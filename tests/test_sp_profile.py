#!/usr/bin/env python3
"""tools/az_bench/sp_profile.py and the checked-in profiles tools/az_bench/profiles/*.args: every profile option
exists in selfplay.py's parser (rebuilt from its source, no torch), the live profile is ledger-06 §875 FLAGS_CUR
minus the machine-specific flags, and the expander keeps argv unchanged without --config. No seeds, no self-play.

Run: python3 tests/test_sp_profile.py
"""

import glob
import io
import json
import os
import shlex
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools", "az_bench"))
import sp_profile  # noqa: E402

PROFILES = sorted(glob.glob(os.path.join(sp_profile.PROFILE_DIR, "*.args")))
LIVE = os.path.join(sp_profile.PROFILE_DIR, "live_0p44m_s875.args")
MACHINE = ["--module-dir", "/m", "--device", "cpu", "--out-dir", "/o", "--seed-base", "1"]

# Frozen copy of docs/experiments/ledger-06.md §875, "Flags (`wd_current.env` FLAGS_CUR)" (restart 2026-11-27 12:31
# CET). Do not edit to follow a profile change: a live-recipe change gets its own ledger entry and a new profile.
FLAGS_CUR_875 = (
    "--out-dir /home/philippherrmann/Documents/sts/stage1/amber_scratch --seed-base 140000000 --ascension 0 "
    "--curriculum --utility amber2-root --merge-cards --no-fast-noise --rng-fix --parallel-nodes 4 --hp-ema-search "
    "--replay-hp-bytes 96 --q-rescale --c-scale 0.1 --value-ema-halflife 20 --value-ema-search --value-ema-moves full "
    "--w-soft-policy 8 --explore-amber --explore-clean-keys --explore-resume --pick-target 0.01 --chance-on-reveal "
    "--cross-combat --sim-help --eval-cache --packed-h2d --train-packed --gpu-timing --hours 168 --compile "
    "--fused-layer --report 30 --force-keys on --full-candidates 8 --fast-candidates 8 --malloc-trim --window 10000000 "
    "--max-pending 0 --curriculum-winrate 1.01 --games 180 --full-sims 64 --fast-sims 16 --compact-samples "
    "--replay-dict-tokens 3 --replay-actions-per-sample 8 --compress-targets --heart-log 0.1 --force-rewards "
    "--attn-row-bounds --packed-heads --force-potions --ooc-canon --early-finish --replay-save "
    "/home/philippherrmann/Documents/sts/stage1/amber_scratch/replay --replay-load "
    "/home/philippherrmann/Documents/sts/stage1/amber_scratch/replay --net 0.44M --teacher-ckpt "
    "/home/philippherrmann/Documents/sts/stage1/amber_scratch/ckpt_teacher_1828683.pt --teacher-net 1.2M "
    "--kickstart-mix 0.5 --aux-fights --stall-log --enemy-tokens --enemy-map-bias --enemy-gate-key --enemy-lr-scale 0.1 "
    "--enemy-train-kernel --lr 3e-4 --lr-anneal-start 2000000000 --lr-anneal-steps 1 --lr-anneal-final 1.0 "
    "--consequences --run-log-loopcount --map-tokens 48 --intent-emb --select-many-bits --root-target policy "
    "--lazy-leaf-state"
)


def pairs(tokens, table):
    """[(flag, value or None)] of an argv of selfplay.py options."""
    out, i = [], 0
    while i < len(tokens):
        flag = tokens[i]
        assert flag in table, flag
        if table[flag]:
            out.append((flag, tokens[i + 1]))
            i += 2
        else:
            out.append((flag, None))
            i += 1
    return out


def write(dirname, name, text):
    path = os.path.join(dirname, name)
    with open(path, "w") as fh:
        fh.write(text)
    return path


