"""Checkpoint / replay / manifest compatibility of the current code with the frozen fixture
tests/fixtures/amber_compat_v1/ (refactor package H2; written by tools/agent/make_compat_fixture.py under the live
recipe's 0.44M net and flags). Fast, CPU, no games played (no seeds):

  (a) the fixture checkpoint loads with torch.load(weights_only=True) and into the net selfplay.py builds for its args
      strictly (no missing / unexpected keys; extra or missing keys fail closed); the optimizer state loads through
      load_opt_state with the live group construction; explore_state goes into a RunDriver and back unchanged
  (b) the replay window passes check_layout, loads, and reproduces the recorded array / sample digests and stats
  (c) resuming from the checkpoint and training 3 steps on the window reproduces the recorded losses and weight /
      optimizer digests; exact only on the producing environment (same torch, numpy and CPU model, which
      MANIFEST.json records), otherwise the losses within 1e-4 and the digests within the process (twice)
  (d) explain.py's loader (the one amber_advisor.py uses) loads the checkpoint into the same net
  plus the fight starts (GameContextBinary records) and MANIFEST.json's file hashes.

Needs torch and az_bench_native (any build; AZ_BENCH_MODULE_DIR picks one). Exits 77 (CTest: skipped) without them
when run as a script.
"""

import hashlib
import importlib.util
import json
import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIXTURE = os.path.join(ROOT, "tests", "fixtures", "amber_compat_v1")
sys.path.insert(0, os.path.join(ROOT, "tests"))
sys.path.insert(0, os.path.join(ROOT, "tools", "az_bench"))

from selfplay_testlib import HAVE_TORCH, MODULES  # noqa: E402

MODULE_DIR = os.environ.get("AZ_BENCH_MODULE_DIR") or (os.path.dirname(MODULES[0]) if MODULES else None)


