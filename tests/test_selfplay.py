"""End-to-end runs of tools/az_bench/selfplay.py (selfplay.main on CPU with a built az_bench_native module):
checkpoint, resume and replay window (--resume, --replay-save / --replay-load, --init-net, utility switches, EMA /
LR anneal, kickstart, aux fights, enemy tokens, consequences). Real self-play: slow. Split from the former single
tests/test_selfplay.py; the other topics live in tests/test_selfplay_*.py and tests/test_az_run_driver_py.py, shared
helpers in tests/selfplay_testlib.py. Skipped when torch or the module is missing."""

import glob
import json
import os
import tempfile
import unittest

from selfplay_testlib import HAVE_TORCH, MODULES, check_progress, load, torch


@unittest.skipUnless(HAVE_TORCH and MODULES, "torch or the az_bench_native module (cmake target) missing")
class SelfplaySmoke(unittest.TestCase):
    def test_aux_fights_resume(self):
        """--aux-fights: a run resumed from a checkpoint and window without the head starts it fresh (optimizer
        state of the rest kept), labels the fight starts and trains the head; resumed without the flag, the window
        and checkpoint load again."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--seed-base", "540", "--ascension", "1",
                  "--compact-samples", "--utility", "amber"]
        with tempfile.TemporaryDirectory() as d:
            rep = os.path.join(d, "replay")

            def ckpt():
                with open(os.path.join(rep, "state.json")) as f:
                    return json.load(f)["extra"]["checkpoint"]

            def rows():
                with open(os.path.join(d, "metrics.jsonl")) as f:
                    return [json.loads(l) for l in f]

            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "10", "--replay-save", rep]), 0)
            n0 = len(rows())
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "20", "--resume", ckpt(),
                                               "--replay-load", rep, "--replay-save", rep, "--aux-fights"]), 0)
            r1 = [r for r in rows()[n0:] if "time" in r]
            self.assertGreater(r1[0]["replay_loaded"], 0)
            a = r1[-1]["aux_fights"]
            self.assertGreater(a["samples"], 0)
            self.assertEqual(a["rows"], a["driver_rows"])
            self.assertTrue(any((r.get("loss") or {}).get("aux", 0) > 0 for r in r1))
            self.assertIn("aux_fight.0.weight", torch.load(ckpt(), map_location="cpu", weights_only=False)["net"])
            n1 = len(rows())
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "24", "--resume", ckpt(),
                                               "--replay-load", rep]), 0)
            r2 = [r for r in rows()[n1:] if "time" in r]
            self.assertGreater(r2[0]["replay_loaded"], 0)
            self.assertNotIn("aux_fights", r2[-1])

    def test_enemy_tokens_and_map_bias_resume(self):
        """--enemy-tokens --enemy-map-bias: a run resumed from a checkpoint without the table (and with the aux head)
        starts the table and gates fresh (their own optimizer group), and the out-of-combat samples carry the encounter tokens; resumed with
        neither flag, the checkpoint loads again."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--seed-base", "560", "--ascension", "1",
                  "--compact-samples", "--utility", "amber"]
        with tempfile.TemporaryDirectory() as d:
            def ckpt():
                return sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]

            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "8", "--aux-fights"]), 0)
            c0 = ckpt()
            self.assertNotIn("enemy_bias", torch.load(c0, map_location="cpu", weights_only=False)["net"])
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "16", "--resume", c0, "--aux-fights",
                                               "--enemy-tokens", "--enemy-map-bias"]), 0)
            net = torch.load(ckpt(), map_location="cpu", weights_only=False)["net"]
            self.assertIn("enemy_bias", net)
            self.assertIn("enemy_gate", net)
            # (whether the table moved depends on train steps over rows with encounter tokens: not asserted here;
            # test_varlen_attn checks the gradients)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                ms = [json.loads(l) for l in f]
            self.assertTrue(any("enemy_bias" in m for m in ms))
            self.assertTrue(any(len(m.get("enemy_gate") or []) == 7 for m in ms))   # 6 layers + summary
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "20", "--resume", ckpt()]), 0)
        with self.assertRaises(SystemExit):
            sp.main(common + ["--out-dir", "/nonexistent", "--enemy-map-bias"])

    def test_check_enemy_gate(self):
        """--check-enemy-gate: a checkpoint without encounter parts on a window with encounter tokens (saved by a
        later --enemy-tokens run): the gated net (gates 0) equals the net without them on the stripped states."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--seed-base", "580", "--ascension", "1",
                  "--compact-samples", "--utility", "amber"]
        with tempfile.TemporaryDirectory() as d:
            rep = os.path.join(d, "replay")

            def ckpt():
                return sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]

            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "6"]), 0)
            c0 = ckpt()
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "12", "--resume", c0, "--enemy-tokens",
                                               "--enemy-map-bias", "--replay-save", rep]), 0)
            self.assertEqual(sp.main(common + ["--out-dir", d, "--resume", c0, "--enemy-tokens", "--enemy-map-bias",
                                               "--replay-load", rep, "--check-enemy-gate", "3", "--compile"]), 0)
            with open(os.path.join(d, "enemy_gate_check.json")) as f:
                res = json.load(f)
        self.assertGreater(res["rows_with_encounter_tokens"], 0)
        self.assertEqual(set(res["gates"]), {0.0})
        for tag in ("train_enc_rows", "train_other_rows", "infer_enc_rows", "infer_other_rows", "infer_compiled"):
            for k, v in res["max_abs_diff"][tag].items():
                self.assertLess(v, 1e-4, (tag, k))
        self.assertIn("with_gates_only", res["train_step_ms"])
        self.assertGreater(res["train_step_ms"]["with"], 0)

    def test_replay_save_load_and_ascension_file(self):
        """--replay-save at the final stop, --replay-load on resume from that checkpoint: the window continues
        (replay_loaded, samples_added carried on); a window saved at another step is not loaded (empty window, the run
        continues); an ASCENSION file sets the ascension of later runs and is renamed .applied."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--seed-base", "520", "--ascension", "1"]
        with tempfile.TemporaryDirectory() as d:
            rep = os.path.join(d, "replay")
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "12", "--replay-save", rep]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            with open(os.path.join(rep, "state.json")) as f:
                st = json.load(f)
            ck = st["extra"]["checkpoint"]
            n_saved = st["scalars"]["s_head"] - st["scalars"]["s_tail"]
            self.assertGreater(n_saved, 0)
            with open(os.path.join(d, "ASCENSION"), "w") as f:
                f.write("3\n")
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "20", "--resume", ck,
                                               "--replay-load", rep]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows2 = [json.loads(l) for l in f][len(rows):]
            self.assertEqual(rows2[0]["replay_loaded"], n_saved)
            self.assertGreaterEqual(rows2[0]["samples_added"], st["scalars"]["added"])
            self.assertTrue(os.path.exists(os.path.join(d, "ASCENSION.applied")))
            self.assertFalse(os.path.exists(os.path.join(d, "ASCENSION")))
            self.assertEqual(rows2[-1]["ascension"], 3)
            self.assertEqual(torch.load(sorted(glob.glob(os.path.join(d, "ckpt_*.pt")),
                                               key=os.path.getmtime)[-1])["counters"]["ascension"], 3)
            # the saved window is from the first run's final step: resuming the second run's checkpoint skips it
            ck2 = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "24", "--resume", ck2,
                                               "--replay-load", rep]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows3 = [json.loads(l) for l in f][len(rows) + len(rows2):]
            self.assertEqual(rows3[0]["replay_loaded"], 0)
            self.assertGreater(rows3[-1]["samples_added"], 0)   # the run trains on with a fresh window
            # another layout (--window): refused before any array is written
            ck3 = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            other = os.path.join(d, "replay_other")
            sp.Replay(4000).save(other, extra={"step": torch.load(ck3)["counters"]["step"]})
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "28", "--resume", ck3,
                                               "--replay-load", other]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows4 = [json.loads(l) for l in f][len(rows) + len(rows2) + len(rows3):]
            self.assertEqual(rows4[0]["replay_loaded"], 0)

    AMBER2_VARIANT = "amber2"

    def test_utility_amber2_root_switch_keeps_replay(self):
        """--utility amber2-root (2026-11-20): the same switch with the root-kind variant."""
        self.AMBER2_VARIANT = "amber2-root"
        self.test_utility_amber2_switch_keeps_replay()

    def test_utility_amber2_switch_keeps_replay(self):
        """--utility amber2 (2026-11-20): a run trained with --utility amber resumes with amber2 and its saved replay
        window (same heads and layout), plays and trains."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--seed-base", "540"]
        with tempfile.TemporaryDirectory() as d:
            rep = os.path.join(d, "replay")
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "12", "--utility", "amber",
                                               "--replay-save", rep]), 0)
            with open(os.path.join(rep, "state.json")) as f:
                st = json.load(f)
            n_saved = st["scalars"]["s_head"] - st["scalars"]["s_tail"]
            with open(os.path.join(d, "metrics.jsonl")) as f:
                n0 = len(f.readlines())
            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "24", "--utility", self.AMBER2_VARIANT,
                                               "--resume", st["extra"]["checkpoint"], "--replay-load", rep]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f][n0:]
            self.assertEqual(rows[0]["replay_loaded"], n_saved)
            self.assertGreaterEqual(rows[-1]["runs_done"], 24)
            self.assertGreater(rows[-1]["train_steps"], rows[0]["train_steps"])
            self.assertTrue(any(r["loss"] and r["loss"].get("hp_floor", 0) > 0 for r in rows))

    def test_run_train_resume(self):
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2"]
        with tempfile.TemporaryDirectory() as d:
            rc = sp.main(common + ["--out-dir", d, "--seed-base", "500", "--max-runs", "24"])
            self.assertEqual(rc, 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreaterEqual(rows[-1]["runs_done"], 24)
            self.assertGreater(rows[-1]["samples_added"], 0)
            self.assertGreater(rows[-1]["train_steps"], 0)
            self.assertGreater(rows[-1]["syncs"], 0)
            prog = {}
            for r in rows:
                for a, e in r["progress_window"].items():
                    t = prog.setdefault(a, dict.fromkeys(e, 0))
                    for k, v in e.items():
                        t[k] += v
            self.assertEqual(sum(e["runs"] for e in prog.values()), rows[-1]["runs_done"])
            for e in prog.values():
                check_progress(self, e)
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            c = torch.load(ck)["counters"]
            self.assertGreaterEqual(c["seeds_used"], 24)
            self.assertEqual(c["runs_done"], rows[-1]["runs_done"])
            # Resume: 8 more runs with the seeds after the first 24.
            # Resume as the continuation does: pick-rate exploration on.
            rc = sp.main(common + ["--out-dir", d, "--seed-base", "500", "--max-runs", "32", "--resume", ck,
                                   "--explore-c", "0.5", "--pick-target", "0.2"])
            self.assertEqual(rc, 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            self.assertGreater(last["ooc_roots"], 0)
            self.assertGreater(last["explore_roots"], 0)
            c2 = torch.load(sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1])["counters"]
            self.assertGreaterEqual(c2["seeds_used"], 32)
            self.assertGreater(c2["step"], c["step"])   # training resumes (the replay-ratio cap counts from the resume)
            self.assertGreaterEqual(c2["runs_done"], 32)

    def test_weight_ema_and_lr_anneal_run(self):
        """--weight-ema: the checkpoint carries the average (differs from the raw weights), a resume keeps it and
        its update count; --lr-anneal-*: the metrics' lr follows the cosine; LR_ANNEAL file starts one live."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--seed-base", "560", "--warmup-steps", "1"]
        with tempfile.TemporaryDirectory() as d:
            rc = sp.main(common + ["--out-dir", d, "--max-runs", "16", "--weight-ema", "0.99",
                                   "--lr-anneal-start", "0", "--lr-anneal-steps", "10", "--lr-anneal-final", "0.25"])
            self.assertEqual(rc, 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            last = rows[-1]
            self.assertGreater(last["train_steps"], 0)
            self.assertEqual(last["weight_ema_updates"], last["train_steps"])
            self.assertAlmostEqual(last["lr"], 1e-3 * sp.lr_anneal_factor(last["train_steps"], [0, 10, 0.25]))
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            blob = torch.load(ck)
            raw = list(blob["net"].values())
            self.assertEqual(len(blob["ema"]), len(raw))
            self.assertEqual(blob["counters"]["ema_updates"], blob["counters"]["step"])
            self.assertEqual(blob["counters"]["lr_anneal"], [0, 10, 0.25])
            if blob["counters"]["step"] > 1:
                self.assertTrue(any(not torch.equal(e, r) for e, r in zip(blob["ema"], raw)))
            # Resume: average and anneal carried over; a live LR_ANNEAL file replaces the anneal.
            with open(os.path.join(d, "LR_ANNEAL"), "w") as f:
                f.write("1000 0.5\n")
            rc = sp.main(common + ["--out-dir", d, "--max-runs", "24", "--weight-ema", "0.99", "--resume", ck])
            self.assertEqual(rc, 0)
            self.assertTrue(os.path.exists(os.path.join(d, "LR_ANNEAL.applied")))
            c2 = torch.load(sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1])["counters"]
            self.assertEqual(c2["ema_updates"], c2["step"])
            self.assertEqual(c2["lr_anneal"][1:], [1000, 0.5])

    def test_amber_utility_run_and_init_net(self):
        """--utility amber trains the per-floor HP head on the driver's labels; --init-net starts it from a floor-hp
        checkpoint (per-floor head fresh, the rest copied); --keyless-hp runs with the default utility."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--max-runs", "16"]
        with tempfile.TemporaryDirectory() as d0, tempfile.TemporaryDirectory() as d1:
            self.assertEqual(sp.main(common + ["--out-dir", d0, "--seed-base", "700", "--keyless-hp"]), 0)
            ck0 = sorted(glob.glob(os.path.join(d0, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            self.assertEqual(tuple(torch.load(ck0)["net"]["hp_floor.2.weight"].shape)[0], 1)
            self.assertEqual(sp.main(common + ["--out-dir", d1, "--seed-base", "800", "--utility", "amber",
                                               "--init-net", ck0]), 0)
            with open(os.path.join(d1, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreater(rows[-1]["train_steps"], 0)
            self.assertTrue(any(r["loss"] and "hp_floor" in r["loss"] for r in rows))
            ck1 = sorted(glob.glob(os.path.join(d1, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            net1 = torch.load(ck1)["net"]
            self.assertEqual(tuple(net1["hp_floor.2.weight"].shape)[0], 56)

    def test_kickstart_run(self):
        """--teacher-ckpt + --kickstart-mix: a 64x2 student started by --init-net / --init-counters from a 32x2 run
        trains with the teacher mixed into its labels (lambda logged, counters continued); KICKSTART_LAMBDA 0 is
        read live."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--utility", "amber2-root", "--w-soft-policy", "8",
                  "--value-ema-halflife", "20"]
        with tempfile.TemporaryDirectory() as d0, tempfile.TemporaryDirectory() as d1:
            self.assertEqual(sp.main(common + ["--out-dir", d0, "--seed-base", "1000", "--net", "32x2",
                                               "--max-runs", "12"]), 0)
            ck0 = sorted(glob.glob(os.path.join(d0, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            c0 = torch.load(ck0)["counters"]
            with open(os.path.join(d1, "KICKSTART_LAMBDA"), "w") as fh:
                fh.write("0.5")
            self.assertEqual(sp.main(common + ["--out-dir", d1, "--seed-base", "1000", "--net", "64x2",
                                               "--init-net", ck0, "--init-counters", ck0, "--teacher-ckpt", ck0,
                                               "--teacher-net", "32x2", "--kickstart-mix", "0.25",
                                               "--max-runs", str(c0["seeds_used"] + 12)]), 0)
            with open(os.path.join(d1, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertTrue(all(r["kickstart_lambda"] == 0.5 for r in rows))   # the file wins over the flag
            self.assertTrue(any(r["loss"] for r in rows))
            ck1 = sorted(glob.glob(os.path.join(d1, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            c1 = torch.load(ck1)["counters"]
            self.assertGreater(c1["step"], c0["step"])
            self.assertGreater(c1["seeds_used"], c0["seeds_used"])
            self.assertEqual(tuple(torch.load(ck1)["net"]["type_emb.weight"].shape), (9, 64))

    def test_consequences_resume_zeroes_inputs(self):
        """--consequences on a checkpoint trained without them sets the consequence input weights to 0 (amber_net.
        zero_consequence_inputs; no train step here, so the saved columns stay exactly 0) and records the flag."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--seed-base", "596", "--ascension", "1",
                  "--compact-samples", "--utility", "amber"]
        with tempfile.TemporaryDirectory() as d:
            def ckpt():
                return sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]

            self.assertEqual(sp.main(common + ["--out-dir", d, "--max-runs", "4"]), 0)
            c0 = ckpt()
            net0 = torch.load(c0, map_location="cpu", weights_only=False)["net"]
            cols = sp.amber_net.consequence_inputs()
            self.assertTrue(all(float(net0[n][:, s].abs().sum()) > 0 for n, s in cols))
            no_train = list(common)
            no_train[no_train.index("--min-replay") + 1] = "1000000"
            self.assertEqual(sp.main(no_train + ["--out-dir", d, "--max-runs", "6", "--resume", c0,
                                                 "--consequences"]), 0)
            ck1 = torch.load(ckpt(), map_location="cpu", weights_only=False)
            self.assertTrue(ck1["args"]["consequences"])
            for n, s in cols:
                self.assertEqual(float(ck1["net"][n][:, s].abs().sum()), 0.0, n)
                self.assertTrue(torch.equal(ck1["net"][n][:, :s.start], net0[n][:, :s.start]), n)


if __name__ == "__main__":
    unittest.main()