class TestParserRebuild(unittest.TestCase):
    def test_parser_matches_source(self):
        table = sp_profile.option_table()
        self.assertGreater(len(table), 100)
        for flag in ("--module-dir", "--lr", "--compile", "--no-nonfinite-skip", "--root-target"):
            self.assertIn(flag, table)
        self.assertFalse(sp_profile.WRAPPER_FLAGS & set(table), "wrapper options must not collide with selfplay.py")
        for flag in sp_profile.MACHINE_FLAGS | sp_profile.PATH_FLAGS:
            self.assertIn(flag, table, flag)
        with self.assertRaises(SystemExit), redirect_stderr(io.StringIO()):
            sp_profile.build_parser().parse_args(["--lr", "1e-3"])   # required options missing

    def test_cross_checks_fire(self):
        args = sp_profile.check(MACHINE)   # defaults pass
        self.assertEqual(args.root_target, "tree")
        for bad, msg in ((["--enemy-map-bias"], "--enemy-map-bias needs --enemy-tokens"),
                         (["--root-target", "policy"], "--value-ema-search"),
                         (["--kickstart-mix", "0.5"], "--teacher-ckpt")):
            with self.assertRaises(sp_profile.ProfileError) as cm:
                sp_profile.check(MACHINE + bad)
            self.assertIn(msg, str(cm.exception))


class TestProfiles(unittest.TestCase):
    def test_every_profile_flag_exists_and_parses(self):
        self.assertEqual({os.path.basename(p) for p in PROFILES},
                         {"live_0p44m_s875.args", "bench_a20_128.args", "leaf_rollout_probe.args"})
        table = sp_profile.option_table()
        for path in PROFILES:
            with self.subTest(profile=os.path.basename(path)):
                tokens = sp_profile.read_profile(path, table)
                for flag, _ in pairs(tokens, table):
                    self.assertIn(flag, table)
                    self.assertNotIn(flag, sp_profile.MACHINE_FLAGS | sp_profile.PATH_FLAGS)
                extra = ["--teacher-ckpt", "/t.pt"] if "--kickstart-mix" in tokens else []
                sp_profile.check(tokens + MACHINE + extra)   # types, choices and selfplay.py's cross-flag checks

    def test_live_profile_equals_flags_cur_875(self):
        table = sp_profile.option_table()
        ledger = pairs(shlex.split(FLAGS_CUR_875), table)
        machine = [p for p in ledger if p[0] in sp_profile.MACHINE_FLAGS]
        self.assertEqual(sorted(f for f, _ in machine),
                         sorted(["--out-dir", "--seed-base", "--hours", "--replay-save", "--replay-load",
                                 "--teacher-ckpt"]))
        recipe = [p for p in ledger if p[0] not in sp_profile.MACHINE_FLAGS]
        self.assertEqual(pairs(sp_profile.read_profile(LIVE, table), table), recipe)   # same pairs, same order
        # and the profile plus the machine flags gives back the whole FLAGS_CUR set
        expanded, _ = sp_profile.expand(["--config", LIVE] + [t for p in machine for t in p if t is not None])
        self.assertEqual(sorted(pairs(expanded, table)), sorted(ledger))