def _load_writer():
    spec = importlib.util.spec_from_file_location("make_compat_fixture",
                                                  os.path.join(ROOT, "tools", "agent", "make_compat_fixture.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


with open(os.path.join(FIXTURE, "MANIFEST.json"), encoding="utf-8") as _fh:
    MANIFEST = json.load(_fh)
EXPECT = MANIFEST["expect"]


class ManifestTest(unittest.TestCase):
    def test_files_match_manifest(self):
        on_disk = sorted(os.path.relpath(os.path.join(d, f), FIXTURE) for d, _, fs in os.walk(FIXTURE) for f in fs
                         if f != "MANIFEST.json")
        self.assertEqual(on_disk, sorted(MANIFEST["files"]))
        for name, rec in MANIFEST["files"].items():
            with open(os.path.join(FIXTURE, name), "rb") as fh:
                data = fh.read()
            self.assertEqual(len(data), rec["bytes"], name)
            self.assertEqual(hashlib.sha256(data).hexdigest(), rec["sha256"], name)

    def test_identity_tool_fields(self):
        # tools/agent/behaviour_identity.py tiers B-live / B-bench / B-leaf read these
        self.assertGreater(int(MANIFEST["counters"]["seeds_used"]), 0)
        self.assertEqual(MANIFEST["net"], "0.44M")
        self.assertIn("--net", MANIFEST["bench_argv"])
        self.assertTrue(MANIFEST["producer"]["commit"])


@unittest.skipUnless(HAVE_TORCH and MODULE_DIR, "torch or az_bench_native missing")
class CompatTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import torch
        torch.set_num_threads(1)
        cls.torch = torch
        cls.w = _load_writer()
        cls.sp, cls.native = cls.w.load_selfplay(MODULE_DIR)
        cls.ck = torch.load(os.path.join(FIXTURE, "ckpt.pt"), map_location="cpu", weights_only=True)
        env = cls.w.environment()
        prod = MANIFEST["producer"]
        cls.same_env = all(env[k] == prod.get(k) for k in ("torch", "numpy", "machine", "cpu"))

    def replay(self):
        rep = self.w.make_replay(self.sp, self.native, self.ck["args"])
        rep.check_layout(os.path.join(FIXTURE, "replay"))
        rep.load(os.path.join(FIXTURE, "replay"))
        return rep

    # (a)
    def test_checkpoint_strict(self):
        e = EXPECT["ckpt"]
        s = self.w.ckpt_summary(self.ck)
        for k in ("top_keys", "net", "net_sha256", "opt_groups", "opt_state_entries", "opt_state_keys", "opt_sha256",
                  "counters", "net_size", "explore_state", "args_keys"):
            self.assertEqual(s[k], e[k], k)
        net, opt, (missing, unexpected) = self.w.build_trainer(self.sp, self.ck)
        self.assertEqual((missing, unexpected), ([], []))
        self.assertEqual([len(g["params"]) for g in opt.param_groups], [g["n"] for g in e["opt_groups"]])
        self.assertEqual(len(opt.state_dict()["state"]), e["opt_state_entries"])
        self.assertEqual(self.w.tensor_digest(net.state_dict()), e["net_sha256"])

    def test_checkpoint_fails_closed(self):
        a = self.ck["args"]
        d, layers = self.ck["net_size"]
        sd = dict(self.ck["net"])
        net = self.sp.net_like_ckpt(d, layers, 56, True, a)
        with self.assertRaises(RuntimeError):
            net.load_state_dict({**sd, "not_a_weight": self.torch.zeros(1)})
        net = self.sp.net_like_ckpt(d, layers, 56, True, a)
        sd.pop(sorted(sd)[0])
        with self.assertRaises(RuntimeError):
            net.load_state_dict(sd)

    def test_explore_state_roundtrip(self):
        blob = self.ck["explore_state"]
        drv = self.native.RunDriver(workers=1, games=1, max_runs=0, explore_amber=True, explore_clean_keys=True)
        drv.set_explore_state(blob)
        # equal after decoding: the item map is an unordered_map, its byte order may change (A6 3.4.9)
        self.assertEqual(self.w.decode_explore_state(drv.explore_state()), self.w.decode_explore_state(blob))

    # (b)
    def test_replay_loads_and_reproduces(self):
        rep = self.replay()
        s = self.w.replay_summary(self.sp, rep, self.ck["args"])
        self.assertEqual(s, EXPECT["replay"])
        with open(os.path.join(FIXTURE, "replay", "state.json"), encoding="utf-8") as fh:
            extra = json.load(fh)["extra"]
        self.assertEqual(extra["step"], self.ck["counters"]["step"])   # what --replay-load with --resume checks
        np_rng = __import__("numpy").random.default_rng(3)
        bt = self.sp.to_torch(rep.sample(np_rng, 32, self.ck["args"]["policy_frac"],
                                         packed=self.ck["args"]["train_packed"]), self.torch.device("cpu"))
        net, _, _ = self.w.build_trainer(self.sp, self.ck)
        a = self.ck["args"]
        loss, parts = self.sp.losses(net, bt, a["w_policy"], a["w_outcome"], a["w_hp"], a["w_hp_floor"],
                                     a["w_soft_policy"], a["w_aux"])
        self.assertTrue(bool(self.torch.isfinite(loss)), parts)

    def test_fight_starts(self):
        self.assertEqual(self.w.fights_summary(self.native, os.path.join(FIXTURE, "fights.states")), EXPECT["fights"])

    # (c)
    def test_resume_train_digest(self):
        first = self.w.train_steps(self.sp, self.ck, self.replay())
        again = self.w.train_steps(self.sp, self.ck, self.replay())
        self.assertEqual(first, again, "training from the fixture is not deterministic within this process")
        e = EXPECT["train"]
        self.assertEqual((first["steps"], first["batch"]), (e["steps"], e["batch"]))
        if self.same_env:
            self.assertEqual(first, e)
        else:   # another torch / CPU: fp32 kernels may round differently (Unverified how far); losses only
            for x, y in zip(first["losses"], e["losses"]):
                self.assertAlmostEqual(x, y, delta=1e-4 * max(1.0, abs(y)))

    def test_forward(self):
        import numpy as np
        rep = self.replay()
        net, _, _ = self.w.build_trainer(self.sp, self.ck)
        net.eval()
        with self.torch.no_grad():
            outs = [o for o in net(self.sp.to_torch(rep.sample(np.random.default_rng(2), self.w.SAMPLE_BATCH),
                                                    self.torch.device("cpu"))) if o is not None]
        sums = [float(o.float().sum()) for o in outs]
        if self.same_env:
            self.assertEqual(self.w._h(*[o.float().contiguous().numpy().tobytes() for o in outs]),
                             EXPECT["forward"]["sha256"])
        for x, y in zip(sums, EXPECT["forward"]["sums"]):
            self.assertAlmostEqual(x, y, delta=1e-4 * max(1.0, abs(y)))

    # (d)
    def test_explain_loader(self):
        import explain
        net = explain.load_net(os.path.join(FIXTURE, "ckpt.pt"))
        self.assertEqual(self.w.tensor_digest(net.state_dict()), EXPECT["ckpt"]["net_sha256"])
        self.assertEqual(net.ckpt_args.get("net"), MANIFEST["net"])

    def test_advisor_loader(self):
        import amber_advisor
        adv = amber_advisor.Amber({"ckpt": os.path.join(FIXTURE, "ckpt.pt"), "module_dir": MODULE_DIR, "threads": 1,
                                   "sims": 1, "ooc": "only", "inner": None})
        if adv.error and "az_bench_live" in adv.error:
            self.skipTest(f"amber_advisor needs az_bench_live (not built here): {adv.error}")
        self.assertIsNone(adv.error)
        self.assertEqual(self.w.tensor_digest(adv.net.state_dict()), EXPECT["ckpt"]["net_sha256"])


if __name__ == "__main__":
    if not (HAVE_TORCH and MODULE_DIR):
        print("SKIP: torch or az_bench_native missing")
        sys.exit(77)
    unittest.main()
