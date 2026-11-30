# Investigations

Last verified: 2026-11-30 for the index and relevant code (historical pages moved to research/historical/). Older scopes: git history.

This directory is for reproducible, unresolved technical investigations. An
investigation is evidence collection, not a decision or a speculative design.

## Current investigations

- [Hardcoded decision rules (2026-11-15)](2026-11-15-hardcoded-decision-rules.md) — #1055 step 1: every rule, chain, fallback and choice-set restriction in the PPO stack, the old default chain and combat, with firing rates from 1,927 recorded games (0 PPO fallbacks) and the javap check of the choice sets; open: out-of-combat drink tokens (a real missing choice), combat pruning counts.

- [Situational Silver leaf evaluation (2026-10-14)](2026-10-14-silver-situational-leaf.md) — which run circumstances Silver's terminal score ignores; post-boss heal already modeled; final-fight potion credit tested in §466 (NOT_SHOWN); open: A20 first act-3 boss heal mis-credit, loss-branch potion credit, Burning Blood heal.

- [Silver retained-search queue-item audit (2026-09-21)](2026-09-21-silver-retained-search-audit.md) — bounded opportunity and native boundary audit for `curCardQueueItem`-only retained-state merging; narrow candidate remains unqualified and no search behavior changed.

Historical records moved to [research/historical/](../research/historical/README.md):
the [stale implementation audit (2026-08-11)](../research/historical/2026-08-11-stale-implementation-audit.md),
many of whose Searcher2/Searcher3 and self-play findings were overtaken by ADR-0019 and
ADR-0020, and the resolved Searcher3 reuse investigation, distilled into
[`s3-obs-stable-reuse-promotion.md`](../research/historical/s3-obs-stable-reuse-promotion.md).
The historical PVNet headline investigation remains in this directory as a
closed reproducibility record, not an active task.

## Required record format

Each investigation should include status, `Last verified`, symptom, scope,
exact reproduction, expected/observed results, evidence, hypotheses labelled
**Inference**, eliminated hypotheses, current blocker or next check, and a
`Relevant code` section. Close it with the fixing commit/test or mark it
obsolete if the reproduction disappears.

## Relevant code

- `src/sim/search/ScumSearchAgent2.cpp` — whole-run playout driver (combat backend dispatch, OOC steps).
- `apps/one_combat.cpp` — reproducibility and CSV producer paths.
- `paired_analysis.py` — current CSV consumer.
- `CMakeLists.txt` and `.gitmodules` — bootstrap discrepancy.
