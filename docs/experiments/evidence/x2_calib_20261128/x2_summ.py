"""X2 (2026-11-28): outcome-head calibration after --root-target policy (live from step 1,653,586, 11-25 17:54 CET).
Aggregates persample_<slice>.npz (x2_eval.py) with a run bootstrap (B = 1000 multinomial resamples of runs, the same
resample for every ckpt -> paired changes). usage: python3 x2_summ.py OUT_DIR
Definitions (fixed before looking at the data):
  pw_won / pw_lost = mean P(win) (outcome class 0) over rows of won / lost runs; sep = pw_won - pw_lost
  brier = mean over rows of (P(win) - won)^2; bias_row = mean P(win) - row win rate; bias_run = mean over runs of
  (run's mean P(win) - run won); floor_bias = mean E[final floor] (win = 57) - real final floor; hp_bias = mean
  E[current-floor end HP] - real hp_end. "Brier improves" = the paired Δbrier 95 % CI lies entirely below 0.
Rule (WORKPLAN-2 X2), on 1635474 -> 1755240, heads_unseen:
  1 Δmean P(win) >= +0.5 pp AND Δpw_lost >= Δpw_won AND Brier does not improve -> upward shift, no better separation
  2 Δsep >= +0.5 pp AND Brier improves -> policy reading helped (mechanism refuted)
  3 |Δmean P(win)| < 0.2 pp -> no visible effect
  4 otherwise undecided (checked in this order)."""
import csv, json, os, sys
import numpy as np

od = sys.argv[1]
B = 1000
STEPS = [1594969, 1635474, 1678542, 1679639, 1717027, 1755240, 1782264, 1803647, 1805354, 1816571, 1828683]
CLEAN = {"heads_unseen": {"<=1805354": 1805354}, "testB_unseen": {"<=1678542 (spec)": 1678542, "<=1679639 (slice ckpt)": 1679639}}
PAIRS = {"heads_unseen": [(1635474, 1755240), (1594969, 1635474), (1755240, 1803647)],
         "testB_unseen": [(1635474, 1755240), (1594969, 1635474), (1755240, 1803647), (1635474, 1678542)]}
MET = ["mean_pwin", "pw_won", "pw_lost", "sep", "brier", "bias_row", "bias_run", "floor_bias", "hp_bias"]
PP = {"mean_pwin", "pw_won", "pw_lost", "sep", "bias_row", "bias_run"}   # reported in pp

rows, pairs, verdict = [], [], {}
for sname in ("heads_unseen", "testB_unseen"):
    z = dict(np.load(os.path.join(od, f"persample_{sname}.npz")))
    run = z["run"].astype(np.int64); R = run.max() + 1
    W = np.random.default_rng(20261128).multinomial(R, np.full(R, 1 / R), size=B).astype(float)
    won = z["win"].astype(float)
    rwon = np.bincount(run, won, minlength=R) > 0
    nrow = np.bincount(run, minlength=R).astype(float)
    real_floor = np.where(z["win"], 57.0, z["outcome"].astype(float))
    real_hp = z["hp_end"].astype(float)
    print(sname, "runs", R, "rows", len(run), "won runs", int(rwon.sum()), "row win rate", round(won.mean(), 4))

    def ratio(x, mask=None):
        m = np.ones(len(run), bool) if mask is None else mask
        n_ = np.bincount(run[m], x[m], minlength=R); d_ = np.bincount(run[m], minlength=R).astype(float)
        return n_.sum() / d_.sum(), (W @ n_) / (W @ d_)

    est = {}
    for s in STEPS:
        p = z[f"{s}.pwin"].astype(float)
        e = {}
        e["mean_pwin"] = ratio(p)
        e["pw_won"] = ratio(p, z["win"])
        e["pw_lost"] = ratio(p, ~z["win"])
        e["sep"] = (e["pw_won"][0] - e["pw_lost"][0], e["pw_won"][1] - e["pw_lost"][1])
        e["brier"] = ratio((p - won) ** 2)
        e["bias_row"] = ratio(p - won)
        rm = np.bincount(run, p, minlength=R) / nrow - rwon
        e["bias_run"] = (rm.mean(), (W @ rm) / W.sum(1))
        e["floor_bias"] = ratio(z[f"{s}.efloor"].astype(float) - real_floor)
        e["hp_bias"] = ratio(z[f"{s}.ehp"].astype(float) - real_hp)
        est[s] = e
        for m in MET:
            k = 100.0 if m in PP else 1.0
            pt, bt = e[m]
            rows.append(dict(slice=sname, ckpt=s,
                             clean_cutoffs=";".join(f"{lab}:{'clean' if s <= c else 'seen'}" for lab, c in CLEAN[sname].items())
                             + (";teacher_partly_trained_on_slice" if s == 1828683 and sname == "heads_unseen" else ""),
                             metric=m, unit="pp" if m in PP else "abs", value=k * pt,
                             ci_lo=k * np.quantile(bt, .025), ci_hi=k * np.quantile(bt, .975)))
    for a, b in PAIRS[sname]:
        d = {}
        for m in MET:
            k = 100.0 if m in PP else 1.0
            g = k * (est[b][m][0] - est[a][m][0]); gb = k * (est[b][m][1] - est[a][m][1])
            d[m] = dict(delta=g, ci=[float(np.quantile(gb, .025)), float(np.quantile(gb, .975))])
            pairs.append(dict(slice=sname, span=f"{a}->{b}", metric=m, unit="pp" if m in PP else "abs", delta=g,
                              ci_lo=d[m]["ci"][0], ci_hi=d[m]["ci"][1],
                              clean=";".join(f"{lab}:{'clean' if max(a, b) <= c else 'b_seen'}" for lab, c in CLEAN[sname].items())))
        brier_impr = d["brier"]["ci"][1] < 0
        dm, dw, dl, ds = (d[m]["delta"] for m in ("mean_pwin", "pw_won", "pw_lost", "sep"))
        if dm >= 0.5 and dl >= dw and not brier_impr:
            v = "1_upward_shift_no_better_separation (supports root-target mechanism)"
        elif ds >= 0.5 and brier_impr:
            v = "2_policy_reading_helped (mechanism refuted)"
        elif abs(dm) < 0.2:
            v = "3_no_visible_effect"
        else:
            v = "4_undecided"
        verdict[f"{sname}/{a}->{b}"] = dict(rule_outcome=v, brier_improves=bool(brier_impr), **d,
                                            decisive=(sname == "heads_unseen" and (a, b) == (1635474, 1755240)))

