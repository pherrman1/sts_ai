"""tools/az_bench/selfplay_dashboard.py: the progress panel, the recent-window cut after a curriculum trim, the
forced-by-class tile, the enemy bias chart and the restart windows left out of settling (the progress panel also
checks tools/az_bench/selfplay.py's progress window against it). Fast, no games."""

import importlib.util
import os
import unittest

from selfplay_testlib import ROOT, load


class DashboardProgressTest(unittest.TestCase):
    def test_panel(self):
        spec = importlib.util.spec_from_file_location(
            "selfplay_dashboard", os.path.join(ROOT, "tools", "az_bench", "selfplay_dashboard.py"))
        dash = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(dash)
        e = dict.fromkeys(dash.PROGRESS_KEYS, 0)
        e.update(runs=100, ruby=40, emerald=10, sapphire=20, all_keys=5, campfires=200, recall_offered=150,
                 rest=120, smith=50, recall=30, elites=150, burning_elites=30, act4=5, heart=4, keyless_victories=20)
        base = {"time": "2026-11-17 18:00:00", "hours": 1, "positions_per_s": 1, "moves_per_s": 1, "runs_window": 100,
                "win_rate_window": 0, "mean_floor_window": 20, "wins_total": 0, "train_steps": 1, "samples_added": 1,
                "stalls": 0, "ascension": 0, "asc_runs_window": 100, "asc_win_rate_window": 0,
                "asc_mean_floor_window": 20, "asc_win_rate_rolling": 0, "asc_rolling_runs": 100}
        old = dict(base, runs_done=100)                                  # a row from before the counters
        rows = [old, dict(base, runs_done=200, progress_window={"0": e}),
                dict(base, runs_done=300, progress_window={"0": e})]
        self.assertEqual(dash.progress_sum(rows)[0]["runs"], 200)
        page = dash.page(rows, "t", "")
        self.assertIn("Keys, Recall, elites, Act 4", page)
        self.assertIn("<td>A0</td><td>200</td><td>40.0</td><td>10.0</td><td>20.0</td><td>5.0</td><td>20.0</td>", page)
        self.assertNotIn("Keys, Recall, elites", dash.page([old], "t", ""))
        self.assertNotIn("Forced key moves", page)
        fk = dict(rows[-1], force_keys={"active": True, "sapphire": 3, "ruby": 2, "emerald": 4, "route_masked": 5})
        page = dash.page(rows[:-1] + [fk], "t", "")
        self.assertIn("Forced key moves", page)
        self.assertIn("Sapphire 3 / Ruby 2 / Emerald 4; routes narrowed 5; on (until the first step-up)", page)
        self.assertNotIn("Relic sources and relics left behind", page)
        sp = load()
        eco = dict(rows[-1], economy_per_run={k: 1.0 for k in sp.ECONOMY_KEYS})
        page = dash.page(rows[:-1] + [eco], "t", "")
        self.assertIn("Relic sources and relics left behind (per run, from run 300)", page)
        self.assertIn("relics not picked up (left + chests not opened)", page)
        dec = dict(rows[-1], decisions={"hall_potion_fight_pct": 25.0, "boss_potions": 0.9, "end_energy_card_pct": 20.0,
                                        "hall_drink_q_gap": 0.003})
        page = dash.page(rows[:-1] + [dec], "t", "")
        self.assertIn("Potions and leftover energy (from run 300)", page)


