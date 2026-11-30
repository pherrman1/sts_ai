#!/usr/bin/env python3
"""Advisor output before / after the live-net repair (AGREED-4 item 4, 2026-11-30), on a fixed set of states.

before: the pre-repair advisor path: explain.load_net's old construction (no enemy gate / bias, no gate key; the
        loader dropped them) and amber_probe.LIVE_SEARCH as frozen on 11-21 (no --enemy-tokens / --consequences
        in the driver, fast_candidates 4).
after:  explain.load_net (selfplay.net_like_ckpt) and probe_states with amber_probe.driver_flags.
Both noise-free, the same search seed and budget; a second after run is the control for search nondeterminism
(worker threads, parallel nodes). States: fresh A20 runs' start states (GameState.new_run; nothing
is played) and, with --live-module-dir, the out-of-combat live fixtures in tests/fixtures.

  python3 advisor_delta.py --module-dir build/linux-gcc-release --ckpt ckpt.pt --seeds 160100000:256 --out d.json
"""
import argparse
import glob
import json
import os
import sys
import time

import numpy as np
import torch

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "az_bench"))
import amber_net  # noqa: E402
import amber_probe as ap  # noqa: E402
import explain as ex  # noqa: E402


def old_net(path):
    """explain.load_net before the repair (main ad4a75e), with the strip it relied on made explicit."""
    ck = torch.load(path, map_location="cpu", weights_only=False)
    sd = ck["net"]
    d = sd["type_emb.weight"].shape[1]
    layers = 1 + max(int(k.split(".")[2]) for k in sd if k.startswith("trunk.layers."))
    net = amber_net.AmberNet(d=d, layers=layers, hp_floors=sd["hp_floor.2.weight"].shape[0],
                             soft_policy=any(k.startswith("pol_soft.") for k in sd),
                             aux_slots=(sd["aux_fight.2.weight"].shape[0] // 2) if "aux_fight.2.weight" in sd else 0)
    net.load_state_dict(sd, strip_optional=True)
    amber_net.input_options_from_ckpt(net, ck)
    net.sdpa = True
    return net.eval()


OLD_FLAGS = dict(enemy_tokens=False, consequences=False, full_candidates=8, fast_candidates=4)


def softmax(lg):
    lg = np.asarray(lg, np.float64)
    p = np.exp(lg - lg.max())
    return p / p.sum()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--module-dir", required=True)
    p.add_argument("--live-module-dir", default="")
    p.add_argument("--ckpt", required=True)
    p.add_argument("--seeds", default="160100000:256")
    p.add_argument("--sims", type=int, default=64)
    p.add_argument("--threads", type=int, default=4)
    p.add_argument("--out", default="")
    a = p.parse_args()
    torch.set_num_threads(a.threads)
    new = ex.load_net(a.ckpt)
    old = old_net(a.ckpt)
    groups = []
    first, count = (int(v) for v in a.seeds.split(":"))
    nat = ap.native_module(a.module_dir)
    groups.append(("neow", nat, [nat.GameState.new_run(first + i, 20, True) for i in range(count)]))
    if a.live_module_dir:
        live = ap.native_module(a.live_module_dir, live=True)
        sts = []
        for f in sorted(glob.glob(os.path.join(ROOT, "tests", "fixtures", "live_*.json"))):
            try:
                sts.append(live.GameState.from_live(open(f).read()))
            except Exception as e:   # combat observations are not out-of-combat states
                print(f"# skip {os.path.basename(f)}: {e}", flush=True)
        groups.append(("live", live, sts))
    rows = []
    for name, native, states in groups:
        t0 = time.time()
        rb = ap.probe_states(native, old, states, full_sims=a.sims, **OLD_FLAGS)
        ra = ap.probe_states(native, new, states, full_sims=a.sims)
        rc = ap.probe_states(native, new, states, full_sims=a.sims)   # control: the after path again (search noise)
        # decomposition: the new net with the old driver flags (net part only); the new path with fast_candidates 4
        rn = ap.probe_states(native, new, states, full_sims=a.sims, **OLD_FLAGS)
        rf = ap.probe_states(native, new, states, full_sims=a.sims, fast_candidates=4)
        print(f"# {name}: {len(states)} states in {time.time() - t0:.0f} s", flush=True)
        for i, (b, n, c, xn, xf) in enumerate(zip(rb, ra, rc, rn, rf)):
            if b["status"] != "searched" or n["status"] != "searched" or c["status"] != "searched":
                continue
            if list(b["bits"]) != list(n["bits"]):
                raise SystemExit(f"{name} {i}: action sets differ")
            pb, pa = softmax(b["logit"]), softmax(n["logit"])
            rows.append({"group": name, "i": i, "k": len(pa), "floor": int(n["floor"]),
                         "ce": float(-(pa * np.log(np.maximum(pb, 1e-12))).sum()),
                         "h": float(-(pa * np.log(np.maximum(pa, 1e-12))).sum()),
                         "argmax_diff": int(np.argmax(pa) != np.argmax(pb)),
                         "pick_diff": int(b["pick"] != n["pick"]),
                         "pick_diff_control": int(c["pick"] != n["pick"]),
                         "pick_diff_net_only": int(xn["pick"] != b["pick"]),
                         "pick_diff_fast_cand4": int(xf["pick"] != n["pick"]),
                         "pick_diff_flags_vs_net_only": int(xn["pick"] != n["pick"]),
                         "tv_policy_control": float(0.5 * np.abs(np.asarray(n["policy"]) - np.asarray(c["policy"])).sum()),
                         "dpwin_search_control": float(n["search_pwin"] - c["search_pwin"]),
                         "tv_prior": float(0.5 * np.abs(pa - pb).sum()),
                         "tv_policy": float(0.5 * np.abs(np.asarray(n["policy"]) - np.asarray(b["policy"])).sum()),
                         "dpwin_net": float(n["root_dist"][0] - b["root_dist"][0]),
                         "dpwin_search": float(n["search_pwin"] - b["search_pwin"]),
                         "dehp_search": float(n["search_ehp"] - b["search_ehp"])})

    def summ(rs):
        if not rs:
            return {"n": 0}
        m = lambda k: round(float(np.mean([r[k] for r in rs])), 4)   # noqa: E731
        return {"n": len(rs), "policy_ce_after_vs_before": m("ce"), "entropy_after": m("h"),
                "kl_after_before": round(float(np.mean([r["ce"] - r["h"] for r in rs])), 4),
                "prior_argmax_disagree": m("argmax_diff"), "search_pick_disagree": m("pick_diff"),
                "search_pick_disagree_control": m("pick_diff_control"),
                "pick_disagree_net_only_vs_before": m("pick_diff_net_only"),
                "pick_disagree_after_vs_driver_flags_off": m("pick_diff_flags_vs_net_only"),
                "pick_disagree_after_vs_fast_cand4": m("pick_diff_fast_cand4"),
                "tv_prior": m("tv_prior"), "tv_improved_policy": m("tv_policy"),
                "tv_improved_policy_control": m("tv_policy_control"),
                "mean_abs_dpwin_net": round(float(np.mean([abs(r["dpwin_net"]) for r in rs])), 4),
                "mean_dpwin_net": m("dpwin_net"),
                "mean_abs_dpwin_search": round(float(np.mean([abs(r["dpwin_search"]) for r in rs])), 4),
                "mean_abs_dpwin_search_control": round(float(np.mean([abs(r["dpwin_search_control"]) for r in rs])), 4),
                "mean_abs_dehp_search": round(float(np.mean([abs(r["dehp_search"]) for r in rs])), 3)}

    rep = {"ckpt": os.path.basename(a.ckpt), "sims": a.sims, "seeds": a.seeds, "old_flags": OLD_FLAGS,
           "new_flags": ap.driver_flags(new), "all": summ(rows),
           "by_group": {g: summ([r for r in rows if r["group"] == g]) for g in sorted({r["group"] for r in rows})},
           "multi_action": summ([r for r in rows if r["k"] > 1])}
    print(json.dumps(rep, indent=1))
    if a.out:
        json.dump({"report": rep, "rows": rows}, open(a.out, "w"), indent=1)


if __name__ == "__main__":
    main()
