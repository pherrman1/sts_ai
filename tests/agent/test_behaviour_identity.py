"""Canonicalisation and comparison logic of tools/agent/behaviour_identity.py (no builds, no games)."""

from __future__ import annotations

import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


ROOT = Path(__file__).resolve().parents[2]


def load_module():
    spec = importlib.util.spec_from_file_location(
        "behaviour_identity", ROOT / "tools" / "agent" / "behaviour_identity.py"
    )
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


bi = load_module()


class CanonicalTests(unittest.TestCase):
    def test_json_lines_sorted_and_timing_keys_dropped(self):
        a = '{"b": 1, "a": {"y": 2, "x": 1}, "advisory": {"seconds": 1.5}}\nplain text  \n\n'
        b = '{"a": {"x": 1, "y": 2}, "advisory": {"seconds": 9.0}, "b": 1}\nplain text\n'
        self.assertEqual(bi.canonical_json_lines(a, ("advisory",)), bi.canonical_json_lines(b, ("advisory",)))
        self.assertEqual(bi.canonical_json_lines(a, ("advisory",))[0], '{"a":{"x":1,"y":2},"b":1}')

    def test_json_lines_keep_every_other_difference(self):
        a = bi.canonical_json_lines('{"digest": "00ff"}', ("advisory",))
        b = bi.canonical_json_lines('{"digest": "00fe"}', ("advisory",))
        self.assertNotEqual(a, b)

    def test_a1_drops_only_the_version_per_batch_race(self):
        line = ('{"no_cache": {"digest": "aa"}, "cache_version_per_batch": {"evals": 501, "hits": 1}}')
        other = ('{"no_cache": {"digest": "aa"}, "cache_version_per_batch": {"evals": 615, "hits": 0}}')
        self.assertEqual(bi.canonical_json_lines(line, bi.A1_TIMING_KEYS),
                         bi.canonical_json_lines(other, bi.A1_TIMING_KEYS))
        err = "FAIL: a cached result was used after the weights version changed\nFAIL: runs differ with the cache\n"
        self.assertEqual(bi.canonical_stderr(err, bi.A1_TIMING_STDERR), ["FAIL: runs differ with the cache"])

    def test_parse_add_tests_reads_multiline_entries_of_one_target(self):
        cmake = (
            "add_test(NAME az_eval_cache COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast)\n"
            "add_test(NAME az_leaf_rollout COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast\n"
            "         --utility amber --amber-search --leaf-rollout 0.5)\n"
            "add_test(NAME az_run_driver_smoke COMMAND $<TARGET_FILE:az-run-driver> --workers 2)\n"
        )
        tests = bi.parse_add_tests(cmake, "az-eval-cache-test")
        self.assertEqual(sorted(tests), ["az_eval_cache", "az_leaf_rollout"])
        self.assertEqual(tests["az_leaf_rollout"][-3:], ["--amber-search", "--leaf-rollout", "0.5"])

    def test_cmake_lists_name_all_eval_cache_tests(self):
        files = [ROOT / "CMakeLists.txt", *sorted((ROOT / "cmake").glob("*.cmake"))]
        tests = bi.parse_add_tests("\n".join(f.read_text(encoding="utf-8") for f in files), "az-eval-cache-test")
        self.assertGreaterEqual(len(tests), 21)

    def test_bestbench_rows_align_by_seed_without_sec(self):
        h = bi.BESTBENCH_HEADER
        a = f"{h}\n995001,0,6,1,0,80,1,1,3,12.5\n995000,1,57,4,40,80,0,0,0,99.1\n"
        b = f"{h}\n995000,1,57,4,40,80,0,0,0,3.2\n995001,0,6,1,0,80,1,1,3,1.0\n"
        self.assertEqual(bi.canonical_bestbench_csv(a), bi.canonical_bestbench_csv(b))
        c = f"{h}\n995000,1,57,4,41,80,0,0,0,3.2\n995001,0,6,1,0,80,1,1,3,1.0\n"
        self.assertNotEqual(bi.canonical_bestbench_csv(a), bi.canonical_bestbench_csv(c))
        with self.assertRaises(bi.IdentityError):
            bi.canonical_bestbench_csv("a,b\n1,2\n")

    def test_bestbench_meta_drops_argv_timestamp_and_sha(self):
        a = json.dumps({"argv": ["/x/one_combat"], "timestamp": "t1", "executableGitSha": "aa", "asc": 20})
        b = json.dumps({"argv": ["/y/one_combat"], "timestamp": "t2", "executableGitSha": "bb", "asc": 20})
        self.assertEqual(bi.canonical_bestbench_meta(a), bi.canonical_bestbench_meta(b))
        c = json.dumps({"argv": [], "timestamp": "t2", "asc": 0})
        self.assertNotEqual(bi.canonical_bestbench_meta(a), bi.canonical_bestbench_meta(c))