class TestExpand(unittest.TestCase):
    def test_identity_without_config(self):
        argv = ["--module-dir", "/m", "--out-dir", "/o", "--seed-base", "5", "--lr", "1e-3", "--compile"]
        self.assertEqual(sp_profile.expand(argv), (argv, []))

    def test_profile_first_cli_overrides(self):
        with tempfile.TemporaryDirectory() as d:
            p = write(d, "a.args", "# c\n--lr 3e-4\n--compile\n\n--net 0.44M  # trailing comment\n")
            expanded, used = sp_profile.expand(MACHINE[:2] + ["--config", p, "--lr", "1e-3"] + MACHINE[2:])
            self.assertEqual(expanded, ["--lr", "3e-4", "--compile", "--net", "0.44M"] + MACHINE[:2]
                             + ["--lr", "1e-3"] + MACHINE[2:])
            self.assertEqual(len(used), 1)
            self.assertEqual(sp_profile.check(expanded).lr, 1e-3)
            self.assertEqual(sp_profile.overridden(expanded, 5), ["--lr"])

    def test_errors_name_file_and_line(self):
        cases = {"--no-such-flag 1\n": "unknown selfplay.py option",
                 "--lr 1e-3\n--config other.args\n": "nested --config",
                 "--init-net /x.pt\n": "command line",
                 "--out-dir /x\n": "command line",
                 "--lr\n": "takes one value",
                 "--compile 1\n": "takes no value",
                 "--lr 1\n--lr 2\n": "repeats line 1",
                 "--lr=1\n": "not '--lr=1'"}
        with tempfile.TemporaryDirectory() as d:
            for text, msg in cases.items():
                with self.subTest(text=text):
                    p = write(d, "bad.args", text)
                    with self.assertRaises(sp_profile.ProfileError) as cm:
                        sp_profile.expand(["--config", p])
                    self.assertIn(msg, str(cm.exception))
                    self.assertRegex(str(cm.exception), r"bad\.args:\d+: ")
            with self.assertRaises(sp_profile.ProfileError) as cm:
                sp_profile.expand(["--config", os.path.join(d, "missing.args")])
            self.assertIn("not found", str(cm.exception))

    def test_bare_name_resolves_to_profile_dir(self):
        self.assertEqual(sp_profile.resolve("live_0p44m_s875"), LIVE)


class TestMain(unittest.TestCase):
    def run_main(self, argv):
        return subprocess.run([sys.executable, os.path.join(ROOT, "tools", "az_bench", "sp_profile.py")] + argv,
                              capture_output=True, text=True, timeout=60)

    def test_print_mode(self):
        r = self.run_main(["--print", "--config", "bench_a20_128", "--net", "0.44M"] + MACHINE)
        self.assertEqual(r.returncode, 0, r.stderr)
        cmd = shlex.split(r.stdout)
        self.assertEqual(cmd[1], sp_profile.SELFPLAY)
        self.assertEqual(cmd[2:4], ["--ascension", "20"])
        self.assertEqual(cmd[-len(MACHINE):], MACHINE)
        self.assertFalse(os.path.exists("/o"))

    def test_broken_argv_exits_2(self):
        r = self.run_main(["--print", "--config", "bench_a20_128", "--root-target", "policy", "--enemy-tokens",
                           "--no-such"] + MACHINE)
        self.assertEqual(r.returncode, 2)
        self.assertIn("sp_profile: error", r.stderr)

    def test_provenance_written_before_exec(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "out")
            argv = ["--config", "bench_a20_128", "--module-dir", d, "--device", "cpu", "--out-dir", out,
                    "--seed-base", "1"]
            expanded, used = sp_profile.expand(argv)
            rec = sp_profile.provenance(expanded, used, argv)
            self.assertEqual(rec["expanded_argv"], expanded)
            self.assertEqual(rec["profiles"][0]["path"], os.path.join(sp_profile.PROFILE_DIR, "bench_a20_128.args"))
            self.assertEqual(rec["profiles"][0]["sha256"], sp_profile.sha256(rec["profiles"][0]["path"]))
            json.dumps(rec)
            # main(): provenance line, then exec (stubbed: selfplay.py itself is not run here)
            calls = []
            real = sp_profile.os.execv
            sp_profile.os.execv = lambda exe, cmd: calls.append(cmd)
            try:
                sp_profile.main(argv)
            finally:
                sp_profile.os.execv = real
            self.assertEqual(calls[0][1:], [sp_profile.SELFPLAY] + expanded)
            with open(os.path.join(out, sp_profile.PROVENANCE_NAME)) as fh:
                line = json.loads(fh.readline())
            self.assertEqual(line["expanded_argv"], expanded)
            self.assertEqual(len(line["profiles"][0]["sha256"]), 64)


if __name__ == "__main__":
    unittest.main()
