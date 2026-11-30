"""The az_bench_native RunDriver driven from Python with a fake net (games are played, no training): death log,
enemy tokens, consequences, value-EMA search targets, wait_requests, progressive widening, max backup, max targets.
Some tests load tools/az_bench/selfplay.py for its constants and helpers. Skipped when the az_bench_native module
(cmake target) or torch is missing."""

import json
import os
import sys
import time
import unittest

import numpy as np

from selfplay_testlib import HAVE_TORCH, MODULES, load, native


@unittest.skipUnless(MODULES, "az_bench_native not built")
class DeathLogTest(unittest.TestCase):
    def test_death_log_driver(self):
        """RunDriver(death_log=True): one JSON record per finished run (seed, result, the last fight's room,
        encounter, entry HP, turns, deck summary); without the flag no record."""
        nat = native()
        for on in (True, False):
            drv = nat.RunDriver(workers=1, games=2, seed_base=1994, max_runs=2, ascension=20, full_sims=8,
                                fast_sims=4, full_candidates=4, fast_candidates=2, max_pending=0, death_log=on)
            R, T, A = 8, 212, 96
            views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                     "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                     "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                     "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                     "a_mask": np.zeros(R * A, np.bool_)}
            rng = np.random.default_rng(0)
            drv.start()
            try:
                while drv.stats()["runs_done"] < 2:
                    got = drv.next_flat(R, 1, 5, [R], [T], [A], views)
                    if got is None:
                        continue
                    ticket, rows, _, _, Ap = got
                    drv.submit(ticket, rng.normal(0, 1, (rows, Ap)).astype(np.float32),
                               rng.random(rows).astype(np.float32), np.full(rows, 40, np.float32))
                    drv.take_samples()
            finally:
                drv.stop()
            recs = [json.loads(r) for r in drv.take_death_logs()]
            if not on:
                self.assertEqual(recs, [])
                continue
            self.assertEqual(sorted(r["seed"] for r in recs), [1994, 1995])
            for r in recs:
                self.assertEqual(r["asc"], 20)
                self.assertIn(r["result"], ("loss", "win", "keyless_victory"))
                self.assertEqual(r["end"], "game")
                self.assertGreaterEqual(r["fights"], 1)
                f = r["fight"]
                self.assertIn(f["room"], ("MONSTER", "ELITE", "BOSS", "EVENT"))
                self.assertGreater(f["entry_hp"], 0)
                self.assertGreaterEqual(f["entry_max_hp"], f["entry_hp"])
                self.assertGreaterEqual(f["turn"], 0)
                self.assertTrue(f["encounter"])
                if r["result"] == "loss" and r["in_fight"]:
                    self.assertEqual(f["floor"], r["floor"])
                    self.assertEqual(f["end_hp"], 0)
                self.assertEqual(r["deck_size"], len(r["deck"]))
                self.assertEqual(sum(r["deck_summary"][k] for k in ("attack", "skill", "power", "curse", "status")),
                                 r["deck_size"])
                self.assertTrue(r["relics"])


