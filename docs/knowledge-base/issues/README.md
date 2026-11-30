# Issues

Last verified: 2026-11-30 against `b78188e` (status of #59, #60 and #62
checked in code; the other statuses are as recorded in the issue files).

This directory is the August 2026 knowledge-base issue register. It is
**closed to new entries**: new issues are filed as GitHub issues (for example
[#359](https://github.com/pherrman1/sts_ai/issues/359), cited by
[ADR-0024](../../../decisions/0024-local-research-execution.md)). Experiments
invalidated by a fix are tracked in the
[rerun ledger](../evaluation/rerun-ledger.md).

Only open issues and issues that other pages link to keep their own file.
Every other issue is recorded in the [resolved index](#resolved-index) below
with a one-line resolution; its full file (symptom, evidence, fix directions)
was deleted on 2026-11-30 and is available in Git at `b78188e`
(`git show b78188e:docs/knowledge-base/issues/<file>`).

## Importance tiers

- **Critical** — silently invalidates measurements, results, or model behavior.
- **High** — blocks operation, progress, or an experiment's validity.
- **Medium** — tooling or evidence gaps that waste effort or mislead readers.
- **Low** — debt and design questions without an immediate functional impact.

## Open issues

| ID | Tier | Title | State |
| --- | --- | --- | --- |
| [62](2026-08-10-issue-62-reliccontainer-replace-id.md) | Medium | `RelicContainer::replaceRelic` compares the wrong id | **OPEN — real engine bug.** `src/game/Game.cpp:33` compares `relic.id == r` instead of `o`. Latent: the function has no caller at `b78188e`. A fix is an engine change and needs independent review |
| [16](2026-08-02-issue-16-pvnet-sweep-provenance.md) | High | Historical PVNet sweep provenance is unverified | open, deferred (rerun only if PVNet becomes a default candidate) |
| [45](2026-08-05-issue-45-eval-train-hygiene-batch.md) | Low | Evaluation/training hygiene batch | open (one sub-item resolved as not-a-bug) |
| [26](2026-08-02-issue-26-one-combat-centralization.md) | Low | `one_combat.cpp` centralizes policy and experiments | open, deferred refactor |
| [29](2026-08-02-issue-29-python-combat-bindings.md) | Low | Python lacks card-by-card combat bindings | open, deliberate boundary pending a design decision |

## Closed issues that keep their file

These files stay because other pages link to them or cite them as a
validation case.

| ID | Tier | Title | Status | Kept because |
| --- | --- | --- | --- | --- |
| [31](2026-08-05-issue-31-probe-cpsi-normalization.md) | Critical | `probe_cpsi.py` feeds C_psi raw scalars + sigmoided quantiles | closed (2026-08-05) | rerun-ledger row |
| [32](2026-08-05-issue-32-pvnet-untrained-heads.md) | Critical | PVNet `turns`/`potion` heads untrained but exported | closed (2026-08-05) | rerun-ledger row |
| [33](2026-08-05-issue-33-vwin-calibration-split-leak.md) | Critical | `fit_vwin_calibration.py` isotonic fit leaks the validation split | closed (2026-08-05) | rerun-ledger row |
| [34](2026-08-05-issue-34-searcher3-encode-buffer-overflow.md) | Critical | Searcher3 `computeEdgePriors` heap overflow for `entityDim` != 128 | closed (2026-08-05) | rerun-ledger row |
| [35](2026-08-05-issue-35-state-bin-byte-size-reuse.md) | High | `_state.bin` reuse keyed on byte size only | closed (2026-08-05) | rerun-ledger row |
| [36](2026-08-05-issue-36-tok-glob-stats-columns.md) | High | Token-state glob 44–49 stats from wrong CSV columns | closed (2026-08-05) | rerun-ledger row |
| [37](2026-08-05-issue-37-pvnet-token-layout-mismatch.md) | High | PVNet dead-monster token layout differs train vs inference | closed (2026-08-05) | rerun-ledger row |
| [41](2026-08-05-issue-41-s3live-ablation-noop.md) | High | `g_s3Live=0` ablation arm measured nothing | closed (2026-08-05) | rerun-ledger row |
| [46](2026-08-05-issue-46-bestbench-append-dedup.md) | Medium | `bestbench` append/dedup consumer safety | closed (2026-08-07) | rerun-ledger row |
| [50](2026-08-09-issue-actionqueue-overflow.md) | High | ActionQueue capacity-50 overflow crashes long datagen/benchmarks | closed (2026-08-09, capacity 50→128) | linked from `docs/experiments/ledger-06.md` |
| [87](2026-08-11-issue-87-gamble-empty-hand-silent-loss.md) | High | Gambler's Brew at an empty hand ends the run as an invisible loss | closed: legality guard and empty-hand multi-select fix (Phases 10–11); loss accounting fixed 2026-11-02 (CTest `run_driver_loss_accounting`) | validation case in [simulator-health-monitor](../behavior/simulator-health-monitor.md) |

## Resolved index

Status as recorded in each deleted file, except #59 and #60, which were still
marked open and were found fixed in code on 2026-11-30. "Fix" names the
fixing commit or PR when the file recorded one; otherwise the fixing change
was recorded only by date.

| ID | Tier | Title | Status | Fix | Resolution |
| --- | --- | --- | --- | --- | --- |
| 01 | Critical | Self-play meta arm bypasses its candidate models | closed (2026-08-02) | — | `selfplay/loop.sh` `META_POLICY_ENV` adds `STS_NATIVE_OOC=0` for meta datagen and gates so candidate models own meta decisions |
| 02 | Critical | No fresh benchmark on the current checkout | closed | — | Default fair stack measured: 27/128 (21.1%), EXPERIMENTS §68 |
| 03 | Critical | Searcher3 composite seeding uses unassigned values | closed | — | Explicit `agentSeed`/`decisionIndex` constructor parameters; `reseed()` on tree reuse; test `seed_contract` |
| 04 | Critical | Searcher3 belief conditioning is a no-op | closed | — | `Belief::update` zero-weights contradicting particles; weighted sampling; test `belief` |
| 05 | Critical | `HiddenBattleState::drawPileOrder` is never applied | closed | — | `applyParticle` installs the particle draw order; test `drawpile` |
| 06 | Critical | PVNet-only multi-edge priors are zero | closed | — | `computeEdgePriors` runs with a PVNet policy head; value-only residual became #71 |
| 07 | Critical | `CombatObservation` equality and hash disagree | closed | — | `operator==` and `visibleHash` share one canonical field set; test `obs_identity` |
| 08 | Critical | `OocCheckpointNet::load` reports success on truncated payloads | closed | — | Every payload read checked; truncated files fail to load |
| 09 | Critical | `paired_analysis.py` reads the wrong HP/time columns | closed | — | Parses by header and asserts the `bestbench` schema |
| 10 | Critical | Fair multi-thread replay is not bit-identical; no test | closed | verified at `63d8b89` | Fair S2/S3 and known-RNG runs replay bit-identically across processes |
| 11 | High | Checked-in self-play snapshot cannot run | closed | — | `selfplay/loop.sh` defaults `BIN` to `build/one_combat`, preflights it |
| 12 | High | Clean clone cannot configure (json/pybind11 absent) | closed | gitlinks `2222d386`, `63d627c5` | Submodules restored; pybind11 module guarded on `find_package(Python)` |
| 13 | High | Baseline cache key omits fixed native trees | closed | — | `baseline_cache_key` hashes binary, models, trees, server and policy envs |
| 14 | High | `VALUE_MARGIN=-0.5` applies to every value candidate | closed | — | Negative margin honored only with `VALUE_MARGIN_LATENCY=1` |
| 15 | High | Repeated gate looks are not multiplicity-adjusted | closed | — | Promotion only on the final hard-cap gate look |
| 17 | High | Aggressive guaranteed-death pruning is unproven | closed | — | `isGuaranteedDead` removed; `canPruneAsDead` only when the player cannot act; test `prune` |
| 18 | Medium | `bestBench` banner/comment describe an older stack | closed | — | Banner emitted from parsed flags and load messages |
| 19 | Medium | `parity_test.py` cannot run as written | closed | — | `parity_test` CMake target; script fails loudly without binary/checkpoint |
| 20 | Medium | `runtrace` is not a mirror of `runFullRunOOC` | closed | — | Server-less draft logging guarded; diagnostic header states it is not a mirror |
| 21 | Medium | `v_server.py` comments describe an old layout | closed | — | Comments document the 1,017-value `RAW` layout |
| 22 | Medium | No automated invariant/test suite exists | closed | — | `enable_testing()` and CTest entries added |
| 23 | Medium | `fairgen` does not enable the fair path itself | closed | — | `fairgen` forces fair play and Searcher3 |
| 24 | Medium | `isBattleOver` is never set true | closed | — | Now derived as `outcome != UNDECIDED`; test `small-test isbattleover` |
| 25 | Medium | Native inference probes a hard-coded OpenBLAS path | closed | — | `init_blas()` prints the active backend at load |
| 27 | Low | No dependency lock for Python packages | closed | — | `pyproject.toml` + `uv.lock`; CI checks the lock |
| 28 | Low | Policy input includes hand-authored Expert features | closed | — | Documented; no code change needed |
| 30 | Low | Self-play bootstrap policy for stale `state.env` is undefined | closed | — | Fresh/resume/repair bootstrap state machine in `selfplay/loop.sh` |
| 38 | High | `export_strategic_tok` ignores non-default config flags | closed (2026-08-05) | — | Trainer saves flags; exporter refuses non-default configs |
| 39 | High | `train_combat_dist` validation split never used | closed (2026-08-05) | — | Per-epoch validation loss and best-model selection on it |
| 40 | High | `check_vwin_calibration` has no map-encoder support | closed (2026-08-05) | — | Explicit refusal for map checkpoints |
| 42 | High | CRN warm start destructively re-warms the tree-reuse path | closed (2026-08-05) | — | `rootCarried`/`crnWarmStarted` gate the warm start |
| 43 | Medium | `STS_PVNET`/`STS_S3_*` documentation stale or absent | closed (2026-08-05) | — | Docs corrected |
| 44 | Medium | Token-pipeline hygiene: dead gather, GELU mismatch, NaN-loss zeroing | closed | — | Tanh GELU throughout; non-finite loss raises |
| 47 | Critical | CARD_SELECT legal-action enumeration gaps in S2/S3/canonical | closed (2026-08-05) | cardselect parity fix | Canonical enumerator covers the full validity contract; S2/S3 delegate to it |
| 48 | High | Multi-select full-subset "regression" | closed (2026-08-05) | — | Was a control-S3 battle-skip exploit (§113), not a regression; enumerator fixed and `exitBattle` UNDECIDED guard added |
| 49 | Medium | `STS_TERM_WIN=1` multi-thread crash | resolved (2026-08-06) | — | Fixed for the opt-in arm; TERM_WIN stays off (§116) |
| 51 | High | CardQueue capacity-10 overflow silently corrupts under NDEBUG | closed (2026-08-09) | — | Capacity asserts guarded by `sts_asserts`, matching ActionQueue |
| 52 | High | `std::bad_function_call` crash via empty `PoisonLoseHpAction` | fixed (2026-08-10) | — | Empty action stubs in `src/combat/Actions.cpp` now return valid actions |
| 53 | High | Sacred Bark + Fairy in a Bottle revives at 1 HP | closed (2026-08-10) | — | Ternary precedence fixed in `GameContext::playerOnDie`; regression in `apps/unit_tests/simulator_fidelity_tests.cpp` (`issue_fixes`) |
| 54 | High | Searcher2 `searchToTotalRootStable` infinite loop on zero-growth config | closed (2026-08-10) | — | Zero-growth guard forces the full budget; regression `scum_convroot_stale_outcome` |
| 55 | High | Searcher3 depth-cap leaf cache serves wrong-world values | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 56 | Medium | Liquid Memories zero-cost broken (stale `cardSelectTask`) | closed (2026-08-10) | — | `chooseDiscardToHandCard` uses its `forZeroCost` parameter; test `issue_fixes` |
| 57 | Medium | Time Eater exhaust flag applied to wrong card | fixed (2026-08-10) | — | Replayed card's own exhaust flag used; test `time_eater_exhaust` |
| 58 | Medium | Searcher3 belief collapse admitted "broken" and default ON | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 59 | Medium | `Deck::removeSelected` removes in pick order, not index order | **closed (verified in code 2026-11-30)**; file still said open | not identified | `src/game/Deck.cpp:299-309` sorts `removeIdx` and removes in descending index order. **Inference:** fixed; not re-run against the original repro |
| 60 | Medium | `Deck::removeAllMatching` starts one past the end | **closed (verified in code 2026-11-30)**; file still said open | not identified | `src/game/Deck.cpp:328-334` starts at `cards.size() - 1`; pinned by `tests/vampires_strike_tag_test.cpp:79-84` (CTest `vampires_strike_tag`) |
| 61 | Medium | `Deck::obtainRaw` double-counts stats on save load | closed | #624 | `obtainRaw` counts each card once |
| 63 | Medium | TOKE (Peace Pipe) removes nothing | closed (2026-08-10) | — | Eager `regainControl()` removed from the TOKE campfire option |
| 64 | Medium | Event-fight `regainControlAction` lambdas consume the original context's RNG in a CF branch | closed (2026-08-10) | — | Lambda invoked with the owning context |
| 65 | Medium | Shop-V intercepts event/Neow/relic removals | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 66 | Low | Omamori counter underflow in `exitBattle` | closed (2026-08-10) | — | Decrement guarded with `> 0`; test `issue_fixes` |
| 67 | Low | Default potion slots INVALID instead of EMPTY | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 68 | Low | Multi-select EXHAUST_MANY/GAMBLE masks validate with a stale task | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 69 | Low | Smoke Bomb drink was a zero-effect action | closed (2026-08-26) | `e53f994` | Rule corrected; supersedes the 2026-08-10 guard-only closure |
| 70 | Low | Searcher2 stale `outcome` on fair-mode re-expansion | closed (2026-08-10) | — | `step()` clears the stale outcome; regression `scum_convroot_stale_outcome` |
| 71 | Low | Searcher3 PUCT gate missing `!g_pvnetValueOnly` | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 72 | Low | `STS_REUSE_ALWAYS_Q` dead code | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 73 | Low | Second `winnettest` mode branch unreachable | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 74 | Low | `datagen` silently overrides `STS_FAIR` | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 75 | Low | `STS_WIN_NET` load failure silent | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 76 | Low | `train_combat_pvnet.py` silently falls back to CPU | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 77 | Medium | Final verification is a no-op in sts-cycle | **obsolete** (file said open) | — | Concerned `.pi/extensions/sts-cycle/`, which is not in the repository at `b78188e` |
| 78 | Medium | Escalation limit is not a rejection condition | **obsolete** (file said open) | — | Same `.pi/extensions/sts-cycle/` tooling; not in the repository |
| 79 | Medium | Seed-cap bypasses in verification and safety hooks | **obsolete** (file said open) | — | Concerned `.pi/extensions/` hooks, not in the repository; seed runs now go through `tools/seed_guard.sh` |
| 80 | Medium | `sts-safety.ts` protection gaps | **obsolete** (file said open) | — | `.pi/extensions/sts-safety.ts` is not in the repository |
| 81 | Low | v_server `WIN_BOOSTER.predict` unlocked | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 82 | Low | Value/policy gates needlessly depend on server startup | closed (2026-08-10) | — | `selfplay/loop.sh::needs_server`; native-OOC gates no longer start v_server |
| 83 | Low | Datagen `pre` snapshot shares map with live run | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 84 | Low | `Deck::anyCardBottled` logic inverted | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 85 | High | Lethal Thorns retaliation flips win to loss | closed (2026-08-10) | — | Recorded as closed; no detail in the file |
| 86 | High | Awakened One premature victory (stage 2 skipped) | closed (2026-08-10) | — | Recorded as closed; no detail in the file |

IDs 85 and 86 were renumbered from legacy duplicates of 50 and 51. File names
for the resolved IDs follow `2026-08-0{2,5}-issue-NN-*.md` or
`2026-08-10-issue-NN-*.md`; #51 was
`2026-08-09-issue-cardqueue-silent-overflow.md`.

## Conventions

- Do not add new issue files; open a GitHub issue instead.
- When a kept open issue is fixed, set its status to `closed` with the fixing
  commit or test. Do not rewrite its evidence. Once nothing links to it, it may
  be collapsed into the resolved index.
