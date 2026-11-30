<!-- Ledger shard 07: CURRENT append target since 2026-11-30 (see EXPERIMENTS.md "Ledger shards").
     Append new entries below as `## §TBD — title`; tools/ledger_assign.py assigns the number at merge. -->

## §881 — Rollout leaf mix (net + Silver greedy rollout as leaf value, Amber deviation) on X4's 52,924 hallway fight copies: L50 loses +0.11 HP per fight [+0.01, +0.20] more than the net-only leaf, L100 +1.14 HP and +0.12 pp deaths → NOT_SHOWN by the fixed rule (PC, 2026-11-30)

**Question:** Philipp (2026-11-29): can Silver's cheap rollouts be brought into the Amber search as a leaf value that
mixes net and rollout? On identical hallway states, does the mixed leaf lose less HP per fight without more deaths?
**Design (frozen, [PREREG](evidence/leaf_rollout_mix_20261129/PREREG.md); Philipp chose the probe 2026-11-29 22:42
CET, death margin +0.25 pp 2026-11-30 01:25 CET, go for the run 2026-11-30):** `--leaf-rollout-lambda L` (PR #1203,
default 0, off bit-identical to main): every new combat leaf is also played to the fight's end by Silver's greedy
rollout policy; leaf value = (1 − L)·V_net + L·V_end (exact on death / run end, else an uncached net value of the
post-fight state). Frozen 1.2M teacher ckpt_1828683, X4 flags (amber2-root, 128 sims, parallel nodes 4), whole X4
dump (13,231 starts × 4 copies, hash 3358bac0…), search seed base 160300000. Arms L0, L25, L50 (primary), L100 at 128
sims and C256 (L 0, 256 sims, equal net evaluations). Paired copies, run-clustered bootstrap (1,000 runs, 10,000
resamples). Code 0cb6c4e3; PC 07:21–11:07 CET with training paused (resumed 11:08).
**Result (HP lost per fight; deaths):** L0 5.27, 1.19 %; L25 5.15, 1.16 %; L50 5.37, 1.11 %; L100 6.41, 1.31 %;
C256 5.18, 1.20 %. L50 − L0 **+0.105 HP [+0.005, +0.201]**, deaths −0.08 pp [−0.14, −0.02]; L25 − L0 −0.12 [−0.19,
−0.05]; L100 − L0 +1.14 [+0.98, +1.30], +0.12 pp [+0.04, +0.20]; C256 − L0 −0.09 [−0.14, −0.03]; L50 − C256 +0.19
[+0.10, +0.29]; L25 − C256 −0.03 [−0.10, +0.04]. Turns per fight rise with L (4.12 → 4.29 / 4.49 / 4.97), potions too.
Rollouts ~11 µs and ~12 actions each, 125–141 M per arm; a rollout dies from ~6 % of leaves (search fights ~1.2 %).
Wall time per arm L0 28, L25 43, L50 45, L100 50, C256 60 min.
**Verdict (fixed rule):** PASS needed L50 − L0 ≤ −1.0 HP; observed +0.11 and no secondary arm reaches −1.0 →
**NOT_SHOWN**, line closed. The descriptive boss arms were not run.
**Inference:** the greedy rollout's end value is far more pessimistic than the net's (6 % rollout deaths vs 1.2 %
real), so weighting it makes the search play longer fights; doubling the simulations (C256) is worth about as much as
the best mix (L25) at lower wall time.
Seeds: no new game seeds (fight copies of the X4 dump); search seeds from the probe range 160300000. Data on the PC:
`stage1/leaf_rollout_mix_20261129/`; summary in
[evidence/leaf_rollout_mix_20261129/RESULT.md](evidence/leaf_rollout_mix_20261129/RESULT.md). **Knowledge impact:**
this entry; the flag stays default off.
