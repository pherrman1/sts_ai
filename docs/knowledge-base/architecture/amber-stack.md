# Amber self-play stack (Gen 2)

Last verified: 2026-11-30 against main `b78188e` (code) and ledger-06 §817–§880.

## Purpose

The repository holds two generations of agent code. This page covers the second one.

- **Gen 1, the production stack.** `one_combat` (`apps/one_combat.cpp::main` and
  `apps/one_combat/*`), the native Silver combat search, the OOC policy chain and the
  compact-tree / CTM models. [Overview](overview.md),
  [combat search](combat-search.md) and [out-of-combat](out-of-combat.md) describe it.
- **Gen 2, the Amber replica.** An AlphaZero-style self-play loop shaped after Amber Eye
  (https://8e9f.github.io/amber_eye/). One token transformer (AmberNet) evaluates combat and
  out-of-combat states. A batched Gumbel search plays whole A20 Ironclad runs and trains the
  net from its own games. The live training run on Philipp's PC uses this stack (§875).

Gen 2 links all of `src/` and reuses some Gen-1 pieces (listed below). It does not use
`one_combat`, its environment flags or its models.

Related pages: [Amber self-play run](../operations/amber-selfplay-run.md) (operating the
live run), [selfplay.py flags](../operations/selfplay-py-flags.md),
[Amber benchmarks](../evaluation/amber-benchmarks.md).

## Current implementation

### Components

| Layer | Code | What it is |
| --- | --- | --- |
| Token encoders | `include/sim/search/AmberTokens.h`, `include/sim/search/AmberEncoder.h`, `src/sim/search/AmberEncoder.cpp`, `src/sim/search/AmberGameEncoder.cpp`, `src/sim/search/AmberCardMerge.cpp`, `src/sim/search/AmberConsequences.cpp` | `amberEncodeCombat` (a `BattleContext` plus its legal actions) and `amberEncodeGame` (an out-of-combat `GameContext` screen) write the net input as typed tokens. Optional parts: `amberMergeCards` (`--merge-cards`), `amberAppendEncounterTokens` (`--enemy-tokens`), `amberAppendConsequences` (`--consequences`) and `amberBalanceMultiSelect` (SELECT_MANY order, §860) |
| Run driver (C++) | `apps/az_bench/az_run_driver.h`, `apps/az_bench/az_run_driver.cpp` | `RunDriver` and its `RunConfig`. Worker threads (`RunDriver::workerLoop`) each play many runs from Neow to the end. Every decision with more than one legal action runs a Gumbel AlphaZero search whose leaves are net requests. Finished runs hand back their searched positions as samples |
| Batch packing | `apps/az_bench/az_pack.h`, `apps/az_bench/az_token_store.h` | Flat packed batches for the GPU net; `TokenStore` keeps each run's distinct tokens once (`--compact-samples`) |
| Python module | `apps/az_bench/az_bench_module.cpp` | pybind11 module `az_bench_native` with the classes `Driver` (stage 0), `TokenStore`, `GameState` and `RunDriver`. The same sources also build `az_bench_live` (`EXCLUDE_FROM_ALL`, with `STS_AZ_LIVE_IMPORT`; the live-game importer for `tools/az_bench/amber_advisor.py`) |
| Trainer | `tools/az_bench/selfplay.py` | Loads `az_bench_native` from `--module-dir` and builds `AmberNet` plus a `RunDriver`. Runs one inference thread (`inference_loop`) and one training thread (`train_loop`) over a replay window (`class Replay`). Writes checkpoints, metrics and logs to `--out-dir` |
| Net | `tools/az_bench/amber_net.py` | `AmberNet`; `SIZES = {"0.44M": (64, 6), "1.2M": (128, 4), "5.4M": (256, 5)}` (width d, layers). GPU kernels: `varlen_attn.py`, `varlen_attn_train.py`, `fused_ffn.py`, `row_mean.py` (Triton) |
| Dashboard | `tools/az_bench/selfplay_dashboard.py` | Reads `<out-dir>/metrics.jsonl` and writes one self-contained HTML page |
| Test CLI (fake net) | `apps/az_bench/az_run_driver_main.cpp` → `az-run-driver` | The run driver against a C++ fake net. CTest smoke runs and `cmake/CheckMeanFloor.cmake` use it |
| Stage 0 bench | `apps/az_bench/az_driver.{h,cpp}`, `apps/az_bench/az_bench_driver.cpp` → `az-bench-driver`, `apps/az_bench_producer.cpp` → `az-bench-producer`, `tools/az_bench/e2e_bench.py`, `tools/az_bench/gpu_forward_bench.py` | The combat-only throughput bench of §817; see [tools/az_bench/README.md](../../../tools/az_bench/README.md) |
| Analysis and advisor (not on the live path) | `tools/az_bench/explain.py`, `explain_lab.py`, `explain_live.py`, `amber_probe.py`, `amber_advisor.py`, `root_target_probe.py`, `root_budget_probe.py`, `capacity_probe.py`, `infer_profile.py`, `heart_probe_report.py`, `enemy_speed.py`, `forward_profile.py`, `fused_net.py`, `fused_net_bench.py` | Offline probes and the decision-explainability advisor (§833, §840). `capacity_probe.py` holds the stage-1 distillation recipe of §875 |

`cmake/targets_python_modules.cmake` (included from `CMakeLists.txt`) builds `az_bench_native` from `az_bench_module.cpp`, `az_driver.cpp`,
`az_run_driver.cpp` and `sts_core_pic_objects` (all of `src/`). `az_run_driver.cpp` is also
compiled into `az-run-driver`, `az-eval-cache-test` and the `az-*-test` rule tests.

### Gen-1 code the stack uses

| Gen-1 piece | Used for | Where |
| --- | --- | --- |
| `search::nativeSilverSearchRoot` (`NativeSilverBackend`) | Builds the public combat root (fair view) for search and net input | `publicCombatRoot`, `az_run_driver.cpp` |
| `search::SilverSearcher` (`enumerateActions`, `translateAction`) and `SilverSearchContext` | Legal combat actions; `escapeForfeitsRun` drops Smoke Bomb at the act-3 burning elite (§836) | `combatActions` in `RunDriver::workerLoop` |
| `search::SilverRolloutAgent` with `kSilverRolloutCardTableG6` | Leaf rollouts, only with `--leaf-rollout-lambda` > 0 (research, default 0) | `leafRollout`, `az_run_driver.cpp` |
| `search::CombatKnowledgeState`, `g_combatKnowledgeObserver` | Tracks the player's information set in a real fight | `initObservedBattle`, `executeObserved` |
| `search::sampleNoncombatFuture`, `detachedGameCopy`, `captureOocHidden`, `oocStepRevealsHidden` (`OocHiddenFuture.h`) | Out-of-combat chance edges: a fresh copy with its hidden future resampled | search expansion in `az_run_driver.cpp` |
| `HeartKeyRules` (`RunGoal`, ADR-0063) | `--force-keys` backstops | `oocActions` |
| `GameAction::getAllActionsInState`, `search::Action` | Legal out-of-combat and combat actions | `oocActions`, `combatActions` |

The `STS_AZGEN_*` variables in `NativeSilverBackend.h` / `SilverSearcher.h` belong to
`one_combat silverazgen` (Gen 1, `apps/one_combat/silver_synth_gen.cpp`), not to this stack.

### Search

`az_run_driver.h` (file header and `RunConfig`) is the reference. In summary:

- Gumbel AlphaZero at the root with `fullCandidates` / `fastCandidates` candidates.
  `fullSims` / `fastSims` simulations per full / fast move. A move is full with probability
  `fullProb` (playout cap randomization); Amber Eye uses 64 / 16 at p = 0.25.
- **Default rules (our choice):** the tree ends at combat boundaries. Every out-of-combat edge
  is a chance edge. Utility U = F + w·H with F = E[final floor] / 57; the default
  `--utility floor-hp` uses H = E[HP at the end of the floor] / max HP.
- **Amber's rules (flags):**
  - `--chance-on-reveal`: an out-of-combat edge is a chance edge only when its step reveals
    hidden information.
  - `--cross-combat`: one tree over combat and out-of-combat states.
  - `--sim-help`: reward gold taken automatically, forced positions skipped, Prismatic Shard
    banned.
  - `--utility amber | amber2 | amber2-root`: Amber Eye's utilities.
  - `--parallel-nodes P`: virtual losses, up to P evaluations in flight per root candidate
    (§829).
  The live run sets all of them (§875).
- **Fair play (ADR-0002):** the search and the net see a fight only through
  `publicCombatRoot`: the draw pile is the information set, and Runic Dome intents are hidden.
- **Out-of-combat action rules:**
  - Singing Bowl actions (`appendSingingBowlActions`).
  - Potion discards that make room for an offered potion, and Fruit Juice / Blood Potion
    drinks (`appendPotionReplacementDiscards`, `appendOocPotionDrinks`).
  - Forced moves from `--force-keys`, `--force-rewards` and `--force-potions`. These are
    deviations from Amber Eye that Philipp chose; see each flag's help text.
- **Targets:**
  - The improved policy on full moves.
  - The final outcome (57 classes: a win, or a death on floor 1..56) and the HP at the end of
    the floor (256 classes). With `--utility amber*` also a per-floor HP head.
  - With `--value-ema-search` / `--hp-ema-search`: search-backed EMA targets that the driver
    builds when the run ends. `--root-target` picks how the root's search result is read
    (§864).

### Environment variables read by the stack

All of them default to on (unset or anything but `0`). `=0` restores the old behaviour.

| Variable | Read in | Effect of `=0` | Ledger |
| --- | --- | --- | --- |
| `STS_AZ_KEY_HOLES` | `az_run_driver.cpp` `keyHolesClosed` | Smoke Bomb allowed at the act-3 burning elite; Secret Portal enterable without keys | §836 |
| `STS_AZ_KEY_HOLES2` | `az_run_driver.cpp` `keyHoles2Closed` | N'loth's Hungry Face may empty the Sapphire chest; old act-3 route mask | §844 |
| `STS_AZ_POOL_TRIM` | `RunDriver::workerLoop` | No node-pool trim | — |
| `STS_AZ_EDGE_SHRINK` | `RunDriver::workerLoop` | Edge vectors keep their largest capacity | — |
| `STS_AZ_SINGING_BOWL` | `RunDriver::workerLoop` | Old action list without Singing Bowl actions | — |
| `STS_AZ_OOC_POTIONS` | `RunDriver::workerLoop` | Old action list without out-of-combat potion discards and drinks | — |
| `STS_AZ_FIGHT_START_END` | `RunDriver::workerLoop` | A fight decided before its first decision ends the run as a stall loss | §842 |
| `STS_AZ_HP_TARGET_GUARD` | `RunDriver::workerLoop` | A non-distribution floor-HP search row ends the process | §851 |
| `STS_AZ_MULTISELECT_BALANCED` | `AmberEncoder.cpp` | Old SELECT_MANY action order (`0` or `1` only) | §860 |
| `STS_AZ_NONFINITE_GUARD` | `selfplay.py` | No non-finite net output guard at inference | §855 |

Other variables:
- `STS_AZ_MAP_TOKENS` (32..48) is set by `selfplay.py` from `--map-tokens` before
  `import az_bench_native`. The encoder reads it once (`amberMapTokenLimit`).
  `amber_net.input_options_from_ckpt` sets it for tools that load a checkpoint.
- `STS_AZ_KEYLESS_LOG=1` logs keyless victories to stderr.
- The driver also inherits the engine fix flags it reaches, for example
  `STS_HIDDEN_LAYOUT_FIX` (`OocHiddenFuture.cpp`) and `STS_MONSTER_POWER_SATURATE_FIX`
  (§846).
- The [environment-variable reference](../operations/environment-variables.md) documents
  only some of these.

## Important data flow

```mermaid
flowchart LR
  SP["selfplay.py main()"] -->|"builds RunDriver(**kwargs)"| RD["az_bench_native.RunDriver (C++ workers)"]
  RD -->|"leaf tokens on one request queue"| NF["inference_loop: drv.next_flat()"]
  NF -->|"packed batch"| INF["AmberNet inference copy (fp16 on CUDA)"]
  INF -->|"logits, outcome, HP heads"| SUB["drv.submit()"]
  SUB --> RD
  RD -->|"finished runs: drv.take_samples()"| RP["Replay window"]
  RP -->|"minibatches, replay-ratio cap"| TR["train_loop: AmberNet fp32 (bf16 autocast)"]
  TR -->|"weights every --sync-steps"| INF
  TR -->|"every --ckpt-minutes and at exit"| CK["ckpt_STEP.pt"]
  RP -->|"--replay-save at exit"| RW["replay/ (npy + state.json)"]
  SP -->|"every --report seconds"| MT["metrics.jsonl, status.json"]
  MT --> DB["selfplay_dashboard.py"]
```

1. `selfplay.py` checks the flags, sets `STS_AZ_MAP_TOKENS` and imports `az_bench_native` from
   `--module-dir`. It builds the training net, the AdamW groups and the inference copy, then
   resumes or initialises from a checkpoint.
2. `RunDriver` workers play runs. Run seeds are `seed_base + i` from a shared counter
   (`RunDriver::nextSeed`); on resume `seed_base = --seed-base + counters.seeds_used`.
3. Every leaf is encoded and queued. The inference thread packs rows (`next_flat`), runs the
   net and posts results (`submit`).
4. When a run ends the driver fills in its labels and EMA targets. `take_samples` hands the
   samples to the replay window.
5. The training thread samples minibatches only while trained samples stay at or below
   `--replay-ratio` × generated samples. It copies weights to the inference net every
   `--sync-steps`.
6. The report loop writes one `metrics.jsonl` row per `--report` seconds and replaces
   `status.json`. It applies the live control files, saves checkpoints and stops on
   `--hours`, `--max-runs` or a `STOP` file. On exit it writes the final checkpoint and, with
   `--replay-save`, the replay window.

## Invariants and assumptions

- **Checkpoint format** (`save_ckpt` in `selfplay.py`):
  - `torch.save` of `{"net", "opt", "counters", ["ema"], "args": vars(args), "net_size": [d, L],
    ["explore_state"]}`.
  - No class paths are pickled. Compatibility depends on the `AmberNet` attribute names
    (state_dict keys), the **positional** optimizer group order (main, aux, enemy, input-fix
    groups; `load_opt_state` matches by position) and the counter keys.
  - `explore_state` is a C++ binary blob (`RunDriver::exploreState` / `setExploreState`).
  - Readers of saved `args` use `.get` in `selfplay.py` and `amber_net.input_options_from_ckpt`.
    `tools/az_bench/infer_profile.py` indexes some keys directly.
- **Replay window format** (`Replay.save` / `check_layout`):
  - One `.npy` per array plus `state.json` (`layout`, `scalars`, `soft_stats`, `extra`).
  - `--replay-load` refuses another layout, with two migrations (`hp_soft` and the target
    ring sizes, §832). The layout depends on the flags marked **L** in the
    [flag table](../operations/selfplay-py-flags.md).
  - `extra.step` must equal the resumed checkpoint's step.
- **Module and script are coupled.** `selfplay.py` passes some `RunDriver` kwargs on every
  start. A kwarg change in `az_bench_module.cpp` and the matching `selfplay.py` change must
  land together. The PC builds its module from a pinned commit (§875).
- **Two modules, one source set.** `az_bench_native` and `az_bench_live` compile the same
  files with different defines.
- **RNG.** Each worker has one search RNG stream that all its runs share (`RunDriver::Worker::rng`, `std::mt19937_64`).
  Batch composition and thread timing therefore change games when there is more than one
  worker or game. **Inference** (inventory, not re-run): runs reproduce only with
  `--workers 1 --games 1`, a frozen net and fixed `--seed`.
- **Fair play:** ADR-0002, as for Silver (above).
- **The live recipe is mostly opt-in flags.** The 77 options of §875 `FLAGS_CUR` are 39
  `store_true` switches and 38 valued options. Defaults stay as they are, and the recipe
  passes its flags explicitly. Changing a default would change every test, CTest smoke run
  and bench that relies on it.

## Relevant code

- `apps/az_bench/az_run_driver.h`: `RunConfig`, `RunDriver`, `Utility`, the
  `completedQValues` / `rootTargetWeights` search math, the OOC rule helpers.
- `apps/az_bench/az_run_driver.cpp`: `RunDriver::workerLoop` (most of the file),
  `nextSeed`, `exploreState`, `leafRollout`.
- `apps/az_bench/az_bench_module.cpp`: the Python API (`RunDriver(...)` kwargs,
  `take_samples`, `stats`).
- `tools/az_bench/selfplay.py`: `Replay`, `losses`, `main` (argparse, `inference_loop`,
  `train_loop`, `save_ckpt`, report loop).
- `tools/az_bench/amber_net.py`: `AmberNet`, `SIZES`, `load_kernel`,
  `input_options_from_ckpt`.
- Tests:
  - CTest: 66 `add_test` entries named `az_*` or `amber_*` (one `foreach` expands to three).
    All carry the `core;smoke` labels, so CI runs them, except `amber_probe`
    (`tooling;smoke`).
  - The `az-eval-cache-test` digests are the "bit-identical when off" checks that §870 and
    the leaf-rollout PREREG rely on.
  - Python (not in CTest): `tests/test_selfplay.py` (runs real self-play),
    `test_amber_net_flat.py`, `test_amber_consequences.py`, `test_input_fixes.py`,
    `test_run_log_loopcount.py`, `test_packed_heads.py`, `test_varlen_attn*.py`,
    `test_fused_ffn.py`, `test_fused_net.py`, `test_infer_profile.py`, `test_az_e2e_bench.py`,
    `test_az_gpu_forward_bench.py`.

## Known limitations

- **No frozen checkpoint or replay fixture in `tests/`.** Compatibility tests write and read
  within one commit, so an incompatible format change is caught only on the PC.
- **Large functions.** `selfplay.py` `main()` is about 1,700 lines of closures over shared
  locals, and `RunDriver::workerLoop` about 2,700 lines of lambdas.
- **Seed guard.** `tools/seed_guard.sh` does not know `selfplay.py` or `az-run-driver` and
  passes them through unchecked. Benches still wrap them in the guard (`x4_chain.sh`,
  `run_arms.sh`).
- **GPU paths are not tested in the cloud.** The Triton kernels, `--compile` and the fp16
  inference copy are checked on the PC only. `--compile` once broke outputs (§843).
- [training-and-inference.md](training-and-inference.md) describes Gen-1 training only.

## Open questions

- Should the live recipe live in a checked-in profile file instead of a ledger code block?
  (Proposed in the 2026-11-30 refactor inventory; no decision.)
- Should `tools/seed_guard.sh` learn `selfplay.py --max-runs` and `az-run-driver`? It is
  protected, so this is Philipp's call.