class CompareTests(unittest.TestCase):
    def test_identical_mismatch_skip_and_one_sided_entries(self):
        base = {"x": {"lines": ["1", "2"]}, "y": {"lines": ["a"]}, "z": {"skipped": "no torch"},
                "only": {"lines": []}}
        head = {"x": {"lines": ["1", "2"]}, "y": {"lines": ["b"]}, "z": {"skipped": "no torch"}}
        r = bi.compare(base, head)
        self.assertEqual(r["status"], "MISMATCH")
        self.assertEqual(r["entries"]["x"]["status"], "IDENTICAL")
        self.assertEqual(r["entries"]["y"]["first_difference"], {"line": 0, "base": "a", "head": "b"})
        self.assertEqual(r["entries"]["z"]["status"], "SKIPPED")
        self.assertEqual(r["entries"]["only"]["status"], "ONLY_IN_BASE")

    def test_all_skipped_is_skipped_not_identical(self):
        r = bi.compare({"z": {"skipped": "fixture"}}, {"z": {"skipped": "fixture"}})
        self.assertEqual(r["status"], "SKIPPED")

    def test_length_difference_is_reported(self):
        self.assertEqual(bi.first_difference(["a"], ["a", "b"]), {"line": 1, "base_lines": 1, "head_lines": 2})


class ReuseTests(unittest.TestCase):
    def test_artifacts_reused_only_from_identical_build_inputs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name, key in (("aaaaaaaaaaaa", "k1"), ("bbbbbbbbbbbb", "k2")):
                d = root / "build" / "baselines" / name
                d.mkdir(parents=True)
                (d / "BUILD_INPUTS").write_text(key + "\n", encoding="utf-8")
                (d / "az-identity").write_text(name, encoding="utf-8")
            with mock.patch.object(bi, "ROOT", root), \
                 mock.patch.object(bi, "build_inputs_key", return_value="k2"):
                left = bi.reuse_artifacts("c" * 40, ["az-identity", "one_combat"], lambda m: None)
            self.assertEqual(left, ["one_combat"])
            copied = root / "build" / "baselines" / ("c" * 12) / "az-identity"
            self.assertEqual(copied.read_text(encoding="utf-8"), "bbbbbbbbbbbb")


class MatrixTests(unittest.TestCase):
    def test_seed_blocks_are_the_approved_constants(self):
        self.assertEqual(bi.GEN2_SEED_BASE, 171_000_000)
        self.assertEqual((bi.BESTBENCH_OFFSET, bi.BESTBENCH_SEEDS), (995_000, 4))
        seeds = []
        for _, _, args in bi.a2_jobs():
            base, runs = int(args[args.index("--seed-base") + 1]), int(args[args.index("--runs") + 1])
            seeds += range(base, base + runs)
        self.assertEqual(len(seeds), len(set(seeds)), "A2 processes share no seed")
        self.assertTrue(all(171_000_000 <= s < 171_000_400 for s in seeds))
        self.assertEqual(len(seeds), 28)

    def test_no_cli_option_changes_seeds(self):
        with self.assertRaises(SystemExit):
            bi.main(["--self-check", "--seed-base", "1"])

    def test_c_applies_only_to_engine_paths(self):
        self.assertTrue(bi.diff_paths_touch_c(["src/sim/x.cpp"]))
        self.assertTrue(bi.diff_paths_touch_c(["CMakeLists.txt"]))
        self.assertTrue(bi.diff_paths_touch_c(["cmake/targets_one_combat.cmake"]))
        self.assertTrue(bi.diff_paths_touch_c(["apps/one_combat/foo.cpp"]))
        self.assertTrue(bi.diff_paths_touch_c(["pybind11"]))
        self.assertFalse(bi.diff_paths_touch_c(["tools/az_bench/selfplay.py", "apps/az_bench/az_run_driver.cpp"]))

    def test_fixture_tiers_are_skipped_without_fixture(self):
        self.assertEqual(set(bi.FIXTURE_TIERS), {"B-live", "B-bench", "B-leaf", "B-train", "D"})
        if not (bi.FIXTURE / "MANIFEST.json").exists():
            self.assertIsNone(bi.fixture_manifest())


