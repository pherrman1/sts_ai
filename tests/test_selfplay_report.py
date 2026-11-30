"""Reporting and system helpers of tools/az_bench/selfplay.py: the per-ascension progress window, malloc_trim /
RSS, and the inference CPU pinning choice. Fast, no games."""

import os
import sys
import unittest

from selfplay_testlib import HAVE_TORCH, load


@unittest.skipUnless(HAVE_TORCH, "torch missing")
class ProgressWindowTest(unittest.TestCase):
    def test_deltas_per_ascension(self):
        sp = load()
        z = [0] * 21
        a = {"runs_done_asc": z[:], "progress_asc": {"ruby": z[:], "recall": z[:]}}
        b = {"runs_done_asc": z[:], "progress_asc": {"ruby": z[:], "recall": z[:]}}
        a["runs_done_asc"][0] = 10; a["progress_asc"]["ruby"][0] = 3
        b["runs_done_asc"][0] = 15; b["progress_asc"]["ruby"][0] = 5; b["progress_asc"]["recall"][0] = 2
        b["runs_done_asc"][1] = 4; b["progress_asc"]["ruby"][1] = 1
        self.assertEqual(sp.progress_window(b, a), {"0": {"runs": 5, "ruby": 2, "recall": 2},
                                                    "1": {"runs": 4, "ruby": 1, "recall": 0}})
        self.assertEqual(sp.progress_window(a, a), {})

    def test_per_run_means(self):
        sp = load()
        pw = {"0": {"runs": 3, "relics_sum": 9, "deck_size_sum": 60}, "1": {"runs": 1, "relics_sum": 7, "deck_size_sum": 20}}
        self.assertEqual(sp.per_run_means(pw), (4.0, 20.0))
        self.assertEqual(sp.per_run_means({}), (None, None))
        self.assertEqual(sp.per_run_means({"0": {"runs": 2, "ruby": 1}}), (None, None))   # driver without the counters

    def test_economy_per_run(self):
        sp = load()
        e0 = {k: 2 for k in sp.ECONOMY_KEYS}; e0["runs"] = 1
        e1 = {k: 4 for k in sp.ECONOMY_KEYS}; e1["runs"] = 2
        self.assertEqual(sp.economy_per_run({"0": e0, "1": e1}), {k: 2.0 for k in sp.ECONOMY_KEYS})
        self.assertIsNone(sp.economy_per_run({}))
        self.assertIsNone(sp.economy_per_run({"0": {"runs": 2, "ruby": 1}}))   # driver without the counters

    def test_decisions_window(self):
        sp = load()
        e0 = {k: 0 for k in sp.DECISION_KEYS}; e0["runs"] = 1
        e0.update(act1_hall_fights=8, act1_hall_potion_fights=2, act1_boss_fights=1, act1_boss_potions=2, hall_drinks=2,
                  hall_drink_q_gap_micro=6000, hall_drink_q_ties=1, end_turns=10, end_turns_all=20, end_turns_energy=10, end_turns_energy_card=4,
                  end_turns_energy_card_best_q=3)
        e1 = {k: 0 for k in sp.DECISION_KEYS}; e1["runs"] = 1; e1.update(act1_hall_fights=2, act1_boss_fights=1)
        d = sp.decisions_window({"0": e0, "1": e1})
        self.assertEqual(d["hall_potion_fight_pct"], 20.0)
        self.assertEqual(d["boss_potions"], 1.0)
        self.assertEqual(d["hall_drink_q_gap"], 0.003)
        self.assertEqual(d["hall_drink_tie_pct"], 50.0)
        self.assertEqual(d["end_energy_card_pct"], 20.0)
        self.assertEqual(d["end_energy_card_of_searched_pct"], 40.0)
        self.assertEqual(d["end_energy_card_of_energy_pct"], 40.0)
        self.assertEqual(d["end_energy_card_best_q_pct"], 75.0)
        self.assertIsNone(sp.decisions_window({}))
        self.assertIsNone(sp.decisions_window({"0": {"runs": 2, "ruby": 1}}))   # driver without the counters


class MallocTrimTest(unittest.TestCase):
    def test_trim_and_rss(self):
        sp = load()
        if not sys.platform.startswith("linux"):
            self.skipTest("glibc only")
        self.assertTrue(sp.malloc_trim())
        self.assertGreater(sp.rss_gb(), 0)


class PinInferenceTest(unittest.TestCase):
    def test_cpu_list(self):
        sp = load()
        self.assertEqual(sp.parse_cpu_list("5,11"), {5, 11})
        self.assertEqual(sp.parse_cpu_list("0-2, 6\n"), {0, 1, 2, 6})
        self.assertEqual(sp.parse_cpu_list(""), set())

    def test_choice_and_refusals(self):
        sp = load()
        allowed = set(range(12))
        self.assertEqual(sp.pin_inference_cpus("5,11", allowed), {5, 11})
        with self.assertRaisesRegex(ValueError, "not in this process"):
            sp.pin_inference_cpus("5,12", allowed)
        with self.assertRaisesRegex(ValueError, "no CPU left"):
            sp.pin_inference_cpus("0-11", allowed)
        with self.assertRaisesRegex(ValueError, "no CPU given"):
            sp.pin_inference_cpus(",", allowed)
        with self.assertRaises(ValueError):
            sp.pin_inference_cpus("five", allowed)

    def test_auto_is_the_top_cpus_core(self):
        """auto = the SMT siblings of the highest allowed CPU, as far as they are allowed."""
        sp = load()
        if not hasattr(os, "sched_getaffinity"):
            self.skipTest("Linux only")
        allowed = os.sched_getaffinity(0)
        if len(allowed) < 2:
            self.skipTest("one CPU")
        top = max(allowed)
        want = {top}
        path = f"/sys/devices/system/cpu/cpu{top}/topology/thread_siblings_list"
        if os.path.exists(path):
            with open(path) as fh:
                want = sp.parse_cpu_list(fh.read()) & allowed
        if not allowed - want:
            self.skipTest("one core")
        got = sp.pin_inference_cpus("auto", allowed)
        self.assertEqual(got, want)
        self.assertIn(top, got)


if __name__ == "__main__":
    unittest.main()
