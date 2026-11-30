# StS AI — Experiment Ledger

The experiment ledger is **chronological evidence**. It records every tried
modification, configuration, and measured result — positive, null, negative,
invalidated, and superseded.

Historical statements such as "best," "current," "deployed," or "running"
describe the state at that point in time unless later evidence says otherwise.

The 2026-08-22 Phase-1b Search-Age preregistration is recorded below in the
chronological ledger.

## Where to find current truth

- **Current baselines** — qualified executable configurations and benchmark
  numbers: [`docs/knowledge-base/evaluation/current-baselines.md`](docs/knowledge-base/evaluation/current-baselines.md)
- **Current research status** — active, parked, and closed research lines:
  [`docs/knowledge-base/evaluation/current-research.md`](docs/knowledge-base/evaluation/current-research.md)
- **Current research understanding** — topic-oriented maintained synthesis:
  [`docs/knowledge-base/research/README.md`](docs/knowledge-base/research/README.md)
- **Current architecture** — implementation contracts:
  [`docs/knowledge-base/architecture/`](docs/knowledge-base/architecture/)
- **Session history** — historical session narratives are retained only in Git history when needed for provenance.

## Reading rules

1. **Project-fair and known-RNG results are separate regimes** and must never
   be compared as one progression.
2. **Experiment identifiers (§N)** are historical. Do not renumber them.
   Locate a section by searching the appropriate ledger shard. A PR writes a
   new entry as `§TBD` (or `§TBD-<label>`); `tools/ledger_assign.py` assigns
   the number when the PR merges.
3. **Missing flags, hashes, or artifacts remain unknown.** Do not reconstruct
   them from incomplete provenance.
4. **The `fairgen` mode does not set `STS_FAIR` or `STS_SEARCHER3`**; a
   historical entry that omits either flag does not establish the intended
   project-fair Searcher3 generation path.

## Ledger shards

Historical experiment content is stored in contiguous chronological shards
under [`docs/experiments/`](docs/experiments/). Each shard is a frozen slice
(except the current append target). The original order is unchanged.

| Shard | Coverage | Status |
| --- | --- | --- |
| [`ledger-01.md`](docs/experiments/ledger-01.md) | Current findings summary (2026-08-08) through §27 rich fair value net (2026-07-15) | FROZEN |
| [`ledger-02.md`](docs/experiments/ledger-02.md) | §28 Fair-play FULL-RUN validation through §66 Checkpointed combat-strength policy | FROZEN |
| [`ledger-03.md`](docs/experiments/ledger-03.md) | §67 Checkpoint-oracle distilled OOC action NN through §96 Wave A1/B sweep Q_win | FROZEN |
| [`ledger-04.md`](docs/experiments/ledger-04.md) | §97 Combat value net under the gate stack through §116 Phase 3 Stage 2 TERM_WIN | FROZEN |
| [`ledger-05.md`](docs/experiments/ledger-05.md) | §117 Searcher2 rollout-usage diagnostic through §135 Leaf-state diagnostic infrastructure | FROZEN |
| [`ledger-06.md`](docs/experiments/ledger-06.md) | §135a Leaf-state diagnostics gate-matching (2026-08-08) through §880 X4 hallway fights of the 1.2M teacher on identical states (2026-11-28/29); its § headings are not in numeric order (the file starts with §175 and its last heading is §876), so locate a section with `grep -nE '^#+ §N\b' docs/experiments/ledger-06.md` | FROZEN |
| [`ledger-07.md`](docs/experiments/ledger-07.md) | Entries merged after 2026-11-30 | **CURRENT** — append here |

## Appending new experiments

New experimental results append to the **CURRENT** shard
([`ledger-07.md`](docs/experiments/ledger-07.md)). `ledger-06.md` was frozen
on 2026-11-30; `tools/ledger_assign.py` numbers new `§TBD` entries above the
highest § in all shards, so numbering continues across the shard change.

When the current shard becomes too large:
1. Mark it FROZEN in this index.
2. Create the next `ledger-NN.md` (two digits, no suffix).
3. Update the index table and mark the new shard CURRENT.

## Lossless guarantee

The historical content of the old monolithic `EXPERIMENTS.md` is preserved
byte-identically across the six ledger shards. Concatenating `ledger-01.md`
through `ledger-06.md` reproduces the original historical content from line 30
onward exactly.

## Previous conventions (historical)

**Fixed setup unless noted:** Ironclad, ascension 0, seeds `0..N-1`, 8 threads
(OpenMP). Combat is MCTS via the built-in `BattleScumSearcher2` (a
*known-RNG* solver — rollouts see the real upcoming draws, so numbers are an
optimistic upper bound, not fair-play). Out-of-combat decisions use
`ScumSearchAgent2`'s heuristic policies unless the experiment replaces one.
All harness code is in `apps/one_combat.cpp`.

Metrics: **win%** (normally reached and beat the Act 3 boss; all-key runs can
continue to Act 4), **avg_floor** (how deep it got), **avg_hp_end**, and
compute. Despite its label, `bestBench` **cpu_sec/run** is mean per-run
steady-clock elapsed time; **wall** is the outer benchmark wall time.
