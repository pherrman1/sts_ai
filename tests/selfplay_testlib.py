"""Shared helpers of the self-play test modules (tests/test_selfplay*.py, tests/test_az_run_driver_py.py): the
az_bench_native module search, tools/az_bench/selfplay.py loaded by path, a take_samples-shaped chunk, and the run
progress counter invariants. Not a test module."""

import glob
import importlib.util
import os
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODULES = sorted(glob.glob(os.path.join(ROOT, "build", "*", "az_bench_native*.so")),
                 key=lambda p: ("debug" in p, p))   # an optimized module first: self-play on a Debug module is far slower

try:
    import torch
    HAVE_TORCH = True
except ImportError:
    torch = None
    HAVE_TORCH = False


def native():
    sys.path.insert(0, os.path.dirname(MODULES[0]))
    import az_bench_native
    return az_bench_native


def load():
    spec = importlib.util.spec_from_file_location("selfplay", os.path.join(ROOT, "tools", "az_bench", "selfplay.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def chunk(rng, S, first_id=0):
    """A take_samples-shaped chunk: sample i has 2..20 tokens and 2..9 actions; ids encode (sample, position)."""
    nt = rng.integers(2, 21, S)
    na = rng.integers(2, 10, S)
    tok_off = np.concatenate([[0], np.cumsum(nt)]).astype(np.int64)
    act_off = np.concatenate([[0], np.cumsum(na)]).astype(np.int64)
    T, A = int(tok_off[-1]), int(act_off[-1])
    sid = np.repeat(np.arange(S) + first_id, nt)
    pos = np.arange(T) - np.repeat(tok_off[:-1], nt)
    ids = np.stack([sid % 30000, pos, sid // 30000, np.ones(T, int)], 1).astype(np.int16)
    pol = rng.random(A).astype(np.float32)
    has = (rng.random(S) < 0.5).astype(np.uint8)
    return {"tok_off": tok_off, "act_off": act_off, "tok_type": rng.integers(0, 9, T).astype(np.int8), "ids": ids,
            "f": rng.normal(0, 1, (T, 64)).astype(np.float16), "a_type": rng.integers(0, 16, A).astype(np.int16),
            "a_src": np.minimum(rng.integers(-1, 2, A), np.repeat(nt, na) - 1).astype(np.int16),
            "a_tgt": np.full(A, -1, np.int16), "a_f": rng.normal(0, 1, (A, 8)).astype(np.float16),
            "policy": pol * np.repeat(has, na), "search_value": rng.random(S).astype(np.float32),
            "outcome": rng.integers(0, 57, S).astype(np.int16), "hp_end": rng.integers(0, 90, S).astype(np.int16),
            "max_hp": np.full(S, 80, np.int16), "floor": rng.integers(0, 56, S).astype(np.int16),
            "combat": rng.integers(0, 2, S).astype(np.uint8), "has_policy": has,
            "run": np.arange(S, dtype=np.uint64)}


def check_progress(tc, e):
    """Invariants of one ascension's run progress counters (driver progress_asc / selfplay progress_window)."""
    n = e["runs"]
    for k in ("ruby", "emerald", "sapphire", "act4", "heart", "keyless_victories"):
        tc.assertLessEqual(0, e[k], k)
        tc.assertLessEqual(e[k], n, k)
    tc.assertLessEqual(e["all_keys"], min(e["ruby"], e["emerald"], e["sapphire"]))
    tc.assertEqual(e["campfires"], e["rest"] + e["smith"] + e["recall"] + e["other_campfire"])
    tc.assertLessEqual(e["recall"], e["recall_offered"])
    tc.assertLessEqual(e["recall_offered"], e["campfires"])
    tc.assertLessEqual(e["recall"], e["ruby"])          # Recall gives the Ruby key (one per run at most)
    tc.assertLessEqual(e["burning_elites"], e["elites"])
    tc.assertLessEqual(e["emerald"], e["burning_elites"])
    tc.assertLessEqual(e["heart"], e["act4"])
    tc.assertLessEqual(e["act4"], e["all_keys"])        # Act 4 needs all three keys
    tc.assertLessEqual(e["keyless_victories"] + e["act4"], n)
    if "relics_sum" in e:   # every run ends with its starter relic and a non-empty deck
        tc.assertGreaterEqual(e["relics_sum"], n)
        tc.assertGreaterEqual(e["deck_size_sum"], n)
    if "chests" in e:   # economy counters (2026-11-19)
        tc.assertLessEqual(e["chests_skipped"], e["chests"])
        tc.assertGreater(e["gold_gained"], 0)   # reward gold
        for k in ("gold_lost", "relics_taken_elite", "relics_taken_chest", "relics_taken_other", "relics_left_elite",
                  "relics_left_other", "sapphire_relic_forfeits", "shops", "shop_cards", "shop_relics", "shop_potions", "shop_removes",
                  "boss_relic_skips"):
            tc.assertGreaterEqual(e[k], 0)
