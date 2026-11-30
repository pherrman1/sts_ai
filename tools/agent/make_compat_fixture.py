#!/usr/bin/env python3
"""Writes (or re-derives and compares) the checkpoint / replay / manifest compatibility fixture
tests/fixtures/amber_compat_v1/ (refactor package H2; design: refactor plan A6 section 3.5).

The fixture is a frozen artefact set produced by the code at one commit under the live recipe's net shape and flags
(tools/az_bench/profiles/live_0p44m_s875.args): a short CPU self-play run of the 0.44M net that trains a few dozen
steps, then its final checkpoint (weights, AdamW state, counters, args, explore_state: what save_ckpt writes), its
--replay-save window (compact layout, as the live run writes it), its status.json, a few hallway fight starts from
--fight-dump, and MANIFEST.json (sha256 of every file, producing commit, exact argv, versions, and the decoded
expectations that tests/test_amber_compat.py and tools/agent/behaviour_identity.py (tiers B-*, D) read).

Shrunk against the live run only in what the design allows: device cpu, 1 worker x 1 game, 3 runs, --window 256,
--train-batch 16, --min-replay 64, --keep-fast 1 (keeps every position; the keep draws happen anyway, so play is
unchanged), the GPU-only flags dropped, and no teacher (training-only; the live teacher ckpt is not in the repo).
The net shape (0.44M) and every other recipe flag are the live ones.

  tools/seed_guard.sh is applied by this script to the self-play child. Seeds: the approved identity block
  171,000,000 + 900 .. 902 (behaviour_identity.py uses offsets 0 .. 507 of the same block).

  python tools/agent/make_compat_fixture.py --module-dir build/baselines/<sha12>          # writes the fixture
  python tools/agent/make_compat_fixture.py --module-dir DIR --compare                     # regenerate in a temp dir
        and compare the structure (state_dict keys / shapes, optimizer groups, replay layout, counter keys) with
        the committed fixture; exit 1 on a difference (the trained values differ run to run: thread timing)
  python tools/agent/make_compat_fixture.py --module-dir DIR --expect-only                 # recompute MANIFEST
        expectations of the committed files (same files, this machine / torch)

Needs a Python with torch and numpy and a Release az_bench_native (a Debug module plays ~10x slower).
The summary functions below are shared with tests/test_amber_compat.py, so the test and the writer agree.
"""

from __future__ import annotations

import argparse
import copy
import hashlib
import importlib.util
import json
import os
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / "tests" / "fixtures" / "amber_compat_v1"
SEED_GUARD = ROOT / "tools" / "seed_guard.sh"
LIVE_PROFILE = ROOT / "tools" / "az_bench" / "profiles" / "live_0p44m_s875.args"
BENCH_PROFILE = ROOT / "tools" / "az_bench" / "profiles" / "bench_a20_128.args"

SEED_BASE = 171_000_900
RUNS = 3
FIGHT_STARTS = 4
NET = "0.44M"
GPU_ONLY_FLAGS = ("--compile", "--fused-layer", "--packed-heads", "--attn-row-bounds", "--gpu-timing",
                  "--enemy-train-kernel")
# valued live options replaced or dropped (teacher: training-only, its checkpoint is not in the repo)
DROP_WITH_VALUE = ("--teacher-net", "--kickstart-mix", "--window", "--games")
SHRINK = ["--window", "256", "--games", "1", "--workers", "1", "--device", "cpu", "--train-batch", "16",
          "--min-replay", "64", "--pack-threads", "1", "--keep-fast", "1", "--max-runs", str(RUNS),
          "--hours", "1", "--ckpt-minutes", "100000"]
# deterministic training check (tests/test_amber_compat.py part c)
TRAIN_STEPS = 3
TRAIN_BATCH = 16
SAMPLE_BATCH = 64


def read_profile(path: Path) -> list[str]:
    out = []
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            out += line.split()
    return out


