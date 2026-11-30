#!/usr/bin/env python3
"""X4 (WORKPLAN-3): hallway fights of the 1.2M teacher's own runs, identical states and copy seeds per arm.

usage: python3 -I analyze_x4.py <x4 dir> [out.json]

Inputs: dump/index.jsonl (seed, floor, copy, entry HP, max HP), a128/fights.jsonl, a1024/fights.jsonl
(selfplay --fight-log; file S-<seed>.states), silver/S-<seed>.jsonl (one_combat statefights). A copy counts for an
arm when it finished (Amber status 0; Silver decided). HP lost = entry HP - exit HP (entry HP on a loss). Stratum =
copy-0 entry HP / max HP < 0.5 (fixed in WORKPLAN-3). Bootstrap over runs (seeds), 10,000 resamples, seed 20261128.
Rule (pre-registered, stratum, 1024 vs 128 paired on copies 0-3): relative reduction of fight deaths >= 1/5 with the
95% interval excluding 0 -> lost by play inside hallway fights at 128 sims; interval excludes 1/5 -> X1's shift comes
mostly from the arriving state; else undecided.
"""
import collections, glob, json, os, random, sys

X = sys.argv[1]
idx = {}
for l in open(f"{X}/dump/index.jsonl"):
    r = json.loads(l)
    idx[(r["seed"], r["floor"], r["copy"])] = r
frac = {(s, f): r["entry_hp"] / r["max_hp"] for (s, f, c), r in idx.items() if c == 0}
strat = {k for k, v in frac.items() if v < 0.5}
BUCK = [(0, .3), (.3, .5), (.5, .7), (.7, .85), (.85, 1.01)]


def bucket(k):
    v = frac[k]
    return next(i for i, (lo, hi) in enumerate(BUCK) if lo <= v < hi)


def amber(path):
    A = {}
    if not os.path.exists(path):
        return A
    for l in open(path):
        r = json.loads(l)
        seed = int(r["file"][2:-7])
        if r["status"] != 0:
            continue
        A[(seed, r["floor"], r["copy"])] = dict(died=not r["won"], lost=r["entry_hp"] - r["exit_hp"],
                                                 turns=r["turns"], pot=r["potions_used"])
    return A


def silver(d):
    S = {}
    for p in glob.glob(f"{d}/S-*.jsonl"):
        seed = int(os.path.basename(p)[2:-6])
        for l in open(p):
            r = json.loads(l)
            if not r["decided"]:
                continue
            S[(seed, r["floor"], r["copy"])] = dict(died=not r["won"], lost=r["entryHp"] - r["exitHp"],
                                                     turns=r["turns"], pot=r["potionsUsed"])
    return S


A128, A1024, SIL = amber(f"{X}/a128/fights.jsonl"), amber(f"{X}/a1024/fights.jsonl"), silver(f"{X}/silver")
act = {(s, f): idx[(s, f, 0)]["act"] for (s, f) in frac}
rng = random.Random(20261128)


def boot(groups, stat, reps=10000):
    v = []
    for _ in range(reps):
        sample = [rng.choice(groups) for _ in groups]
        x = stat([e for g in sample for e in g])
        if x is not None:
            v.append(x)
    v.sort()
    return [round(v[int(.025 * len(v))], 4), round(v[int(.975 * len(v)) - 1], 4)] if v else None


def grouped(keys):
    g = collections.defaultdict(list)
    for k in keys:
        g[k[0]].append(k)
    return list(g.values())


def side(arms, keys):
    out = {}
    for name, A in arms.items():
        ks = [k for k in keys if k in A]
        out[name] = dict(n=len(ks), death=round(sum(A[k]["died"] for k in ks) / max(1, len(ks)), 4),
                         hp_lost=round(sum(A[k]["lost"] for k in ks) / max(1, len(ks)), 2),
                         hp_lost_won=round(sum(A[k]["lost"] for k in ks if not A[k]["died"]) / max(1, sum(not A[k]["died"] for k in ks)), 2),
                         turns=round(sum(A[k]["turns"] for k in ks) / max(1, len(ks)), 2),
                         potions=round(sum(A[k]["pot"] for k in ks) / max(1, len(ks)), 3))
    return out


res = dict(starts=len(frac), stratum_starts=len(strat), copies=dict(a128=len(A128), a1024=len(A1024), silver=len(SIL)))
# primary: stratum, copies 0-3, paired 1024 vs 128
pk = [(s, f, c) for (s, f) in strat for c in range(4) if (s, f, c) in A128 and (s, f, c) in A1024]
if pk:
    d128 = sum(A128[k]["died"] for k in pk); d1024 = sum(A1024[k]["died"] for k in pk)
    rel = lambda ks: (lambda a, b: None if a == 0 else 1 - b / a)(sum(A128[k]["died"] for k in ks), sum(A1024[k]["died"] for k in ks))
    G = grouped(pk)
    ci = boot(G, rel)
    r_ = 1 - d1024 / d128 if d128 else None
    verdict = ("play inside hallway fights" if r_ is not None and r_ >= 0.2 and ci and ci[0] > 0 else
               "arriving state" if ci and ci[1] < 0.2 else "undecided")
    res["stratum_1024_vs_128"] = dict(copies=len(pk), runs=len(G), deaths_128=d128, deaths_1024=d1024,
        rate_128=round(d128 / len(pk), 4), rate_1024=round(d1024 / len(pk), 4), rel_reduction=r_ and round(r_, 3),
        rel_reduction_ci=ci, diff_pp_ci=boot(G, lambda ks: (sum(A1024[k]["died"] for k in ks) - sum(A128[k]["died"] for k in ks)) / len(ks) * 100),
        discordant=dict(died_128_only=sum(A128[k]["died"] and not A1024[k]["died"] for k in pk),
                        died_1024_only=sum(A1024[k]["died"] and not A128[k]["died"] for k in pk)),
        arms=side({"a128": A128, "a1024": A1024}, pk),
        by_act={a: side({"a128": A128, "a1024": A1024}, [k for k in pk if act[k[:2]] == a]) for a in (1, 2, 3)},
        verdict=verdict)
# all states, copies 0-1: 128 vs Silver
ak = [(s, f, c) for (s, f) in frac for c in (0, 1) if (s, f, c) in A128 and (s, f, c) in SIL]
if ak:
    G = grouped(ak)
    res["all_128_vs_silver"] = dict(copies=len(ak), runs=len(G), arms=side({"a128": A128, "silver": SIL}, ak),
        death_diff_pp_ci=boot(G, lambda ks: (sum(A128[k]["died"] for k in ks) - sum(SIL[k]["died"] for k in ks)) / len(ks) * 100, reps=2000),
        hp_diff_ci=boot(G, lambda ks: (sum(A128[k]["lost"] for k in ks) - sum(SIL[k]["lost"] for k in ks)) / len(ks), reps=2000),
        by_act={a: side({"a128": A128, "silver": SIL}, [k for k in ak if act[k[:2]] == a]) for a in (1, 2, 3)})
# by entry-HP bucket, all three arms where they exist (copies 0-1)
res["by_entry_hp"] = {f"{lo}-{hi}": side({"a128": A128, "a1024": A1024, "silver": SIL},
                       [(s, f, c) for (s, f) in frac for c in (0, 1) if bucket((s, f)) == i])
                      for i, (lo, hi) in enumerate(BUCK)}
s = json.dumps(res, indent=1)
print(s)
if len(sys.argv) > 2:
    open(sys.argv[2], "w").write(s + "\n")