@unittest.skipUnless(HAVE_TORCH and MODULES, "torch or the az_bench_native module (cmake target) missing")
class SelfplaySmoke(unittest.TestCase):
    def test_enemy_tokens_driver(self):
        """RunDriver(enemy_tokens=True): out-of-combat samples carry the encounter tokens (MONSTER, ids[3] =
        ENC_KIND_BASE + kind, the boss first, then elites, then hallway), combat samples none; without the flag no
        sample has one."""
        sp = load()
        import importlib
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        nat = importlib.import_module("az_bench_native")
        base = sp.amber_net.ENC_KIND_BASE
        for on in (True, False):
            drv = nat.RunDriver(workers=1, games=2, seed_base=1990, max_runs=2, ascension=20, full_sims=8,
                                fast_sims=4, full_candidates=4, fast_candidates=2, max_pending=0, enemy_tokens=on)
            R, T, A = 8, 224, 96
            views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                     "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                     "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                     "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                     "a_mask": np.zeros(R * A, np.bool_)}
            rng = np.random.default_rng(0)
            chunks = []
            drv.start()
            try:
                while drv.stats()["runs_done"] < 2:
                    got = drv.next_flat(R, 1, 5, [R], [T], [A], views)
                    if got is None:
                        continue
                    ticket, rows, _, _, Ap = got
                    drv.submit(ticket, rng.normal(0, 1, (rows, Ap)).astype(np.float32),
                               rng.random(rows).astype(np.float32), np.full(rows, 40, np.float32))
                    c = drv.take_samples()
                    if c is not None:
                        chunks.append(c)
            finally:
                drv.stop()
            c = drv.take_samples()
            if c is not None:
                chunks.append(c)
            enc_samples = 0
            for c in chunks:
                off = c["tok_off"]
                ids = c["ids"].reshape(-1, 4)
                for i in range(len(off) - 1):
                    tt, kid = c["tok_type"][off[i]:off[i + 1]], ids[off[i]:off[i + 1], 3]
                    kinds = kid[(tt == 3) & (kid >= base) & (kid < base + 3)] - base
                    if not len(kinds):
                        continue
                    enc_samples += 1
                    self.assertTrue(on)
                    self.assertEqual(int(c["combat"][i]), 0)
                    self.assertEqual(int(kinds[0]), 0)
                    self.assertGreaterEqual(len(kinds), 2)
                    self.assertTrue((np.diff(kinds) >= 0).all())
            if on:
                self.assertGreater(enc_samples, 0)

    def test_consequences_driver(self):
        """RunDriver(consequences=True): combat samples carry the consequence features (PLAYER float 54 = 1, some
        hand card / potion previewed, CARD / POTION 42 = 1), out-of-combat samples none; without the flag no sample
        has a nonzero consequence slot (amber_net.CONSEQUENCE_FLOATS, action feature 3)."""
        sp = load()
        import importlib
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        nat = importlib.import_module("az_bench_native")
        A_ = sp.amber_net
        types = {t: A_.TOKEN_TYPES.index(t) for t in A_.CONSEQUENCE_FLOATS}
        for on in (True, False):
            drv = nat.RunDriver(workers=1, games=2, seed_base=1994, max_runs=2, ascension=20, full_sims=8,
                                fast_sims=4, full_candidates=4, fast_candidates=2, max_pending=0, consequences=on)
            R, T, A = 8, 212, 96
            views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                     "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                     "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                     "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                     "a_mask": np.zeros(R * A, np.bool_)}
            rng = np.random.default_rng(0)
            chunks = []
            drv.start()
            try:
                while drv.stats()["runs_done"] < 2:
                    got = drv.next_flat(R, 1, 5, [R], [T], [A], views)
                    if got is None:
                        continue
                    ticket, rows, _, _, Ap = got
                    drv.submit(ticket, rng.normal(0, 1, (rows, Ap)).astype(np.float32),
                               rng.random(rows).astype(np.float32), np.full(rows, 40, np.float32))
                    c = drv.take_samples()
                    if c is not None:
                        chunks.append(c)
            finally:
                drv.stop()
            c = drv.take_samples()
            if c is not None:
                chunks.append(c)
            combat = previewed = lethal = 0
            for c in chunks:
                off, aoff = c["tok_off"], c["act_off"]
                f = c["f"].reshape(-1, 64).astype(np.float32)
                af = c["a_f"].reshape(-1, 8).astype(np.float32)
                for i in range(len(off) - 1):
                    tt, fi = c["tok_type"][off[i]:off[i + 1]], f[off[i]:off[i + 1]]
                    used = any(np.any(fi[tt == k][:, lo:hi] != 0) for t, k in types.items()
                               for lo, hi in [A_.CONSEQUENCE_FLOATS[t]])
                    lethal_i = np.any(af[aoff[i]:aoff[i + 1], 3] != 0)
                    if not (on and int(c["combat"][i])):
                        self.assertFalse(used or lethal_i, (on, int(c["combat"][i])))
                        continue
                    combat += 1
                    self.assertEqual(float(fi[tt == types["player"]][0, 54]), 1.0)
                    previewed += bool(np.any(fi[(tt == types["card"]) | (tt == types["potion"])][:, 42] == 1))
                    lethal += bool(lethal_i)
            if on:
                self.assertGreater(combat, 0)
                self.assertGreater(previewed, 0)
                self.assertGreater(lethal, 0)

    def test_value_ema_search_driver(self):
        """Driver level (every searched move kept): the EMA targets are the recursion of ema_outcome_targets over
        the chain moves' search-backed distributions (full moves only, or all searched moves), a fast move outside
        the full-only chain takes the next full move's target, the final outcome's weight is lam ** (chain moves
        after + 1), and with hp weights 0 each search value is F of its search-backed distribution."""
        for full_only in (True, False):
            with self.subTest(full_only=full_only):
                self._ema_search_driver(full_only)

    def _ema_search_driver(self, full_only):
        sp = load()
        import importlib
        sys_path = os.path.dirname(MODULES[0])
        import sys
        sys.path.insert(0, sys_path)
        nat = importlib.import_module("az_bench_native")
        lam = 0.8
        drv = nat.RunDriver(workers=1, games=2, seed_base=760, max_runs=3, ascension=20, full_sims=8, fast_sims=4,
                            full_candidates=4, fast_candidates=2, keep_full=1.0, keep_fast=1.0,
                            hp_weight_combat=0.0, hp_weight_ooc=0.0, search_ema_lambda=lam,
                            search_ema_full_only=full_only)
        R, T, A = 8, 212, 96
        views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                 "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                 "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                 "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                 "a_mask": np.zeros(R * A, np.bool_)}
        rng = np.random.default_rng(0)
        fv = np.arange(57, dtype=np.float64)
        fv[0] = 57.0
        fv /= 57.0
        chunks = []
        drv.start()
        try:
            while drv.stats()["runs_done"] < 3:
                got = drv.next_flat(R, 1, 5, [R], [T], [A], views)
                if got is None:
                    continue
                ticket, rows, _, _, Ap = got
                p = rng.random((rows, 57)) + 1e-3
                p /= p.sum(1, keepdims=True)
                drv.submit(ticket, rng.normal(0, 1, (rows, Ap)).astype(np.float32), (p @ fv).astype(np.float32),
                           np.full(rows, 40, np.float32), None, 0, p.astype(np.float32))
                c = drv.take_samples()
                if c is not None:
                    chunks.append(c)
        finally:
            drv.stop()
        c = drv.take_samples()
        if c is not None:
            chunks.append(c)
        cat = {k: np.concatenate([x[k] for x in chunks]) for k in ("search_dist", "outcome_target", "outcome",
                                                                     "run", "search_value", "ema_real_weight",
                                                                     "has_policy")}
        self.assertGreater(len(cat["run"]), 10)
        np.testing.assert_allclose(cat["search_dist"].sum(1), 1, atol=1e-5)
        np.testing.assert_allclose(cat["search_dist"].astype(np.float64) @ fv, cat["search_value"], atol=1e-5)
        # Reference: the chain moves (full = has a policy target), then off-chain moves take the next chain target.
        chain = cat["has_policy"].astype(bool) if full_only else np.ones(len(cat["run"]), bool)
        self.assertTrue(chain.any() and (not full_only or not chain.all()))
        ct, cw = sp.ema_outcome_targets(cat["search_dist"][chain], cat["outcome"][chain], cat["run"][chain], lam)
        tgt = np.zeros_like(cat["outcome_target"])
        real_w = np.zeros(len(tgt), np.float32)
        nxt_t, nxt_w, nxt_run = None, None, None
        ci = int(chain.sum())
        for i in range(len(tgt) - 1, -1, -1):
            if nxt_run != cat["run"][i]:   # a new run (from its end): the final outcome
                nxt_run = cat["run"][i]
                nxt_t = np.eye(57, dtype=np.float32)[int(cat["outcome"][i])]
                nxt_w = 1.0
            if chain[i]:
                ci -= 1
                nxt_t, nxt_w = ct[ci], cw[ci]
            tgt[i], real_w[i] = nxt_t, nxt_w
        # float16 chain distributions: ~1e-3 relative error per term.
        np.testing.assert_allclose(cat["outcome_target"], tgt, atol=2e-3)
        np.testing.assert_allclose(cat["ema_real_weight"], real_w, rtol=1e-4)

    def test_wait_requests_takes_nothing(self):
        """RunDriver.wait_requests: True once min_rows requests are queued, False after the timeout otherwise, and it
        takes none of them (the next next_flat returns the same rows)."""
        load()
        import importlib
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        nat = importlib.import_module("az_bench_native")
        drv = nat.RunDriver(workers=1, games=3, seed_base=1960, max_runs=3, ascension=20, full_sims=8, fast_sims=4,
                            full_candidates=4, fast_candidates=2)
        R, T, A = 8, 212, 96
        views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                 "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                 "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                 "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                 "a_mask": np.zeros(R * A, np.bool_)}
        drv.start()
        try:
            # every game asks for its root: three requests, never four (one pending evaluation per game)
            self.assertTrue(drv.wait_requests(3, 10_000_000))
            t0 = time.perf_counter()
            self.assertFalse(drv.wait_requests(4, 20_000))
            self.assertGreaterEqual(time.perf_counter() - t0, 0.015)
            self.assertTrue(drv.wait_requests(3, 0))   # still there
            got = drv.next_flat(R, 1, 0, [R], [T], [A], views)
            self.assertEqual(got[1], 3)
            self.assertFalse(drv.wait_requests(1, 1000))   # taken, and nothing new before the answers
        finally:
            drv.stop()