def strip_flags(tokens: list[str], drop_with_value=(), drop=GPU_ONLY_FLAGS) -> list[str]:
    out, skip = [], False
    for t in tokens:
        if skip:
            skip = False
            continue
        if t in drop_with_value:
            skip = True
            continue
        if t in drop:
            continue
        out.append(t)
    return out


def live_argv() -> list[str]:
    """selfplay.py argv of the producing run, paths relative to its working directory."""
    return (strip_flags(read_profile(LIVE_PROFILE), DROP_WITH_VALUE) + SHRINK
            + ["--seed-base", str(SEED_BASE), "--module-dir", "mod", "--out-dir", "run",
               "--replay-save", "run/replay", "--fight-dump", "run/fd", "--fight-dump-copies", "1",
               "--death-log", "run/d.jsonl"])


def bench_argv() -> list[str]:
    """The bench recipe (profiles/bench_a20_128.args) without GPU flags and with the fixture's net size: the base of
    behaviour_identity.py tiers B-bench / B-leaf (which add --init-net, --ascension, --max-runs, paths)."""
    return strip_flags(read_profile(BENCH_PROFILE)) + ["--net", NET]


def pinned_env(path_prefix: str) -> dict[str, str]:
    env = {k: os.environ[k] for k in ("HOME",) if k in os.environ}
    env.update({"PATH": path_prefix + os.pathsep + os.environ.get("PATH", "/usr/bin:/bin"),
                "OMP_NUM_THREADS": "1", "MKL_NUM_THREADS": "1", "OPENBLAS_NUM_THREADS": "1",
                "PYTHONHASHSEED": "0", "CUDA_VISIBLE_DEVICES": "", "LC_ALL": "C"})
    return env


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for block in iter(lambda: fh.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def load_selfplay(module_dir: str):
    sys.path.insert(0, str(module_dir))
    import az_bench_native  # noqa: F401  (TokenStore for the compact window)
    spec = importlib.util.spec_from_file_location("selfplay", ROOT / "tools" / "az_bench" / "selfplay.py")
    sp = importlib.util.module_from_spec(spec)
    sys.modules.setdefault("selfplay", sp)
    spec.loader.exec_module(sp)
    return sp, az_bench_native


# ---------------------------------------------------------------- summaries (shared with the test)

def _h(*parts: bytes) -> str:
    h = hashlib.sha256()
    for p in parts:
        h.update(p)
    return h.hexdigest()


def tensor_digest(sd: dict) -> str:
    import torch
    h = hashlib.sha256()
    for k in sorted(sd):
        v = sd[k]
        if isinstance(v, torch.Tensor):
            h.update(k.encode())
            h.update(str(v.dtype).encode())
            h.update(repr(tuple(v.shape)).encode())
            h.update(v.detach().cpu().contiguous().numpy().tobytes())
    return h.hexdigest()


def opt_digest(opt_sd: dict) -> str:
    h = hashlib.sha256()
    for pid in sorted(opt_sd["state"], key=int):
        h.update(str(pid).encode())
        h.update(tensor_digest(opt_sd["state"][pid]).encode())
    return h.hexdigest()


def decode_explore_state(blob: bytes) -> dict:
    """RunDriver::exploreState() decoded (az_run_driver.cpp): the item map is an unordered_map, so its byte order
    can change without any change in meaning; this form is canonical (items sorted by key)."""
    blob, pos = bytes(blob), 0

    def get(fmt):
        nonlocal pos
        v = struct.unpack_from("<" + fmt, blob, pos)
        pos += struct.calcsize("<" + fmt)
        return v[0] if len(v) == 1 else v
    if blob[:8] != b"STSEXPL1":
        raise ValueError("not an explore state")
    pos = 8
    out = {"clean_keys": get("i"), "games": get("q")}
    out["buckets"] = sorted(list(get("iII")) for _ in range(get("I")))
    items = []
    for _ in range(get("I")):
        key, natural, runs = get("i"), get("q"), get("q")
        items.append([key, natural, runs, [list(get("HI")) for _ in range(get("I"))]])
    if pos != len(blob):
        raise ValueError("explore state has trailing bytes")
    out["items"] = sorted(items)
    return out


def ckpt_summary(ck: dict) -> dict:
    opt = ck["opt"]
    counters = {k: v for k, v in ck["counters"].items() if k != "wall"}
    es = ck.get("explore_state")
    return {
        "top_keys": sorted(ck),
        "net": {k: [list(v.shape), str(v.dtype)] for k, v in sorted(ck["net"].items())},
        "net_sha256": tensor_digest(ck["net"]),
        "opt_groups": [{"n": len(g["params"]), **{k: g[k] for k in sorted(g) if k in ("lr_scale", "weight_decay")}}
                       for g in opt["param_groups"]],
        "opt_state_entries": len(opt["state"]),
        "opt_state_keys": sorted({k for s in opt["state"].values() for k in s}),
        "opt_sha256": opt_digest(opt),
        "counters": counters,
        "net_size": list(ck["net_size"]),
        "explore_state": None if es is None else {
            "bytes": len(es), "decoded_sha256": _h(json.dumps(decode_explore_state(es), sort_keys=True).encode())},
        "args_keys": sorted(ck["args"]),
    }


def make_replay(sp, native, args: dict):
    """The window exactly as selfplay.main() builds it from these (checkpoint) args."""
    amber = args["utility"] in ("amber", "amber2", "amber2-root")
    ema_lam = 0.5 ** (1.0 / args["value_ema_halflife"]) if args["value_ema_halflife"] > 0 else 0.0
    return sp.Replay(args["window"], hp_floors=56 if amber else 0, soft_outcome=ema_lam > 0,
                     compact=args["compact_samples"], dict_tokens_per_sample=args["replay_dict_tokens"],
                     token_store=native.TokenStore if args["compact_samples"] else None,
                     tokens_per_sample=args["replay_tokens_per_sample"],
                     actions_per_sample=args["replay_actions_per_sample"],
                     compress_targets=args["compress_targets"], soft_bytes_per_sample=args["replay_soft_bytes"],
                     hp_runs_per_sample=args["replay_hp_runs"], hp_soft=bool(args["hp_ema_search"]),
                     hp_bytes_per_sample=args["replay_hp_bytes"],
                     aux_slots=sp.AUX_SLOTS if args["aux_fights"] else 0)


def batch_digest(b: dict) -> str:
    import numpy as np
    h = hashlib.sha256()
    for k in sorted(b):
        v = np.ascontiguousarray(b[k])
        h.update(k.encode())
        h.update(str(v.dtype).encode())
        h.update(repr(v.shape).encode())
        h.update(v.tobytes())
    return h.hexdigest()


def replay_summary(sp, replay, args: dict) -> dict:
    import numpy as np
    arrays = {k: v for k, v in sorted(replay._arrays().items())}
    h = hashlib.sha256()
    for k, v in arrays.items():
        h.update(k.encode())
        h.update(np.ascontiguousarray(v).tobytes())
    if replay.compact:
        for v in replay.store.views():
            h.update(np.ascontiguousarray(v).tobytes())
        h.update(np.ascontiguousarray(replay.store.refs()).tobytes())
    j = (replay.s_tail + np.arange(len(replay))) % replay.cs
    meta = {k: replay.meta[k][j] for k in ("outcome", "floor", "combat", "has_policy")}
    batch = replay.sample(np.random.default_rng(0), SAMPLE_BATCH, args["policy_frac"], packed=args["train_packed"])
    return {
        "samples": len(replay), "added": int(replay.added),
        "scalars": {k: int(getattr(replay, k)) for k in replay._SCALARS},
        "layout_sha256": _h(json.dumps(replay._layout(), sort_keys=True).encode()),
        "arrays_sha256": h.hexdigest(),
        "stats": {"combat": int(meta["combat"].sum()), "has_policy": int(meta["has_policy"].sum()),
                  "floor_max": int(meta["floor"].max()), "floor_sum": int(meta["floor"].sum()),
                  "outcome_sum": int(meta["outcome"].sum())},
        "sample_batch_sha256": batch_digest(batch),
    }


def build_trainer(sp, ck: dict):
    """Net and AdamW as selfplay.main() builds them for this checkpoint's args (CPU, no GPU kernels), loaded strictly
    (the net) and through load_opt_state (the optimizer)."""
    import torch
    a = ck["args"]
    d, layers = ck["net_size"]
    hp_floors = 56 if a["utility"] in ("amber", "amber2", "amber2-root") else 1
    net = sp.net_like_ckpt(d, layers, hp_floors, a["w_soft_policy"] > 0, a)
    net.sdpa = True
    missing, unexpected = net.load_state_dict(ck["net"], strict=True)
    main_params = [p for n, p in net.named_parameters() if not sp.extra_param(n)]
    aux_params = [p for n, p in net.named_parameters() if n.startswith("aux_fight.")]
    enemy_params = [p for n, p in net.named_parameters() if n in ("enemy_bias", "enemy_gate")]
    fix_groups = [{"params": [p]} for n, p in net.named_parameters() if n in sp.amber_net.INPUT_FIX_PARAMS]
    opt = torch.optim.AdamW([{"params": main_params}] + ([{"params": aux_params}] if aux_params else [])
                            + ([{"params": enemy_params, "lr_scale": a["enemy_lr_scale"], "weight_decay": 0.0}]
                               if enemy_params else []) + fix_groups,
                            lr=a["lr"], weight_decay=a["weight_decay"])
    # a copy: Optimizer.load_state_dict keeps the given tensors when dtype and device match, so AdamW would update
    # the checkpoint's moments in place
    sp.load_opt_state(opt, copy.deepcopy(ck["opt"]))
    return net, opt, (list(missing), list(unexpected))


def train_steps(sp, ck: dict, replay, steps=TRAIN_STEPS, batch=TRAIN_BATCH) -> dict:
    """Resume from the checkpoint and train `steps` steps on the fixture window the way train_loop does (same lr
    schedule, losses, clipping; no teacher, CPU fp32), single-threaded with fixed seeds: the digest of the weights
    and optimizer state after them."""
    import numpy as np
    import torch
    torch.manual_seed(0)
    a = ck["args"]
    net, opt, _ = build_trainer(sp, ck)
    net.train()
    rng = np.random.default_rng(1)
    step = int(ck["counters"]["step"])
    losses = []
    for _ in range(steps):
        b = replay.sample(rng, batch, a["policy_frac"], packed=a["train_packed"])
        bt = sp.to_torch(b, torch.device("cpu"))
        lr = a["lr"] * min(1.0, (step + 1) / max(1, a["warmup_steps"])) \
            * sp.lr_anneal_factor(step, ck["counters"].get("lr_anneal"))
        for g in opt.param_groups:
            g["lr"] = lr * g.get("lr_scale", 1.0)
        with torch.enable_grad():
            loss, _parts = sp.losses(net, bt, a["w_policy"], a["w_outcome"], a["w_hp"], a["w_hp_floor"],
                                     a["w_soft_policy"], a["w_aux"])
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(net.parameters(), 1.0)
        opt.step()
        step += 1
        losses.append(float(loss.detach()))
    return {"steps": steps, "batch": batch, "losses": losses, "net_sha256": tensor_digest(net.state_dict()),
            "opt_sha256": opt_digest(opt.state_dict())}


def fights_summary(native, path: Path) -> dict:
    snaps = native.GameState.load_snapshots(str(path))
    return {"count": len(snaps), "floors": [int(f) for f, _, _ in snaps], "copies": [int(c) for _, c, _ in snaps],
            "hp": [int(s.hp) for _, _, s in snaps], "ascension": [int(s.ascension) for _, _, s in snaps]}


def environment() -> dict:
    import numpy
    import torch
    cpu = ""
    try:
        for line in open("/proc/cpuinfo", encoding="utf-8"):
            if line.startswith("model name"):
                cpu = line.split(":", 1)[1].strip()
                break
    except OSError:
        pass
    return {"python": platform.python_version(), "torch": torch.__version__, "numpy": numpy.__version__,
            "machine": platform.machine(), "cpu": cpu}


def expectations(fixture: Path, module_dir: str) -> dict:
    import torch
    torch.set_num_threads(1)
    sp, native = load_selfplay(module_dir)
    ck = torch.load(fixture / "ckpt.pt", map_location="cpu", weights_only=True)
    replay = make_replay(sp, native, ck["args"])
    replay.check_layout(str(fixture / "replay"))
    replay.load(str(fixture / "replay"))
    net, _, (missing, unexpected) = build_trainer(sp, ck)
    if missing or unexpected:
        raise SystemExit(f"fixture checkpoint does not load strictly: missing {missing} unexpected {unexpected}")
    with torch.no_grad():
        net.eval()
        b = sp.to_torch(replay.sample(__import__("numpy").random.default_rng(2), SAMPLE_BATCH), torch.device("cpu"))
        outs = net(b)
    forward = {"sha256": _h(*[o.float().contiguous().numpy().tobytes() for o in outs if o is not None]),
               "sums": [float(o.float().sum()) for o in outs if o is not None]}
    return {"ckpt": ckpt_summary(ck), "replay": replay_summary(sp, replay, ck["args"]),
            "forward": forward, "train": train_steps(sp, ck, replay),
            "fights": fights_summary(native, fixture / "fights.states"), "env": environment()}


# ---------------------------------------------------------------- producing run

def produce(work: Path, module_dir: Path, log) -> dict:
    """Plays the producing run in work/ (cwd; relative paths, so no absolute path enters the artefacts)."""
    work.mkdir(parents=True, exist_ok=True)
    (work / "mod").symlink_to(module_dir.resolve())
    argv = [sys.executable, str(ROOT / "tools" / "az_bench" / "selfplay.py"), *live_argv()]
    log("producing run: " + " ".join(argv[2:]))
    r = subprocess.run(["bash", str(SEED_GUARD), *argv], cwd=work, env=pinned_env(str(Path(sys.executable).parent)),
                       text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (work / "log.txt").write_text(r.stdout, encoding="utf-8")
    if r.returncode != 0:
        raise SystemExit(f"producing run failed (rc {r.returncode}):\n{r.stdout[-3000:]}")
    final = [json.loads(ln) for ln in r.stdout.splitlines() if ln.startswith('{"final_checkpoint"')]
    if not final or final[-1]["errors"]:
        raise SystemExit(f"producing run: no clean final checkpoint:\n{r.stdout[-3000:]}")
    return final[-1]


def assemble(work: Path, out: Path, final: dict) -> None:
    run = work / "run"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    shutil.copy2(work / final["final_checkpoint"], out / "ckpt.pt")
    shutil.copytree(run / "replay", out / "replay")
    shutil.copy2(run / "status.json", out / "status.json")
    # fight starts: the first FIGHT_STARTS records of the dump, in seed order (the GameContextBinary record stream
    # that GameState.load_snapshots reads; records concatenate)
    recs, index = [], [json.loads(x) for x in (run / "fd" / "index.jsonl").read_text().splitlines() if x.strip()]
    for path in sorted((run / "fd").glob("S-*.states")):
        data, at = path.read_bytes(), 0
        while at < len(data):
            n = struct.unpack_from("<III", data, at)[2]
            recs.append(data[at:at + 12 + n])
            at += 12 + n
    if len(recs) < FIGHT_STARTS:
        raise SystemExit(f"only {len(recs)} fight starts dumped, need {FIGHT_STARTS}")
    (out / "fights.states").write_bytes(b"".join(recs[:FIGHT_STARTS]))
    index.sort(key=lambda r: (r["seed"], r["floor"], r["copy"]))
    (out / "fights_index.jsonl").write_text("".join(json.dumps(r) + "\n" for r in index[:FIGHT_STARTS]))


def write_manifest(out: Path, argv: list[str], producer: str, expect: dict) -> dict:
    import torch
    ck = torch.load(out / "ckpt.pt", map_location="cpu", weights_only=True)
    files = {}
    for p in sorted(out.rglob("*")):
        if p.is_file() and p.name != "MANIFEST.json":
            files[str(p.relative_to(out))] = {"sha256": sha256_file(p), "bytes": p.stat().st_size}
    manifest = {
        "format": "amber_compat_v1",
        "producer": {"commit": producer, "tool": "tools/agent/make_compat_fixture.py", **expect["env"]},
        "argv": argv, "cwd_layout": "mod -> Release az_bench_native dir; run -> out dir",
        "env": {"OMP_NUM_THREADS": "1", "MKL_NUM_THREADS": "1", "OPENBLAS_NUM_THREADS": "1", "PYTHONHASHSEED": "0",
                "CUDA_VISIBLE_DEVICES": ""},
        "seeds": {"seed_base": SEED_BASE, "runs": RUNS},
        "net": NET,
        "counters": dict(ck["counters"]),
        "bench_argv": bench_argv(),
        "files": files,
        "total_bytes": sum(f["bytes"] for f in files.values()),
        "expect": {k: v for k, v in expect.items() if k != "env"},
    }
    (out / "MANIFEST.json").write_text(json.dumps(manifest, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    return manifest


STRUCTURAL = (("ckpt", "top_keys"), ("ckpt", "net"), ("ckpt", "opt_groups"), ("ckpt", "opt_state_keys"),
              ("ckpt", "net_size"), ("ckpt", "args_keys"), ("replay", "layout_sha256"))


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--module-dir", required=True, type=Path, help="directory of a Release az_bench_native")
    ap.add_argument("--out", type=Path, default=FIXTURE)
    ap.add_argument("--work", type=Path, help="producing run directory (default: a temp dir)")
    ap.add_argument("--compare", action="store_true", help="regenerate in a temp dir, compare the structure")
    ap.add_argument("--expect-only", action="store_true", help="recompute the expectations of --out's files")
    args = ap.parse_args(argv)
    log = lambda m: print(f"[compat-fixture] {m}", flush=True)  # noqa: E731
    producer = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True, stdout=subprocess.PIPE,
                              check=True).stdout.strip()
    if args.expect_only:
        mpath = args.out / "MANIFEST.json"
        old = json.loads(mpath.read_text()) if mpath.exists() else {"argv": live_argv(),
                                                                     "producer": {"commit": producer}}
        expect = expectations(args.out, str(args.module_dir))
        write_manifest(args.out, old["argv"], old["producer"]["commit"], expect)
        log(f"expectations rewritten in {args.out / 'MANIFEST.json'}")
        return 0
    with tempfile.TemporaryDirectory(prefix="amber-compat-") as tmp:
        work = args.work or Path(tmp) / "work"
        out = Path(tmp) / "fixture" if args.compare else args.out
        final = produce(work, args.module_dir, log)
        assemble(work, out, final)
        # expectations in a fresh process: no state of the producing run, one torch thread
        r = subprocess.run([sys.executable, __file__, "--module-dir", str(args.module_dir), "--out", str(out),
                            "--expect-only"], env=pinned_env(str(Path(sys.executable).parent)))
        if r.returncode != 0:
            return r.returncode
        old = json.loads((out / "MANIFEST.json").read_text())
        old["argv"], old["producer"]["commit"] = live_argv(), producer
        (out / "MANIFEST.json").write_text(json.dumps(old, indent=1, sort_keys=True) + "\n", encoding="utf-8")
        if args.compare:
            ref = json.loads((args.out / "MANIFEST.json").read_text())["expect"]
            bad = [f"{a}.{b}" for a, b in STRUCTURAL if ref[a][b] != old["expect"][a][b]]
            log("structure " + ("differs: " + ", ".join(bad) if bad else "identical") + " (trained values are not "
                "compared: thread timing decides how many steps the producing run trains)")
            return 1 if bad else 0
        log(f"fixture written to {out}: {old['total_bytes']:,} bytes")
        for name, f in old["files"].items():
            log(f"  {name}: {f['bytes']:,} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
