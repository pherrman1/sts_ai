"""End-to-end runs of tools/az_bench/selfplay.py exercising operations (non-finite guards, packed H2D / packed
training / fused net, curriculum and forced keys, time-split metrics, early finish, inference pinning, progress
counters, heart log). Real self-play (selfplay.main on CPU with a built az_bench_native module): slow. Skipped when
torch or the module is missing."""

import contextlib
import glob
import gzip
import io
import json
import os
import tempfile
import unittest

import numpy as np

from selfplay_testlib import HAVE_TORCH, MODULES, check_progress, load, torch


@unittest.skipUnless(HAVE_TORCH and MODULES, "torch or the az_bench_native module (cmake target) missing")
class SelfplaySmoke(unittest.TestCase):
    def test_nonfinite_guards(self):
        """guard_outputs: a row with a NaN / +inf net output gets neutral outputs and is counted (-inf logits of masked
        actions are fine); sanitize_ema_targets: a NaN EMA target becomes the one-hot real outcome / HP."""
        sp = load()
        lg = torch.tensor([[0.5, -float("inf")], [float("nan"), 1.0], [1.0, 2.0]])
        outcome = torch.randn(3, sp.OUTCOME_CLASSES)
        outcome[2, 3] = float("inf")
        hp = torch.randn(3, sp.HP_CLASSES)
        hpf = torch.rand(3, 56)
        g_lg, g_o, g_hp, g_hpf, n = sp.guard_outputs(lg, outcome, hp, hpf)
        self.assertEqual(int(n), 2)
        torch.testing.assert_close(g_lg[0], lg[0])
        torch.testing.assert_close(g_o[0], outcome[0])
        for r in (1, 2):
            self.assertTrue(torch.all(g_lg[r] == 0) and torch.all(g_o[r] == 0) and torch.all(g_hp[r] == 0))
            self.assertTrue(torch.all(g_hpf[r] == 0.5))
        S = 3
        ot = np.full((S, sp.OUTCOME_CLASSES), 1.0 / sp.OUTCOME_CLASSES, np.float16)
        ot[1] = np.nan
        hq = np.zeros((S, sp.HP_CLASSES), np.uint8)
        hq[:, 40] = 255
        hq[2] = 0
        hf = np.full((S, 56), 0.3, np.float32)
        hf[1, 5] = np.nan
        ch = {"outcome_target": ot, "outcome": np.array([0, 12, 20], np.int16), "hp_target": hq,
              "hp_end": np.array([10, 20, 30], np.int16), "hp_floor_target": hf,
              "hp_floor": np.full((S, 56), 51, np.int16)}
        self.assertEqual(sp.sanitize_ema_targets(ch, True), 2)
        np.testing.assert_array_equal(ch["outcome_target"][0], ot[0])
        self.assertEqual(float(ch["outcome_target"][1, 12]), 1.0)
        self.assertEqual(float(ch["outcome_target"][1].sum()), 1.0)
        self.assertEqual(int(ch["hp_target"][2, 30]), 255)
        self.assertEqual(int(ch["hp_target"][2].sum()), 255)
        self.assertTrue(np.isfinite(ch["hp_floor_target"]).all())
        self.assertAlmostEqual(float(ch["hp_floor_target"][1, 5]), 0.2, places=6)
        self.assertAlmostEqual(float(ch["hp_floor_target"][0, 5]), 0.3, places=6)

    def test_progress_counters_late_floors(self):
        """With a huge max HP, A0 runs reach campfires and elites: the driver counts them per ascension and the
        counters are consistent (Recall gives the Ruby key, Act 4 needs all keys, the Heart needs Act 4)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "3",
                "--full-sims", "4", "--fast-sims", "2", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "1000000", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1300", "--max-runs", "6",
                "--ascension", "0", "--test-max-hp", "3000"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
        e = {}
        for r in rows:
            for k, v in r["progress_window"].get("0", {}).items():
                e[k] = e.get(k, 0) + v
        self.assertGreaterEqual(e["runs"], 6)
        check_progress(self, e)
        self.assertGreater(e["campfires"], 0)
        self.assertGreater(e["chests"], 0)   # economy counters: every act has a treasure row and shops are common
        self.assertGreater(e["shops"], 0)
        self.assertLessEqual(e["sapphire_relic_forfeits"], e["sapphire"])   # one Sapphire key per run
        self.assertGreater(e["elites"], 0)

    def test_heart_log(self):
        """--heart-log 1 (diagnostic): every run that fought the Heart leaves one record in heart_runs.jsonl.gz with
        its entry state and the net's / search's values per act and at the Heart; the count matches the progress
        counter `heart`. One worker, no training (--min-replay above the runs' samples) and a fixed --seed make the
        play deterministic; in this setting seed 1301 reaches the Heart (review of PR #1111)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "1", "--games", "3",
                "--full-sims", "4", "--fast-sims", "2", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "1000000", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1300", "--max-runs", "6", "--seed", "3",
                "--ascension", "0", "--test-max-hp", "3000", "--utility", "amber", "--value-ema-halflife", "20",
                "--value-ema-search", "--curriculum", "--force-keys", "curriculum"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--heart-log", "1", "--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            path = os.path.join(d, "heart_runs.jsonl.gz")
            recs = []
            if os.path.exists(path):
                with gzip.open(path, "rt") as f:
                    recs = [json.loads(l) for l in f]
        heart = sum(r["progress_window"].get("0", {}).get("heart", 0) for r in rows)
        self.assertGreater(heart, 0, "the test setting should reach the Heart")
        self.assertEqual(len(recs), heart)
        self.assertEqual(rows[-1]["heart_log"]["records"], heart)
        self.assertEqual(len({r["seed"] for r in recs}), len(recs))
        for r in recs:
            self.assertEqual(r["asc"], 0)
            self.assertIn(r["win"], (0, 1))
            self.assertEqual(r["root_floor"][4], r["floor"])   # the Heart fight's first searched move
            self.assertTrue(all(0 <= f <= r["floor"] for f in r["root_floor"]))
            self.assertEqual(r["root_floor"], sorted(r["root_floor"]))
            for k in ("net_p_win", "net_p_heart_death", "search_p_win"):
                self.assertEqual(len(r[k]), 5)
                self.assertTrue(all(0.0 <= x <= 1.0 for x in r[k]), k)
            self.assertTrue(all(1.0 <= x <= 57.0 for x in r["net_e_floor"]))
            self.assertGreater(r["entry_hp"], 0)
            self.assertLessEqual(r["entry_hp"], r["entry_max_hp"])
            self.assertEqual(r["floor_hp"][r["floor"] - 2], r["entry_hp"])   # HP at the end of the floor before
            self.assertEqual(r["heart_hp"] == 0, r["win"] == 1)
            self.assertEqual(r["end_hp"] > 0, r["win"] == 1)
            self.assertGreater(len(r["deck"]), 0)
            self.assertGreater(len(r["relics"]), 0)
            self.assertEqual(len(r["floor_hp"]), 56)

    def test_nonfinite_step_skipped(self):
        """A training step with a NaN loss is skipped (no optimizer step): the weights stay finite, the skip is
        counted in metrics and checkpoint counters, and grad_norm is logged for the finite steps."""
        sp = load()
        real = sp.losses
        calls = {"n": 0}

        def poisoned(*a, **k):
            loss, parts = real(*a, **k)
            calls["n"] += 1
            if calls["n"] in (2, 5):
                loss = loss * float("nan")
            return loss, parts

        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1500", "--max-runs", "16"]
        sp.losses = poisoned
        try:
            with tempfile.TemporaryDirectory() as d:
                self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
                with open(os.path.join(d, "metrics.jsonl")) as f:
                    rows = [json.loads(l) for l in f]
                ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
                c = torch.load(ck)
        finally:
            sp.losses = real
        self.assertGreater(rows[-1]["train_steps"], 0)
        self.assertEqual(rows[-1]["nonfinite_skips"], 2)
        self.assertEqual(c["counters"]["nonfinite_skips"], 2)
        for v in c["net"].values():
            self.assertTrue(bool(torch.isfinite(v.float()).all()))
        g = [r["grad_norm"] for r in rows if r.get("grad_norm")]
        self.assertTrue(g and all(x["max"] >= x["mean"] > 0 for x in g))

    def test_nonfinite_abort_after(self):
        """Only non-finite steps: after --nonfinite-abort-after consecutive skips the run stops (exit 1, an error
        naming the streak) and its final checkpoint still holds finite weights."""
        sp = load()
        real = sp.losses

        def poisoned(*a, **k):
            loss, parts = real(*a, **k)
            return loss * float("nan"), parts

        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1600", "--max-runs", "40",
                "--nonfinite-abort-after", "5"]
        sp.losses = poisoned
        out = io.StringIO()
        try:
            with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(out):
                rc = sp.main(args + ["--out-dir", d])
                ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
                c = torch.load(ck)
        finally:
            sp.losses = real
        self.assertEqual(rc, 1)
        final = json.loads([l for l in out.getvalue().splitlines() if l.startswith('{"final_checkpoint"')][-1])
        self.assertTrue(any("5 consecutive non-finite" in e for e in final["errors"]))
        self.assertEqual(c["counters"]["step"], 0)
        self.assertEqual(c["counters"]["nonfinite_skips"], 5)
        for v in c["net"].values():
            self.assertTrue(bool(torch.isfinite(v.float()).all()))

    def test_packed_h2d_run(self):
        """--packed-h2d (live tokens packed by the driver) plays and trains as usual (bit-identical forward:
        tests/test_amber_net_flat.py, packing: ctest az_pack_packed_tokens)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1400", "--max-runs", "16", "--packed-h2d"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreaterEqual(rows[-1]["runs_done"], 16)
            self.assertGreater(rows[-1]["train_steps"], 0)
            self.assertEqual(rows[-1]["invalid_actions"], 0)

    @unittest.skipUnless(os.environ.get("TRITON_INTERPRET") == "1", "needs TRITON_INTERPRET=1 (fused-net kernel on CPU)")
    def test_fused_net_run(self):
        """--fused-net (whole net as one Triton kernel, tools/az_bench/fused_net.py) plays and trains (the kernel's weight
        refresh after a sync is unit-tested in tests/test_fused_net.py); --gpu-timing is accepted (no CUDA streams on a CPU)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1400", "--max-runs", "16", "--packed-h2d",
                "--fused-net", "--gpu-timing", "--utility", "amber"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreaterEqual(rows[-1]["runs_done"], 16)
            self.assertGreater(rows[-1]["train_steps"], 0)   # weight syncs may not land before the last run ends;
            # refresh() after a sync: tests/test_fused_net.py test_refresh_after_weight_change
            self.assertEqual(rows[-1]["invalid_actions"], 0)
            self.assertIn("gpu_ms_per_s", rows[-1])
            self.assertIn("fused_long_rows", rows[-1])

    def test_train_packed_run(self):
        """--train-packed trains on packed batches (same loss: ReplayTest.test_packed_batch_same_loss_and_grads)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1500", "--max-runs", "16", "--train-packed"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreaterEqual(rows[-1]["runs_done"], 16)
            self.assertGreater(rows[-1]["train_steps"], 0)
            self.assertTrue(any(r["loss"] for r in rows))   # some report has a training loss

    def test_curriculum_switch(self):
        """With a 0 % threshold the curriculum moves up after --curriculum-runs runs and the checkpoint keeps it."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "900", "--max-runs", "24",
                "--ascension", "0", "--curriculum", "--curriculum-runs", "4", "--curriculum-winrate", "0"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertEqual(rows[0]["ascension"], 0)
            self.assertGreaterEqual(rows[-1]["ascension"], 1)
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            # The last report may have raised it once more.
            self.assertIn(torch.load(ck)["counters"]["ascension"], (rows[-1]["ascension"], rows[-1]["ascension"] + 1))

    def test_force_keys_curriculum(self):
        """--force-keys curriculum: the key backstops are on for the first runs, off from the first curriculum step-up,
        and stay off on resume; without --curriculum the flag is refused; off by default (no metrics field)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "4", "--fast-sims", "2", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "1000000", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1400", "--test-max-hp", "5000",
                "--max-fight-moves", "2000", "--ascension", "0"]
        with self.assertRaises(SystemExit):
            sp.main(args + ["--out-dir", "unused", "--max-runs", "1", "--force-keys", "curriculum"])
        cur = ["--curriculum", "--curriculum-runs", "4", "--curriculum-winrate", "0", "--force-keys", "curriculum"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + cur + ["--out-dir", d, "--max-runs", "16"]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertTrue(all("force_keys" in r for r in rows))
            self.assertTrue(rows[0]["force_keys"]["active"])
            self.assertGreaterEqual(rows[-1]["ascension"], 1)
            self.assertFalse(rows[-1]["force_keys"]["active"])
            act = [r["force_keys"]["active"] for r in rows]
            self.assertEqual(act, sorted(act, reverse=True))   # on, then off for good
            self.assertTrue(all(r["ascension"] == 0 for r in rows if r["force_keys"]["active"]))
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            self.assertTrue(torch.load(ck)["counters"]["curriculum_stepped"])
            self.assertEqual(sp.main(args + cur + ["--out-dir", d, "--max-runs", "20", "--resume", ck]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows2 = [json.loads(l) for l in f][len(rows):]
            self.assertTrue(rows2 and not any(r["force_keys"]["active"] for r in rows2))
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d, "--max-runs", "4"]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                self.assertFalse(any("force_keys" in json.loads(l) for l in f))

    def test_force_keys_on(self):
        """--force-keys on: the key backstops stay on across curriculum step-ups (Philipp 2026-11-19)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "4", "--fast-sims", "2", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "1000000", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1400", "--test-max-hp", "5000",
                "--max-fight-moves", "2000", "--ascension", "0",
                "--curriculum", "--curriculum-runs", "4", "--curriculum-winrate", "0", "--force-keys", "on"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d, "--max-runs", "16"]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreaterEqual(rows[-1]["ascension"], 1)
            self.assertTrue(all(r["force_keys"]["active"] for r in rows))

    def test_time_split_metrics_and_no_pinning_by_default(self):
        """Every report carries the time split (inference batches and rows, phase times of the inference and the
        training thread, worker CPU); without --pin-inference no affinity is set."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1500", "--max-runs", "16", "--train-packed"]
        calls = []
        real = getattr(os, "sched_setaffinity", None)
        if real is not None:
            os.sched_setaffinity = lambda *a: calls.append(a) or real(*a)
        try:
            with tempfile.TemporaryDirectory() as d:
                self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
                with open(os.path.join(d, "metrics.jsonl")) as f:
                    rows = [json.loads(l) for l in f]
        finally:
            if real is not None:
                os.sched_setaffinity = real
        self.assertEqual(calls, [])
        infer_keys = {"wait_pack", "weights", "h2d", "forward", "out", "sync", "submit"}
        train_keys = {"take_add", "idle", "sample", "h2d", "fwd_bwd", "sync", "opt", "loss_read", "publish"}
        for r in rows:
            self.assertNotIn("pin_inference", r)
            self.assertEqual(set(r["infer_ms_per_s"]), infer_keys)
            self.assertEqual(set(r["train_ms_per_s"]), train_keys)
            self.assertEqual(set(r["worker_cpu_s_per_s"]), {"search", "step", "encode"})
            for box in (r["infer_ms_per_s"], r["train_ms_per_s"], r["worker_cpu_s_per_s"]):
                self.assertTrue(all(v >= 0 for v in box.values()))
            # one thread each: its phases cannot add up to more than the wall clock (slack: report-time skew)
            self.assertLess(sum(r["infer_ms_per_s"].values()), 1300)
            self.assertLess(sum(r["train_ms_per_s"].values()), 1300)
            self.assertGreaterEqual(r["pack_s_per_s"], 0)
            self.assertEqual(r["infer_early_per_batch"], 0)   # --early-finish is off by default
            self.assertEqual(r["infer_early_packed_per_batch"], 0)
            # batches per token bucket and live tokens per row (2026-11-20): only buckets of --tok-buckets, and
            # batches exactly when rows were evaluated
            tb = r["infer_tok_bucket_batches"]
            self.assertLessEqual(set(tb), {"32", "40", "48", "56", "64", "80", "96", "128", "212"})
            self.assertEqual(sum(tb.values()) > 0, r["infer_rows_per_batch"] > 0)
            if tb:
                self.assertGreater(r["infer_tokens_per_row"], 1)
                self.assertLessEqual(r["infer_tokens_per_row"], max(int(t) for t in tb))
            # "search" is the workers' whole loop and contains the other two
            w = r["worker_cpu_s_per_s"]
            self.assertGreaterEqual(w["search"] + 0.05, w["step"] + w["encode"])
        busy = [r for r in rows if r["infer_batches_per_s"] > 0]
        self.assertTrue(busy)
        for r in busy:
            self.assertGreater(r["infer_rows_per_batch"], 0)
            self.assertLessEqual(r["infer_rows_per_batch"], 32)
            self.assertGreater(r["infer_ms_per_s"]["forward"], 0)
        self.assertTrue(any(r["train_ms_per_s"]["fwd_bwd"] > 0 for r in rows))
        self.assertTrue(any(r["worker_cpu_s_per_s"]["search"] > 0 for r in rows))

    def test_early_finish_run(self):
        """--early-finish: finished batches go back to the workers before the next batch is gathered (on the CPU a
        batch is finished when its forward returns, so every batch with a successor); the run plays and trains."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1500", "--max-runs", "16", "--train-packed",
                "--early-finish"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
        self.assertGreaterEqual(rows[-1]["runs_done"], 16)
        busy = [r for r in rows if r["infer_batches_per_s"] > 0]
        self.assertTrue(busy)
        self.assertTrue(all(0 <= r["infer_early_per_batch"] <= 1.5 for r in rows))
        self.assertGreater(max(r["infer_early_per_batch"] for r in busy), 0.9)
        # on the CPU every batch is done before the loop comes back, so the second point (after packing) never fires
        self.assertTrue(all(r["infer_early_packed_per_batch"] == 0 for r in rows))

    def test_early_finish_all_hand_back_points(self):
        """--early-finish with a batch that is "done" on 40 % of the looks: results go back while the loop waits
        for rows, right after packing, or after the launch as without the flag; the run plays and trains with all
        three mixed."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1500", "--max-runs", "16", "--train-packed",
                "--early-finish"]
        coin = np.random.default_rng(5)
        real = sp.batch_done

        def fake(ev):
            return coin.random() < 0.4
        sp.batch_done = fake
        try:
            with tempfile.TemporaryDirectory() as d:
                self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
                with open(os.path.join(d, "metrics.jsonl")) as f:
                    rows = [json.loads(l) for l in f]
        finally:
            sp.batch_done = real
        self.assertGreaterEqual(rows[-1]["runs_done"], 16)
        busy = [r for r in rows if r["infer_batches_per_s"] > 0]
        self.assertTrue(busy)
        self.assertGreater(max(r["infer_early_per_batch"] for r in busy), 0)
        self.assertGreater(max(r["infer_early_packed_per_batch"] for r in busy), 0)
        # and some batches went back the old way, after the next launch
        self.assertLess(min(r["infer_early_per_batch"] + r["infer_early_packed_per_batch"] for r in busy), 1)
        self.assertTrue(any(r["train_ms_per_s"]["fwd_bwd"] > 0 for r in rows))
        self.assertTrue(any(r["train_ms_per_s"]["fwd_bwd"] > 0 for r in rows))

    def test_pin_inference_run(self):
        """--pin-inference: the inference thread runs on the given CPU, every other thread on the rest; the run
        plays and trains; the caller's threads get their CPUs back at the end; a bad list is refused."""
        sp = load()
        if not hasattr(os, "sched_setaffinity"):
            self.skipTest("Linux only")
        before = os.sched_getaffinity(0)
        if len(before) < 2:
            self.skipTest("one CPU")
        cpu = max(before)
        rest = before - {cpu}
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1500", "--max-runs", "16", "--train-packed"]
        seen = []
        real = sp.pin_threads

        def spy(infer_tid, infer_cpus, other_cpus):
            n = real(infer_tid, infer_cpus, other_cpus)
            if infer_tid:   # a sweep of the run (the restore at the end passes 0)
                masks = {}
                for name in os.listdir("/proc/self/task"):
                    try:
                        masks[int(name)] = os.sched_getaffinity(int(name))
                    except OSError:
                        pass
                seen.append((infer_tid, masks))
            return n
        sp.pin_threads = spy
        try:
            with tempfile.TemporaryDirectory() as d:
                buf = io.StringIO()
                with contextlib.redirect_stdout(buf):
                    self.assertEqual(sp.main(args + ["--out-dir", d, "--pin-inference", str(cpu)]), 0)
                with open(os.path.join(d, "metrics.jsonl")) as f:
                    rows = [json.loads(l) for l in f]
            self.assertEqual(os.sched_getaffinity(0), before)
            for name in os.listdir("/proc/self/task"):   # threads that outlive the run too
                try:
                    self.assertEqual(os.sched_getaffinity(int(name)), before)
                except OSError:
                    pass
        finally:
            sp.pin_threads = real
            os.sched_setaffinity(0, before)
        self.assertIn(f"# pin-inference: thread {seen[0][0]} on CPUs [{cpu}]", buf.getvalue())
        self.assertGreaterEqual(len(seen), 2)   # after the start and at every report
        for infer_tid, masks in seen:
            self.assertNotEqual(infer_tid, 0)
            self.assertEqual(masks[infer_tid], {cpu})
            others = [m for t, m in masks.items() if t != infer_tid]
            self.assertGreaterEqual(len(others), 4)   # main, trainer, 2 workers
            self.assertTrue(all(m == rest for m in others))
        self.assertGreaterEqual(rows[-1]["runs_done"], 16)
        self.assertGreater(rows[-1]["train_steps"], 0)
        for r in rows:
            self.assertEqual(r["pin_inference"]["cpus"], [cpu])
            self.assertEqual(r["pin_inference"]["other_cpus"], sorted(rest))
            self.assertGreaterEqual(r["pin_inference"]["other_threads"], 4)
        for bad in (str(max(before) + 1000), ",".join(str(c) for c in sorted(before))):
            with tempfile.TemporaryDirectory() as d, contextlib.redirect_stderr(io.StringIO()) as err:
                with self.assertRaises(SystemExit):
                    sp.main(args + ["--out-dir", d, "--pin-inference", bad])
            self.assertIn("--pin-inference", err.getvalue())
            self.assertEqual(os.sched_getaffinity(0), before)


if __name__ == "__main__":
    unittest.main()