@unittest.skipUnless(MODULES, "az_bench_native not built")
class WideningTest(unittest.TestCase):
    def test_widening_driver(self):
        """RunDriver(widening_c=, widening_alpha=): the defaults are Silver's constants (passing them explicitly plays
        exactly as omitting them), C = 1 / alpha = 0.5 changes the search, and invalid values are refused. The net is
        a fixed function of each row's own inputs, so two runs with the same settings are identical."""
        import importlib
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        nat = importlib.import_module("az_bench_native")

        def play(**kw):
            drv = nat.RunDriver(workers=1, games=2, seed_base=1994, max_runs=2, ascension=20, full_sims=16,
                                fast_sims=8, full_candidates=4, fast_candidates=2, max_pending=0, **kw)
            R, T, A = 8, 212, 96
            views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                     "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                     "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                     "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                     "a_mask": np.zeros(R * A, np.bool_)}
            pols = []
            drv.start()
            try:
                while drv.stats()["runs_done"] < 2:
                    got = drv.next_flat(R, 1, 5, [R], [T], [A], views)
                    if got is None:
                        continue
                    ticket, rows, _, _, Ap = got
                    f = views["f"].astype(np.float32).reshape(R, -1)[:rows]
                    af = views["a_f"].astype(np.float32).reshape(R, -1)[:rows, :Ap * 8].reshape(rows, Ap, 8)
                    v = (0.5 + 0.4 * np.tanh(f.sum(1) / 50)).astype(np.float32)
                    drv.submit(ticket, np.tanh(af.sum(2)).astype(np.float32), v, np.full(rows, 40, np.float32))
                    c = drv.take_samples()
                    if c is not None:
                        pols.append(c["policy"])
            finally:
                drv.stop()
            c = drv.take_samples()
            if c is not None:
                pols.append(c["policy"])
            st = drv.stats()
            return np.concatenate(pols), (st["moves"], st["evals"], st["floors_sum"])

        base = play()
        again = play()
        np.testing.assert_array_equal(base[0], again[0])
        self.assertEqual(base[1], again[1])
        same = play(widening_c=3.7028, widening_alpha=0.52389)
        np.testing.assert_array_equal(base[0], same[0])
        self.assertEqual(base[1], same[1])
        wide = play(widening_c=1.0, widening_alpha=0.5)
        self.assertTrue(base[1] != wide[1] or base[0].shape != wide[0].shape or np.any(base[0] != wide[0]))
        for bad in ({"widening_c": 0.0}, {"widening_alpha": 1.5}):
            with self.assertRaises(ValueError):
                nat.RunDriver(workers=1, games=1, **bad)


