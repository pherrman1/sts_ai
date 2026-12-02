"""P20 read-out (WORKPLAN-4): arm B (--w-hp-floor 100) minus arm A (1) on held-out runs, paired bootstrap over runs
(95 % interval, 10,000 resamples, row-weighted run means), the pre-registered decision rule, the per-floor head's
gradient share per arm, and per-floor HP RMSE in HP (sqrt(MSE on HP/255) x 255).
usage: python3 analyze.py ARM_A.json ARM_B.json > result.json"""
import json
import sys

import numpy as np

A, B = (json.load(open(p)) for p in sys.argv[1:3])
ra, rb = A["results"][0], B["results"][0]
runs = sorted(ra["per_run"])
assert runs == sorted(rb["per_run"]), "held-out runs differ: not the same --seed / window"
n = np.array([ra["per_run"][r]["n"] for r in runs], float)


def col(r, k):
    return np.array([r["per_run"][x].get(k, np.nan) for x in runs], float)


rng = np.random.default_rng(20261130)
idx = rng.integers(0, len(runs), (10000, len(runs)))
out = {"held_out_runs": len(runs), "held_out_rows": int(n.sum()), "diff_B_minus_A": {}}
for k in ("hp_floor", "outcome", "policy", "hp", "soft_policy"):
    a, b = col(ra, k), col(rb, k)
    if np.isnan(a).all():
        continue
    w = n * ~np.isnan(a)
    a, b = np.nan_to_num(a), np.nan_to_num(b)
    ma, mb = (w @ a) / w.sum(), (w @ b) / w.sum()
    boot = ((w[idx] * (b - a)[idx]).sum(1)) / w[idx].sum(1)
    lo, hi = np.percentile(boot, [2.5, 97.5])
    out["diff_B_minus_A"][k] = {"A": ma, "B": mb, "diff": mb - ma, "ci95": [lo, hi], "rel": (mb - ma) / ma}
d = out["diff_B_minus_A"]
for k in ("A", "B"):
    out.setdefault("hp_floor_rmse_hp", {})[k] = float(np.sqrt(d["hp_floor"][k]) * 255)
better = lambda k: d[k]["diff"] <= -0.005 and d[k]["ci95"][1] < 0
worse = lambda k: d[k]["ci95"][0] > 0
if worse("outcome") or worse("policy"):
    verdict = "HARMFUL"
elif d["hp_floor"]["rel"] <= -0.03 and (better("outcome") or better("policy")):
    verdict = "WORTH_LIVE_PROPOSAL"
else:
    verdict = "NOT_SHOWN_AT_20M"
out["verdict"] = verdict
out["grad_share_hp_floor"] = {nm: [{"step": g["step"], "share_sq": g["heads"].get("w_hp_floor", {}).get("share_sq")}
                                   for g in r.get("grad_share", [])] for nm, r in (("A", ra), ("B", rb))}
out["final"] = {"A": ra["final"], "B": rb["final"]}
out["wall_s"] = {"A": ra["wall_s"], "B": rb["wall_s"]}
out["replay_step"], out["train_samples"] = A["replay_step"], A["train_samples"]
print(json.dumps(out, indent=1, default=float))