class DashboardRecentTest(unittest.TestCase):
    def test_recent_cut_after_curriculum_trim(self):
        """The top charts cover the last RECENT_RUNS runs of the charted (curriculum) rows, also when A20 rows precede
        the curriculum: x values come from the trimmed rows."""
        spec = importlib.util.spec_from_file_location(
            "selfplay_dashboard", os.path.join(ROOT, "tools", "az_bench", "selfplay_dashboard.py"))
        dash = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(dash)
        rows = []
        for i in range(300):   # 100 A20 rows, then 200 curriculum rows at A1; 1,000 runs per row
            m, sec = divmod(i * 30, 60)
            h, m = divmod(m, 60)
            rows.append({"time": f"2026-11-19 {10 + h:02d}:{m:02d}:{sec:02d}", "runs_done": 1000 * (i + 1),
                         "samples_added": 1000 * (i + 1), "mean_floor_window": 40.0, "win_rate_window": 0.05,
                         "runs_window": 300, "positions_per_s": 140000, "train_steps": i,
                         "ascension": 20 if i < 100 else 1})
        page = dash.page(rows, "t", "")
        self.assertIn("Last 100,000 runs", page)
        self.assertIn("Full history", page)
        # top grid: x axis starts at 200,000 (last 100k of 300,000); full grid: at the first curriculum row, 101,000
        top, full = page.split("Full history", 1)
        # tick labels: top grid starts at 200000 (last 100k of 300k), full grid at the first curriculum row, 101000
        self.assertIn('class="tick">200000</text>', top)
        self.assertNotIn('class="tick">101000</text>', top)
        self.assertIn('class="tick">101000</text>', full)

    def test_forced_by_class_tile(self):
        spec = importlib.util.spec_from_file_location(
            "selfplay_dashboard", os.path.join(ROOT, "tools", "az_bench", "selfplay_dashboard.py"))
        dash = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(dash)
        row = {"time": "2026-11-19 23:00:00", "runs_done": 1000, "samples_added": 1000, "mean_floor_window": 40.0,
               "win_rate_window": 0.05, "runs_window": 300, "positions_per_s": 140000, "train_steps": 1,
               "ascension": 1, "forced_picks": 7, "explore_roots": 9, "ooc_roots": 90,
               "forced_by_class": [3, 0, 2, 0, 1, 1, 0, 0]}
        page = dash.page([row], "t", "")
        self.assertIn("Forced by class", page)
        self.assertIn("card 3 / relic 2 / event 1 / rest 1", page)
        self.assertNotIn("Forced by class", dash.page([dict(row, forced_by_class=None)], "t", ""))

    def test_enemy_bias_chart(self):
        spec = importlib.util.spec_from_file_location(
            "selfplay_dashboard", os.path.join(ROOT, "tools", "az_bench", "selfplay_dashboard.py"))
        dash = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(dash)
        row = {"time": "2026-11-21 21:00:00", "runs_done": 1000, "samples_added": 1000, "mean_floor_window": 40.0,
               "win_rate_window": 0.05, "runs_window": 300, "positions_per_s": 140000, "train_steps": 1,
               "ascension": 1}
        eb = {"abs_mean": 0.01, "enemy_to_node": [0.1, 0.0, -0.1], "node_to_enemy": [0.2, 0.0, 0.05]}
        rows = [dict(row, runs_done=1000 * (i + 1), enemy_bias=eb) for i in range(3)]
        self.assertIn("Enemy-map attention bias", dash.page(rows, "t", ""))
        rows = [dict(r, enemy_gate=[0.0, 0.01, 0.02, 0.0, 0.05]) for r in rows]
        self.assertIn("Encounter-token gates", dash.page(rows, "t", ""))
        self.assertNotIn("Enemy-map attention bias", dash.page([row], "t", ""))


class DashboardSettlingTest(unittest.TestCase):
    def test_restart_windows_left_out(self):
        spec = importlib.util.spec_from_file_location(
            "selfplay_dashboard", os.path.join(ROOT, "tools", "az_bench", "selfplay_dashboard.py"))
        dash = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(dash)
        rows, added = [], 0
        for i in range(60):   # two processes, one row per 30 s; the second starts at row 40
            if i == 40:
                added = 0
            added += 1000
            m, sec = divmod(i * 30, 60)
            rows.append({"time": f"2026-11-19 13:{m:02d}:{sec:02d}", "samples_added": added})
        mask = dash.settling(rows, minutes=15)
        # first row at 13:00:00 counts from 12:59:30: rows up to 13:14:00 settle (29 rows), then 13:14:30 is kept
        self.assertEqual(mask[:30], [True] * 29 + [False])
        self.assertFalse(any(mask[30:40]))
        self.assertTrue(all(mask[40:60]))   # 13:20 .. 13:29:30, all within 15 min of the restart
        self.assertEqual(dash.settling([{"time": "bad"}]), [False])
        self.assertEqual(dash.SETTLE_MINUTES, 5)
        # the mask only blanks the floor / win-rate curves: the death-floor histogram keeps settling rows
        base = {"positions_per_s": 1, "moves_per_s": 1, "runs_window": 10, "win_rate_window": 0.5,
                "mean_floor_window": 30, "wins_total": 0, "train_steps": 1, "stalls": 0, "runs_done": 10}
        page = dash.page([dict(base, time="2026-11-19 13:00:00", samples_added=1, death_floors_window={"7": 3})],
                         "t", "")
        self.assertIn("restart (1)", page)
        self.assertIn('height="192.0"', page)   # the death-floor bar of the settling row (full height)
        self.assertIn("<h2>Mean final floor per window</h2><p class=\"empty\">No data yet.", page)


if __name__ == "__main__":
    unittest.main()