with open(os.path.join(od, "results.csv"), "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=list(rows[0])); w.writeheader()
    w.writerows({k: (f"{v:.6g}" if isinstance(v, float) else v) for k, v in r.items()} for r in rows)
with open(os.path.join(od, "changes.csv"), "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=list(pairs[0])); w.writeheader()
    w.writerows({k: (f"{v:.6g}" if isinstance(v, float) else v) for k, v in r.items()} for r in pairs)
json.dump(verdict, open(os.path.join(od, "verdict.json"), "w"), indent=1, default=float)

F = {m: ("{:.2f}" if m in PP else "{:.4f}" if m == "brier" else "{:.2f}") for m in MET}
L = ["# X2: outcome-head calibration after --root-target policy (step 1,653,586, 11-25 17:54 CET)", "",
     "pp columns ×100; 95 % run-bootstrap CI half-width after ±. floor_bias in floors, hp_bias in HP. "
     "Marks: * = runs seen in training (heads: > 1805354; Test B: > 1679639, † = 1679639 itself, clean only by the "
     "slice-ckpt cutoff, not by the spec's ≤ 1678542); T = teacher.", ""]
for sname in ("heads_unseen", "testB_unseen"):
    L += [f"## {sname}", "", "| ckpt | " + " | ".join(MET) + " |", "|---" * (len(MET) + 1) + "|"]
    for s in STEPS:
        rr = {r["metric"]: r for r in rows if r["slice"] == sname and r["ckpt"] == s}
        mark = ("T" if s == 1828683 and sname == "heads_unseen" else "*" if s > (1805354 if sname == "heads_unseen" else 1679639)
                else "†" if sname == "testB_unseen" and s == 1679639 else "")
        L.append(f"| {s}{mark} | " + " | ".join(F[m].format(rr[m]["value"]) + " ± " + F[m].format((rr[m]["ci_hi"] - rr[m]["ci_lo"]) / 2) for m in MET) + " |")
    L += ["", "| change | " + " | ".join(MET) + " | rule |", "|---" * (len(MET) + 2) + "|"]
    for k, v in verdict.items():
        if k.startswith(sname + "/"):
            L.append(f"| {k.split('/')[1]}{' **(decisive)**' if v['decisive'] else ''} | " + " | ".join(
                f"{v[m]['delta']:+.3g} [{v[m]['ci'][0]:+.2g}, {v[m]['ci'][1]:+.2g}]" for m in MET) + f" | {v['rule_outcome']} |")
    L.append("")
dv = verdict["heads_unseen/1635474->1755240"]
L.append(f"**Verdict (heads_unseen, 1635474 → 1755240): {dv['rule_outcome']}**")
open(os.path.join(od, "results.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
