"""End-to-end runs of tools/az_bench/selfplay.py exercising search options (search / candidate / Amber search
flags, value and HP EMA search, root targets, eval cache, merge cards, savescum, compact samples, soft policy and
exploration, forced potions / OOC canon reports). Real self-play (selfplay.main on CPU with a built az_bench_native
module): slow. Skipped when torch or the module is missing."""

import glob
import json
import os
import sys
import tempfile
import unittest

import numpy as np

from selfplay_testlib import HAVE_TORCH, MODULES, load, torch


@unittest.skipUnless(HAVE_TORCH and MODULES, "torch or the az_bench_native module (cmake target) missing")
class SelfplaySmoke(unittest.TestCase):
    def test_soft_policy_and_explore_amber_run(self):
        """--w-soft-policy trains the soft head in a real run (loss logged, head in the checkpoint; the inference copy
        and the EMA / eval calls take the 4 usual outputs); --explore-amber explores and forces picks in the same run;
        the removed --explore-c (2026-11-30) is refused."""
        sp = load()
        common = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                  "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                  "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                  "--report", "1", "--sync-steps", "2", "--max-runs", "16"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(common + ["--out-dir", d, "--seed-base", "900", "--w-soft-policy", "8",
                                               "--value-ema-halflife", "20", "--explore-amber",
                                               "--pick-target", "0.2"]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreater(rows[-1]["train_steps"], 0)
            self.assertTrue(any(r["loss"] and r["loss"].get("soft_policy", 0) > 0 for r in rows))
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            self.assertIn("pol_soft.2.weight", torch.load(ck)["net"])
            self.assertGreater(rows[-1]["explore_roots"], 0)
            self.assertGreater(rows[-1]["forced_picks"], 0)
            # per-class counters (2026-11-19) partition the forced picks
            self.assertEqual(len(rows[-1]["forced_by_class"]), 8)
            self.assertEqual(sum(rows[-1]["forced_by_class"]), rows[-1]["forced_picks"])
            ex = rows[-1]["explore_amber"]
            self.assertGreater(ex["attempts"], 0)
            self.assertEqual(ex["natural_unplayed"], 0)   # only items the search played count as natural
            # c = 0 needs natural >= need while the item counts as under target: only a cross-thread read race
            self.assertLessEqual(ex["c_zero"], max(1, ex["attempts"] // 20))
        with tempfile.TemporaryDirectory() as d, self.assertRaises(SystemExit):
            sp.main(common + ["--out-dir", d, "--seed-base", "950", "--explore-amber", "--explore-c", "0.5"])
        # --explore-clean-keys (2026-11-21) reaches the driver: the run explores, and without an exploration rule
        # the driver refuses it.
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(common + ["--out-dir", d, "--seed-base", "960", "--explore-amber",
                                               "--explore-clean-keys", "--pick-target", "0.2"]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreater(rows[-1]["forced_picks"], 0)
            # --explore-resume (2026-11-21): the checkpoint holds the pick-rate state; a resumed run continues its
            # finished-run count, and a state of the other item rule is refused.
            import struct
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            blob = torch.load(ck)["explore_state"]
            self.assertEqual(blob[:8], b"STSEXPL1")
            clean, runs0 = struct.unpack_from("<iq", blob, 8)
            self.assertEqual(clean, 1)
            self.assertGreaterEqual(runs0, 16)
            more = [a if a != "16" else "32" for a in common]
            self.assertEqual(sp.main(more + ["--out-dir", d, "--seed-base", "960", "--resume", ck, "--explore-amber", "--explore-clean-keys",
                                             "--pick-target", "0.2", "--explore-resume"]), 0)
            ck2 = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            self.assertNotEqual(ck2, ck)
            runs1 = struct.unpack_from("<iq", torch.load(ck2)["explore_state"], 8)[1]
            self.assertGreater(runs1, runs0)   # base of the loaded state + this process's runs
            with self.assertRaises(Exception):
                sp.main(more + ["--out-dir", d, "--seed-base", "960", "--resume", ck, "--explore-amber", "--pick-target", "0.2",
                                "--explore-resume"])
        with tempfile.TemporaryDirectory() as d, self.assertRaises(Exception):
            sp.main(common + ["--out-dir", d, "--seed-base", "970", "--explore-clean-keys"])

    def test_search_flags(self):
        """--no-fast-noise / --q-rescale / --c-scale reach the driver; the OOC search diagnostics are logged."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "700", "--max-runs", "8",
                "--no-fast-noise", "--q-rescale", "--c-scale", "0.1"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            self.assertEqual(len(last["ooc_searched"]), 2)
            self.assertGreater(sum(last["ooc_searched"]), 0)
            self.assertTrue(all(0 <= b <= a for a, b in zip(last["ooc_searched"], last["ooc_not_best_q"])))
            self.assertTrue(all(0 <= x <= 1 for x in last["ooc_q_spread_mean"]))
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            a = torch.load(ck)["args"]
            self.assertTrue(a["no_fast_noise"] and a["q_rescale"])
            self.assertEqual(a["c_scale"], 0.1)

    def test_force_potions_ooc_canon_reports(self):
        """--force-potions / --ooc-canon reach the driver and survive several metrics reports (2026-11-20: the
        ooc_canon row once overwrote the outcome counts, so the second report crashed)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "720", "--max-runs", "24",
                "--sim-help", "--force-rewards", "--force-potions", "--ooc-canon"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            rows = [r for r in rows if "ooc_canon" in r]
            self.assertGreaterEqual(len(rows), 2)
            last = rows[-1]
            self.assertGreater(last["forced_potions"], 0)
            self.assertGreater(last["ooc_canon"]["screens"], 0)
            self.assertGreaterEqual(last["ooc_canon"]["removed"], last["ooc_canon"]["screens"])

    def test_candidate_flags(self):
        """--full-candidates / --fast-candidates reach RunDriver (defaults 16 / 4 when not given)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "1", "--games", "2",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "710", "--max-runs", "2"]
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        import az_bench_native
        real, seen = az_bench_native.RunDriver, []

        def spy(*a, **kw):
            seen.append(kw)
            return real(*a, **kw)
        az_bench_native.RunDriver = spy
        try:
            for extra, want in (([], (16, 4)), (["--full-candidates", "8", "--fast-candidates", "2"], (8, 2))):
                seen.clear()
                with tempfile.TemporaryDirectory() as d:
                    self.assertEqual(sp.main(args + extra + ["--out-dir", d]), 0)
                self.assertEqual((seen[0]["full_candidates"], seen[0]["fast_candidates"]), want)
        finally:
            az_bench_native.RunDriver = real

    def test_amber_search_flags(self):
        """--chance-on-reveal / --cross-combat / --sim-help / --max-pending 0 reach the driver, play and train; the
        driver's counters show each rule acting (deterministic and chance OOC edges, fights inside the search,
        reward gold taken automatically)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1700", "--max-runs", "8", "--test-max-hp", "900",
                "--chance-on-reveal", "--cross-combat", "--sim-help", "--max-pending", "0"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            self.assertGreaterEqual(last["runs_done"], 8)
            self.assertGreater(last["train_steps"], 0)
            det, chance = last["ooc_edges_det_chance"]
            self.assertGreater(det, 0)
            self.assertGreater(chance, 0)
            self.assertGreater(last["tree_fight_starts"], 0)
            self.assertGreater(last["tree_fight_exits"], 0)
            self.assertGreater(last["auto_gold"], 0)
            a = torch.load(sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1])["args"]
            self.assertTrue(a["chance_on_reveal"] and a["cross_combat"] and a["sim_help"])
            self.assertEqual(a["max_pending"], 0)

    def test_compact_samples_run(self):
        """--compact-samples with --max-pending 0: the driver hands out compact chunks (indices inside their run
        dictionaries, a dictionary shared by many samples), the run plays, trains and reports the window's memory."""
        sp = load()
        import importlib
        sys.path.insert(0, os.path.dirname(MODULES[0]))
        nat = importlib.import_module("az_bench_native")
        drv = nat.RunDriver(workers=1, games=2, seed_base=1950, max_runs=2, ascension=20, full_sims=8, fast_sims=4,
                            full_candidates=4, fast_candidates=2, max_pending=0, sim_help=True,
                            compact_samples=True)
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
                drv.submit(ticket, rng.normal(0, 1, (rows, Ap)).astype(np.float32), rng.random(rows).astype(np.float32),
                           np.full(rows, 40, np.float32))
                c = drv.take_samples()
                if c is not None:
                    chunks.append(c)
        finally:
            drv.stop()
        c = drv.take_samples()
        if c is not None:
            chunks.append(c)
        self.assertTrue(chunks)
        for c in chunks:
            self.assertIn("tok_idx", c)
            nt = np.diff(c["tok_off"])
            src = np.repeat(c["tok_base"], nt) + c["tok_idx"].astype(np.int64)
            self.assertTrue((src < len(c["tok_type"])).all())
            self.assertLess(len(c["tok_type"]), int(nt.sum()))   # tokens shared across a run's samples
            self.assertEqual(len(c["ids"]), len(c["tok_type"]))
            e = sp.Replay.expand_chunk(c)
            self.assertEqual(len(e["tok_type"]), int(nt.sum()))
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1960", "--max-runs", "8", "--test-max-hp", "900",
                "--sim-help", "--max-pending", "0", "--compact-samples"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            self.assertGreaterEqual(last["runs_done"], 8)
            self.assertGreater(last["train_steps"], 0)
            self.assertGreater(last["replay"], 0)
            self.assertLess(last["replay_gb"], sp.Replay(5000, hp_floors=0).nbytes() / 2 ** 30)
            self.assertGreater(last["replay_dict_used"], 0)
        # With Amber's target compression (EMA targets 8-bit, per-floor HP once per run) and a smaller ring layout.
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d, "--seed-base", "1970", "--utility", "amber",
                                             "--value-ema-halflife", "20", "--value-ema-search", "--compress-targets",
                                             "--replay-tokens-per-sample", "40", "--replay-actions-per-sample", "8"]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            self.assertGreater(last["train_steps"], 0)
            self.assertGreater(last["replay_soft_bytes_mean"], 0)
            self.assertLess(last["replay_soft_bytes_mean"], 57)
            self.assertIn("outcome_ema", last["loss"])
            rr = last["replay_rings"]
            self.assertTrue(0 < rr["tok_mean"] <= rr["tok_max"] and 0 < rr["act_mean"] <= rr["act_max"])   # max may
            # exceed the per-sample ring share (the rings are shared; the mean decides)
            self.assertTrue(0 < rr["tok_ring_fill"] <= 1 and 0 < rr["act_ring_fill"] <= 1)

    def test_savescum(self):
        """--savescum reaches the driver: runs play it and every checked search child equals the real next state; a
        file SAVESCUM_OFF turns it off for new runs and is recorded, so a resume stays off."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1800", "--max-runs", "8",
                "--chance-on-reveal", "--cross-combat", "--sim-help", "--savescum"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            ss = last["savescum"]
            self.assertTrue(ss["active"])
            self.assertGreaterEqual(ss["runs"], 8)
            self.assertGreater(ss["checks"], 0)
            self.assertEqual(ss["mismatches"], 0)
            self.assertEqual(last["ooc_edges_det_chance"], [0, 0])   # nothing tested or resampled
            ck = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            self.assertFalse(torch.load(ck)["counters"].get("savescum_off", False))
            # SAVESCUM_OFF before the resume: off from the first report, kept in the counters.
            open(os.path.join(d, "SAVESCUM_OFF"), "w").close()
            self.assertEqual(sp.main(args[:-5] + ["12", "--chance-on-reveal", "--cross-combat", "--sim-help",
                                                  "--savescum", "--out-dir", d, "--resume", ck]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            self.assertFalse(last["savescum"]["active"])
            self.assertEqual(last["savescum"]["runs"], 0)   # the file was there at start: no run played savescum
            ck2 = sorted(glob.glob(os.path.join(d, "ckpt_*.pt")), key=os.path.getmtime)[-1]
            self.assertTrue(torch.load(ck2)["counters"]["savescum_off"])
            # A resume from that checkpoint starts with savescum off.
            os.remove(os.path.join(d, "SAVESCUM_OFF"))
            self.assertEqual(sp.main(args[:-5] + ["14", "--chance-on-reveal", "--cross-combat", "--sim-help",
                                                  "--savescum", "--out-dir", d, "--resume", ck2]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                last = [json.loads(l) for l in f][-1]
            self.assertFalse(last["savescum"]["active"])
            self.assertEqual(last["savescum"]["runs"], 0)

    def test_value_ema_run(self):
        """--value-ema-halflife trains on EMA targets; take_samples in 1-sample chunks never splits a run."""
        sp = load()
        sp.TAKE_CHUNK = 1
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "700", "--max-runs", "16",
                "--value-ema-halflife", "8"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            last = rows[-1]
            self.assertGreater(last["train_steps"], 0)
            self.assertEqual(last["value_ema"]["labelled"], last["samples_added"])
            self.assertGreater(last["value_ema"]["real_weight_mean"], 0)
            self.assertLess(last["value_ema"]["real_weight_mean"], 1)
            self.assertTrue(any(r["loss"] and "outcome_ema" in r["loss"] for r in rows))

    def test_value_ema_search_run(self):
        """--value-ema-search: the driver hands out search-backed distributions and EMA targets; the replay trains
        on them (no net forward for D_t)."""
        sp = load()
        sp.TAKE_CHUNK = 1
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "750", "--max-runs", "16",
                "--value-ema-halflife", "8", "--value-ema-search", "--eval-cache", "--merge-cards", "--packed-h2d",
                "--utility", "amber"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            last = rows[-1]
            self.assertGreater(last["train_steps"], 0)
            self.assertTrue(last["value_ema"]["search"])
            self.assertEqual(last["value_ema"]["moves"], "full")
            self.assertEqual(last["value_ema"]["labelled"], last["samples_added"])
            self.assertGreater(last["value_ema"]["real_weight_mean"], 0)
            self.assertLess(last["value_ema"]["real_weight_mean"], 1)
            self.assertTrue(any(r["loss"] and "outcome_ema" in r["loss"] for r in rows))
        with self.assertRaises(SystemExit):   # needs a half-life
            sp.main(args[:args.index("--value-ema-halflife")] + ["--value-ema-search", "--out-dir", "/nonexistent"])

    def test_hp_ema_search_run(self):
        """--hp-ema-search: the driver hands out floor HP and per-floor HP search targets with every sample, the
        replay keeps them (plain and compressed window) and the HP heads train on them ("hp_ema", "hp_floor_ema");
        the flag needs --value-ema-search and Amber's search rules."""
        sp = load()
        sp.TAKE_CHUNK = 1
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--max-runs", "16", "--eval-cache", "--merge-cards",
                "--packed-h2d", "--utility", "amber", "--chance-on-reveal", "--cross-combat", "--sim-help",
                "--value-ema-halflife", "8", "--value-ema-search", "--hp-ema-search"]
        for extra in (["--seed-base", "760"],
                      ["--seed-base", "770", "--compact-samples", "--compress-targets", "--max-pending", "0"]):
            with self.subTest(extra=extra), tempfile.TemporaryDirectory() as d:
                self.assertEqual(sp.main(args + extra + ["--out-dir", d]), 0)
                with open(os.path.join(d, "metrics.jsonl")) as f:
                    rows = [json.loads(l) for l in f]
                last = rows[-1]
                self.assertGreater(last["train_steps"], 0)
                self.assertTrue(last["value_ema"]["hp"])
                self.assertEqual(last["value_ema"]["labelled"], last["samples_added"])
                losses = [r["loss"] for r in rows if r["loss"]]
                self.assertTrue(losses)
                for k in ("hp", "hp_ema", "hp_floor", "hp_floor_ema", "outcome_ema"):
                    self.assertTrue(all(k in l and np.isfinite(l[k]) for l in losses), k)
                if "--compress-targets" in extra:   # outcome and floor HP bytes together
                    self.assertGreater(last["replay_soft_bytes_mean"], 2)
                self.assertEqual(last["infer_nonfinite_rows"], 0)
                self.assertEqual(last["ema_bad_targets"], 0)
        with self.assertRaises(SystemExit):   # needs --value-ema-search
            sp.main([a for a in args if a != "--value-ema-search"] + ["--seed-base", "1", "--out-dir", "/nonexistent"])
        with self.assertRaises(SystemExit):   # needs Amber's search rules
            sp.main([a for a in args if a not in ("--chance-on-reveal", "--cross-combat", "--sim-help")]
                    + ["--seed-base", "1", "--out-dir", "/nonexistent"])

    def test_root_target_run(self):
        """--root-target policy / pick: a run with HP search targets trains on finite targets and logs the reading;
        the flag needs --value-ema-search."""
        sp = load()
        sp.TAKE_CHUNK = 1
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--max-runs", "16", "--eval-cache", "--merge-cards",
                "--packed-h2d", "--utility", "amber", "--chance-on-reveal", "--cross-combat", "--sim-help",
                "--value-ema-halflife", "8", "--value-ema-search", "--hp-ema-search", "--parallel-nodes", "4"]
        for mode, seed in (("policy", "780"), ("pick", "790")):
            with self.subTest(mode=mode), tempfile.TemporaryDirectory() as d:
                self.assertEqual(sp.main(args + ["--root-target", mode, "--seed-base", seed, "--out-dir", d]), 0)
                with open(os.path.join(d, "metrics.jsonl")) as f:
                    rows = [json.loads(l) for l in f]
                last = rows[-1]
                self.assertGreater(last["train_steps"], 0)
                self.assertEqual(last["value_ema"]["root_target"], mode)
                losses = [r["loss"] for r in rows if r["loss"]]
                for k in ("outcome_ema", "hp_ema", "hp_floor_ema"):
                    self.assertTrue(all(k in l and np.isfinite(l[k]) for l in losses), k)
                self.assertEqual(last["ema_bad_targets"], 0)
        with self.assertRaises(SystemExit):   # needs --value-ema-search
            sp.main([a for a in args if a not in ("--value-ema-search", "--hp-ema-search")]
                    + ["--root-target", "pick", "--seed-base", "1", "--out-dir", "/nonexistent"])

    def test_eval_cache_run(self):
        """--eval-cache plays and trains as usual and answers some leaves from the cache (exactness: ctest
        az_eval_cache)."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "1000000", "--seed-base", "1300", "--max-runs", "16", "--eval-cache"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreaterEqual(rows[-1]["runs_done"], 16)
            self.assertGreater(rows[-1]["train_steps"], 0)
            self.assertGreater(sum(r["cache_hits_per_s"] for r in rows), 0)

    def test_merge_cards_run(self):
        """--merge-cards (card stacks in the net input; property test: ctest az_merge_cards) plays and trains."""
        sp = load()
        args = ["--module-dir", os.path.dirname(MODULES[0]), "--device", "cpu", "--workers", "2", "--games", "4",
                "--full-sims", "8", "--fast-sims", "4", "--batch", "32", "--row-buckets", "32", "--pack-step", "32",
                "--pack-threads", "1", "--min-replay", "50", "--train-batch", "32", "--window", "5000",
                "--report", "1", "--sync-steps", "2", "--seed-base", "1600", "--max-runs", "16", "--merge-cards"]
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(sp.main(args + ["--out-dir", d]), 0)
            with open(os.path.join(d, "metrics.jsonl")) as f:
                rows = [json.loads(l) for l in f]
            self.assertGreaterEqual(rows[-1]["runs_done"], 16)
            self.assertGreater(rows[-1]["train_steps"], 0)
            self.assertEqual(rows[-1]["invalid_actions"], 0)


if __name__ == "__main__":
    unittest.main()
