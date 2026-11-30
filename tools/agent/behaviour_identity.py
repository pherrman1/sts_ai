#!/usr/bin/env python3
"""Behaviour-identity harness: do two commits play and train byte-identically?

Builds both commits from `git archive` (tools/agent/baseline_build.py, Release preset, cached under
build/baselines/<sha12>/), runs a fixed matrix of deterministic configurations through tools/seed_guard.sh in a
pinned environment, canonicalises the outputs (no tolerances) and compares them.

  python3 tools/agent/behaviour_identity.py --base origin/main --head HEAD [--tiers S,A1,A2,C] [--jobs 4]
  python3 tools/agent/behaviour_identity.py --self-check [--head HEAD]    # every tier twice at one commit

Tiers (design: refactor plan A6 sections 3.1-3.4):
  S        surface: az_bench_native classes / methods / docstrings and an empty RunDriver's stats() keys; with torch:
           selfplay.py --help and the parsed live argv (vars(args))
  A1       az-eval-cache-test: every add_test of that commit's CMakeLists.txt that runs it
  A2       az-identity live (A0 and A20), bench and leaf configurations (row-hash fake net)
  B-live, B-bench, B-leaf, B-train, D
           need the checkpoint / replay compat fixture tests/fixtures/amber_compat_v1/ (package H2); without it they
           are SKIPPED, never passed
  C        one_combat bestbench at A0 and A20 (only when the diff touches src/, include/, apps/one_combat*,
           CMakeLists.txt, cmake/ or a submodule, or when --tiers names it)

The seed blocks are fixed constants (approved by Philipp 2026-11-30): Gen-2 runs 171,000,000 + k, bestbench seed
offset 995000 with 4 seeds per ascension. No option changes them.

Exit status: 0 when every tier that ran is identical (skipped tiers are listed as SKIPPED), 1 on any mismatch or
failure, 2 on usage errors.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import sysconfig
import tarfile
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SEED_GUARD = ROOT / "tools" / "seed_guard.sh"
BASELINE_BUILD = ROOT / "tools" / "agent" / "baseline_build.py"
FIXTURE = ROOT / "tests" / "fixtures" / "amber_compat_v1"

# ---- fixed matrix (constants on purpose: no CLI option changes seeds or counts) ----
GEN2_SEED_BASE = 171_000_000
# (tier, az-identity config, ascension, processes, runs per process, seed offset within the Gen-2 block)
A2_MATRIX = (
    ("A2-live", "live", 0, 4, 2, 0),
    ("A2-live", "live", 20, 4, 2, 100),
    ("A2-bench", "bench", 20, 4, 2, 200),
    ("A2-leaf", "leaf", 20, 4, 1, 300),
)
B_LIVE_SEED_OFFSET = 400     # B-live: 4 processes x 2 runs
B_BENCH_SEED_OFFSET = 500    # B-bench: 4 processes x 1 run
B_ROW_BUCKETS = "16,32,64,128,256,2048"   # B-* inference row padding on the CPU (see b_selfplay_argv)
BESTBENCH_SIMS = 1000
BESTBENCH_SEEDS = 4
BESTBENCH_OFFSET = 995_000
BESTBENCH_ASCENSIONS = (0, 20)

TIERS = ("S", "A1", "A2", "B-live", "B-bench", "B-leaf", "B-train", "C", "D")
DEFAULT_TIERS = ("S", "A1", "A2", "B-live", "B-bench", "B-leaf", "B-train", "C", "D")
SELF_CHECK_TIERS = ("S", "A1", "A2", "B-live")
FIXTURE_TIERS = ("B-live", "B-bench", "B-leaf", "B-train", "D")

TARGET_EVAL_CACHE = "az-eval-cache-test"
TARGET_IDENTITY = "az-identity"
TARGET_NATIVE = "az_bench_native"
TARGET_ONE_COMBAT = "one_combat"

# az-eval-cache-test: the version-per-batch play seeds the fake net with a weights version bumped before every
# batch, so its games depend on how requests fall into batches (timing). Its output object and the FAIL lines of
# its race (a worker may look up the cache before the main thread bumps the version) are not behaviour.
A1_TIMING_KEYS = ("cache_version_per_batch",)
A1_TIMING_STDERR = (
    "FAIL: a cached result was used after the weights version changed",
    "FAIL: two-generation cache: a cached result was used after the weights version changed",
)
A2_TIMING_KEYS = ("advisory",)

# Live training argv (ledger §875 FLAGS_CUR) with dummy paths, for tier S.
LIVE_ARGV = (
    "--out-dir /OUT --seed-base 140000000 --ascension 0 --curriculum --utility amber2-root --merge-cards "
    "--no-fast-noise --rng-fix --parallel-nodes 4 --hp-ema-search --replay-hp-bytes 96 --q-rescale --c-scale 0.1 "
    "--value-ema-halflife 20 --value-ema-search --value-ema-moves full --w-soft-policy 8 --explore-amber "
    "--explore-clean-keys --explore-resume --pick-target 0.01 --chance-on-reveal --cross-combat --sim-help "
    "--eval-cache --packed-h2d --train-packed --gpu-timing --hours 168 --compile --fused-layer --report 30 "
    "--force-keys on --full-candidates 8 --fast-candidates 8 --malloc-trim --window 10000000 --max-pending 0 "
    "--curriculum-winrate 1.01 --games 180 --full-sims 64 --fast-sims 16 --compact-samples --replay-dict-tokens 3 "
    "--replay-actions-per-sample 8 --compress-targets --heart-log 0.1 --force-rewards --attn-row-bounds "
    "--packed-heads --force-potions --ooc-canon --early-finish --replay-save /OUT/replay --replay-load /OUT/replay "
    "--net 0.44M --teacher-ckpt /OUT/ckpt_teacher.pt --teacher-net 1.2M --kickstart-mix 0.5 --aux-fights "
    "--stall-log --enemy-tokens --enemy-map-bias --enemy-gate-key --enemy-lr-scale 0.1 --enemy-train-kernel "
    "--lr 3e-4 --lr-anneal-start 2000000000 --lr-anneal-steps 1 --lr-anneal-final 1.0 --consequences "
    "--run-log-loopcount --map-tokens 48 --intent-emb --select-many-bits --root-target policy --lazy-leaf-state"
).split()
GPU_ONLY_FLAGS = ("--compile", "--fused-layer", "--packed-heads", "--attn-row-bounds", "--gpu-timing",
                  "--enemy-train-kernel")


class IdentityError(RuntimeError):
    pass


# ---------------------------------------------------------------- refs, builds, environment

def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, check=True, text=True, stdout=subprocess.PIPE).stdout.strip()


def resolve(ref: str) -> str:
    try:
        return git("rev-parse", "--verify", f"{ref}^{{commit}}")
    except subprocess.CalledProcessError as exc:
        raise IdentityError(f"cannot resolve {ref}") from exc


def native_name() -> str:
    return TARGET_NATIVE + sysconfig.get_config_var("EXT_SUFFIX")


def artifact_name(target: str) -> str:
    return native_name() if target == TARGET_NATIVE else target


def cmake_text(sha: str) -> str:
    """The root CMakeLists.txt plus the cmake/*.cmake files it includes (targets and tests live there)."""
    included = [p for p in git("ls-tree", "--name-only", sha, "cmake/").splitlines() if p.endswith(".cmake")]
    return "\n".join(git("show", f"{sha}:{p}") for p in ["CMakeLists.txt", *sorted(included)])


def has_target(sha: str, target: str) -> bool:
    text = cmake_text(sha)
    if target == TARGET_NATIVE:
        return re.search(r"pybind11_add_module\(\s*az_bench_native\b", text) is not None
    return re.search(r"add_executable\(\s*" + re.escape(target) + r"\s", text) is not None


def baseline_dir(sha: str) -> Path:
    return ROOT / "build" / "baselines" / sha[:12]


def configure_presets() -> tuple[str, str]:
    if shutil.which("ccache"):
        return "linux-gcc-release-ccache", "linux-gcc-release-ccache-build"
    return "linux-gcc-release", "linux-gcc-build"


# Everything the built targets compile or configure from. Two commits with the same trees here build the same
# binaries, so a commit that changes only tools, tests or docs reuses the artifacts of one already built.
BUILD_INPUTS = ("CMakeLists.txt", "CMakePresets.json", "cmake", "src", "include", "apps", "bindings", "extern",
                "json", "pybind11")


def build_inputs_key(sha: str) -> str:
    return hashlib.sha256(git("ls-tree", sha, "--", *BUILD_INPUTS).encode()).hexdigest()


def reuse_artifacts(sha: str, missing: list[str], log) -> list[str]:
    """Copies missing artifacts from another commit with identical build inputs; returns what is still missing."""
    key = build_inputs_key(sha)
    baselines = ROOT / "build" / "baselines"
    for donor in sorted(baselines.iterdir()) if baselines.is_dir() else []:
        stamp = donor / "BUILD_INPUTS"
        if not stamp.exists():   # a baseline_build.py directory (named by its commit): stamp it once
            try:
                stamp.write_text(build_inputs_key(resolve(donor.name)) + "\n", encoding="utf-8")
            except IdentityError:
                continue
        if donor == baseline_dir(sha) or stamp.read_text(encoding="utf-8").strip() != key:
            continue
        for t in list(missing):
            src = donor / artifact_name(t)
            if src.is_file():
                baseline_dir(sha).mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, baseline_dir(sha) / artifact_name(t))
                log(f"build {sha[:12]}: {t} reused from {donor.name} (identical build inputs)")
                missing.remove(t)
    return missing


def build(sha: str, targets: list[str], jobs: int, log) -> dict[str, Path]:
    """Release-builds the missing targets of one commit in one export (cached); returns target -> artifact."""
    out = {t: baseline_dir(sha) / artifact_name(t) for t in targets}
    missing = reuse_artifacts(sha, [t for t in targets if not out[t].exists()], log)
    if missing:
        configure, build_preset = configure_presets()
        command = [sys.executable, str(BASELINE_BUILD), sha, "--configure-preset", configure,
                   "--build-preset", build_preset, "--jobs", str(jobs), "--skip-existing"]
        for t in missing:
            command += ["--target", t]
        for t in missing:
            command += ["--artifact-name", artifact_name(t)]
        log(f"build {sha[:12]}: {' '.join(missing)} ({configure}, -j{jobs})")
        started = time.monotonic()
        result = subprocess.run(command, cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode != 0:
            raise IdentityError(f"baseline build of {sha[:12]} failed:\n{result.stdout[-4000:]}")
        log(f"build {sha[:12]}: done in {time.monotonic() - started:.0f} s")
    stamp = baseline_dir(sha) / "BUILD_INPUTS"
    if not stamp.exists():
        stamp.write_text(build_inputs_key(sha) + "\n", encoding="utf-8")
    return out


def export_runtime(sha: str) -> Path:
    """The commit's runtime files (models/, tools/az_bench/), once per commit: one_combat and selfplay.py read
    them relative to the source root."""
    dest = baseline_dir(sha) / "src"
    stamp = dest / ".complete"
    if stamp.exists():
        return dest
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="sts-ai-identity-") as tmp:
        archive = Path(tmp) / "runtime.tar"
        paths = [p for p in ("models", "tools/az_bench")
                 if git("ls-tree", "--name-only", sha, "--", p)]
        subprocess.run(["git", "archive", "--format=tar", f"--output={archive}", sha, "--", *paths],
                       cwd=ROOT, check=True)
        with tarfile.open(archive) as bundle:
            bundle.extractall(dest, filter="data")
    stamp.write_text(sha + "\n", encoding="utf-8")
    return dest


def pinned_env(omp_threads: int = 1) -> dict[str, str]:
    env = {k: os.environ[k] for k in ("PATH", "HOME") if k in os.environ}
    env.update({
        "OMP_NUM_THREADS": str(omp_threads), "MKL_NUM_THREADS": "1", "OPENBLAS_NUM_THREADS": "1",
        "PYTHONHASHSEED": "0", "CUDA_VISIBLE_DEVICES": "", "LC_ALL": "C", "COLUMNS": "120",
    })
    return env


def run_child(argv: list[str], cwd: Path, timeout: float, omp_threads: int = 1,
              guard: bool = True) -> dict:
    command = ["bash", str(SEED_GUARD), *argv] if guard else argv
    started = time.monotonic()
    try:
        r = subprocess.run(command, cwd=cwd, env=pinned_env(omp_threads), text=True, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, timeout=timeout)
        rc, out, err = r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired as exc:   # a time stop is a failure, never a result
        rc, out, err = "timeout", exc.stdout or "", exc.stderr or ""
        out = out.decode() if isinstance(out, bytes) else out
        err = err.decode() if isinstance(err, bytes) else err
    return {"argv": argv, "rc": rc, "stdout": out, "stderr": err, "seconds": time.monotonic() - started}


def run_parallel(jobs: int, tasks: list) -> list:
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        return list(pool.map(lambda f: f(), tasks))


# ---------------------------------------------------------------- canonicalisation (pure; unit-tested)

def canonical_json_lines(text: str, drop_keys=()) -> list[str]:
    """Each line: a JSON object minus drop_keys, re-serialised with sorted keys; other lines verbatim."""
    out = []
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped:
            continue
        if stripped.startswith("{"):
            try:
                obj = json.loads(stripped)
            except json.JSONDecodeError:
                out.append(line.rstrip())
                continue
            if isinstance(obj, dict):
                for k in drop_keys:
                    obj.pop(k, None)
            out.append(json.dumps(obj, sort_keys=True, separators=(",", ":")))
        else:
            out.append(line.rstrip())
    return out


def canonical_stderr(text: str, drop_lines=()) -> list[str]:
    return [ln.rstrip() for ln in text.splitlines() if ln.strip() and ln.strip() not in drop_lines]


def parse_add_tests(cmake: str, target: str) -> dict[str, list[str]]:
    """add_test(NAME n COMMAND $<TARGET_FILE:target> args...) entries -> {n: args}."""
    tests = {}
    pattern = re.compile(r"add_test\(\s*NAME\s+(\S+)\s+COMMAND\s+\$<TARGET_FILE:" + re.escape(target) + r">([^)]*)\)",
                         re.S)
    for m in pattern.finditer(cmake):
        tests[m.group(1)] = m.group(2).split()
    return tests


BESTBENCH_HEADER = "seed,won,floor,act,hpEnd,maxHp,fightsLost,deathCombat,deathEncounter,sec"


def canonical_bestbench_csv(text: str) -> list[str]:
    """Rows sorted by seed, without the wall-clock `sec` column (rows arrive in completion order)."""
    lines = [ln.strip() for ln in text.strip().splitlines() if ln.strip()]
    if not lines or lines[0] != BESTBENCH_HEADER:
        raise IdentityError(f"unexpected bestbench header: {lines[:1]}")
    rows = []
    for ln in lines[1:]:
        cells = ln.split(",")
        if len(cells) != 10:
            raise IdentityError(f"bad bestbench row: {ln}")
        rows.append((int(cells[0]), ",".join(cells[:-1])))
    return [r for _, r in sorted(rows)]


META_VOLATILE = ("argv", "timestamp", "executableGitSha", "executable_git_sha", "git_sha", "gitSha")


def canonical_bestbench_meta(text: str) -> list[str]:
    out = []
    for line in text.splitlines():
        if not line.strip():
            continue
        obj = json.loads(line)
        target = obj.get("config", obj) if isinstance(obj.get("config"), dict) else obj
        for k in META_VOLATILE:
            target.pop(k, None)
            obj.pop(k, None)
        out.append(json.dumps(obj, sort_keys=True, separators=(",", ":")))
    return out


def first_difference(a: list[str], b: list[str]) -> dict | None:
    for i, (x, y) in enumerate(zip(a, b)):
        if x != y:
            return {"line": i, "base": x[:400], "head": y[:400]}
    if len(a) != len(b):
        return {"line": min(len(a), len(b)), "base_lines": len(a), "head_lines": len(b)}
    return None


def digest(lines: list[str]) -> str:
    return hashlib.sha256("\n".join(lines).encode()).hexdigest()


def diff_paths_touch_c(paths: list[str]) -> bool:
    return any(p in ("CMakeLists.txt", "json", "pybind11")
               or p.startswith(("src/", "include/", "apps/one_combat", "cmake/"))
               for p in paths)


# ---------------------------------------------------------------- tiers

class Side:
    """One commit: its SHA, built artifacts and runtime export."""

    def __init__(self, sha: str):
        self.sha = sha
        self.artifacts: dict[str, Path] = {}
        self.missing: set[str] = set()


def tier_a1(side: Side, jobs: int, timeout: float) -> dict:
    exe = side.artifacts[TARGET_EVAL_CACHE]
    tests = parse_add_tests(cmake_text(side.sha), TARGET_EVAL_CACHE)
    if not tests:
        raise IdentityError(f"{side.sha[:12]}: no add_test runs {TARGET_EVAL_CACHE}")
    names = sorted(tests)
    results = run_parallel(jobs, [lambda n=n: run_child([str(exe), *tests[n]], ROOT, timeout) for n in names])
    out = {}
    for name, r in zip(names, results):
        out[name] = {
            "lines": canonical_json_lines(r["stdout"], A1_TIMING_KEYS)
            + ["stderr: " + ln for ln in canonical_stderr(r["stderr"], A1_TIMING_STDERR)],
            "rc": r["rc"], "seconds": round(r["seconds"], 2),
        }
    return out


def a2_jobs() -> list[tuple[str, str, list[str]]]:
    jobs = []
    for tier, config, asc, procs, runs, offset in A2_MATRIX:
        for p in range(procs):
            seed_base = GEN2_SEED_BASE + offset + p * runs
            key = f"{tier}/{config}/A{asc}/{seed_base}"
            jobs.append((tier, key, ["--config", config, "--seed-base", str(seed_base), "--runs", str(runs),
                                     "--ascension", str(asc)]))
    return jobs


def tier_a2(side: Side, jobs: int, timeout: float) -> dict:
    exe = side.artifacts[TARGET_IDENTITY]
    plan = a2_jobs()
    results = run_parallel(jobs, [lambda a=a: run_child([str(exe), *a], ROOT, timeout) for _, _, a in plan])
    out = {}
    for (tier, key, _), r in zip(plan, results):
        advisory = [json.loads(ln).get("advisory") for ln in r["stdout"].splitlines()
                    if ln.startswith("{") and '"advisory"' in ln]
        out[key] = {"tier": tier, "lines": canonical_json_lines(r["stdout"], A2_TIMING_KEYS)
                    + ["stderr: " + ln for ln in canonical_stderr(r["stderr"])] + [f"rc: {r['rc']}"],
                    "rc": r["rc"], "seconds": round(r["seconds"], 2), "advisory": advisory}
    return out


SURFACE_NATIVE = r'''
import inspect, json, sys
sys.path.insert(0, sys.argv[1])
import az_bench_native as m
out = {}
for name in sorted(dir(m)):
    if name.startswith("__"):
        continue
    obj = getattr(m, name)
    if inspect.isclass(obj):
        members = {}
        for k in sorted(vars(obj)):
            if k.startswith("__") and k not in ("__init__",):
                continue
            v = vars(obj)[k]
            if isinstance(v, (staticmethod, classmethod)):
                v = v.__func__
            members[k] = getattr(v, "__doc__", None) if callable(v) or isinstance(v, property) else repr(type(v))
        out[name] = {"kind": "class", "doc": obj.__doc__, "members": members}
    elif callable(obj):
        out[name] = {"kind": "function", "doc": obj.__doc__}
    else:
        out[name] = {"kind": type(obj).__name__, "value": repr(obj)}
d = m.RunDriver(workers=1, games=1, max_runs=0)
out["<empty RunDriver>.stats() keys"] = sorted(d.stats().keys())
s = d.take_samples(1)
out["<empty RunDriver>.take_samples(1)"] = None if s is None else sorted(s.keys())
print(json.dumps(out, sort_keys=True, indent=1))
'''

SURFACE_SELFPLAY = r'''
import argparse, contextlib, importlib.util, io, json, sys
src, argv = sys.argv[1], json.loads(sys.argv[2])
spec = importlib.util.spec_from_file_location("selfplay", src + "/tools/az_bench/selfplay.py")
sp = importlib.util.module_from_spec(spec)
sys.modules["selfplay"] = sp
spec.loader.exec_module(sp)
sys.argv[0] = "selfplay.py"
help_text = io.StringIO()
with contextlib.redirect_stdout(help_text):
    try:
        sp.main(["--help"])
    except SystemExit:
        pass
class Parsed(Exception):
    pass
captured = {}
original = argparse.ArgumentParser.parse_args
def capture(self, args=None, namespace=None):
    captured["args"] = vars(original(self, args, namespace))
    raise Parsed()
argparse.ArgumentParser.parse_args = capture
try:
    sp.main(argv)
except Parsed:
    pass
parsed = {k: (str(v).replace(src, "<SRC>") if isinstance(v, str) else v) for k, v in captured["args"].items()}
print(json.dumps({"help": help_text.getvalue().replace(src, "<SRC>").splitlines(), "live_args": parsed},
                 sort_keys=True, indent=1, default=repr))
'''


def torch_available() -> bool:
    r = subprocess.run([sys.executable, "-c", "import torch, numpy"], capture_output=True, env=pinned_env())
    return r.returncode == 0


def tier_s(side: Side, timeout: float) -> dict:
    out = {}
    native = side.artifacts[TARGET_NATIVE]
    r = run_child([sys.executable, "-I", "-c", SURFACE_NATIVE, str(native.parent)], ROOT, timeout, guard=False)
    out["native"] = {"lines": [f"rc: {r['rc']}"] + r["stdout"].splitlines()
                     + ["stderr: " + ln for ln in canonical_stderr(r["stderr"])],
                     "rc": r["rc"], "seconds": round(r["seconds"], 2)}
    if torch_available():
        src = export_runtime(side.sha)
        mod_dir = native.parent
        argv = [*LIVE_ARGV, "--module-dir", str(mod_dir)]
        r = run_child([sys.executable, "-I", "-c", SURFACE_SELFPLAY, str(src), json.dumps(argv)], ROOT, timeout,
                      guard=False)
        text = r["stdout"].replace(str(mod_dir), "<MODULE_DIR>")
        out["selfplay"] = {"lines": [f"rc: {r['rc']}"] + text.splitlines()
                           + ["stderr: " + ln for ln in canonical_stderr(r["stderr"])],
                           "rc": r["rc"], "seconds": round(r["seconds"], 2)}
    else:
        out["selfplay"] = {"skipped": f"torch/numpy not importable by {sys.executable}"}
    return out


def tier_c(side: Side, jobs: int, timeout: float) -> dict:
    exe = side.artifacts[TARGET_ONE_COMBAT]
    src = export_runtime(side.sha)   # bestbench reads models/ relative to its working directory
    out = {}
    with tempfile.TemporaryDirectory(prefix="sts-ai-identity-c-") as tmp:
        for asc in BESTBENCH_ASCENSIONS:
            csv = Path(tmp) / f"out_a{asc}.csv"
            argv = [str(exe), "bestbench", str(BESTBENCH_SIMS), str(BESTBENCH_SEEDS), str(asc), str(BESTBENCH_OFFSET),
                    str(csv)]
            r = run_child(argv, src, timeout, omp_threads=max(1, min(jobs, BESTBENCH_SEEDS)))
            lines = [f"rc: {r['rc']}"]
            if r["rc"] == 0:
                lines += canonical_bestbench_csv(csv.read_text(encoding="utf-8"))
                lines += ["meta: " + ln for ln in canonical_bestbench_meta(
                    Path(str(csv) + ".meta.json").read_text(encoding="utf-8"))]
            else:
                lines += ["stderr: " + ln for ln in canonical_stderr(r["stderr"])[-20:]]
            out[f"bestbench/A{asc}"] = {"lines": lines, "rc": r["rc"], "seconds": round(r["seconds"], 2)}
    return out


# --- fixture tiers (B-*, D): need tests/fixtures/amber_compat_v1 (package H2; tools/agent/make_compat_fixture.py
# writes it). Design: A6 sections 3.3 and 3.5.

def fixture_manifest() -> dict | None:
    path = FIXTURE / "MANIFEST.json"
    if not path.is_file():
        return None
    return json.loads(path.read_text(encoding="utf-8"))


# RunDriver::exploreState() (az_run_driver.cpp) decoded to a canonical digest: its item map is an unordered_map, so
# the byte order can change without any change in meaning (A6 3.4.9). Same decoding as
# tools/agent/make_compat_fixture.py decode_explore_state.
EXPLORE_DECODE = r'''
import hashlib, json, struct
def decode_explore(blob):
    pos = 8
    def get(fmt):
        nonlocal pos
        v = struct.unpack_from("<" + fmt, blob, pos)
        pos += struct.calcsize("<" + fmt)
        return v[0] if len(v) == 1 else v
    if blob[:8] != b"STSEXPL1":
        return ["undecodable", len(blob), hashlib.sha256(blob).hexdigest()]
    out = {"clean_keys": get("i"), "games": get("q")}
    out["buckets"] = sorted(list(get("iII")) for _ in range(get("I")))
    items = []
    for _ in range(get("I")):
        key, natural, runs = get("i"), get("q"), get("q")
        items.append([key, natural, runs, [list(get("HI")) for _ in range(get("I"))]])
    out["items"] = sorted(items)
    out["trailing_bytes"] = len(blob) - pos
    return hashlib.sha256(json.dumps(out, sort_keys=True).encode()).hexdigest()
'''

CANON_RUN_DIR = r'''
import hashlib, json, os, sys
import numpy as np, torch
out_dir, src = sys.argv[1], sys.argv[2]
res = {}
def h(b): return hashlib.sha256(b).hexdigest()
''' + EXPLORE_DECODE + r'''
dl = os.path.join(out_dir, "d.jsonl")
if os.path.exists(dl):
    rows = [json.loads(x) for x in open(dl) if x.strip()]
    res["death_log"] = [json.dumps(r, sort_keys=True) for r in sorted(rows, key=lambda r: r.get("seed", 0))]
rep = os.path.join(out_dir, "replay")
if os.path.isdir(rep):
    for name in sorted(os.listdir(rep)):
        p = os.path.join(rep, name)
        if name.endswith(".npy"):
            a = np.load(p, allow_pickle=False)
            res["replay/" + name] = [str(a.dtype), list(a.shape), h(np.ascontiguousarray(a).tobytes())]
        elif name == "state.json":
            st = json.load(open(p))
            if isinstance(st.get("extra"), dict):
                st["extra"].pop("checkpoint", None)
            res["replay/state.json"] = json.dumps(st, sort_keys=True).replace(out_dir, "<OUT>")
ckpts = sorted(f for f in os.listdir(out_dir) if f.startswith("ckpt_") and f.endswith(".pt"))
if ckpts:
    ck = torch.load(os.path.join(out_dir, ckpts[-1]), map_location="cpu", weights_only=False)
    def tens(sd): return {k: [str(v.dtype), list(v.shape), h(v.contiguous().numpy().tobytes())]
                          for k, v in sd.items() if hasattr(v, "numpy")}
    res["ckpt/net"] = tens(ck.get("net", {}))
    opt = ck.get("opt", {})
    res["ckpt/opt"] = {str(k): tens(v) for k, v in opt.get("state", {}).items()}
    res["ckpt/opt_groups"] = json.dumps([{k: v for k, v in g.items() if k != "params"} | {"n": len(g["params"])}
                                         for g in opt.get("param_groups", [])], sort_keys=True, default=repr)
    counters = dict(ck.get("counters", {}))
    counters.pop("wall", None)
    res["ckpt/counters"] = json.dumps(counters, sort_keys=True, default=repr)
    args = {k: v for k, v in dict(ck.get("args", {})).items()
            if k not in ("out_dir", "module_dir", "replay_save", "replay_load", "resume", "init_net", "death_log",
                         "fight_log", "fight_roots", "teacher_ckpt")}
    res["ckpt/args"] = json.dumps(args, sort_keys=True, default=repr)
    res["ckpt/net_size"] = repr(ck.get("net_size"))
    es = ck.get("explore_state")
    res["ckpt/explore_state"] = None if es is None else decode_explore(bytes(es))
mp = os.path.join(out_dir, "metrics.jsonl")
if os.path.exists(mp):
    rows = [json.loads(x) for x in open(mp) if x.strip()]
    if rows:
        last = rows[-1]
        res["metrics/keys"] = sorted(last)
        res["metrics/counters"] = {k: last[k] for k in sorted(last)
                                   if k in ("runs_done", "wins_total", "samples_added", "replay", "replay_loaded",
                                            "train_steps", "trained_samples", "death_log", "fight_dump", "stalls",
                                            "invalid_actions", "unsupported", "forced_potions", "auto_gold")}
fl = os.path.join(out_dir, "f.jsonl")
if os.path.exists(fl):
    res["fight_log"] = sorted(json.dumps(json.loads(x), sort_keys=True) for x in open(fl) if x.strip())
    # --fight-roots stops when every fight is logged; the final metrics row can be taken before the driver counts
    # the last run (seen: runs_done 3 vs 4 at one commit). The fight log and the checkpoint counters hold it.
    res.get("metrics/counters", {}).pop("runs_done", None)
print(json.dumps(res, sort_keys=True, indent=1))
'''


def b_selfplay_argv(kind: str, side: Side, out: Path, seed_base: int, manifest: dict) -> list[str]:
    src = export_runtime(side.sha)
    fix = FIXTURE
    # --row-buckets: the default pads every inference batch to 2048 rows (one compiled shape on the GPU); on the CPU
    # that made a forward of the 0.44M net ~0.6 s for the ~6 rows of a games=1 wave (runs of tens of minutes). Fixed
    # small buckets keep the comparison exact (the same on both sides) and the tier minutes long.
    common = ["--device", "cpu", "--workers", "1", "--games", "1", "--min-replay", "1000000000000",
              "--row-buckets", B_ROW_BUCKETS, "--train-batch", "1", "--pack-threads", "1", "--death-log", str(out / "d.jsonl"), "--hours", "2",
              "--out-dir", str(out), "--module-dir", str(side.artifacts[TARGET_NATIVE].parent),
              "--seed-base", str(seed_base)]
    seeds_used = int(manifest.get("counters", {}).get("seeds_used", 0))
    if kind == "B-live":
        argv, skip = [], False
        drop_with_value = ("--out-dir", "--replay-save", "--replay-load", "--teacher-ckpt", "--teacher-net",
                           "--kickstart-mix", "--seed-base", "--hours", "--games", "--net", "--window")
        for i, a in enumerate(LIVE_ARGV):
            if skip:
                skip = False
                continue
            if a in drop_with_value:
                skip = True
                continue
            if a in GPU_ONLY_FLAGS:
                continue
            argv.append(a)
        argv += ["--resume", str(fix / "ckpt.pt"), "--replay-load", str(fix / "replay"),
                 "--replay-save", str(out / "replay"), "--window", "256", "--net", manifest.get("net", "32x1"),
                 "--max-runs", str(seeds_used + 2)]
    else:
        bench = manifest.get("bench_argv")
        if not bench:
            raise IdentityError("compat fixture MANIFEST.json has no bench_argv")
        # B-leaf: every fixture fight start is one run (the process stops when all are played); --max-runs 1 played
        # only the first of them
        fights = int(manifest.get("expect", {}).get("fights", {}).get("count", 1)) if kind == "B-leaf" else 1
        argv = [*bench, "--init-net", str(fix / "ckpt.pt"), "--ascension", "20", "--max-runs", str(fights)]
        if kind == "B-leaf":
            argv += ["--leaf-rollout-lambda", "0.5", "--fight-roots", str(fix / "fights.states"),
                     "--fight-log", str(out / "f.jsonl")]
    return [sys.executable, str(src / "tools" / "az_bench" / "selfplay.py"), *argv, *common]


def tier_b(kind: str, side: Side, jobs: int, timeout: float, manifest: dict) -> dict:
    procs = 4 if kind in ("B-live", "B-bench") else 1
    offset = B_LIVE_SEED_OFFSET if kind == "B-live" else B_BENCH_SEED_OFFSET
    runs = 2 if kind == "B-live" else 1
    out = {}
    with tempfile.TemporaryDirectory(prefix=f"sts-ai-identity-{kind}-") as tmp:
        dirs = [Path(tmp) / f"p{p}" for p in range(procs)]
        tasks = []
        for p, d in enumerate(dirs):
            d.mkdir()
            argv = b_selfplay_argv(kind, side, d, GEN2_SEED_BASE + offset + p * runs, manifest)
            tasks.append(lambda a=argv: run_child(a, ROOT, timeout))
        results = run_parallel(jobs, tasks)
        for p, (d, r) in enumerate(zip(dirs, results)):
            canon = run_child([sys.executable, "-I", "-c", CANON_RUN_DIR, str(d), str(export_runtime(side.sha))],
                              ROOT, timeout, guard=False)
            out[f"{kind}/p{p}"] = {"lines": [f"rc: {r['rc']}"] + canon["stdout"].splitlines()
                                   + ["stderr: " + ln for ln in canonical_stderr(canon["stderr"])],
                                   "rc": r["rc"] if canon["rc"] == 0 else canon["rc"],
                                   "seconds": round(r["seconds"], 2)}
    return out


# capacity_probe.py output keys that measure the machine, not the training (wall time, speed, free memory)
B_TRAIN_VOLATILE = ("seconds", "wall", "time", "wall_s", "samples_per_s", "data_share", "mem_avail_gb",
                    "memory_estimate", "saved")

HASH_SAVED_NETS = r'''
import hashlib, json, sys
import torch
out = {}
for path in sys.argv[1:]:
    sd = torch.load(path, map_location="cpu", weights_only=False)["net"]
    out[path.rsplit(".", 2)[-2]] = {k: [str(v.dtype), list(v.shape), hashlib.sha256(v.contiguous().numpy().tobytes())
                                        .hexdigest()] for k, v in sorted(sd.items())}
print(json.dumps(out, sort_keys=True, indent=1))
'''


def scrub(obj, drop=B_TRAIN_VOLATILE):
    if isinstance(obj, dict):
        return {k: scrub(v, drop) for k, v in obj.items() if k not in drop}
    if isinstance(obj, list):
        return [scrub(v, drop) for v in obj]
    return obj


def tier_b_train(side: Side, timeout: float, manifest: dict) -> dict:
    """capacity_probe.py trains the fixture's net shape from scratch on the fixture window (seeded, one thread). The
    fixture window holds samples of one run, so nothing is held out: the trained weights (--save-nets, hashed) and
    the probe's training record are compared."""
    src = export_runtime(side.sha)
    with tempfile.TemporaryDirectory(prefix="sts-ai-identity-btrain-") as tmp:
        probe = Path(tmp) / "probe.json"
        net = manifest.get("net", "32x1")
        argv = [sys.executable, str(src / "tools" / "az_bench" / "capacity_probe.py"), "--replay",
                str(FIXTURE / "replay"), "--arch-ckpt", str(FIXTURE / "ckpt.pt"), "--nets", net,
                "--samples", "256", "--holdout", "0",
                "--budget", "4096", "--batch", "64", "--eval-every", "16", "--threads", "1", "--device", "cpu",
                "--seed", "0", "--save-nets", "--out", str(probe)]
        r = run_child(argv, ROOT, timeout)
        lines = [f"rc: {r['rc']}"]
        if probe.exists():
            data = scrub(json.loads(probe.read_text(encoding="utf-8")))
            data.get("args", {}).pop("out", None)
            lines += canonical_json_lines(json.dumps(data, sort_keys=True).replace(tmp, "<OUT>"))
        saved = sorted(str(p) for p in Path(tmp).glob("probe.*.pt"))
        h = run_child([sys.executable, "-I", "-c", HASH_SAVED_NETS, *saved], ROOT, timeout, guard=False)
        lines += [f"saved nets: {len(saved)}", f"hash rc: {h['rc']}"] + h["stdout"].splitlines() \
            + ["stderr: " + ln for ln in canonical_stderr(h["stderr"])]
        rc = r["rc"] if r["rc"] != 0 or saved else "no saved net"
        return {"B-train/probe": {"lines": lines, "rc": rc if h["rc"] == 0 else h["rc"],
                                  "seconds": round(r["seconds"], 2)}}


def tier_d(timeout: float) -> dict:
    test = ROOT / "tests" / "test_amber_compat.py"
    if not test.exists():
        return {"D/pytest": {"skipped": "tests/test_amber_compat.py missing (package H2)"}}
    r = run_child([sys.executable, "-m", "pytest", "-q", str(test)], ROOT, timeout, guard=False)
    return {"D/pytest": {"lines": [f"rc: {r['rc']}"], "rc": r["rc"], "seconds": round(r["seconds"], 2),
                         "tail": r["stdout"].splitlines()[-5:]}}


# ---------------------------------------------------------------- driver

TIER_TARGETS = {
    "S": [TARGET_NATIVE], "A1": [TARGET_EVAL_CACHE], "A2": [TARGET_IDENTITY], "C": [TARGET_ONE_COMBAT],
    "B-live": [TARGET_NATIVE], "B-bench": [TARGET_NATIVE], "B-leaf": [TARGET_NATIVE], "B-train": [], "D": [],
}


def compare(base: dict, head: dict) -> dict:
    """Per entry: identical / mismatch with the first differing line; entries present on one side only."""
    report = {"entries": {}, "status": "IDENTICAL"}
    for key in sorted(set(base) | set(head)):
        a, b = base.get(key), head.get(key)
        if a is None or b is None:
            report["entries"][key] = {"status": "ONLY_IN_" + ("HEAD" if a is None else "BASE")}
            continue
        if "skipped" in a or "skipped" in b:
            report["entries"][key] = {"status": "SKIPPED", "reason": a.get("skipped") or b.get("skipped")}
            continue
        diff = first_difference(a["lines"], b["lines"])
        entry = {"status": "IDENTICAL" if diff is None else "MISMATCH", "digest": digest(b["lines"]),
                 "seconds": [a.get("seconds"), b.get("seconds")]}
        if diff is not None:
            entry["first_difference"] = diff
            report["status"] = "MISMATCH"
        if a.get("rc") not in (0, None) or b.get("rc") not in (0, None):
            entry["rc"] = [a.get("rc"), b.get("rc")]
        report["entries"][key] = entry
    compared = [e for e in report["entries"].values() if e["status"] in ("IDENTICAL", "MISMATCH")]
    if not compared and report["status"] == "IDENTICAL":
        report["status"] = "SKIPPED"
    return report


def run_tier(tier: str, side: Side, jobs: int, timeout: float, manifest: dict | None) -> dict:
    if tier == "S":
        return tier_s(side, timeout)
    if tier == "A1":
        return tier_a1(side, jobs, timeout)
    if tier == "A2":
        return tier_a2(side, jobs, timeout)
    if tier == "C":
        return tier_c(side, jobs, timeout)
    if tier == "B-train":
        return tier_b_train(side, timeout, manifest)
    if tier == "D":
        return tier_d(timeout)
    return tier_b(tier, side, jobs, timeout, manifest)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", help="base ref (required unless --self-check)")
    ap.add_argument("--head", default="HEAD")
    ap.add_argument("--tiers", help=f"comma-separated subset of {','.join(TIERS)} "
                                    f"(default: all; --self-check: {','.join(SELF_CHECK_TIERS)})")
    ap.add_argument("--jobs", type=int, default=4, help="parallel game processes and build jobs (default 4)")
    ap.add_argument("--build-jobs", type=int, default=2, help="parallel compile jobs of the Release builds (default 2)")
    ap.add_argument("--timeout", type=float, default=7200, help="seconds per child process; a timeout is a failure")
    ap.add_argument("--out", type=Path, help="report directory (default build/identity/<base12>_<head12>/)")
    ap.add_argument("--self-check", action="store_true", help="run the tiers twice at --head and require identity")
    args = ap.parse_args(argv)

    def log(msg: str) -> None:
        print(f"[identity] {msg}", flush=True)

    try:
        head = resolve(args.head)
        if args.self_check:
            base = head
        elif not args.base:
            ap.error("--base is required unless --self-check")
        else:
            base = resolve(args.base)
        tiers = (args.tiers.split(",") if args.tiers else
                 list(SELF_CHECK_TIERS if args.self_check else DEFAULT_TIERS))
        unknown = [t for t in tiers if t not in TIERS]
        if unknown:
            ap.error(f"unknown tiers: {unknown}")
        out_dir = args.out or ROOT / "build" / "identity" / (
            f"self_{head[:12]}" if args.self_check else f"{base[:12]}_{head[:12]}")
        out_dir.mkdir(parents=True, exist_ok=True)

        report = {"base": base, "head": head, "self_check": args.self_check, "tiers": {},
                  "seed_blocks": {"gen2_seed_base": GEN2_SEED_BASE, "a2_matrix": A2_MATRIX,
                                  "bestbench": [BESTBENCH_SIMS, BESTBENCH_SEEDS, BESTBENCH_OFFSET,
                                                list(BESTBENCH_ASCENSIONS)]},
                  "python": sys.executable, "presets": configure_presets()}
        manifest = fixture_manifest()
        run_tiers = []
        for tier in tiers:
            if tier in FIXTURE_TIERS and manifest is None:
                report["tiers"][tier] = {"status": "SKIPPED",
                                         "reason": f"compat fixture missing ({FIXTURE.relative_to(ROOT)}, package H2)"}
            elif tier == "C" and not args.self_check and args.tiers is None and base != head and \
                    not diff_paths_touch_c(git("diff", "--name-only", base, head).splitlines()):
                report["tiers"][tier] = {"status": "SKIPPED", "reason": "not applicable: the diff touches no "
                                         "src/, include/, apps/one_combat*, CMakeLists.txt, cmake/ or submodule"}
            else:
                run_tiers.append(tier)

        sides = [Side(base)] if base == head else [Side(base), Side(head)]
        for side in sides:
            wanted = sorted({t for tier in run_tiers for t in TIER_TARGETS[tier]})
            present = [t for t in wanted if has_target(side.sha, t)]
            side.missing = set(wanted) - set(present)
            if present:
                side.artifacts = build(side.sha, present, args.build_jobs, log)

        for tier in run_tiers:
            needed = TIER_TARGETS[tier]
            missing = {s.sha[:12]: sorted(set(needed) & s.missing) for s in sides if set(needed) & s.missing}
            if missing:
                report["tiers"][tier] = {"status": "SKIPPED", "reason": "target missing at "
                                         + ", ".join(f"{sha} ({', '.join(t)})" for sha, t in missing.items())
                                         + ": nothing to compare"}
                log(f"{tier}: SKIPPED ({report['tiers'][tier]['reason']})")
                continue
            runs = []
            seconds = []
            for side in ([sides[0], sides[0]] if args.self_check else sides):
                log(f"{tier}: running at {side.sha[:12]}")
                started = time.monotonic()
                runs.append(run_tier(tier, side, args.jobs, args.timeout, manifest))
                seconds.append(round(time.monotonic() - started, 1))
            result = compare(runs[0], runs[1])
            failed = [k for k, e in runs[1].items() if e.get("rc") not in (0, None)] + \
                     [k for k, e in runs[0].items() if e.get("rc") not in (0, None)]
            result["seconds_per_run"] = seconds
            partial = sorted({e["reason"] for e in result["entries"].values() if e["status"] == "SKIPPED"})
            if partial and result["status"] == "IDENTICAL":
                result["reason"] = "partial, skipped: " + "; ".join(partial)
            if failed:
                result["nonzero_exit"] = sorted(set(failed))
                # A1 keeps its tests' verdicts in the compared lines (identical failures are identical
                # behaviour); every other tier must run cleanly on both sides.
                if tier != "A1":
                    result["status"] = "FAILED"
            if tier == "A2":
                result["advisory_evals_per_s"] = {k: [e.get("advisory"), runs[1][k].get("advisory")]
                                                  for k, e in runs[0].items() if k in runs[1]}
            report["tiers"][tier] = result
            (out_dir / f"{tier}.base.json").write_text(json.dumps(runs[0], indent=1, sort_keys=True), encoding="utf-8")
            (out_dir / f"{tier}.head.json").write_text(json.dumps(runs[1], indent=1, sort_keys=True), encoding="utf-8")
            status = result["status"]
            first = next((dict(e, key=k) for k, e in result["entries"].items() if e["status"] == "MISMATCH"), None)
            log(f"{tier}: {status} ({seconds} s)" + (f"; first mismatch {first}" if first else ""))

        statuses = {t: r["status"] for t, r in report["tiers"].items()}
        report["summary"] = statuses
        (out_dir / "report.json").write_text(json.dumps(report, indent=1, sort_keys=True), encoding="utf-8")
        for tier in tiers:
            r = report["tiers"][tier]
            print(f"{tier:8s} {r['status']:10s} {r.get('reason', '')}")
        print(f"report: {out_dir / 'report.json'}")
        bad = [t for t, s in statuses.items() if s not in ("IDENTICAL", "SKIPPED")]
        return 1 if bad else 0
    except (IdentityError, subprocess.CalledProcessError, OSError) as exc:
        print(f"behaviour-identity: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
