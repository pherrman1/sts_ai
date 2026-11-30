# Rollout leaf mix (AlphaGo-style net + Silver rollout), offline probe: pre-registration

Status: **registered 2026-11-29, not run.** The run needs Philipp's typed go (seeds / run size) and the merge of
PR #1201 (fight roots, fight dump, fight log), whose tooling the arms use.

## Question

Philipp (2026-11-29): can Silver's cheap rollouts be brought into the Amber search, e.g. a leaf value that mixes net
and rollout? On identical hallway fight states, does the mixed leaf lose less HP per fight than the net-only leaf, at
equal net-evaluation cost too, without more deaths?

This is a deviation from Amber Eye (its page mentions no rollouts; leaves are the net's). Philipp chose the offline
probe on 2026-11-29 (decision card in the project thread). No training, no default change.

## Baseline and existing evidence

- X4 (PR #1201, `amber_combat_gap_20261127/results/x4_analysis.json`): the frozen 1.2M teacher (ckpt_1828683) at
  128 simulations vs production Silver on 13,231 hallway starts of its own runs (copies 0-1 + stratum): deaths equal
  (1.17 % vs 1.24 %), HP lost per fight 5.30 vs 3.03 (+2.27 [+2.09, +2.45]), more turns and twice the potions.
- §812/§813: the opposite mix (the net as Silver's leaf) failed on per-fight level offsets; one Silver playout is a
  noisy estimate (order accuracy R1 0.687 vs R32 0.797).
- Competing-risks split of X1 (Carbon discussion): of the +9.8 pp that 1024 instead of 128 simulations buy, 3.53 pp
  are hallways.

## Intervention

`--leaf-rollout-lambda L` (RunConfig::leafRolloutLambda, default 0): every new combat leaf is also played to the
fight's end by Silver's greedy rollout policy (SilverRolloutAgent, ADR-0040 card table, 1,000-action cap) on the
leaf's own search sample; leaf value = (1 - L) * V_net(leaf) + L * V_end, V_end exact after a death or a run end,
else the net's value of the state after the won fight (one extra net evaluation per leaf, not cached). Off (L = 0)
is bit-identical to main (az-eval-cache-test digests, 7 configurations + az-run-driver, see the PR).

## Frozen configuration

- Code: this PR merged with PR #1201; RUN_COMMIT recorded in `results/provenance.txt` at launch; the module and
  the X4 snapshots must share the build layout (GameContext fingerprint; no header change since the dump's base).
- Net: ckpt_1828683 (frozen 1.2M teacher, as X4), `--min-replay 1e12` (no training).
- Flags: X4's `smoke/flags_common.txt` unchanged (utility amber2-root, parallel nodes 4, chance-on-reveal,
  cross-combat, sim-help, eval cache, ... `--fast-sims 128 --full-prob 0`), `--workers 3 --games 40`.
- States: the whole X4 dump (`x4/dump/*.states`, hash `3358bac0...`): 13,231 hallway starts x 4 copies = 52,924
  fights per arm.
- Search seeds: `--seed-base 160300000` in every arm (as X4's arms; probe range).

## Arms

| Arm | L | sims | role |
|---|---|---|---|
| L0 | 0 | 128 | control (fresh rerun of X4's a128 on this build) |
| L50 | 0.5 | 128 | **primary** |
| L25 | 0.25 | 128 | secondary |
| L100 | 1.0 | 128 | secondary (rollout end only) |
| C256 | 0 | 256 | equal-net-evaluation control (the mix costs up to ~2 evaluations per leaf) |

Secondary, descriptive only and only if the hallway arms finish: Baalorlord's elite and boss states (§770 set, copies
0-1, as PR #1201's amber128) with L0 and L50 (`run_arms.sh` covers the hallway arms; the boss input list is fixed at
launch from PR #1201's `c01_files.txt`).

## Metrics

Per fight copy (Amber status 0): died, HP lost = entry HP - exit HP (entry HP on a death), turns, potions. Paired
differences per copy against L0 and against C256; 95 % intervals by run-clustered bootstrap (10,000 resamples, seed
20261129). Cost: wall time, net evaluations + rollout end evaluations, rollout CPU per arm.

## Decision rule (fixed before any run)

- **PASS** (mix helps): L50 - L0 HP lost <= -1.0 with the interval's upper end < 0, AND L50 - C256 upper end < 0,
  AND death rate L50 - L0 upper end <= +0.25 pp (margin changed from +0.1 pp by Philipp 2026-11-30 before
  any run, after review K showed +0.1 pp misses a real HP gain at equal deaths in ~1 of 4 cases). Next: whole-run bench of L50 vs L0 (1,000 fixed seeds), only on
  Philipp's typed go.
- **NOT_SHOWN** (line closed, ledger entry): L50 - L0 > -0.5 HP (point estimate) and neither L25 nor L100 reaches
  <= -1.0 HP with upper end < 0, or L50's death interval lies above 0.
- **INCONCLUSIVE** otherwise (report; no follow-up without a new decision).

## Cost estimate

X4's a128 played 31,952 copies in 43 min beside the live run (3 workers, PC GPU). Per arm about 70 min (L0) to
~2-2.5 h (mix arms, C256); all hallway arms ~9 h, bosses ~2 h, in windows between the 6-hourly benches with X4's RAM
guard (MemAvailable < 1 GB or a bench start stops the arm; finished copies are kept).