@unittest.skipUnless(MODULES, "az_bench_native not built")
class MaxBackupTest(unittest.TestCase):
    def test_max_backup_driver(self):
        """RunDriver(max_backup=): 0 (explicit) plays exactly as omitting it, M = 1 changes the search, a negative M is
        refused. The net is a fixed function of each row's own inputs, so two runs with the same settings are identical."""
        import importlib
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        nat = importlib.import_module("az_bench_native")

        def play(**kw):
            drv = nat.RunDriver(workers=1, games=2, seed_base=1994, max_runs=2, ascension=20, full_sims=16,
                                fast_sims=8, full_candidates=4, fast_candidates=2, max_pending=0, **kw)
            R, T, A = 8, 212, 96
            views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                     "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                     "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                     "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                     "a_mask": np.zeros(R * A, np.bool_)}
            pols = []
            drv.start()
            try:
                while drv.stats()["runs_done"] < 2:
                    got = drv.next_flat(R, 1, 5, [R], [T], [A], views)
                    if got is None:
                        continue
                    ticket, rows, _, _, Ap = got
                    f = views["f"].astype(np.float32).reshape(R, -1)[:rows]
                    af = views["a_f"].astype(np.float32).reshape(R, -1)[:rows, :Ap * 8].reshape(rows, Ap, 8)
                    v = (0.5 + 0.4 * np.tanh(f.sum(1) / 50)).astype(np.float32)
                    drv.submit(ticket, np.tanh(af.sum(2)).astype(np.float32), v, np.full(rows, 40, np.float32))
                    c = drv.take_samples()
                    if c is not None:
                        pols.append(c["policy"])
            finally:
                drv.stop()
            c = drv.take_samples()
            if c is not None:
                pols.append(c["policy"])
            st = drv.stats()
            return np.concatenate(pols), (st["moves"], st["evals"], st["floors_sum"])

        base = play()
        again = play()
        np.testing.assert_array_equal(base[0], again[0])
        self.assertEqual(base[1], again[1])
        same = play(max_backup=0)
        np.testing.assert_array_equal(base[0], same[0])
        self.assertEqual(base[1], same[1])
        mx = play(max_backup=1)
        self.assertTrue(base[1] != mx[1] or base[0].shape != mx[0].shape or np.any(base[0] != mx[0]))
        with self.assertRaises(ValueError):
            nat.RunDriver(workers=1, games=1, max_backup=-1)


