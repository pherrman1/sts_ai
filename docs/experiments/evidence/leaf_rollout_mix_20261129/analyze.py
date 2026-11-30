#!/usr/bin/env python3
"""Rollout leaf mix probe (PREREG.md): paired arm comparison on the X4 hallway dump.

usage: python3 -I analyze.py <probe dir> [out.json]

Reads <dir>/<ARM>/chunk.*/fights.jsonl (selfplay --fight-log). A copy counts when it finished (status 0) in both arms
of a pair. HP lost = entry HP - exit HP (entry HP on a death). Run-clustered bootstrap, 10,000 resamples, seed
20261129. Applies the pre-registered rule.
"""
import collections, glob, json, os, random, sys

D = sys.argv[1]
ARMS = ["L0", "L25", "L50", "L100", "C256"]


def load(arm):
    A = {}
    for p in glob.glob(f"{D}/{arm}/chunk.*/fights.jsonl"):
        for l in open(p):
            r = json.loads(l)
            if r["status"] != 0:
                continue
            seed = int(r["file"].rsplit("/", 1)[-1][2:-7])
            A[(seed, r["floor"], r["copy"])] = dict(died=not r["won"], lost=r["entry_hp"] - r["exit_hp"],
                                                     turns=r["turns"], pot=r["potions_used"])
    return A


data = {a: load(a) for a in ARMS}
rng = random.Random(20261129)


def boot(groups, reps=int(os.environ.get("BOOT_REPS", 10000))):
    """95 % intervals of the mean HP difference and death difference: resample runs (groups of (dhp, ddeath))."""
    agg = [(sum(e[0] for e in g), sum(e[1] for e in g), len(g)) for g in groups]
    hp, de = [], []
    for _ in range(reps):
        sh = sd = n = 0
        for _ in agg:
            a = agg[rng.randrange(len(agg))]
            sh += a[0]; sd += a[1]; n += a[2]
        hp.append(sh / n); de.append(sd / n)
    ci = lambda v: (v.sort(), [round(v[int(.025 * len(v))], 4), round(v[int(.975 * len(v)) - 1], 4)])[1]
    return ci(hp), ci(de)


def summary(A, keys):
    n = len(keys)
    return dict(n=n, death=round(sum(A[k]["died"] for k in keys) / n, 5), hp_lost=round(sum(A[k]["lost"] for k in keys) / n, 3),
                turns=round(sum(A[k]["turns"] for k in keys) / n, 3), potions=round(sum(A[k]["pot"] for k in keys) / n, 4)) if n else None


def pair(a, b):
    A, B = data[a], data[b]
    keys = sorted(set(A) & set(B))
    if not keys:
        return None
    g = collections.defaultdict(list)
    for k in keys:
        g[k[0]].append((B[k]["lost"] - A[k]["lost"], B[k]["died"] - A[k]["died"]))
    groups = list(g.values())
    flat = [e for gg in groups for e in gg]
    hp_ci, de_ci = boot(groups)
    return dict(arm=b, vs=a, copies=len(keys), runs=len(groups), arms={a: summary(A, keys), b: summary(B, keys)},
                hp_diff=round(sum(e[0] for e in flat) / len(flat), 3), hp_diff_ci=hp_ci,
                death_diff_pp=round(100 * sum(e[1] for e in flat) / len(flat), 3),
                death_diff_pp_ci=[round(100 * x, 3) for x in de_ci])


out = dict(copies={a: len(v) for a, v in data.items()}, pairs={})
for b in ["L25", "L50", "L100", "C256"]:
    out["pairs"][f"{b}-L0"] = pair("L0", b)
for b in ["L25", "L50", "L100"]:
    out["pairs"][f"{b}-C256"] = pair("C256", b)
P = out["pairs"]
p50, c50 = P.get("L50-L0"), P.get("L50-C256")
verdict = "incomplete"
if p50 and c50:
    strong = lambda p: p and p["hp_diff"] <= -1.0 and p["hp_diff_ci"][1] < 0
    if strong(p50) and c50["hp_diff_ci"][1] < 0 and p50["death_diff_pp_ci"][1] <= 0.25:
        verdict = "PASS"
    elif (p50["hp_diff"] > -0.5 and not strong(P.get("L25-L0")) and not strong(P.get("L100-L0"))) \
            or p50["death_diff_pp_ci"][0] > 0:
        verdict = "NOT_SHOWN"
    else:
        verdict = "INCONCLUSIVE"
out["complete"] = all(len(data[a]) >= 0.98 * 52924 for a in ARMS)   # PREREG: 13,231 starts x 4 copies
out["provisional"] = verdict   # on the data so far (live dashboard only)
out["verdict"] = verdict if out["complete"] else "incomplete"   # the rule applies to complete arms only
s = json.dumps(out, indent=1)
print(s)
if len(sys.argv) > 2:
    open(sys.argv[2], "w").write(s + "\n")
