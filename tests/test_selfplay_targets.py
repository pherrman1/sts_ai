"""Targets, heads and losses of tools/az_bench/selfplay.py: heads -> (F, E[HP]), kickstart targets, the Amber
utility, EMA outcome labels (--value-ema-halflife), weight EMA and LR anneal, aux-fight labels, loss and optimizer
state across the aux group. Fast (torch on CPU, no games). Skipped when torch is missing."""

import math
import unittest

import numpy as np

from selfplay_testlib import HAVE_TORCH, load, torch


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class HeadsTest(unittest.TestCase):
    def test_search_values(self):
        sp = load()
        out = torch.full((3, 57), -1e4)
        out[0, 0] = 0      # sure win -> F = 1
        out[1, 10] = 0     # sure death on floor 10 -> 10 / 57
        out[2, 0] = out[2, 57 // 1 - 1] = 0   # half win, half floor 56
        hp = torch.full((3, 256), -1e4)
        hp[:, 40] = 0
        hp[2, 40], hp[2, 60] = 0, 0
        F, ehp = sp.search_values(out, hp)
        self.assertAlmostEqual(float(F[0]), 1.0, places=5)
        self.assertAlmostEqual(float(F[1]), 10 / 57, places=5)
        self.assertAlmostEqual(float(F[2]), (1 + 56 / 57) / 2, places=5)
        self.assertAlmostEqual(float(ehp[0]), 40.0, places=3)
        self.assertAlmostEqual(float(ehp[2]), 50.0, places=3)

    def test_search_values_constants_built_once(self):
        """The floor / HP vectors are built once per device and dtype (no item assignment on a device tensor per
        batch: on a GPU that copy waits for the stream), are plain tensors even when first asked for in inference
        mode, and give exactly the per-call formula's values."""
        sp = load()
        torch.manual_seed(3)
        out, hp = torch.randn(40, 57), torch.randn(40, 256)

        def reference(outcome_logits, hp_logits):   # the per-call form
            p = torch.softmax(outcome_logits.float(), -1)
            floors = torch.arange(57, device=p.device, dtype=p.dtype)
            floors[0] = 57.0
            ph = torch.softmax(hp_logits.float(), -1)
            return (p * floors).sum(-1) / 57.0, (ph * torch.arange(256, device=ph.device, dtype=ph.dtype)).sum(-1)
        with torch.inference_mode():
            F1, e1 = sp.search_values(out, hp)
        c = sp.search_consts(out.device, torch.float32)
        self.assertFalse(c[0].is_inference() or c[1].is_inference())
        self.assertEqual(c[0].tolist(), [57.0] + [float(i) for i in range(1, 57)])
        self.assertEqual(c[1].tolist(), [float(i) for i in range(256)])
        F2, e2 = sp.search_values(out.half(), hp.half())   # fp16 logits as in inference: cast to fp32 first
        self.assertIs(sp.search_consts(out.device, torch.float32)[0], c[0])
        self.assertEqual(len(sp._SEARCH_CONSTS), 1)
        Fr, er = reference(out, hp)
        self.assertTrue(torch.equal(F1, Fr) and torch.equal(e1, er))
        Fh, eh = reference(out.half(), hp.half())
        self.assertTrue(torch.equal(F2, Fh) and torch.equal(e2, eh))
        g = out.clone().requires_grad_(True)   # usable under autograd too
        sp.search_values(g, hp)[0].sum().backward()
        self.assertTrue(torch.isfinite(g.grad).all())


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class KickstartTest(unittest.TestCase):
    def test_targets(self):
        """kickstart_targets: lam 0 keeps the labels, lam 1 is the teacher's prediction (policy on legal actions of
        rows with a policy target, outcome, HP, per-floor HP on unmasked floors); losses log against the labels."""
        sp = load()
        g = torch.Generator().manual_seed(0)
        B, A = 3, 4
        b = {"policy": torch.tensor([[0.5, 0.5, 0, 0], [1.0, 0, 0, 0], [0, 0, 0, 0]]),
             "a_mask": torch.tensor([[1, 1, 1, 0], [1, 1, 0, 0], [1, 1, 1, 1]], dtype=torch.bool),
             "has_policy": torch.tensor([1, 1, 0]), "outcome": torch.tensor([0, 5, 30]),
             "hp_end": torch.tensor([10, 0, 255]),
             "hp_floor": torch.tensor([[-1] * 2 + [20] * 54, [-1] * 56, [100] * 56])}
        t = (torch.randn(B, A, generator=g), torch.randn(B, 57, generator=g), torch.randn(B, 256, generator=g),
             torch.rand(B, 56, generator=g))
        k0 = sp.kickstart_targets(b, t, 0.0)
        self.assertTrue(torch.allclose(k0["policy"], b["policy"]))
        self.assertEqual(int(k0["soft_outcome"].argmax(-1)[1]), 5)
        self.assertTrue(torch.allclose(k0["hp_floor_t"][0, 2:], torch.full((54,), 20 / 255)))
        self.assertTrue((k0["hp_floor_t"][1] == -1).all())
        k1 = sp.kickstart_targets(b, t, 1.0)
        tp = torch.softmax(t[0].masked_fill(~b["a_mask"], -1e4), -1)
        self.assertTrue(torch.allclose(k1["policy"][:2], tp[:2], atol=1e-6))
        self.assertTrue(torch.allclose(k1["policy"][2], b["policy"][2]))   # no policy target: unchanged
        self.assertEqual(float(k1["policy"][0, 3]), 0.0)                    # illegal action stays 0
        self.assertTrue(torch.allclose(k1["soft_outcome"], torch.softmax(t[1], -1)))
        self.assertTrue(torch.allclose(k1["hp_soft"], torch.softmax(t[2], -1)))
        self.assertTrue(torch.allclose(k1["hp_floor_t"][2], t[3][2]))
        self.assertTrue(torch.allclose(k1["policy_label"], b["policy"]))

    def test_targets_hp_ema_search(self):
        """With --hp-ema-search targets in the batch, kickstart mixes the teacher into them (lam 0 = the search EMA
        targets, not the real-HP labels; lam 1 = the teacher), and losses() trains the floor HP head on the mixed
        target instead of letting hp_target override it."""
        sp = load()
        g = torch.Generator().manual_seed(1)
        B, A = 3, 4
        ht = torch.softmax(torch.randn(B, 256, generator=g), -1)
        hft = torch.rand(B, 56, generator=g)
        hft[0, :2] = -1
        hft[1] = -1
        b = {"policy": torch.tensor([[0.5, 0.5, 0, 0], [1.0, 0, 0, 0], [0, 0, 0, 0]]),
             "a_mask": torch.tensor([[1, 1, 1, 0], [1, 1, 0, 0], [1, 1, 1, 1]], dtype=torch.bool),
             "has_policy": torch.tensor([1, 1, 0]), "outcome": torch.tensor([0, 5, 30]),
             "hp_end": torch.tensor([10, 0, 255]),
             "hp_floor": torch.tensor([[-1] * 2 + [20] * 54, [-1] * 56, [100] * 56]),
             "hp_target": ht, "hp_floor_target": hft}
        t = (torch.randn(B, A, generator=g), torch.randn(B, 57, generator=g), torch.randn(B, 256, generator=g),
             torch.rand(B, 56, generator=g))
        k0 = sp.kickstart_targets(b, t, 0.0)
        self.assertTrue(torch.allclose(k0["hp_soft"], ht))
        self.assertTrue(torch.allclose(k0["hp_floor_t"], hft))
        k1 = sp.kickstart_targets(b, t, 1.0)
        self.assertTrue(torch.allclose(k1["hp_soft"], torch.softmax(t[2], -1)))
        self.assertTrue(torch.allclose(k1["hp_floor_t"][2], t[3][2]))
        self.assertTrue(torch.allclose(k1["hp_floor_t"][0, 2:], t[3][0, 2:]))
        self.assertTrue((k1["hp_floor_t"][1] == -1).all() and (k1["hp_floor_t"][0, :2] == -1).all())
        hp_logits, hpf_pred = torch.randn(B, 256, generator=g), torch.rand(B, 56, generator=g)

        def net(_):
            return torch.zeros(B, A), torch.zeros(B, 57), hp_logits, hpf_pred

        lsm = torch.log_softmax(hp_logits, -1)
        km = sp.kickstart_targets(b, t, 0.5)
        tot, parts = sp.losses(net, km, 0.0, 0.0, 1.0)
        self.assertAlmostEqual(float(tot), float(-(km["hp_soft"] * lsm).sum(-1).mean()), places=5)
        self.assertAlmostEqual(float(parts["hp_ema"]), float(-(ht * lsm).sum(-1).mean()), places=5)
        tot, parts = sp.losses(net, km, 0.0, 0.0, 0.0, 1.0)
        m = (km["hp_floor_t"] >= 0).float()
        want = (((hpf_pred - km["hp_floor_t"].clamp(min=0)) ** 2) * m).sum() / m.sum()
        self.assertAlmostEqual(float(tot), float(want), places=5)
        self.assertAlmostEqual(float(parts["hp_floor_ema"]), float(sp.hp_floor_target_loss(hpf_pred, hft)), places=5)
        tot, _ = sp.losses(net, b, 0.0, 0.0, 1.0)   # no kickstart: hp_target still trains the head
        self.assertAlmostEqual(float(tot), float(-(ht * lsm).sum(-1).mean()), places=5)


class AmberUtilityTest(unittest.TestCase):
    def test_amber_h(self):
        sp = load()
        hpf = torch.zeros(3, 56)
        hpf[0, 9:20] = 0.2           # floor 10: (9 + 11 * 0.2) / 56
        hpf[1] = 1.0                 # full HP everywhere: 1
        hpf[2, :5] = 7.0             # floor 6: past floors ignored, (5 + 0) / 56
        h = sp.amber_h(torch.tensor([10, 1, 6]), hpf)
        self.assertAlmostEqual(float(h[0]), (9 + 11 * 0.2) / 56, places=5)
        self.assertAlmostEqual(float(h[1]), 1.0, places=5)
        self.assertAlmostEqual(float(h[2]), 5 / 56, places=5)

    def test_hp_floor_loss_masks(self):
        sp = load()
        label = torch.full((2, 56), -1, dtype=torch.int16)
        label[0, 3:] = 51            # 0.2 of 255
        pred = torch.full((2, 56), 0.2)
        pred[:, :3] = 9.0            # masked slots do not count
        pred[1] = 9.0                # row 1 fully masked
        self.assertAlmostEqual(float(sp.hp_floor_loss(pred, label)), 0.0, places=6)
        pred[0, 10] = 0.7
        self.assertAlmostEqual(float(sp.hp_floor_loss(pred, label)), 0.25 / 53, places=6)


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class ValueEmaTest(unittest.TestCase):
    def test_targets_by_hand(self):
        sp = load()
        C, lam = 4, 0.5
        dist = np.array([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [.25, .25, .25, .25], [0, 0, 0, 1]], np.float32)
        outcome = np.array([3, 3, 3, 1, 1])
        run = np.array([7, 7, 7, 9, 9])
        tgt, w = sp.ema_outcome_targets(dist, outcome, run, lam)
        oh = np.eye(C, dtype=np.float32)
        t2 = (1 - lam) * dist[2] + lam * oh[3]
        t1 = (1 - lam) * dist[1] + lam * t2
        t0 = (1 - lam) * dist[0] + lam * t1
        t4 = (1 - lam) * dist[4] + lam * oh[1]
        t3 = (1 - lam) * dist[3] + lam * t4
        np.testing.assert_allclose(tgt, np.stack([t0, t1, t2, t3, t4]), atol=1e-6)
        np.testing.assert_allclose(w, [lam ** 3, lam ** 2, lam, lam ** 2, lam], atol=1e-7)
        np.testing.assert_allclose(tgt.sum(1), 1.0, atol=1e-6)
        # The final outcome's share of each target is its weight (dist rows with no mass on it).
        self.assertAlmostEqual(float(tgt[0, 3]), lam ** 3, places=6)

    def test_limits_and_contiguity(self):
        sp = load()
        rng = np.random.default_rng(4)
        S, C = 50, 57
        dist = rng.dirichlet(np.ones(C), S).astype(np.float32)
        run = np.repeat([1, 2, 3], [20, 1, 29])
        outcome = np.repeat([0, 5, 33], [20, 1, 29])
        # lam -> 1: every target is the final outcome (the label without EMA).
        tgt, w = sp.ema_outcome_targets(dist, outcome, run, 1.0)
        np.testing.assert_allclose(tgt, np.eye(C)[outcome], atol=1e-6)
        np.testing.assert_allclose(w, 1.0)
        # lam = 0: the net's own distribution.
        tgt, _ = sp.ema_outcome_targets(dist, outcome, run, 0.0)
        np.testing.assert_allclose(tgt, dist, atol=1e-6)
        with self.assertRaises(ValueError):
            sp.ema_outcome_targets(dist[:3], outcome[:3], np.array([1, 2, 1]), 0.5)


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class WeightEmaLrAnnealTest(unittest.TestCase):
    """--weight-ema (Polyak average of the weights) and --lr-anneal-* / LR_ANNEAL (cosine decay of the lr)."""

    def test_lr_anneal_factor(self):
        sp = load()
        f = sp.lr_anneal_factor
        self.assertEqual(f(123, None), 1.0)
        self.assertEqual(f(99, [100, 50, 0.1]), 1.0)          # before the start
        self.assertAlmostEqual(f(100, [100, 50, 0.1]), 1.0)   # cosine starts at 1
        self.assertAlmostEqual(f(125, [100, 50, 0.1]), 0.55)  # half way: the mean of 1 and final
        self.assertAlmostEqual(f(150, [100, 50, 0.1]), 0.1)
        self.assertAlmostEqual(f(10 ** 6, [100, 50, 0.1]), 0.1)   # final kept afterwards
        self.assertEqual(f(5, [-1, 50, 0.1]), 1.0)
        prev = 2.0
        for st in range(100, 151):   # monotone down
            v = f(st, [100, 50, 0.0])
            self.assertLessEqual(v, prev)
            prev = v

    def test_weight_ema_update_by_hand(self):
        sp = load()
        p = [torch.zeros(3), torch.zeros(2, 2)]
        ema = [t.clone() for t in p]
        decays = []
        for n in range(200):
            for t in p:
                t.fill_(float(n + 1))
            prev = [e.clone() for e in ema]
            d = sp.weight_ema_update(ema, p, 0.9, n)
            decays.append(d)
            self.assertAlmostEqual(d, min(0.9, (1 + n) / (10 + n)))
            for e, e0, t in zip(ema, prev, p):
                self.assertTrue(torch.allclose(e, d * e0 + (1 - d) * t))
        self.assertEqual(decays[0], 0.1)    # warm-up: the first update takes 90 % of the new weights
        self.assertEqual(decays[-1], 0.9)
        # a constant target: the average converges to it
        for t in p:
            t.fill_(5.0)
        for n in range(200, 400):
            sp.weight_ema_update(ema, p, 0.9, n)
        self.assertTrue(all(torch.allclose(e, torch.full_like(e, 5.0)) for e in ema))


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class AuxFightsTest(unittest.TestCase):
    """--aux-fights: labels from the HP head, the loss, the optimizer state across the aux group and the replay
    window across the aux arrays."""

    def test_labels(self):
        sp = load()
        p = np.zeros((5, 256), np.float32)
        p[0, 0] = 1.0                 # sample 0 boss: certain death
        p[1, 40] = 1.0                # sample 0 hallway: 40 HP left
        p[2, 0], p[2, 80] = 0.5, 0.5  # sample 0 hallway: half death, else 80 HP
        p[3, 60] = 1.0                # sample 2 elite 2
        p[4, 200] = 1.0               # sample 2 boss: above max HP -> 1
        tgt, mask = sp.aux_fight_labels(p, np.array([80, 70, 80]), np.array([0, 0, 0, 2, 2]),
                                        np.array([0, 4, 4, 2, 0]), 3)
        self.assertEqual(list(mask), [1 | 16, 0, 1 | 4])
        self.assertEqual(list(tgt[0, [0, 1]]), [255, 0])
        self.assertEqual(list(tgt[0, [8, 9]]), [round(255 * 0.25), round(255 * 0.5)])   # mean of the two rows
        self.assertEqual(list(tgt[1]), [0] * 10)
        self.assertEqual(list(tgt[2, [4, 5]]), [0, round(255 * 0.75)])
        self.assertEqual(list(tgt[2, [0, 1]]), [0, 255])

    def test_loss_masks_slots(self):
        sp = load()
        out = torch.zeros(2, 10)
        tgt = torch.zeros(2, 10, dtype=torch.uint8)
        tgt[0, 1] = 255                        # slot 0 of sample 0: all HP left (logit 0 -> loss log 2 + log 2)
        mask = torch.tensor([1, 0], dtype=torch.uint8)
        l = sp.aux_fight_loss(out, tgt, mask)
        self.assertAlmostEqual(float(l), 2 * math.log(2), places=5)
        self.assertEqual(float(sp.aux_fight_loss(out, tgt, torch.zeros(2, dtype=torch.uint8))), 0.0)

    def test_optimizer_state_across_aux_group(self):
        sp = load()
        an = sp.amber_net
        torch.manual_seed(0)

        def make(aux):
            net = an.AmberNet(d=32, layers=1, aux_slots=5 if aux else 0)
            main = [p for n, p in net.named_parameters() if not n.startswith("aux_fight.")]
            extra = [p for n, p in net.named_parameters() if n.startswith("aux_fight.")]
            opt = torch.optim.AdamW([{"params": main}] + ([{"params": extra}] if extra else []), lr=1e-3)
            for p in net.parameters():
                p.grad = torch.ones_like(p)
            opt.step()
            return net, opt

        n0, o0 = make(False)
        n1, o1 = make(True)
        sp.load_opt_state(o1, o0.state_dict())   # without -> with: main state taken, aux group fresh
        sd = o1.state_dict()
        self.assertEqual(len(sd["param_groups"]), 2)
        n_main = len(o0.state_dict()["param_groups"][0]["params"])
        self.assertEqual(sorted(sd["state"]), list(range(n_main)))
        for k in range(n_main):
            self.assertTrue(torch.equal(sd["state"][k]["exp_avg"], o0.state_dict()["state"][k]["exp_avg"]))
        n2, o2 = make(True)
        n3, o3 = make(False)
        sp.load_opt_state(o3, o2.state_dict())   # with -> without: the aux state is dropped
        self.assertEqual(sorted(o3.state_dict()["state"]), list(range(n_main)))
        # with aux + an enemy group (own lr_scale) <- with aux only: aux state kept, enemy group fresh, lr_scale kept
        net4 = an.AmberNet(d=32, layers=1, aux_slots=5, enemy_bias=True, enemy_gate=True)
        groups = [[p for n, p in net4.named_parameters() if not (n.startswith("aux_fight.") or n.startswith("enemy_"))],
                  [p for n, p in net4.named_parameters() if n.startswith("aux_fight.")],
                  [p for n, p in net4.named_parameters() if n.startswith("enemy_")]]
        o4 = torch.optim.AdamW([{"params": groups[0]}, {"params": groups[1]},
                                {"params": groups[2], "lr_scale": 0.01, "weight_decay": 0.0}], lr=1e-3)
        sp.load_opt_state(o4, o2.state_dict())
        sd4 = o4.state_dict()
        n_aux = len(groups[1])
        self.assertEqual(sorted(sd4["state"]), list(range(n_main + n_aux)))
        self.assertEqual(sd4["param_groups"][2]["lr_scale"], 0.01)
        self.assertTrue(torch.equal(sd4["state"][n_main]["exp_avg"], o2.state_dict()["state"][n_main]["exp_avg"]))
        # a net without the head loads a checkpoint with it only on request (fails closed otherwise)
        with self.assertRaises(ValueError):
            n0.load_state_dict(n1.state_dict())
        n0.load_state_dict(n1.state_dict(), strip_optional=True)
        with self.assertRaises(RuntimeError):
            n1.load_state_dict(n0.state_dict())   # strict: the head is missing
        n1.load_state_dict(n0.state_dict(), strict=False)


if __name__ == "__main__":
    unittest.main()
