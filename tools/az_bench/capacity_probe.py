"""Offline capacity probe (2026-11-21): is the stage 1 self-play net capacity-limited?

Trains AmberNet sizes from scratch on one fixed sample of a saved replay window (selfplay.py --replay-save), with the
training step of selfplay.py's trainer (same losses and weights, AdamW, warmup, grad clip 1.0, bf16 autocast on CUDA),
the same sample budget and the same batch sequence for every net, and logs held-out losses per head and the top-1
agreement with the search policy. A clearly lower held-out loss of the larger net at an equal budget means the small net
is capacity-limited on this data; equal losses mean a larger net would mostly cost inference speed.

Read-only on the replay: every array is opened with np.load(mmap_mode="r"), so the window is never copied into memory;
the pages a batch touches go through the page cache (reclaimable). Held-out split by run (the sample's run counter,
hp_ref), so no run has samples on both sides.

  python3 tools/az_bench/capacity_probe.py --replay ~/Documents/sts/stage1/amber_scratch/replay \
      --samples 2000000 --budget 20000000 --nets 0.44M,1.2M --out probe.json

--nets takes amber_net.SIZES keys or DxL (width x layers; heads = D // 32). --init-ckpt CKPT adds a reference row:
the 0.44M net from that checkpoint, evaluated before and after the same budget (its held-out samples were seen by the
live run, so it is a reference, not an unseen test). --infer-bench times the plain inference forward (fp16, eval mode,
padded flat layout, not selfplay.py's packed kernels) per net on the device. Aborts when MemAvailable falls below
--min-avail-gb (checked at start and at every eval).
"""

import argparse
import importlib.util
import json
import math
import os
import sys
import time

import numpy as np
import torch

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("az_selfplay", os.path.join(HERE, "selfplay.py"))
sp = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(sp)
amber_net = sp.amber_net


def mem_available_gb():
    try:
        with open("/proc/meminfo") as fh:
            for line in fh:
                if line.startswith("MemAvailable:"):
                    return int(line.split()[1]) / 2 ** 20
    except OSError:
        pass
    return float("nan")


class ReplayView(sp.Replay):
    """A saved window opened read-only by memory map, sampled with Replay._gather (same batches as the trainer)."""

    def __init__(self, path):   # noqa: super().__init__ would allocate the window
        with open(os.path.join(path, "state.json")) as fh:
            state = json.load(fh)
        lay = state["layout"]
        if not lay["compact"]:
            raise ValueError("capacity_probe: only --compact-samples windows are supported")
        ld = lambda n: np.load(os.path.join(path, n + ".npy"), mmap_mode="r")
        for k in lay["arrays"]:
            if not k.startswith("meta."):
                setattr(self, k, ld(k))
        self.meta = {k[5:]: ld(k) for k in lay["arrays"] if k.startswith("meta.")}
        self.compact, self.compress = True, lay["compress"]
        self.hp_runs, self.soft_q = lay["hp_runs"], lay["soft_q"]
        self.soft_outcome = None
        self.store = None
        self.tok_type, self.ids = ld("store.tok_type"), ld("store.ids")
        self.f = ld("store.f").view(np.float16)
        self.cs, self.ci, self.ca = len(self.ntok), len(self.tok_idx), len(self.a_type)
        self.cr, self.cq = len(self.hpr), len(self.sq)
        for k, v in state["scalars"].items():
            setattr(self, k, v)
        self.extra = state.get("extra", {})
        self.file_bytes = sum(os.path.getsize(os.path.join(path, n)) for n in os.listdir(path))

    def live_positions(self):
        return (self.s_tail + np.arange(self.s_head - self.s_tail)) % self.cs

    def batch(self, j):
        return self._gather(np.asarray(j))