class FixtureTierTests(unittest.TestCase):
    @staticmethod
    def explore_blob(items):
        import struct
        b = b"STSEXPL1" + struct.pack("<iq", 1, 7) + struct.pack("<I", 1) + struct.pack("<iII", 3, 2, 5)
        b += struct.pack("<I", len(items))
        for key, natural, runs, bins in items:
            b += struct.pack("<iqqI", key, natural, runs, len(bins))
            for bin_, n in bins:
                b += struct.pack("<HI", bin_, n)
        return b

    def test_explore_state_digest_ignores_item_order(self):
        ns = {}
        exec(bi.EXPLORE_DECODE, ns)
        items = [(4, 1, 2, [(0, 3)]), (9, 0, 5, [(1, 1), (7, 2)])]
        a, b = self.explore_blob(items), self.explore_blob(items[::-1])
        self.assertNotEqual(a, b)
        self.assertEqual(ns["decode_explore"](a), ns["decode_explore"](b))
        self.assertNotEqual(ns["decode_explore"](a), ns["decode_explore"](self.explore_blob(items[:1])))
        self.assertEqual(ns["decode_explore"](b"junk")[0], "undecodable")

    def test_b_train_scrub_drops_machine_measures_only(self):
        probe = {"args": {"out": "/tmp/x"}, "results": [{"curve": [{"step": 16, "samples_per_s": 1.0, "data_share": 0.1,
                                                                     "mem_avail_gb": 3.0, "top1": 0.5}],
                                                          "wall_s": 9.0, "saved": "/tmp/x.pt", "params": 7}],
                 "memory_estimate": {"a": 1}}
        self.assertEqual(bi.scrub(probe), {"args": {"out": "/tmp/x"},
                                           "results": [{"curve": [{"step": 16, "top1": 0.5}], "params": 7}]})

    def test_b_argv_small_row_buckets_and_every_fight_start(self):
        side = bi.Side("0" * 40)
        side.artifacts = {bi.TARGET_NATIVE: Path("/mod/az_bench_native.so")}
        manifest = {"counters": {"seeds_used": 3}, "net": "0.44M", "bench_argv": ["--net", "0.44M"],
                    "expect": {"fights": {"count": 4}}}
        with mock.patch.object(bi, "export_runtime", return_value=Path("/src")):
            leaf = bi.b_selfplay_argv("B-leaf", side, Path("/out"), 1, manifest)
            live = bi.b_selfplay_argv("B-live", side, Path("/out"), 1, manifest)
        self.assertEqual(leaf[leaf.index("--max-runs") + 1], "4")
        self.assertEqual(live[live.index("--max-runs") + 1], "5")
        for argv in (leaf, live):
            self.assertEqual(argv[argv.index("--row-buckets") + 1], bi.B_ROW_BUCKETS)
        self.assertFalse(set(bi.GPU_ONLY_FLAGS) & set(live))

    def test_fixture_manifest_has_what_the_b_tiers_read(self):
        manifest = bi.fixture_manifest()
        if manifest is None:
            self.skipTest("no compat fixture")
        self.assertGreater(int(manifest["counters"]["seeds_used"]), 0)
        self.assertTrue(manifest["net"])
        self.assertIn("--net", manifest["bench_argv"])
        for name in ("ckpt.pt", "fights.states", "replay/state.json"):
            self.assertTrue((bi.FIXTURE / name).is_file(), name)


if __name__ == "__main__":
    unittest.main()