@unittest.skipUnless(MODULES, "az_bench_native not built")
class MaxTargetsTest(unittest.TestCase):
    def _run(self, nat, hp=False, **kw):
        extra = dict(utility=1, chance_on_reveal=True, cross_combat=True, sim_help=True, search_ema_hp=True) if hp \
            else dict(hp_weight_combat=0.0, hp_weight_ooc=0.0)
        drv = nat.RunDriver(workers=1, games=2, seed_base=760, max_runs=3, ascension=20, full_sims=8, fast_sims=4,
                            full_candidates=4, fast_candidates=2, keep_full=1.0, keep_fast=1.0, search_ema_lambda=0.8,
                            **extra, **kw)
        R, T, A = 8, 212, 96
        views = {"tok_type": np.zeros(R * T, np.int8), "ids": np.zeros(R * T * 4, np.int16),
                 "f": np.zeros(R * T * 64, np.float16), "mask": np.zeros(R * T, np.bool_),
                 "a_type": np.zeros(R * A, np.int16), "a_src": np.zeros(R * A, np.int16),
                 "a_tgt": np.zeros(R * A, np.int16), "a_f": np.zeros(R * A * 8, np.float16),
                 "a_mask": np.zeros(R * A, np.bool_)}
        rng = np.random.default_rng(0)
        fv = np.arange(57, dtype=np.float64)
        fv[0] = 57.0
        fv /= 57.0
        chunks = []
        drv.start()
        try:
            while drv.stats()["runs_done"] < 3:
                got = drv.next_flat(R, 1, 5, [R], [T], [A], views)
                if got is None:
                    continue
                ticket, rows, _, _, Ap = got
                p = rng.random((rows, 57)) + 1e-3
                p /= p.sum(1, keepdims=True)
                h = rng.random((rows, 256)) + 1e-3
                h /= h.sum(1, keepdims=True)
                drv.submit(ticket, rng.normal(0, 1, (rows, Ap)).astype(np.float32), (p @ fv).astype(np.float32),
                           (h @ np.arange(256)).astype(np.float32),
                           rng.random((rows, 56)).astype(np.float32) if hp else None, 0, p.astype(np.float32),
                           h.astype(np.float32) if hp else None)
                c = drv.take_samples()
                if c is not None:
                    chunks.append(c)
        finally:
            drv.stop()
        c = drv.take_samples()
        if c is not None:
            chunks.append(c)
        return {k: np.concatenate([x[k] for x in chunks]) for k in chunks[0]}, fv

    def test_max_targets_driver(self):
        """RunDriver(max_targets=True) with max_backup: the search result is the max-backed line's, so with hp weights
        0 (value = F) each sample's search value is F of its search distribution, as with mean targets; root_target
        policy / pick and the HP targets (utility AMBER, search_ema_hp) run with distributions summing to 1;
        max_targets without max_backup or search_ema_lambda is refused."""
        import importlib
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        nat = importlib.import_module("az_bench_native")
        for kw in ({"max_backup": 1, "max_targets": True}, {"max_backup": 2, "max_targets": True},
                   {"max_backup": 1, "max_targets": True, "chance_on_reveal": True, "cross_combat": True,
                    "sim_help": True, "q_rescale": True}):
            with self.subTest(kw=kw):
                cat, fv = self._run(nat, **kw)
                d = cat["search_dist"].astype(np.float64)
                self.assertGreater(len(d), 10)
                np.testing.assert_allclose(d.sum(1), 1, atol=1e-5)
                np.testing.assert_allclose(d @ fv, cat["search_value"], atol=1e-5)
        # M above any visit count: no edge qualifies, every node falls back to the visit mix, which is the mean
        # backup's search result (and the mean backup's play).
        mean, _ = self._run(nat)
        mix, _ = self._run(nat, max_backup=100000, max_targets=True)
        np.testing.assert_array_equal(mean["policy"], mix["policy"])
        np.testing.assert_allclose(mix["search_dist"].astype(np.float64), mean["search_dist"].astype(np.float64),
                                   atol=1e-5)
        np.testing.assert_allclose(mix["search_value"], mean["search_value"], atol=1e-5)
        for rt in (0, 1, 2):
            with self.subTest(hp=True, root_target=rt):
                cat, _ = self._run(nat, hp=True, max_backup=1, max_targets=True, root_target=rt)
                np.testing.assert_allclose(cat["search_dist"].astype(np.float64).sum(1), 1, atol=1e-5)
                self.assertTrue(np.isfinite(cat["hp_floor_target"]).all())
        with self.assertRaises(ValueError):
            nat.RunDriver(workers=1, games=1, max_targets=True, search_ema_lambda=0.8)
        with self.assertRaises(ValueError):
            nat.RunDriver(workers=1, games=1, max_targets=True, max_backup=1)


if __name__ == "__main__":
    unittest.main()
