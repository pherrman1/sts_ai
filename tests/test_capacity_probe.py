"""tools/az_bench/capacity_probe.py on a tiny saved compact window: --grad-share-at logs each head's share of the
mean shared-trunk gradient (shares sum to 1, a larger --w-hp-floor raises the per-floor head's share) and
--per-run-eval stores held-out loss parts per run, the same runs for two outputs with the same --seed. Fast: no games,
a 32-wide one-layer net, a few steps on CPU. Needs torch and the az_bench_native module (TokenStore)."""

import json
import os
import tempfile
import unittest

import numpy as np

from selfplay_testlib import HAVE_TORCH, MODULES, ROOT, chunk, load, native
import test_selfplay_replay as tsr   # module import: its tests are not collected twice


@unittest.skipUnless(HAVE_TORCH and MODULES, "torch or az_bench_native missing")
class CapacityProbeTest(unittest.TestCase):
    def window(self, d):
        sp = load()
        rep = sp.Replay(600, tokens_per_sample=24, actions_per_sample=12, hp_floors=56, compact=True,
                        dict_tokens_per_sample=24, token_store=native().TokenStore, compress_targets=True,
                        soft_bytes_per_sample=40, hp_runs_per_sample=0.5)   # as the live window (hp_ref)
        rng = np.random.default_rng(3)
        first = 0
        for _ in range(20):
            S = 25
            c = chunk(rng, S, first)
            c["run"] = (np.arange(S) // 5 + first).astype(np.uint64)
            c["floor"] = (np.arange(S) % 5 + 1).astype(np.int16)
            hp = rng.integers(0, 80, (S, 56)).astype(np.int16)
            for i in range(S):
                hp[i] = hp[i - i % 5]
            c["hp_floor"] = np.where(np.arange(1, 57)[None, :] >= c["floor"].astype(np.int64)[:, None], hp,
                                     -1).astype(np.int16)
            rep.add(tsr.ReplayTest.compactify(c))
            first += S
        path = os.path.join(d, "replay")
        rep.save(path, extra={"step": 1})
        return path

    def run_probe(self, path, out, w_hp_floor):
        import importlib.util
        spec = importlib.util.spec_from_file_location("cprobe", os.path.join(ROOT, "tools", "az_bench",
                                                                             "capacity_probe.py"))
        cp = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cp)
        cp.main(["--replay", path, "--samples", "600", "--holdout", "0.3", "--eval-samples", "200", "--budget", "256",
                 "--batch", "32", "--nets", "32x1", "--eval-every", "4", "--min-avail-gb", "0", "--seed", "5",
                 "--w-soft-policy", "0", "--w-hp-floor", str(w_hp_floor), "--grad-share-at", "0,0.5,1",
                 "--grad-share-batches", "2", "--grad-share-micro", "8", "--per-run-eval", "--out", out])
        with open(out) as fh:
            o = json.load(fh)
        return {**o["results"][0], "eval_samples": o["eval_samples"]}

    def test_grad_share_and_per_run(self):
        with tempfile.TemporaryDirectory() as d:
            path = self.window(d)
            a = self.run_probe(path, os.path.join(d, "a.json"), 1)
            b = self.run_probe(path, os.path.join(d, "b.json"), 100)
        self.assertEqual([g["step"] for g in a["grad_share"]], [0, 4, 8])
        for g in a["grad_share"] + b["grad_share"]:
            self.assertAlmostEqual(sum(h["share_sq"] for h in g["heads"].values()), 1.0, places=6)
            self.assertIn("w_hp_floor", g["heads"])
        sa = a["grad_share"][0]["heads"]["w_hp_floor"]["share_sq"]
        sb = b["grad_share"][0]["heads"]["w_hp_floor"]["share_sq"]   # same init and batches: only the weight differs
        self.assertGreater(sb, sa)
        self.assertEqual(sorted(a["per_run"]), sorted(b["per_run"]))
        self.assertGreater(len(a["per_run"]), 1)
        self.assertEqual(sum(r["n"] for r in a["per_run"].values()), a["eval_samples"])
        self.assertIn("hp_floor", next(iter(a["per_run"].values())))


if __name__ == "__main__":
    unittest.main()
