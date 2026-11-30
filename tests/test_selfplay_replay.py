"""The replay window of tools/az_bench/selfplay.py (Replay): stored samples come back in forward_flat's layout,
FIFO eviction, packed batches, compact samples and the native TokenStore, compressed targets, save / load, the soft
outcome and HP rings, the HP floor and aux-fight arrays. Fast: no games are played (some tests need the
az_bench_native module for TokenStore). Skipped when torch is missing."""

import os
import tempfile
import unittest

import numpy as np

from selfplay_testlib import HAVE_TORCH, MODULES, chunk, load, native, torch


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class ReplayTest(unittest.TestCase):
    def test_roundtrip_and_eviction(self):
        sp = load()
        rng = np.random.default_rng(0)
        rep = sp.Replay(300, tokens_per_sample=12, actions_per_sample=6)   # small rings: forces wrap and eviction
        chunks, first = [], 0
        for _ in range(12):
            S = int(rng.integers(20, 60))
            c = chunk(rng, S, first)
            rep.add(c)
            chunks.append(c)
            first += S
        self.assertLessEqual(len(rep), 300)
        self.assertEqual(rep.added, first)
        live_first = first - len(rep)
        # Every live sample is among the most recent ones (FIFO), and a batch reproduces them exactly.
        b = rep.sample(np.random.default_rng(1), 64)
        by_id = {}
        for c in chunks:
            S = len(c["outcome"])
            for i in range(S):
                sid = int(c["ids"][c["tok_off"][i], 0]) + 30000 * int(c["ids"][c["tok_off"][i], 2])
                by_id[sid] = (c, i)
        for r in range(64):
            n = int(b["mask"][r].sum())
            self.assertTrue(b["mask"][r, :n].all())
            sid = int(b["ids"][r, 0, 0]) + 30000 * int(b["ids"][r, 0, 2])
            self.assertGreaterEqual(sid, live_first)
            c, i = by_id[sid]
            t0, t1 = c["tok_off"][i], c["tok_off"][i + 1]
            a0, a1 = c["act_off"][i], c["act_off"][i + 1]
            self.assertEqual(n, t1 - t0)
            np.testing.assert_array_equal(b["tok_type"][r, :n], c["tok_type"][t0:t1])
            np.testing.assert_array_equal(b["ids"][r, :n], c["ids"][t0:t1])
            np.testing.assert_array_equal(b["f"][r, :n], c["f"][t0:t1])
            na = int(b["a_mask"][r].sum())
            self.assertEqual(na, a1 - a0)
            np.testing.assert_array_equal(b["a_type"][r, :na], c["a_type"][a0:a1])
            np.testing.assert_array_equal(b["a_src"][r, :na], c["a_src"][a0:a1])
            np.testing.assert_array_equal(b["a_f"][r, :na], c["a_f"][a0:a1])
            np.testing.assert_array_equal(b["policy"][r, :na], c["policy"][a0:a1])
            self.assertTrue((b["a_src"][r, na:] == -1).all())
            for k in ("outcome", "hp_end", "has_policy", "floor", "combat"):
                self.assertEqual(b[k][r], c[k][i], k)

    def test_packed_batch_same_loss_and_grads(self):
        """sample(packed=True) holds the same rows as the padded batch, and forward_packed gives the same losses and
        gradients (fp32, float rounding only), with and without trash entries (pack_step)."""
        sp = load()
        rng = np.random.default_rng(4)
        rep = sp.Replay(2000)
        rep.add(chunk(rng, 400))
        torch.manual_seed(0)
        net = sp.amber_net.jitter_1d_params(sp.amber_net.AmberNet(64, 2))
        net.sdpa = True
        for step in (1, 64):
            b = rep.sample(np.random.default_rng(5), 48)
            p = rep.sample(np.random.default_rng(5), 48, packed=True, pack_step=step)
            B, T = b["mask"].shape
            n = int(b["mask"].sum())
            np.testing.assert_array_equal(p["mask"], b["mask"])
            np.testing.assert_array_equal(p["pack_idx"][:n], np.flatnonzero(b["mask"]))
            self.assertTrue((p["pack_idx"][n:] == B * T).all())
            np.testing.assert_array_equal(p["f"][:n], b["f"].reshape(B * T, -1)[np.flatnonzero(b["mask"])])
            res = []
            for x in (b, p):
                net.zero_grad()
                loss, parts = sp.losses(net, sp.to_torch(x, torch.device("cpu")), 1.0, 1.0, 1.0)
                loss.backward()
                res.append((float(loss), [torch.zeros_like(q) if q.grad is None else q.grad.clone() for q in net.parameters()]))
            self.assertAlmostEqual(res[0][0], res[1][0], places=5)
            for g0, g1 in zip(res[0][1], res[1][1]):
                self.assertLess(float((g0 - g1).abs().max()), 1e-5 + 1e-4 * float(g0.abs().max()))

    def test_soft_policy_head(self):
        """--w-soft-policy (Amber Eye / KataGo): target p^(1/4) renormalised over the legal actions; the soft head is a
        5th output in training mode only; its loss is the masked cross-entropy on policy rows, weighted into the total;
        w = 0 builds no head and gives the old loss."""
        sp = load()
        pol = torch.tensor([[0.81, 0.16, 0.03, 0.0], [0.0, 0.0, 0.0, 0.0]])
        mask = torch.tensor([[True, True, True, False], [True, True, False, False]])
        t = sp.soft_policy_target(pol, mask)
        r = np.array([0.81, 0.16, 0.03]) ** 0.25
        np.testing.assert_allclose(t[0, :3].numpy(), r / r.sum(), rtol=1e-6)
        self.assertEqual(float(t[0, 3]), 0.0)
        self.assertEqual(float(t[1].sum()), 0.0)
        rng = np.random.default_rng(9)
        rep = sp.Replay(2000)
        rep.add(chunk(rng, 300))
        bt = sp.to_torch(rep.sample(np.random.default_rng(1), 40), torch.device("cpu"))
        torch.manual_seed(0)
        plain = sp.amber_net.AmberNet(64, 2)
        torch.manual_seed(0)
        soft = sp.amber_net.AmberNet(64, 2, soft_policy=True)
        self.assertFalse(any(k.startswith("pol_soft") for k in plain.state_dict()))
        self.assertEqual(len(soft.eval()(bt)), 4)
        soft.train()
        out = soft(bt)
        self.assertEqual(len(out), 5)
        soft.load_state_dict({**soft.state_dict(), **plain.state_dict()})
        l0, p0 = sp.losses(plain, bt, 1.0, 1.0, 1.0)
        l1, p1 = sp.losses(soft, bt, 1.0, 1.0, 1.0)   # weight 0: soft output ignored
        self.assertAlmostEqual(float(l0), float(l1), places=6)
        self.assertNotIn("soft_policy", p1)
        l8, p8 = sp.losses(soft, bt, 1.0, 1.0, 1.0, 0.0, 8.0)
        slogit = soft(bt)[4]
        slogp = torch.log_softmax(slogit.float().masked_fill(~bt["a_mask"], -1e4), -1)
        has = bt["has_policy"].bool()
        ce = -(sp.soft_policy_target(bt["policy"], bt["a_mask"]) * slogp).sum(-1)
        want = float(ce[has].mean())
        self.assertAlmostEqual(float(p8["soft_policy"]), want, places=5)
        self.assertAlmostEqual(float(l8), float(l1) + 8.0 * want, places=4)
        gs, gp = torch.autograd.grad(ce[has].mean(), [soft.pol_soft[2].weight, soft.pol[2].weight], allow_unused=True)
        self.assertGreater(float(gs.abs().sum()), 0)   # the soft term moves the soft head, not the normal policy head
        self.assertIsNone(gp)

    @staticmethod
    def compactify(c):
        """The compact form of a chunk (as take_samples gives it with --compact-samples): each run's distinct tokens
        once (order of first use), samples refer to them by index."""
        nt = np.diff(c["tok_off"])
        S = len(nt)
        rows = np.concatenate([c["tok_type"].astype(np.int16)[:, None].view(np.uint16), c["ids"].view(np.uint16),
                               c["f"].view(np.uint16)], 1)
        tt, ids, f, idx, base = [], [], [], [], np.zeros(S, np.int64)
        n_dict, i = 0, 0
        while i < S:
            j = i
            while j < S and c["run"][j] == c["run"][i]:
                j += 1
            lo, hi = c["tok_off"][i], c["tok_off"][j]
            seen = {}
            for t in range(lo, hi):
                seen.setdefault(rows[t].tobytes(), len(seen))
            order = sorted(seen, key=seen.get)
            first = [lo + next(t - lo for t in range(lo, hi) if rows[t].tobytes() == k) for k in order]
            tt.append(c["tok_type"][first]); ids.append(c["ids"][first]); f.append(c["f"][first])
            idx.append(np.array([seen[rows[t].tobytes()] for t in range(lo, hi)], np.uint16))
            base[i:j] = n_dict
            n_dict += len(order)
            i = j
        out = dict(c, tok_type=np.concatenate(tt), ids=np.concatenate(ids), f=np.concatenate(f),
                   tok_idx=np.concatenate(idx), tok_base=base)
        return out

    @unittest.skipUnless(MODULES, "az_bench_native not built")
    def test_compact_same_batches(self):
        """--compact-samples: a compact Replay (one global token dictionary) fed compact chunks (run dictionaries +
        indices) returns exactly the batches of a plain one fed the copied chunks; Replay.expand_chunk undoes
        compactify; a plain Replay takes compact chunks (expanded) and a compact one copied chunks; with a small
        dictionary every live sample still reads its own tokens; tokens shared across runs are stored once; the
        dictionary's reference counts equal the live samples' references, and freed slots are reused; the compact
        window takes less memory."""
        sp = load()
        TS = native().TokenStore
        rng = np.random.default_rng(6)
        plain = sp.Replay(300, tokens_per_sample=48, actions_per_sample=12)
        comp = sp.Replay(300, tokens_per_sample=48, actions_per_sample=12, compact=True, dict_tokens_per_sample=48,
                         token_store=TS)
        tight = sp.Replay(300, tokens_per_sample=24, actions_per_sample=12, compact=True, dict_tokens_per_sample=3,
                          token_store=TS)
        mixed = sp.Replay(300, tokens_per_sample=48, actions_per_sample=12)   # gets compact chunks
        mixed2 = sp.Replay(300, tokens_per_sample=48, actions_per_sample=12, compact=True, dict_tokens_per_sample=48,
                           token_store=TS)
        shared = c0 = None
        flat, first = [], 0
        for _ in range(10):
            S = int(rng.integers(20, 60))
            c = chunk(rng, S, first)
            c["run"] = (np.arange(S) // 5 + first).astype(np.uint64)
            if c0 is None:
                c0 = c
            # Tokens shared across runs (a card in every deck): each sample's last token is the same one.
            last = c["tok_off"][1:] - 1
            for key in ("tok_type", "ids", "f"):
                c[key][last] = c0[key][0]
            # Runs share tokens: every sample of a run repeats some of the run's first sample's tokens.
            for i in range(S):
                r0 = c["tok_off"][i - i % 5]
                lo, hi = c["tok_off"][i], c["tok_off"][i + 1]
                k = min(hi - lo, c["tok_off"][i - i % 5 + 1] - r0) // 2
                for key in ("tok_type", "ids", "f"):
                    c[key][lo:lo + k] = c[key][r0:r0 + k]
            cc = self.compactify(c)
            self.assertLess(len(cc["tok_type"]), len(c["tok_type"]))
            back = sp.Replay.expand_chunk(cc)
            for key in ("tok_type", "ids", "f"):
                np.testing.assert_array_equal(back[key], c[key])
            plain.add(c); comp.add(cc); tight.add(cc); mixed.add(cc); mixed2.add(c)
            flat.append(c)
            first += S
            for r in (comp, tight, mixed2):   # reference counts = the live samples' token references
                live = (r.s_tail + np.arange(len(r))) % r.cs
                nt = r.ntok[live].astype(np.int64)
                cols = np.arange(int(nt.sum())) - np.repeat(np.cumsum(nt) - nt, nt)
                refs = r.tok_idx[(np.repeat(r.idx_start[live], nt) + cols) % r.ci]
                want = np.bincount(refs, minlength=r.store.capacity)
                np.testing.assert_array_equal(r.store.refs(), want)
                self.assertEqual(r.store.used, int((want > 0).sum()))
                self.assertEqual(len(set(refs[np.cumsum(nt) - 1].tolist())), 1)   # the shared token: one slot
        self.assertEqual(len(plain), len(comp))
        self.assertEqual(len(plain), len(mixed))
        self.assertEqual(len(plain), len(mixed2))
        lo = plain.s_tail
        a, b, m, m2 = (r.rows(lo, len(plain)) for r in (plain, comp, mixed, mixed2))
        for key in a:
            np.testing.assert_array_equal(a[key], b[key], key)
            np.testing.assert_array_equal(a[key], m[key], key)
            np.testing.assert_array_equal(a[key], m2[key], key)
        # The tight window keeps fewer samples (dictionary ring full), each read exactly.
        self.assertLess(len(tight), len(plain))
        t = tight.rows(tight.s_tail, len(tight))
        p = plain.rows(tight.s_tail, len(tight))
        for key in t:
            if key in p and p[key].shape == t[key].shape:
                np.testing.assert_array_equal(p[key], t[key], key)
        b1 = comp.sample(np.random.default_rng(9), 64, packed=True)
        b0 = plain.sample(np.random.default_rng(9), 64, packed=True)
        for key in b0:
            np.testing.assert_array_equal(b0[key], b1[key], key)
        self.assertGreater(tight.store.used, 0)
        big_p = sp.Replay(10000)
        big_c = sp.Replay(10000, compact=True, token_store=TS)
        self.assertLess(big_c.nbytes(), 0.5 * big_p.nbytes())

    @unittest.skipUnless(MODULES, "az_bench_native not built")
    def test_save_load_roundtrip(self):
        """--replay-save / --replay-load (2026-11-20): a window saved and loaded into a fresh Replay of the same
        layout gives the same rows, batches and dictionary reference counts, and stays identical while both take
        more chunks (wrap-around, eviction, reused dictionary slots); a different layout or a non-empty window is
        refused."""
        sp = load()
        TS = native().TokenStore
        configs = [dict(tokens_per_sample=24, actions_per_sample=12),
                   dict(tokens_per_sample=24, actions_per_sample=12, compact=True, dict_tokens_per_sample=6,
                        token_store=TS),
                   dict(tokens_per_sample=24, actions_per_sample=12, hp_floors=56, soft_outcome=True, compact=True,
                        dict_tokens_per_sample=6, token_store=TS, compress_targets=True, soft_bytes_per_sample=40,
                        hp_runs_per_sample=0.5)]
        for ci, kw in enumerate(configs):
            rng = np.random.default_rng(40 + ci)
            pool = 300   # shared tokens across chunks: freed and reused dictionary slots
            ptt = rng.integers(0, 9, pool).astype(np.int8)
            pids = rng.integers(0, 50, (pool, 4)).astype(np.int16)
            pf = rng.normal(0, 1, (pool, 64)).astype(np.float16)
            state = {"first": 0}

            def mk():
                S = int(rng.integers(10, 30))
                first = state["first"]
                c = chunk(rng, S, first)
                k = rng.integers(0, pool, len(c["tok_type"]))
                c["tok_type"], c["ids"], c["f"] = ptt[k], pids[k], pf[k]
                c["run"] = (np.arange(S) // 5 + first).astype(np.uint64)
                if kw.get("hp_floors"):
                    c["floor"] = (np.arange(S) % 5 + 1).astype(np.int16)
                    fl = c["floor"].astype(np.int64)
                    hp = rng.integers(0, 80, (S, 56)).astype(np.int16)
                    for i in range(S):   # one HP vector per run
                        hp[i] = hp[i - i % 5]
                    c["hp_floor"] = np.where(np.arange(1, 57)[None, :] >= fl[:, None], hp, -1).astype(np.int16)
                state["first"] += S
                t = rng.dirichlet(np.full(57, 0.3), S).astype(np.float32) if kw.get("soft_outcome") else None
                return (self.compactify(c) if kw.get("compact") else c), t

            def feed(reps, n):
                for _ in range(n):
                    c, t = mk()
                    for r in reps:
                        f0 = r.add(c)
                        if t is not None:
                            r.set_soft_outcome(f0, t)

            def same(a, b):
                self.assertEqual((a.s_tail, a.s_head, a.added), (b.s_tail, b.s_head, b.added))
                ra, rb = a.rows(a.s_tail, len(a)), b.rows(b.s_tail, len(b))
                for key in ra:
                    np.testing.assert_array_equal(np.asarray(ra[key]), np.asarray(rb[key]), err_msg=f"{ci} {key}")
                ba = a.sample(np.random.default_rng(7), 32, 0.5)
                bb = b.sample(np.random.default_rng(7), 32, 0.5)
                for key in ba:
                    np.testing.assert_array_equal(np.asarray(ba[key]), np.asarray(bb[key]), err_msg=f"{ci} {key}")
                if a.compact:
                    np.testing.assert_array_equal(a.store.refs(), b.store.refs())
                    self.assertEqual(a.store.used, b.store.used)

            src = sp.Replay(200, **kw)
            feed([src], 25)   # several times the window: wrapped rings, evicted samples
            self.assertGreater(src.s_tail, 0)
            with tempfile.TemporaryDirectory() as d:
                path = os.path.join(d, "replay")
                src.save(path, extra={"step": 5})
                dst = sp.Replay(200, **kw)
                self.assertEqual(dst.load(path), {"step": 5})
                same(src, dst)
                feed([src, dst], 15)   # both continue identically (dictionary free slots and lookups rebuilt)
                same(src, dst)
                with self.assertRaises(ValueError):   # loading into a non-empty window
                    dst.load(path)
                with self.assertRaises(ValueError):   # another layout (--window)
                    sp.Replay(150, **kw).load(path)

    def test_compact_eviction_fuzz(self):
        """Compact Replay with a small dictionary and tokens drawn from a small pool (heavy sharing across chunks,
        so evicting old samples frees tokens the incoming chunk uses): every add either fits or, only for a chunk
        with more distinct tokens than the whole dictionary, raises ValueError; reference counts stay equal to the
        live samples' references and every live sample reads its own tokens."""
        sp = load()
        TS = native().TokenStore
        for seed in range(12):   # seeds 1, 6, 7, 9, 11 hit the stale count_new of the first global version
            rng = np.random.default_rng(seed)
            cs, per = int(rng.integers(40, 200)), int(rng.integers(1, 4))
            pool = int(rng.integers(cs * per // 2, cs * per * 2))   # about the dictionary's size
            ptt = rng.integers(0, 9, pool).astype(np.int8)
            pids = rng.integers(0, 50, (pool, 4)).astype(np.int16)
            pf = rng.normal(0, 1, (pool, 64)).astype(np.float16)
            rep = sp.Replay(cs, tokens_per_sample=24, actions_per_sample=12, compact=True,
                            dict_tokens_per_sample=per, token_store=TS)
            plain = sp.Replay(4000, tokens_per_sample=24, actions_per_sample=12)   # every sample, for the check
            first = 0
            for _ in range(40):
                S = int(rng.integers(5, 40))
                c = chunk(rng, S, first)
                k = rng.integers(0, pool, len(c["tok_type"]))
                c["tok_type"], c["ids"], c["f"] = ptt[k], pids[k], pf[k]
                c["run"] = (np.arange(S) // 4 + first).astype(np.uint64)
                cc = self.compactify(c)
                try:
                    rep.add(cc)
                except ValueError:
                    self.assertGreater(len(np.unique(k)), rep.store.capacity - 16)
                    break
                plain.add(c)
                first += S
                live = (rep.s_tail + np.arange(len(rep))) % rep.cs
                nt = rep.ntok[live].astype(np.int64)
                cols = np.arange(int(nt.sum())) - np.repeat(np.cumsum(nt) - nt, nt)
                refs = rep.tok_idx[(np.repeat(rep.idx_start[live], nt) + cols) % rep.ci]
                np.testing.assert_array_equal(rep.store.refs(), np.bincount(refs, minlength=rep.store.capacity))
                if len(rep):
                    got = rep.rows(rep.s_tail, len(rep))
                    want = plain.rows(rep.s_tail, len(rep))
                    for key in ("tok_type", "ids", "f", "mask", "a_type", "outcome"):
                        np.testing.assert_array_equal(got[key], want[key], key)

    @unittest.skipUnless(MODULES, "az_bench_native not built")
    def test_compress_targets(self):
        """--compress-targets: a compressed compact Replay returns the batches of an uncompressed one (per-floor HP
        labels identical: kept once per run; tokens, actions, policy identical), and EMA outcome targets within
        8-bit quantization (|q/255 renormalised - p| < 1/255 + renorm); unset targets are the final outcome; the
        losses agree except the EMA term, which moves only within quantization noise; tight byte / run rings evict
        early but every live sample stays exact; less memory."""
        sp = load()
        TS = native().TokenStore
        rng = np.random.default_rng(21)
        kw = dict(tokens_per_sample=48, actions_per_sample=12, hp_floors=56, soft_outcome=True, compact=True,
                  dict_tokens_per_sample=48, token_store=TS)
        ref = sp.Replay(400, **kw)
        cmp_ = sp.Replay(400, compress_targets=True, soft_bytes_per_sample=60, hp_runs_per_sample=1.0, **kw)
        tight = sp.Replay(400, compress_targets=True, soft_bytes_per_sample=16, hp_runs_per_sample=0.05, **kw)
        # Only the byte ring tight (HP run ring roomy): every eviction comes from overwritten soft bytes.
        tbyte = sp.Replay(400, compress_targets=True, soft_bytes_per_sample=12, hp_runs_per_sample=1.0, **kw)
        tq = []   # (first, exact uint8 quantization) of each set chunk, for an independent check
        first, chunks = 0, []
        for n in range(8):
            S = int(rng.integers(20, 60))
            c = chunk(rng, S, first)
            c["run"] = (np.arange(S) // 6 + first).astype(np.uint64)
            # Per-floor HP as the driver writes it: the run's HP per floor, masked before the sample's floor.
            runs = np.asarray(c["run"])
            c["floor"] = np.zeros(S, np.int16)
            vec = {}
            for i in range(S):
                r = int(runs[i])
                if r not in vec:
                    vec[r] = (rng.integers(0, 120, 56).astype(np.int16), int(rng.integers(0, 40)))
                c["floor"][i] = vec[r][1] + i % 6
            fl = np.clip(c["floor"].astype(np.int64), 1, 56)
            c["hp_floor"] = np.where(np.arange(1, 57)[None, :] >= fl[:, None],
                                     np.stack([vec[int(r)][0] for r in runs]), -1).astype(np.int16)
            cc = self.compactify(c)
            fr = [r.add(cc) for r in (ref, cmp_, tight, tbyte)]
            if n % 3 != 2:   # some chunks keep their final-outcome targets (set_soft_outcome not called)
                t = rng.dirichlet(np.full(57, 0.3), S).astype(np.float32)
                for r, f0 in zip((ref, cmp_, tight), fr):
                    r.set_soft_outcome(f0, t)
            # tbyte: every chunk set, intervals ~57 bytes > 12 per sample, so the byte ring wraps repeatedly.
            tb = rng.dirichlet(np.full(57, 0.3), S).astype(np.float32)
            tbyte.set_soft_outcome(fr[3], tb)
            q = np.rint(tb.astype(np.float64) * 255.0)
            tq.append((fr[3], q / q.sum(-1, keepdims=True)))
            first += S
        self.assertEqual(len(ref), len(cmp_))
        a = ref.rows(ref.s_tail, len(ref))
        b = cmp_.rows(ref.s_tail, len(ref))
        for key in a:
            if key != "soft_outcome":
                np.testing.assert_array_equal(a[key], b[key], key)
        np.testing.assert_allclose(b["soft_outcome"].sum(-1), 1.0, atol=1e-5)
        self.assertLess(float(np.abs(a["soft_outcome"] - b["soft_outcome"]).max()), 0.02)
        unset = a["soft_outcome"].max(-1) == 1.0
        self.assertTrue(unset.any())
        np.testing.assert_array_equal(a["soft_outcome"][unset], b["soft_outcome"][unset])
        self.assertLess(cmp_.soft_stats[1] / cmp_.soft_stats[0], 57)   # the nonzero interval only
        # Tight rings: fewer samples, each exact.
        self.assertLess(len(tight), len(ref))
        t = tight.rows(tight.s_tail, len(tight))
        u = cmp_.rows(tight.s_tail, len(tight))
        for key in t:
            np.testing.assert_array_equal(t[key], u[key], key)
        # Tight byte ring: evicted through overwritten soft bytes only; every live sample's EMA target is exactly its
        # own quantized target (an under-evicted sample would decode another sample's bytes).
        self.assertLess(len(tbyte), len(ref) // 2)   # bounded by the byte ring (12 of ~57 bytes per sample)
        v = tbyte.rows(tbyte.s_tail, len(tbyte))
        want = np.concatenate([q for _, q in tq])[-len(tbyte):]
        np.testing.assert_allclose(v["soft_outcome"], want, rtol=0, atol=1e-6)
        # Losses: equal but for the EMA term, which moves within quantization noise.
        torch.manual_seed(0)
        net = sp.amber_net.AmberNet(64, 2, hp_floors=56)
        la = sp.losses(net, sp.to_torch(a, torch.device("cpu")), 1.0, 1.0, 1.0, 1.0)[1]
        lb = sp.losses(net, sp.to_torch(b, torch.device("cpu")), 1.0, 1.0, 1.0, 1.0)[1]
        for k in la:
            if k == "outcome_ema":
                self.assertLess(abs(float(la[k]) - float(lb[k])), 0.02 * float(la[k]) + 1e-3, k)
            else:
                self.assertEqual(float(la[k]), float(lb[k]), k)
        self.assertLess(cmp_.nbytes(), ref.nbytes())

    @unittest.skipUnless(MODULES, "az_bench_native not built")
    def test_eviction_scans_equal_full_scan(self):
        """The eviction scans of the compact window read it from its old end in blocks, so their cost does not grow
        with the window. With tiny blocks and tight rings every call returns what a test of all live samples
        returns (evictions longer than a block included), and the window ends up identical to one scanned in a
        single block. Targets set out of sample order switch the byte-ring scan to all live samples (same result);
        a loaded window finds out from its data whether its targets are in order."""
        sp = load()
        TS = native().TokenStore
        seen = {"keep": 0, "keep_multi": 0, "soft": 0, "soft_multi": 0}

        class Checked(sp.Replay):
            def _first_keep(self, live, keep):
                got = super()._first_keep(live, keep)
                ok = keep((self.s_tail + np.arange(live)) % self.cs)
                want = int(np.argmax(ok)) if ok.any() else live
                assert got == want, ("first_keep", got, want)
                seen["keep"] += want > 0
                seen["keep_multi"] += want > self.SCAN_BLOCK
                return got

            def _soft_bytes_evict(self, live, limit):
                got = super()._soft_bytes_evict(live, limit)
                j = (self.s_tail + np.arange(live)) % self.cs
                bad = (self.sq_len[j] > 0) & (self.sq_start[j] < limit)
                want = int(np.flatnonzero(bad)[-1]) + 1 if bad.any() else 0
                assert got == want, ("soft_bytes_evict", got, want, self.sq_ordered)
                seen["soft"] += want > 0
                seen["soft_multi"] += want > self.SCAN_BLOCK
                return got

        def hp_chunk(rng, S, first):   # per-floor HP as the driver writes it (one vector per run)
            c = chunk(rng, S, first)
            c["run"] = (np.arange(S) // 6 + first).astype(np.uint64)
            runs = np.asarray(c["run"])
            vec = {int(r): (rng.integers(0, 120, 56).astype(np.int16), int(rng.integers(0, 40))) for r in runs}
            c["floor"] = np.array([vec[int(r)][1] + i % 6 for i, r in enumerate(runs)], np.int16)
            fl = np.clip(c["floor"].astype(np.int64), 1, 56)
            c["hp_floor"] = np.where(np.arange(1, 57)[None, :] >= fl[:, None],
                                     np.stack([vec[int(r)][0] for r in runs]), -1).astype(np.int16)
            return self.compactify(c)

        kw = dict(tokens_per_sample=48, actions_per_sample=12, hp_floors=56, soft_outcome=True, compact=True,
                  dict_tokens_per_sample=48, token_store=TS, compress_targets=True)
        rings = [dict(soft_bytes_per_sample=12, hp_runs_per_sample=1.0),    # byte ring tight
                 dict(soft_bytes_per_sample=60, hp_runs_per_sample=0.05),   # run ring tight
                 dict(soft_bytes_per_sample=60, hp_runs_per_sample=1.0)]    # sample / index rings
        for block in (1, 3, 8):
            Checked.SCAN_BLOCK = block
            for seed in range(3):
                rng = np.random.default_rng(100 * block + seed)
                pairs = [(Checked(300, **kw, **r), sp.Replay(300, **kw, **r)) for r in rings]
                first = 0
                for n in range(24):
                    S = int(rng.integers(20, 56))   # at most 55 * 57 bytes: fits the tight byte ring
                    cc = hp_chunk(rng, S, first)
                    t = rng.dirichlet(np.full(57, 0.3), S).astype(np.float32)
                    for a, b in pairs:
                        fa, fb = a.add(cc), b.add(cc)
                        self.assertEqual(fa, fb)
                        if n % 4 != 3:   # some chunks keep their final-outcome targets
                            a.set_soft_outcome(fa, t)
                            b.set_soft_outcome(fb, t)
                    first += S
                for a, b in pairs:
                    self.assertTrue(a.sq_ordered and b.sq_ordered)
                    self.assertEqual((a.s_tail, a.s_head, a.q_head), (b.s_tail, b.s_head, b.q_head))
                    ra, rb = a.rows(a.s_tail, len(a)), b.rows(b.s_tail, len(b))
                    for key in ra:
                        np.testing.assert_array_equal(ra[key], rb[key], key)
        self.assertGreater(seen["keep_multi"], 20)   # evictions longer than one block happened in both scans
        self.assertGreater(seen["soft_multi"], 20)
        # Out of order: chunk A's targets set after chunk B's. The scan tests all live samples from then on.
        Checked.SCAN_BLOCK = 2
        rng = np.random.default_rng(7)
        a = Checked(300, **kw, **rings[0])
        fa = a.add(hp_chunk(rng, 30, 0))
        fb = a.add(hp_chunk(rng, 30, 30))
        a.set_soft_outcome(fb, rng.dirichlet(np.full(57, 0.3), 30).astype(np.float32))
        self.assertTrue(a.sq_ordered)
        a.set_soft_outcome(fa, rng.dirichlet(np.full(57, 0.3), 30).astype(np.float32))
        self.assertFalse(a.sq_ordered)
        self.assertFalse(a._sq_starts_rise())
        first, before = 60, seen["soft"]
        for n in range(12):
            S = int(rng.integers(20, 56))
            f0 = a.add(hp_chunk(rng, S, first))
            a.set_soft_outcome(f0, rng.dirichlet(np.full(57, 0.3), S).astype(np.float32))
            first += S
        self.assertGreater(seen["soft"], before)
        # Save / load: the flag comes from the loaded data (out-of-order targets long evicted: in order again).
        with tempfile.TemporaryDirectory() as d:
            a.save(os.path.join(d, "w"))
            b = Checked(300, **kw, **rings[0])
            b.load(os.path.join(d, "w"))
            self.assertEqual(b.sq_ordered, a._sq_starts_rise())
            self.assertTrue(b.sq_ordered)
            self.assertEqual(b.sq_hi, b.s_head)
            S = 40
            cc, t = hp_chunk(rng, S, first), rng.dirichlet(np.full(57, 0.3), S).astype(np.float32)
            a.sq_ordered = True   # same scan in both; Checked compares each with the full scan
            for r in (a, b):
                r.set_soft_outcome(r.add(cc), t)
            ra, rb = a.rows(a.s_tail, len(a)), b.rows(b.s_tail, len(b))
            for key in ra:
                np.testing.assert_array_equal(ra[key], rb[key], key)

    @unittest.skipUnless(MODULES, "az_bench_native not built")
    def test_token_store(self):
        """TokenStore (the global dictionary): random intern / release against a model. Equal tokens share a slot
        while referenced, reference counts and used slots match, released slots are reused, a full store throws and
        the slots' contents are the tokens (many deletions exercise the table's backward-shift deletion)."""
        TS = native().TokenStore
        rng = np.random.default_rng(11)
        pool = 300
        tt = rng.integers(0, 9, pool).astype(np.int8)
        ids = rng.integers(0, 50, (pool, 4)).astype(np.int16)
        f = rng.normal(0, 1, (pool, 64)).astype(np.float16)
        st = TS(120)
        vt, vi, vf = st.views()
        slot_of, refs = {}, {}
        held = []   # slots referenced, one entry per reference
        for step in range(400):
            if rng.random() < 0.55 or not held:
                k = rng.choice(pool, int(rng.integers(1, 12)), replace=True)
                uk, cnt = np.unique(k, return_counts=True)
                new = sum(1 for x in uk if x not in slot_of)
                if new > st.free:
                    with self.assertRaises(RuntimeError):
                        st.intern(tt[uk], ids[uk], f[uk].view(np.uint16), cnt.astype(np.int64))
                    break
                self.assertGreaterEqual(st.count_new(tt[uk], ids[uk], f[uk].view(np.uint16), cnt.astype(np.int64)), new)
                sl = st.intern(tt[uk], ids[uk], f[uk].view(np.uint16), cnt.astype(np.int64))
                for x, s_, c in zip(uk, sl, cnt):
                    if x in slot_of:
                        self.assertEqual(s_, slot_of[x])
                    slot_of[x] = int(s_)
                    refs[x] = refs.get(x, 0) + int(c)
                    held += [int(x)] * int(c)
            else:
                drop = rng.choice(len(held), int(rng.integers(1, min(len(held), 20) + 1)), replace=False)
                xs = [held[i] for i in drop]
                st.release(np.array([slot_of[x] for x in xs], np.int32))
                for i in sorted(drop, reverse=True):
                    held.pop(i)
                for x in xs:
                    refs[x] -= 1
                    if refs[x] == 0:
                        del refs[x], slot_of[x]
            self.assertEqual(st.used, len(slot_of))
            r = st.refs()
            for x, s_ in slot_of.items():
                self.assertEqual(r[s_], refs[x])
                self.assertEqual(vt[s_], tt[x])
                np.testing.assert_array_equal(vi[s_], ids[x])
                np.testing.assert_array_equal(vf[s_], f[x])
            self.assertEqual(int(r.sum()), len(held))
        self.assertGreater(len(slot_of), 0)
        with self.assertRaises(RuntimeError):   # a slot without references cannot be released
            st.release(np.array([-1], np.int32))

    def test_policy_frac(self):
        sp = load()
        rng = np.random.default_rng(2)
        rep = sp.Replay(1000)
        rep.add(chunk(rng, 500))
        b = rep.sample(np.random.default_rng(3), 200, policy_frac=0.9)
        self.assertGreaterEqual(int(b["has_policy"].sum()), 180)


class AmberUtilityTest(unittest.TestCase):
    def test_replay_carries_hp_floor(self):
        sp = load()
        rng = np.random.default_rng(4)
        rep = sp.Replay(500, hp_floors=56)
        c = chunk(rng, 100)
        c["hp_floor"] = rng.integers(-1, 90, (100, 56)).astype(np.int16)
        rep.add(c)
        b = rep.sample(np.random.default_rng(5), 50)
        self.assertEqual(b["hp_floor"].shape, (50, 56))
        rows = {tuple(r) for r in c["hp_floor"]}
        self.assertTrue(all(tuple(r) in rows for r in b["hp_floor"]))


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class ValueEmaTest(unittest.TestCase):
    @unittest.skipUnless(MODULES, "az_bench_native not built")
    def test_hp_soft_targets(self):
        """--hp-ema-search (Replay hp_soft): the floor HP targets (round(255 p) rows from the driver) and per-floor
        targets of a chunk come back per sample, renormalised, from a plain window and from a compressed one (HP
        bytes after the outcome bytes in the byte ring), also through wrap-around, eviction by a tight byte ring and
        save / load; before set_soft_outcome a compressed sample's floor HP target is its real HP; without the option
        a window's layout is the old one; losses: targets equal to the real labels give the real-label losses, other
        targets change only the trained terms."""
        sp = load()
        TS = native().TokenStore
        rng = np.random.default_rng(77)
        plain_kw = dict(tokens_per_sample=48, actions_per_sample=12, hp_floors=56, soft_outcome=True)
        ckw = dict(compact=True, dict_tokens_per_sample=48, token_store=TS, compress_targets=True,
                   hp_runs_per_sample=1.0, **plain_kw)
        ref = sp.Replay(400, hp_soft=True, **plain_kw)
        cmp_ = sp.Replay(400, hp_soft=True, soft_bytes_per_sample=60, hp_bytes_per_sample=260, **ckw)
        tight = sp.Replay(400, hp_soft=True, soft_bytes_per_sample=12, hp_bytes_per_sample=8, **ckw)
        old = sp.Replay(400, soft_bytes_per_sample=60, **ckw)
        self.assertFalse(any(k.startswith("hq_") or "hp_target" in k or "hp_floor_target" in k
                             for k in old._layout()["arrays"]))
        self.assertNotEqual(old._layout(), cmp_._layout())
        with self.assertRaises(ValueError):
            sp.Replay(100, hp_soft=True, tokens_per_sample=12, actions_per_sample=6)
        want_hp, want_hpf, first = [], [], 0
        for n in range(9):
            S = int(rng.integers(20, 60))
            c = chunk(rng, S, first)
            c["run"] = (np.arange(S) // 6 + first).astype(np.uint64)
            c["floor"] = (np.arange(S) % 6 + 1 + n).astype(np.int16)
            vec = rng.integers(0, 120, (S, 56)).astype(np.int16)
            for i in range(S):   # one HP vector per run
                vec[i] = vec[i - i % 6]
            keep = np.arange(1, 57)[None, :] >= c["floor"].astype(np.int64)[:, None]
            c["hp_floor"] = np.where(keep, vec, -1).astype(np.int16)
            # Floor HP targets as the driver gives them: round(255 p) of a peaked distribution, 0 outside an interval.
            centre = rng.integers(0, 200, S)
            p = np.exp(-0.5 * ((np.arange(256)[None, :] - centre[:, None]) / rng.uniform(0.3, 6.0, (S, 1))) ** 2)
            q = np.rint(255.0 * p / p.sum(-1, keepdims=True)).astype(np.uint8)
            c["hp_target"] = q
            c["hp_floor_target"] = np.where(keep, rng.random((S, 56)), -1.0).astype(np.float32)
            t = rng.dirichlet(np.full(57, 0.3), S).astype(np.float32)
            cc = ReplayTest.compactify(c)   # keeps the chunk's other keys (the targets)
            f0 = ref.add(c)
            ref.set_soft_outcome(f0, t)
            for r in (cmp_, tight):
                f1 = r.add(cc)
                if r is cmp_:   # until set: the real HP at the end of the floor
                    b = r.rows(f1, S)
                    np.testing.assert_array_equal(b["hp_target"].argmax(1), c["hp_end"].clip(0, 255))
                    np.testing.assert_array_equal(b["hp_target"].max(1), 1.0)
                    with self.assertRaises(ValueError):
                        r.set_soft_outcome(f1, t)   # the floor HP targets are missing
                r.set_soft_outcome(f1, t, c["hp_target"])
            want_hp.append(q.astype(np.float32) / q.astype(np.float32).sum(-1, keepdims=True))
            want_hpf.append(np.where(keep, np.rint(c["hp_floor_target"].clip(0, 1) * 255.0) / 255.0, -1.0)
                            .astype(np.float32))   # kept as whole HP
            first += S
        want_hp, want_hpf = np.concatenate(want_hp), np.concatenate(want_hpf)
        for r in (ref, cmp_, tight):
            v = r.rows(r.s_tail, len(r))
            np.testing.assert_allclose(v["hp_target"], want_hp[r.s_tail:r.s_head], rtol=0, atol=1e-6)
            np.testing.assert_allclose(v["hp_floor_target"], want_hpf[r.s_tail:r.s_head], rtol=0, atol=1e-6)
            np.testing.assert_array_equal(v["hp_floor_target"] < 0, v["hp_floor"] < 0)
        self.assertEqual(len(ref), len(cmp_))
        self.assertLess(len(tight), len(ref) // 2)   # the byte ring (20 bytes per sample) decides
        a, b = ref.rows(ref.s_tail, len(ref)), cmp_.rows(cmp_.s_tail, len(cmp_))
        for key in ("hp_end", "hp_floor", "floor", "outcome", "policy"):
            np.testing.assert_array_equal(a[key], b[key], key)
        # A random batch carries each sample's own targets.
        bt = cmp_.sample(np.random.default_rng(3), 64)
        sid = bt["ids"][:, 0, 0].astype(np.int64) + 30000 * bt["ids"][:, 0, 2].astype(np.int64)
        np.testing.assert_allclose(bt["hp_target"], want_hp[sid], rtol=0, atol=1e-6)
        np.testing.assert_allclose(bt["hp_floor_target"], want_hpf[sid], rtol=0, atol=1e-6)
        # save / load keeps them.
        with tempfile.TemporaryDirectory() as d:
            cmp_.save(os.path.join(d, "w"))
            again = sp.Replay(400, hp_soft=True, soft_bytes_per_sample=60, hp_bytes_per_sample=260, **ckw)
            again.load(os.path.join(d, "w"))
            c2 = again.rows(again.s_tail, len(again))
            for key in b:
                np.testing.assert_array_equal(np.asarray(b[key]), np.asarray(c2[key]), key)
            with self.assertRaises(ValueError):
                old.check_layout(os.path.join(d, "w"))   # saved with the option, loaded without: refused
        torch.manual_seed(0)
        net = sp.amber_net.AmberNet(d=32, layers=1, hp_floors=56)
        # Another byte ring size (--replay-soft-bytes / --replay-hp-bytes changed) loads too: the same rows; a
        # smaller ring keeps the newest samples that fit; samples added afterwards keep working.
        with tempfile.TemporaryDirectory() as d:
            cmp_.save(os.path.join(d, "w"))
            for sb, hb in ((80, 300), (40, 60), (8, 8)):
                other = sp.Replay(400, hp_soft=True, soft_bytes_per_sample=sb, hp_bytes_per_sample=hb, **ckw)
                other.load(os.path.join(d, "w"))
                self.assertEqual(other.s_head, cmp_.s_head)
                self.assertTrue(0 < len(other) <= len(cmp_))
                self.assertEqual(len(other) == len(cmp_), sb + hb >= 100, (sb, hb))
                x, y = cmp_.rows(other.s_tail, len(other)), other.rows(other.s_tail, len(other))
                for key in x:
                    np.testing.assert_array_equal(np.asarray(x[key]), np.asarray(y[key]), key)
                c = chunk(rng, 30, first)
                c["run"] = (np.arange(30) // 6 + first).astype(np.uint64)
                c["floor"] = np.full(30, 2, np.int16)
                c["hp_floor"] = np.where(np.arange(1, 57)[None, :] >= 2, 40, -1).astype(np.int16) * np.ones((30, 1), np.int16)
                c["hp_target"] = np.zeros((30, 256), np.uint8)
                c["hp_target"][:, 50:53] = (60, 135, 60)
                c["hp_floor_target"] = np.where(np.arange(1, 57)[None, :] >= 2, 0.2, -1.0).astype(np.float32) * np.ones((30, 1), np.float32)
                f1 = other.add(ReplayTest.compactify(c))
                other.set_soft_outcome(f1, np.full((30, 57), 1 / 57, np.float32), c["hp_target"])
                v = other.rows(f1, 30)
                np.testing.assert_allclose(v["hp_target"][:, 50:53], np.array([60, 135, 60]) / 255.0 * np.ones((30, 1)), atol=1e-6)
                z = other.rows(other.s_tail, f1 - other.s_tail)   # the loaded samples still live are intact
                w0 = cmp_.rows(other.s_tail, f1 - other.s_tail)
                for key in ("hp_target", "soft_outcome", "hp_floor_target"):
                    np.testing.assert_array_equal(z[key], w0[key], key)
        # A window saved WITHOUT the option loads into a replay with it (other byte ring size): the same rows, the
        # old samples' HP targets are their real labels, and samples added afterwards carry their search targets.
        for okw, nkw in ((dict(soft_bytes_per_sample=60, **ckw), dict(soft_bytes_per_sample=60, hp_bytes_per_sample=30, **ckw)),
                         (dict(soft_bytes_per_sample=60, **ckw), dict(soft_bytes_per_sample=40, hp_bytes_per_sample=8, **ckw)),
                         (plain_kw, plain_kw)):
            compact = "compact" in okw
            src = sp.Replay(400, **okw)
            mk_first = [0]

            def mk(S):
                c = chunk(rng, S, mk_first[0])
                c["run"] = (np.arange(S) // 6 + mk_first[0]).astype(np.uint64)
                c["floor"] = (np.arange(S) % 6 + 3).astype(np.int16)
                vec = rng.integers(0, 300, (S, 56)).astype(np.int16)   # HP above 255 too
                for i in range(S):
                    vec[i] = vec[i - i % 6]
                keep = np.arange(1, 57)[None, :] >= c["floor"].astype(np.int64)[:, None]
                c["hp_floor"] = np.where(keep, vec, -1).astype(np.int16)
                mk_first[0] += S
                return c, keep, rng.dirichlet(np.full(57, 0.3), S).astype(np.float32)

            for _ in range(12):   # wraps: the old byte ring's live bytes are spread around it
                c, _, t = mk(int(rng.integers(30, 60)))
                src.set_soft_outcome(src.add(ReplayTest.compactify(c) if compact else c), t)
            with tempfile.TemporaryDirectory() as d:
                src.save(os.path.join(d, "w"))
                dst = sp.Replay(400, hp_soft=True, **nkw)
                dst.load(os.path.join(d, "w"))
            self.assertEqual(dst.migrated_hp, len(dst))
            self.assertEqual((dst.s_head, dst.added), (src.s_head, src.added))
            if nkw.get("soft_bytes_per_sample", 60) + nkw.get("hp_bytes_per_sample", 0) < 57:
                self.assertTrue(0 < len(dst) < len(src))   # a smaller byte ring keeps the newest samples that fit
            else:
                self.assertEqual(len(dst), len(src))
            a, b = src.rows(dst.s_tail, len(dst)), dst.rows(dst.s_tail, len(dst))
            for key in a:
                np.testing.assert_array_equal(np.asarray(a[key]), np.asarray(b[key]), key)
            np.testing.assert_array_equal(b["hp_target"].argmax(1), a["hp_end"].clip(0, 255))
            np.testing.assert_array_equal(b["hp_target"].max(1), 1.0)
            np.testing.assert_allclose(b["hp_floor_target"],
                                       np.where(a["hp_floor"] >= 0, a["hp_floor"].clip(0, 255) / 255.0, -1.0), atol=1e-6)
            # real-label targets: the trained HP losses are the real-label losses
            bt = sp.to_torch(dst.sample(np.random.default_rng(9), 32), "cpu")
            _, parts = sp.losses(net, bt, 1, 1, 1, 1)
            self.assertAlmostEqual(float(parts["hp_ema"]), float(parts["hp"]), places=4)
            self.assertAlmostEqual(float(parts["hp_floor_ema"]), float(parts["hp_floor"]), places=6)
            # new samples on top
            c, keep, t = mk(40)
            centre = rng.integers(0, 200, 40)
            pq = np.exp(-0.5 * ((np.arange(256)[None, :] - centre[:, None]) / 3.0) ** 2)
            c["hp_target"] = np.rint(255.0 * pq / pq.sum(-1, keepdims=True)).astype(np.uint8)
            c["hp_floor_target"] = np.where(keep, rng.random((40, 56)), -1.0).astype(np.float32)
            f1 = dst.add(ReplayTest.compactify(c) if compact else c)
            dst.set_soft_outcome(f1, t, c["hp_target"])
            v = dst.rows(f1, 40)
            q = c["hp_target"].astype(np.float32)
            np.testing.assert_allclose(v["hp_target"], q / q.sum(-1, keepdims=True), atol=1e-6)
            np.testing.assert_allclose(v["hp_floor_target"],
                                       np.where(keep, np.rint(c["hp_floor_target"].clip(0, 1) * 255.0) / 255.0, -1.0), atol=1e-6)
            w = dst.rows(dst.s_tail, f1 - dst.s_tail)   # the old samples still live keep their real labels
            np.testing.assert_array_equal(w["hp_target"].max(1), 1.0)
            np.testing.assert_array_equal(w["hp_target"].argmax(1), w["hp_end"].clip(0, 255))
            np.testing.assert_array_equal(w["soft_outcome"], src.rows(dst.s_tail, f1 - dst.s_tail)["soft_outcome"])
        # Losses.
        bt = sp.to_torch(cmp_.sample(np.random.default_rng(4), 32), "cpu")
        base = {k: v for k, v in bt.items() if k not in ("hp_target", "hp_floor_target")}
        total0, parts0 = sp.losses(net, base, 1, 1, 1, 1)
        real = dict(base, hp_target=torch.nn.functional.one_hot(bt["hp_end"].long().clamp(0, 255), 256).float(),
                    hp_floor_target=torch.where(bt["hp_floor"] >= 0, bt["hp_floor"].float().clamp(0, 255) / 255.0,
                                                torch.full_like(bt["hp_floor"], -1).float()))
        total1, parts1 = sp.losses(net, real, 1, 1, 1, 1)
        self.assertAlmostEqual(float(total0.detach()), float(total1.detach()), places=4)
        self.assertAlmostEqual(float(parts1["hp_ema"]), float(parts1["hp"]), places=4)
        self.assertAlmostEqual(float(parts1["hp_floor_ema"]), float(parts1["hp_floor"]), places=6)
        total2, parts2 = sp.losses(net, bt, 1, 1, 1, 1)
        for k in ("hp", "hp_floor", "outcome", "outcome_ema", "policy"):
            self.assertAlmostEqual(float(parts2[k]), float(parts1[k]), places=5, msg=k)
        self.assertNotAlmostEqual(float(parts2["hp_ema"]), float(parts2["hp"]), places=2)
        self.assertNotAlmostEqual(float(parts2["hp_floor_ema"]), float(parts2["hp_floor"]), places=3)
        self.assertAlmostEqual(float(total2.detach()),
                               float(total1.detach() - parts1["hp_ema"] - parts1["hp_floor_ema"]
                                     + parts2["hp_ema"] + parts2["hp_floor_ema"]), places=4)

    def test_replay_soft_ring_and_loss(self):
        sp = load()
        rng = np.random.default_rng(5)
        rep = sp.Replay(120, tokens_per_sample=12, actions_per_sample=6, soft_outcome=True)
        first_id, firsts = 0, []
        for _ in range(5):   # 5 x 40 samples into 120: wraps and evicts
            c = chunk(rng, 40, first_id)
            first = rep.add(c)
            self.assertEqual(first, first_id)
            # Until set: the final outcome.
            b = rep.rows(first, 40)
            np.testing.assert_array_equal(b["soft_outcome"].argmax(1), c["outcome"])
            np.testing.assert_array_equal(b["ids"][:, 0, 0], np.arange(first_id, first_id + 40) % 30000)
            tgt = rng.dirichlet(np.ones(57), 40).astype(np.float32)
            rep.set_soft_outcome(first, tgt)
            np.testing.assert_allclose(rep.rows(first, 40)["soft_outcome"], tgt, atol=2e-3)   # float16 storage
            firsts.append((first, tgt))
            first_id += 40
        with self.assertRaises(ValueError):
            rep.rows(0, 10)   # evicted
        # A random batch carries each sample's own target.
        b = rep.sample(np.random.default_rng(6), 64)
        by_id = {f + i: t[i] for f, t in firsts for i in range(40)}
        for r in range(64):
            np.testing.assert_allclose(b["soft_outcome"][r], by_id[int(b["ids"][r, 0, 0])], atol=2e-3)
        # Setting targets of partly evicted samples writes only the live ones.
        rep.set_soft_outcome(first_id - 160, np.full((80, 57), 1 / 57, np.float32))
        self.assertTrue(np.allclose(rep.rows(first_id - 120, 40)["soft_outcome"], 1 / 57, atol=1e-3))
        # Loss: a one-hot soft target gives the plain cross-entropy; "outcome" is always the final-outcome CE.
        net = sp.amber_net.AmberNet(d=32, layers=1)
        bt = sp.to_torch(rep.sample(np.random.default_rng(7), 16), "cpu")
        _, parts0 = sp.losses(net, {k: v for k, v in bt.items() if k != "soft_outcome"}, 1, 1, 1)
        bt["soft_outcome"] = torch.nn.functional.one_hot(bt["outcome"].long(), 57).float()
        total1, parts1 = sp.losses(net, bt, 1, 1, 1)
        self.assertAlmostEqual(float(parts1["outcome_ema"]), float(parts1["outcome"]), places=4)
        self.assertAlmostEqual(float(parts0["outcome"]), float(parts1["outcome"]), places=5)
        bt["soft_outcome"] = torch.full_like(bt["soft_outcome"], 1 / 57)
        total2, parts2 = sp.losses(net, bt, 1, 1, 1)
        self.assertNotAlmostEqual(float(total1.detach()), float(total2.detach()), places=3)
        self.assertAlmostEqual(float(parts2["outcome"]), float(parts1["outcome"]), places=5)


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class AuxFightsTest(unittest.TestCase):
    """--aux-fights: labels from the HP head, the loss, the optimizer state across the aux group and the replay
    window across the aux arrays."""

    def test_replay_window_across_aux_arrays(self):
        sp = load()
        rng = np.random.default_rng(3)
        ch = chunk(rng, 40)
        with tempfile.TemporaryDirectory() as d:
            plain = sp.Replay(200)
            plain.add(ch)
            plain.save(os.path.join(d, "plain"))
            aux = sp.Replay(200, aux_slots=5)
            aux.load(os.path.join(d, "plain"))   # saved without: mask 0
            self.assertEqual(len(aux), 40)
            self.assertEqual(int(aux.meta["aux_mask"].sum()), 0)
            c2 = dict(chunk(rng, 10, first_id=100))
            c2["aux_target"] = np.full((10, 10), 7, np.uint8)
            c2["aux_mask"] = np.full(10, 31, np.uint8)
            aux.add(c2)
            b = aux.rows(40, 10)
            self.assertTrue((b["aux_mask"] == 31).all() and (b["aux_target"] == 7).all())
            aux.save(os.path.join(d, "aux"))
            back = sp.Replay(200)
            back.load(os.path.join(d, "aux"))   # saved with, loaded without: aux arrays not read
            self.assertEqual(len(back), 50)
            self.assertNotIn("aux_mask", back.rows(0, 5))
            again = sp.Replay(200, aux_slots=5)
            again.load(os.path.join(d, "aux"))
            self.assertTrue((again.rows(40, 10)["aux_mask"] == 31).all())


if __name__ == "__main__":
    unittest.main()