def split_by_run(rv, n_samples, holdout, rng):
    """(train positions, held-out positions): whole runs drawn at random until n_samples, held out by a hash of the
    run counter (holdout share of the runs)."""
    pos = rv.live_positions()
    run = np.asarray(rv.hp_ref[pos])
    order = np.argsort(run, kind="stable")
    run_s, pos_s = run[order], pos[order]
    starts = np.flatnonzero(np.concatenate([[True], run_s[1:] != run_s[:-1]]))
    ends = np.append(starts[1:], len(run_s))
    pick = rng.permutation(len(starts))
    take = np.searchsorted(np.cumsum((ends - starts)[pick]), n_samples) + 1
    pick = pick[:take]
    held = ((run_s[starts[pick]] * 2654435761) % 1000) < int(round(holdout * 1000))
    cat = lambda sel: (np.concatenate([pos_s[starts[i]:ends[i]] for i in sel]) if len(sel)
                       else np.zeros(0, np.int64))
    return cat(pick[~held]), cat(pick[held]), int(take), int(held.sum())


def make_net(spec, dev, soft_policy, ck_args=None):
    """ck_args (a checkpoint's saved selfplay.py args, --arch-ckpt / the teacher's own): the net with that run's
    optional parts and input options (selfplay.net_like_ckpt); None: the plain net."""
    d, layers = amber_net.SIZES.get(spec) or tuple(int(x) for x in spec.split("x")[:2])
    if ck_args is None:
        net = amber_net.AmberNet(d=d, layers=layers, hp_floors=56, soft_policy=soft_policy).to(dev)
    else:
        net = sp.net_like_ckpt(d, layers, 56, soft_policy, ck_args).to(dev)
    net.sdpa = True
    return net, (d, layers, max(1, d // 32))


def evaluate(net, batches, args, dev):
    """Mean held-out loss parts over the fixed held-out batches (training-mode forward for the soft head; the net has
    no dropout) and the top-1 agreement of the policy head with the search policy on samples with a policy."""
    net.train()
    tot, n_rows, agree, n_pol = {}, 0, 0, 0
    with torch.no_grad():
        for b in batches:
            bt = sp.to_torch(b, dev)
            with amp_ctx(dev):
                _, parts = sp.losses(net, bt, args.w_policy, args.w_outcome, args.w_hp, args.w_hp_floor,
                                     args.w_soft_policy, args.w_aux)
                logits = net(bt)[0]
            B = len(b["outcome"])
            for k, v in parts.items():
                tot[k] = tot.get(k, 0.0) + float(v) * B
            n_rows += B
            has = bt["has_policy"].bool()
            if has.any():
                pa = logits.float().masked_fill(~bt["a_mask"], -1e9).argmax(-1)
                ta = bt["policy"].argmax(-1)
                agree += int(((pa == ta) & has).sum())
                n_pol += int(has.sum())
    out = {k: round(v / n_rows, 5) for k, v in tot.items()}
    out["top1"] = round(agree / max(1, n_pol), 5)
    return out


HEAD_PREFIXES = ("pol.", "pol_soft.", "outcome.", "hp.", "hp_floor.", "aux_fight.")
HEAD_WEIGHTS = ("w_policy", "w_soft_policy", "w_outcome", "w_hp", "w_hp_floor", "w_aux")


def grad_share(net, rv, batches, args, dev):
    """Per-head share of the squared norm of the mean shared-trunk gradient (the method of
    docs/experiments/evidence/heads_20261127/softpol_probe.py part (a)): for each weighted loss term alone (the
    run's own weight, the others 0), the gradient on every parameter outside the heads' own MLPs, averaged over the
    fixed batches (ring positions; each one gathered in --grad-share-micro row micro-batches, the loss weighted by
    rows, so the batch fits an 8 GB GPU); share_sq = |mean grad_h|^2 / sum over heads. Same autocast as the training
    step. Read-only on the net."""
    shared = [p_ for n_, p_ in net.named_parameters() if not n_.startswith(HEAD_PREFIXES)]
    W = {k: getattr(args, k) for k in HEAD_WEIGHTS}
    net.train()
    mean = {}
    for h in HEAD_WEIGHTS:
        if W[h] == 0:
            continue
        acc = None
        for b in batches:
            net.zero_grad(set_to_none=True)
            rows = len(b)
            mb = max(1, args.grad_share_micro)
            for i in range(0, rows, mb):   # micro-batches: a full fp32 2048-row backward does not fit an 8 GB GPU
                part = rv.batch(b[i:i + mb])
                bt = sp.to_torch(part, dev)
                with torch.enable_grad(), amp_ctx(dev):   # as the training step (bf16 autocast on CUDA)
                    loss, _ = sp.losses(net, bt, **{k: (W[k] if k == h else 0.0) for k in HEAD_WEIGHTS})
                (loss * (len(part["outcome"]) / rows)).backward()
            g = torch.cat([(p_.grad if p_.grad is not None else torch.zeros_like(p_)).flatten().float()
                           for p_ in shared])
            acc = g if acc is None else acc + g
        if acc is not None:
            mean[h] = acc / len(batches)
    net.zero_grad(set_to_none=True)
    tot = sum(float((g ** 2).sum()) for g in mean.values()) or float("nan")
    cos = lambda a, b: float((a @ b) / (a.norm() * b.norm() + 1e-30))
    out = {"batches": len(batches), "shared_params": int(sum(p_.numel() for p_ in shared)), "heads": {}}
    for h, g in mean.items():
        out["heads"][h] = {"weight": W[h], "norm_mean_grad": float(g.norm()), "share_sq": float((g ** 2).sum()) / tot,
                           "cos_policy": cos(g, mean["w_policy"]) if "w_policy" in mean else None,
                           "cos_outcome": cos(g, mean["w_outcome"]) if "w_outcome" in mean else None}
    return out


def per_run_eval(net, rv, positions, args, dev):
    """Held-out loss parts per run (run counter hp_ref) on the given positions: {run: {"n": rows, part: mean}}, for a
    paired bootstrap over runs between two probe outputs with the same --seed (same split)."""
    run = np.asarray(rv.hp_ref[positions])
    net.train()
    out = {}
    with torch.no_grad():
        for r in np.unique(run):
            sel = positions[run == r]
            row = {"n": int(len(sel))}
            for i in range(0, len(sel), args.batch):
                b = rv.batch(sel[i:i + args.batch])
                bt = sp.to_torch(b, dev)
                with amp_ctx(dev):
                    _, parts = sp.losses(net, bt, args.w_policy, args.w_outcome, args.w_hp, args.w_hp_floor,
                                         args.w_soft_policy, args.w_aux)
                for k, v in parts.items():
                    row[k] = row.get(k, 0.0) + float(v) * len(b["outcome"])
            out[str(int(r))] = {k: (v if k == "n" else round(v / row["n"], 6)) for k, v in row.items()}
    return out


def amp_ctx(dev):
    return torch.autocast(dev.type, dtype=torch.bfloat16, enabled=dev.type == "cuda")


def train_one(name, net, rv, train_pos, held_batches, args, dev, log, teacher=None):
    if args.arch_ckpt or args.teacher_arch:   # the live run's optimizer groups (selfplay.py main)
        named = list(net.named_parameters())
        groups = [{"params": [p_ for n_, p_ in named if not sp.extra_param(n_)]}]
        aux_p = [p_ for n_, p_ in named if n_.startswith("aux_fight.")]
        enemy_p = [p_ for n_, p_ in named if n_ in ("enemy_bias", "enemy_gate")]
        groups += [{"params": aux_p}] if aux_p else []
        groups += [{"params": enemy_p, "lr_scale": args.enemy_lr_scale, "weight_decay": 0.0}] if enemy_p else []
        groups += [{"params": [p_]} for n_, p_ in named if n_ in amber_net.INPUT_FIX_PARAMS]
        opt = torch.optim.AdamW(groups, lr=args.lr, weight_decay=args.weight_decay)
    else:
        opt = torch.optim.AdamW(net.parameters(), lr=args.lr, weight_decay=args.weight_decay)
    steps = max(1, args.budget // args.batch)
    rng = np.random.default_rng(args.seed + 1 if args.batch_seed < 0 else args.batch_seed)   # same sequence for every net
    curve = [{"step": 0, "samples": 0, **evaluate(net, held_batches, args, dev)}]
    log(name, curve[-1])
    grads, grad_at, grad_batches = [], set(), []
    if args.grad_share_at:   # fixed training batches, the same for every net and every point
        grad_at = {int(round(float(f) * steps)) for f in args.grad_share_at.split(",") if f.strip()}
        g_rng = np.random.default_rng(args.seed + 7)
        grad_batches = [train_pos[g_rng.integers(0, len(train_pos), args.batch)]
                        for _ in range(args.grad_share_batches)]

    def grad_point(step):
        if step in grad_at:
            grads.append({"step": step, **grad_share(net, rv, grad_batches, args, dev)})
            log(name, {"grad_share_step": step, **{h: round(v["share_sq"], 8) for h, v in grads[-1]["heads"].items()}})

    grad_point(0)
    t0, t_data, skipped = time.time(), 0.0, 0
    for step in range(steps):
        ta = time.time()
        b = rv.batch(train_pos[rng.integers(0, len(train_pos), args.batch)])
        bt = sp.to_torch(b, dev)
        t_data += time.time() - ta
        for g in opt.param_groups:
            g["lr"] = args.lr * g.get("lr_scale", 1.0) * min(1.0, (step + 1) / max(1, args.warmup_steps))
        if teacher is not None and args.teacher_mix > 0:   # distillation pretraining: selfplay.py kickstart targets
            with torch.no_grad(), amp_ctx(dev):
                bt = sp.kickstart_targets(bt, teacher(bt), args.teacher_mix)
        net.train()
        with torch.enable_grad(), amp_ctx(dev):
            loss, _ = sp.losses(net, bt, args.w_policy, args.w_outcome, args.w_hp, args.w_hp_floor,
                                args.w_soft_policy, args.w_aux)
        opt.zero_grad(set_to_none=True)
        loss.backward()
        gn = torch.nn.utils.clip_grad_norm_(net.parameters(), 1.0)
        if not (math.isfinite(float(gn)) and math.isfinite(float(loss))):
            opt.zero_grad(set_to_none=True)
            skipped += 1
            continue
        opt.step()
        if step + 1 in grad_at and step + 1 > 0:
            grad_point(step + 1)
        if (step + 1) % args.eval_every == 0 or step + 1 == steps:
            avail = mem_available_gb()
            if avail < args.min_avail_gb:
                raise SystemExit(f"capacity_probe: MemAvailable {avail:.2f} GB < {args.min_avail_gb} GB, stopping")
            el = time.time() - t0
            curve.append({"step": step + 1, "samples": (step + 1) * args.batch,
                          "samples_per_s": round((step + 1) * args.batch / el, 1),
                          "data_share": round(t_data / el, 3), "mem_avail_gb": round(avail, 2),
                          **evaluate(net, held_batches, args, dev)})
            log(name, curve[-1])
    return curve, skipped, time.time() - t0, grads


def infer_bench(net, batches, dev, reps):
    """ms per batch of the plain inference forward (fp16 on CUDA, eval mode, padded flat layout)."""
    m = net.eval()
    if dev.type == "cuda":
        m = m.half()
    bts = [sp.to_torch(b, dev) for b in batches]
    if dev.type == "cuda":
        for bt in bts:
            bt["f"], bt["a_f"] = bt["f"].half(), bt["a_f"].half()
    with torch.inference_mode():
        for bt in bts[:2]:
            m(bt)
        if dev.type == "cuda":
            torch.cuda.synchronize()
        t = time.time()
        for _ in range(reps):
            for bt in bts:
                m(bt)
        if dev.type == "cuda":
            torch.cuda.synchronize()
    return round((time.time() - t) * 1000 / (reps * len(bts)), 3)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--replay", required=True, help="a window saved by selfplay.py --replay-save (read-only)")
    ap.add_argument("--samples", type=int, default=2_000_000, help="samples drawn (whole runs) from the window")
    ap.add_argument("--holdout", type=float, default=0.05, help="share of the drawn runs held out")
    ap.add_argument("--eval-samples", type=int, default=20_000, help="held-out samples evaluated (fixed set)")
    ap.add_argument("--budget", type=int, default=20_000_000, help="training samples per net (steps x batch)")
    ap.add_argument("--nets", default="0.44M,1.2M", help="amber_net.SIZES keys or DxL, comma-separated")
    ap.add_argument("--init-ckpt", default="", help="reference: the 0.44M net from this checkpoint ('net')")
    ap.add_argument("--batch", type=int, default=1024)
    ap.add_argument("--lr", type=float, default=1e-3)
    ap.add_argument("--weight-decay", type=float, default=1e-4)
    ap.add_argument("--warmup-steps", type=int, default=500)
    ap.add_argument("--w-policy", type=float, default=1.0)
    ap.add_argument("--w-outcome", type=float, default=1.0)
    ap.add_argument("--w-hp", type=float, default=1.0)
    ap.add_argument("--w-hp-floor", type=float, default=1.0)
    ap.add_argument("--w-soft-policy", type=float, default=8.0, help="as the live run (--w-soft-policy 8)")
    ap.add_argument("--eval-every", type=int, default=1000, help="steps between held-out evaluations")
    ap.add_argument("--infer-bench", action="store_true", help="time the inference forward per net (use with cuda)")
    ap.add_argument("--infer-rows", type=int, default=1280, help="rows per inference batch (live run ~1280)")
    ap.add_argument("--min-avail-gb", type=float, default=3.0)
    ap.add_argument("--threads", type=int, default=0, help="torch CPU threads (0 = torch default)")
    ap.add_argument("--device", default="cpu", help="cpu (default, safe next to a live run) or cuda")
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--batch-seed", type=int, default=-1, help="seed of the batch sequence (default --seed + 1); "
                    "a chained --init-student continuation keeps --seed (same split) and changes this")
    ap.add_argument("--out", default="capacity_probe.json")
    ap.add_argument("--teacher-ckpt", default="", help="pretraining with the teacher's prediction mixed into the "
                    "labels (selfplay.py --kickstart-mix targets) with weight --teacher-mix")
    ap.add_argument("--teacher-net", default="0.44M")
    ap.add_argument("--init-student", default="", help="start the --nets net from this saved net instead of scratch")
    ap.add_argument("--teacher-mix", type=float, default=0.5)
    ap.add_argument("--arch-ckpt", default="", help="build the --nets nets with this checkpoint's optional parts and "
                    "input options (enemy tokens, aux head, intent emb, ...; selfplay.net_like_ckpt) and the live "
                    "optimizer groups, so a saved net can continue in that run (--init-net)")
    ap.add_argument("--teacher-arch", action="store_true", help="build the --nets nets like the teacher "
                    "(--arch-ckpt = --teacher-ckpt)")
    ap.add_argument("--w-aux", type=float, default=1.0, help="--aux-fights head loss weight (as selfplay.py; only "
                    "for nets with the aux head)")
    ap.add_argument("--enemy-lr-scale", type=float, default=0.1, help="as selfplay.py (--arch-ckpt nets only)")
    ap.add_argument("--save-nets", action="store_true",
                    help="save each trained net as <out stem>.<net>.pt ({'net': state_dict, ...}; --init-net loadable)")
    ap.add_argument("--grad-share-at", default="", help="fractions of the run's steps (e.g. 0,0.5,1) at which to log "
                    "each head's share of the mean shared-trunk gradient (softpol_probe part (a)); default off")
    ap.add_argument("--grad-share-batches", type=int, default=16, help="fixed training batches per --grad-share-at point")
    ap.add_argument("--grad-share-micro", type=int, default=256, help="rows per micro-batch in the gradient share")
    ap.add_argument("--per-run-eval", action="store_true", help="store held-out loss parts per run (for a paired "
                    "bootstrap between two outputs with the same --seed)")
    args = ap.parse_args(argv)
    if args.threads:
        torch.set_num_threads(args.threads)
    dev = torch.device(args.device)

    rv = ReplayView(args.replay)
    live = rv.s_head - rv.s_tail
    rng = np.random.default_rng(args.seed)
    train_pos, held_pos, n_runs, n_held = split_by_run(rv, min(args.samples, live), args.holdout, rng)
    held_eval = held_pos[rng.permutation(len(held_pos))[:args.eval_samples]]
    share = (len(train_pos) + len(held_pos)) / max(1, live)
    est = {"index_arrays_gb": round((rv.hp_ref.nbytes + 4 * live * 8 + 2 * (len(train_pos) + len(held_pos)) * 8)
                                    / 2 ** 30, 2),
           "page_cache_upper_gb": round(rv.file_bytes / 2 ** 30, 2),
           "page_cache_typical_gb": round(rv.file_bytes * min(1.0, share + 0.4) / 2 ** 30, 2),
           "torch_and_batches_gb": 1.5}
    avail = mem_available_gb()
    print(f"# replay {args.replay}: {live} live samples, step {rv.extra.get('step')}, files "
          f"{rv.file_bytes / 2 ** 30:.2f} GB (memory-mapped, read-only)", flush=True)
    print(f"# drawn {n_runs} runs ({n_held} held out): {len(train_pos)} train / {len(held_pos)} held-out samples, "
          f"eval on {len(held_eval)}", flush=True)
    print(f"# memory estimate: anonymous ~{est['index_arrays_gb'] + est['torch_and_batches_gb']:.1f} GB "
          f"(index arrays {est['index_arrays_gb']} + torch/batches ~{est['torch_and_batches_gb']}); page cache "
          f"(reclaimable) typically ~{est['page_cache_typical_gb']} GB, at most {est['page_cache_upper_gb']} GB; "
          f"MemAvailable now {avail:.2f} GB", flush=True)
    if avail < args.min_avail_gb:
        raise SystemExit(f"capacity_probe: MemAvailable {avail:.2f} GB < {args.min_avail_gb} GB, not starting")
    held_batches = [rv.batch(held_eval[i:i + args.batch]) for i in range(0, len(held_eval), args.batch)]

    logf = open(os.path.splitext(args.out)[0] + ".log.jsonl", "w")

    def log(name, row):
        print(json.dumps({"net": name, **row}), flush=True)
        logf.write(json.dumps({"net": name, **row}) + "\n")
        logf.flush()

    soft = args.w_soft_policy > 0
    teacher = None
    if args.teacher_ckpt:
        t_ck = torch.load(args.teacher_ckpt, map_location=dev, weights_only=False)
        teacher, _ = make_net(args.teacher_net, dev, soft, t_ck.get("args") or {})   # its own optional parts
        teacher.load_state_dict(t_ck["net"])
        amber_net.input_options_from_ckpt(teacher, t_ck)   # e.g. --run-log-loopcount
        teacher.eval()
        for p_ in teacher.parameters():
            p_.requires_grad_(False)
        print(f"# teacher {args.teacher_ckpt} ({args.teacher_net}), mix {args.teacher_mix}", flush=True)
    if args.teacher_arch and not args.arch_ckpt:
        args.arch_ckpt = args.teacher_ckpt
    arch_args = None
    if args.arch_ckpt:
        arch_args = torch.load(args.arch_ckpt, map_location="cpu", weights_only=False).get("args") or {}
        if not isinstance(arch_args, dict):
            arch_args = vars(arch_args)
        print(f"# arch-ckpt {args.arch_ckpt}: " + ", ".join(k for k in ("aux_fights", "enemy_tokens", "enemy_map_bias",
              "enemy_gate_key", "intent_emb", "select_many_bits", "run_log_loopcount", "consequences")
              if arch_args.get(k)) + f", map_tokens {arch_args.get('map_tokens')}", flush=True)
    results = []
    specs = [s for s in args.nets.split(",") if s]
    for spec in specs:
        torch.manual_seed(args.seed)
        net, shape = make_net(spec, dev, soft, arch_args)
        if args.init_student:   # continue a saved net (--save-nets file) of this shape
            s_ck = torch.load(args.init_student, map_location=dev, weights_only=False)
            net.load_state_dict(s_ck["net"])
            amber_net.input_options_from_ckpt(net, s_ck)
            print(f"# init-student {args.init_student}", flush=True)
        params = sum(p.numel() for p in net.parameters())
        print(f"# net {spec}: d {shape[0]}, layers {shape[1]}, heads {shape[2]}, {params} parameters", flush=True)
        curve, skipped, wall, grads = train_one(spec, net, rv, train_pos, held_batches, args, dev, log, teacher)
        r = {"net": spec, "d": shape[0], "layers": shape[1], "heads": shape[2], "params": params,
             "init": "scratch", "nonfinite_skips": skipped, "wall_s": round(wall, 1), "curve": curve,
             "final": curve[-1]}
        if grads:
            r["grad_share"] = grads
        if args.per_run_eval:
            r["per_run"] = per_run_eval(net, rv, held_eval, args, dev)
        if args.save_nets:
            r["saved"] = os.path.splitext(args.out)[0] + f".{spec}.pt"
            torch.save({"net": net.state_dict(), "args": arch_args, "probe": {"net": spec, "d": shape[0], "layers": shape[1],
                                                          "final": curve[-1]}}, r["saved"])
        if args.infer_bench:
            inf_rows = held_eval[:args.infer_rows]
            r["infer_ms_per_batch"] = infer_bench(net, [rv.batch(inf_rows)], dev, 20)
        results.append(r)
        del net
    if args.init_ckpt:
        net, shape = make_net("0.44M", dev, soft)
        ck = torch.load(args.init_ckpt, map_location=dev, weights_only=False)   # our own checkpoint
        net.load_state_dict(ck["net"], strip_optional=True)   # the plain 0.44M (unchanged behaviour)
        amber_net.input_options_from_ckpt(net, ck)
        params = sum(p.numel() for p in net.parameters())
        curve, skipped, wall, _ = train_one("0.44M@ckpt", net, rv, train_pos, held_batches, args, dev, log)
        results.append({"net": "0.44M@ckpt", "d": shape[0], "layers": shape[1], "heads": shape[2], "params": params,
                        "init": args.init_ckpt, "note": "held-out samples were trained on by the live run",
                        "nonfinite_skips": skipped, "wall_s": round(wall, 1), "curve": curve, "final": curve[-1]})

    out = {"args": vars(args), "replay_step": rv.extra.get("step"), "live_samples": live,
           "train_samples": len(train_pos), "heldout_samples": len(held_pos), "eval_samples": len(held_eval),
           "runs_drawn": n_runs, "runs_held_out": n_held, "memory_estimate": est, "results": results,
           "torch": torch.__version__, "device": str(dev)}
    with open(args.out, "w") as fh:
        json.dump(out, fh, indent=1)
    keys = ["policy", "soft_policy", "outcome", "outcome_ema", "hp", "hp_floor", "top1"]
    print("\nnet          params    " + " ".join(f"{k:>11}" for k in keys) + "   samples/s   wall_s")
    for r in results:
        f = r["final"]
        print(f"{r['net']:<12} {r['params']:>8} " + " ".join(f"{f.get(k, float('nan')):>11.4f}" for k in keys)
              + f"   {f.get('samples_per_s', 0):>9}   {r['wall_s']:>6}")
    print(f"# wrote {args.out}", flush=True)


if __name__ == "__main__":
    main()
