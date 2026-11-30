# Amber benchmarks

Last verified: 2026-11-30 against main `b78188e` and ledger-06 §817–§880.

## Purpose

This page lists how the Gen-2 [Amber stack](../architecture/amber-stack.md) is measured, and how the results
reach the ledger. It does not keep numbers: each bench's results are in its ledger §. The Gen-1 `one_combat
bestbench` protocol is in [benchmark-protocol.md](benchmark-protocol.md).

## Current implementation

### 1. Fixed-seed whole-run bench (A20, 128 simulations)

The play-strength measure of a checkpoint, and the bench that the §875 gates use.

- **Command:** `selfplay.py` with a frozen net: `--init-net CKPT` and `--min-replay 1000000000000`, so it
  never trains. It runs at `--ascension 20` with `--seed-base 160200000 --max-runs 1000`.
  - `RunDriver::nextSeed` hands out `seed_base + i`, so the runs are seeds **160,200,000–160,200,999**.
  - The counters start at 0 with `--init-net`.
- **Search:** every move is a 128-simulation search: `--full-prob 0 --fast-sims 128 --fast-candidates 8`,
  with `--keep-full 0 --keep-fast 0`.
  - The rules and net-input flags match the run being measured. The bench is deterministic per seed (§836
    calls it "deterministic").
  - The checked-in record of these flags is X4's `flags_common.txt`, quoted in
    `docs/experiments/evidence/amber_combat_gap_20261127/results/provenance.txt` (lines 4-5, the 128 and
    1024 variants, net `128x4`).
- **Scheduler:** the PC script `bench_run.sh` (§858), through the seed guard. It is on the PC, not in the
  repository, so the exact gate-bench arguments are **Unverified**. The X4 snapshot run in
  `amber_combat_gap_20261127/x4/x4_chain.sh` is the closest checked-in form.
  - That form adds `--workers 3 --games 40`, `--death-log` and the GPU flags
    `--packed-h2d --fused-layer --gpu-timing`.
- **Optional outputs:**
  - `--death-log PATH`: one record per run, wins too, with room, encounter, entry HP, deck and the last
    fight (§861).
  - `--fight-dump DIR`: snapshots of every hallway fight start for later fight-level benches (§880). Play
    is unchanged.
- **Reading results:**
  - Win rate is over the 1,000 seeds. Comparisons are **paired per seed** (McNemar, §863; or the 95 %
    interval of the per-seed difference, §875 gate (b)).
  - Per §858, two regular checkpoints 6 h apart differ on about 344 seeds. A single bench pair therefore
    resolves only differences of about 4 pp or more.
  - Benches run beside the live training run. Some arms paused training (§863).

### 2. Fight-level benches on identical states

These measure combat play only: the same fight start states, the Amber search against another arm.

- **Inputs** (§877):
  - Fight-start snapshots from `one_combat expertfights` with `STS_EXPERT_FIGHTS_DUMP=1` (Gen-1 states,
    §770's set).
  - Or snapshots from `selfplay.py --fight-dump` (Amber's own runs, §880).
  - Snapshots use `GameContextBinary` (`include/game/GameContextBinary.h`). They load only into a build with
    the same layout.
- **Run:** `selfplay.py --fight-roots FILES --fight-log PATH` plays each snapshot's fight once as its own
  run, and stops when all are done. Use a frozen net.
- **Analysis:** HP lost per fight, fight deaths, turns and potions, paired per copy, with run-clustered
  bootstrap intervals. Examples: §877 (Baalorlord's A20 elite and boss states) and §880 (X4 hallway fights);
  scripts in `docs/experiments/evidence/amber_combat_gap_20261127/`.

### 3. Rollout-leaf probe (pre-registered, not run as of the page date)

`docs/experiments/evidence/leaf_rollout_mix_20261129/` (`PREREG.md`, `run_arms.sh`, `analyze.py`).

- **Question:** does a leaf value that mixes the net with a Silver greedy rollout
  (`--leaf-rollout-lambda L`) lose less HP per hallway fight than the net alone?
- **States:** X4's 13,231 hallway starts × 4 copies.
- **Arms:** L0 / L25 / L50 / L100 / C256, on frozen checkpoint `ckpt_1828683` at `--seed-base 160300000`.
- **Decision rule:** fixed in `PREREG.md` before any run.
- **Status:** it needs Philipp's typed go. `L = 0` is bit-identical to `main` by the `az_leaf_rollout*` /
  `az-eval-cache-test` digests (PREREG).

### 4. Offline net probes (no play)

These score a checkpoint on saved replay windows or held-out runs instead of playing games:

- held-out learning curves (W5, §874);
- heads audits (§871, §875 P3);
- outcome-head calibration (§876);
- root probes (`tools/az_bench/root_budget_probe.py`, §873; `root_target_probe.py`, §864);
- capacity / distillation probes (`tools/az_bench/capacity_probe.py`, §875 stage 1).

### 5. Throughput

- **Stage 0 end-to-end throughput** (§817): `tools/az_bench/e2e_bench.py` (GPU net) and `az-bench-driver`
  (C++ fake net), combat only, with no game seeds (fights restart from `tests/data/combat_net_wire_sample.jsonl`).
  How to run it: [tools/az_bench/README.md](../../../tools/az_bench/README.md). Evidence:
  `docs/experiments/evidence/stage0_throughput_20261117/`.
- **Live throughput** (moves/s, GPU load, time split) comes from `metrics.jsonl` rows of the live run
  (§820–§828). These are before/after comparisons on one machine, and often confounded (§825, §826).
- **Inference profile:** `tools/az_bench/infer_profile.py` (§823–§826).

### 6. Self-play win rate

Every `metrics.jsonl` row carries `asc_win_rate_rolling`: the Heart-kill rate at the current ascension over the last `--curriculum-runs` finished runs (`asc_rolling_runs`). It is the run's own
measure (§875 stop target: 55 % rolling A20). It is not a fixed-seed bench: the ascension, the seeds and
the net all change.

## Important data flow

1. Before a bench or probe whose design is new, freeze its provenance: code SHA, module sha256, checkpoint
   sha256, flags, seeds. Use a `provenance.txt` / `PREREG.md` in a new `docs/experiments/evidence/<name>/`
   directory (as in `amber_combat_gap_20261127/` and `leaf_rollout_mix_20261129/`).
2. Run through `tools/seed_guard.sh` on the PC, beside the live run. The repo's scripts stop an arm when a
   periodic bench starts or memory runs low.
3. Analyse with the checked-in `analyze*.py`.
4. Record the result as a new ledger entry `§TBD`; `tools/ledger_assign.py` numbers it at merge
   ([agent-context-and-workflow.md](../operations/agent-context-and-workflow.md)). Gate benches go into the
   §875 bench table.

## Invariants and assumptions

- The bench seed block 160,200,000–160,200,999 is shared by every whole-run bench. Results are comparable
  only at the same bench flags.
- The probe seed base 160,300,000 (§880, leaf-rollout PREREG) is separate from the bench block. Training
  blocks are 140M and 200M–209.99M (§875).
- A frozen net needs `--min-replay` above any sample count. Otherwise the process trains during the bench.
- A bench must use the same `--net` shape and input flags as the checkpoint. `--intent-emb` and
  `--select-many-bits` are enforced; the others print warnings or start parts fresh (`init-net … fresh [...]`
  should be empty).

## Relevant code

- `tools/az_bench/selfplay.py` (`--init-net`, `--max-runs`, `--death-log`, `--fight-roots`, `--fight-log`,
  `--fight-dump`, `--leaf-rollout-lambda`, `--probe-states`).
- `apps/az_bench/az_run_driver.cpp` (`nextSeed`, `leafRollout`, death / fight logs).
- `docs/experiments/evidence/amber_combat_gap_20261127/`, `docs/experiments/evidence/leaf_rollout_mix_20261129/`.

## Known limitations

- **The gate bench's scheduler is not in the repository** (`bench_run.sh`, §858).
- **No confidence interval for single benches** is recorded in a tool. The paired analyses are per-§
  scripts.
- **Bench and live run share the PC.** Wall time and throughput numbers taken during a bench are not clean.

## Open questions

- Should a checked-in bench profile (flags file) replace `flags_common.txt` on the PC? (2026-11-30 refactor
  inventory.)
