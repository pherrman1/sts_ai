# Rollout leaf mix (net + Silver rollout), offline probe: result

Verdict by the fixed rule of [PREREG.md](PREREG.md): **NOT_SHOWN** (ledger §881).

## Run

- PC (pop-os), 2026-11-30 07:21-11:07 CET, training paused for the whole chain and resumed automatically at
  11:08 CET (`auto_resume.log`). Code 0cb6c4e3 (PR #1203 merged with #1201), net ckpt_1828683 (sha256 1b2c02e8…),
  X4 dump hash 3358bac0…, flags in [results/provenance.txt](results/provenance.txt); search seed base 160300000.
- All 5 arms finished all 10 chunks with rc 0 ([results/chain.log](results/chain.log)); finished copies per arm:
  L0 52,918, L25 52,918, L50 52,897, L100 52,806, C256 52,917 of 52,924 (complete: every arm >= 98 %).
- Wall time per arm (3 workers, free GPU): L0 28 min, L25 43 min, L50 45 min, L100 50 min, C256 60 min.
- The descriptive boss arms (Baalorlord elites/bosses) were not run: `run_arms.sh` covers only the hallway arms,
  and the verdict did not need them.

## Result (paired copies, 1,000 runs as clusters, 10,000 bootstrap resamples)

| Arm | deaths | HP lost / fight | turns | potions |
|---|---|---|---|---|
| L0 (128 sims, net leaf) | 1.189 % | 5.27 | 4.12 | 0.307 |
| L25 | 1.159 % | 5.15 | 4.29 | 0.325 |
| L50 (primary) | 1.110 % | 5.37 | 4.49 | 0.339 |
| L100 | 1.309 % | 6.41 | 4.97 | 0.373 |
| C256 (256 sims, net leaf) | 1.198 % | 5.18 | 4.11 | 0.310 |

| Pair | HP lost diff [95 %] | death diff pp [95 %] |
|---|---|---|
| L50 - L0 | **+0.105 [+0.005, +0.201]** | -0.08 [-0.14, -0.02] |
| L25 - L0 | -0.118 [-0.188, -0.049] | -0.03 [-0.08, +0.02] |
| L100 - L0 | +1.139 [+0.981, +1.302] | +0.12 [+0.04, +0.20] |
| C256 - L0 | -0.086 [-0.138, -0.034] | +0.01 [-0.05, +0.07] |
| L50 - C256 | +0.193 [+0.098, +0.287] | -0.09 [-0.15, -0.03] |
| L25 - C256 | -0.031 [-0.102, +0.041] | -0.04 [-0.10, +0.02] |
| L100 - C256 | +1.224 [+1.072, +1.381] | +0.11 [+0.03, +0.19] |

Full numbers: [results/result.json](results/result.json).

## Rule

PASS needed L50 - L0 <= -1.0 HP. L50 - L0 is +0.105 (> -0.5), neither L25 (-0.12) nor L100 (+1.14) reaches
-1.0 HP → **NOT_SHOWN**. The line is closed; no follow-up without a new decision.

## Rollout statistics (sum over chunks)

| Arm | leaf rollouts | rollout deaths | capped | actions / rollout | CPU / rollout |
|---|---|---|---|---|---|
| L25 | 125.1 M | 6.0 % | 0.05 % | 11.5 | 11.4 µs |
| L50 | 129.7 M | 6.2 % | 0.10 % | 11.9 | 11.3 µs |
| L100 | 140.6 M | 6.7 % | 0.15 % | 12.2 | 11.2 µs |

**Inference:** the greedy Silver rollout dies from about 6 % of leaves while the search itself dies in about 1.2 %
of fights, so its end value is much more pessimistic than the net's; with more weight on it (L100) the search plays
longer, slower fights and loses more HP and more fights. The small L50 death reduction (-0.08 pp) comes with more HP
lost and does not clear the rule. The rollouts themselves are cheap (~11 µs each); the extra wall time comes mostly
from the uncached end evaluation of the state after a won rollout.
