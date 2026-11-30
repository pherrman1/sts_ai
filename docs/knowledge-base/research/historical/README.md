# Historical research records

Last verified: 2026-11-30 for page placement and inbound links (moved here from their old KB paths); page contents are unchanged and dated as written.

## Purpose

This directory holds knowledge-base pages whose subject code was removed or
whose research line is closed. They are kept as evidence, not as current
guidance: code pointers in them name files that no longer exist, and
"default", "deployed" or "current" in them means at the time of writing. For
current understanding start at the [knowledge-base index](../../README.md),
[CODE_MAP](../../CODE_MAP.md) and the [research graph](../README.md).

Archive pages live here (or as `evaluation/research-archive-*.md`), never under
`docs/archive/`, which `tools/repo_health.py` rejects.

## Pages

| Page | Moved from | Why historical |
| --- | --- | --- |
| [Searcher3 ISMCTS](searcher3.md) | `research/combat-search/` | Searcher3 removed by [ADR-0019](../../../../decisions/0019-remove-searcher3.md) |
| [Searcher3 belief state](belief-state.md) | `research/combat-search/` (stub left) | ADR-0019 |
| [Searcher3 particle budget](particle-budget.md) | `research/combat-search/` (stub left) | ADR-0019 |
| [S3 obs-stable reuse promotion](s3-obs-stable-reuse-promotion.md) | `decisions/` | Searcher3 default-configuration record; ADR-0019 |
| [V_combat distribution shift (2026-08-09)](vnet-distribution-shift-2026-08-09.md) | `experiments/` | Diagnostic of the Searcher3 VNet leaf; ADR-0019 |
| [Self-play loop](selfplay-loop.md) | `operations/` (stub left) | `selfplay/loop.sh` and its scripts removed by [ADR-0020](../../../../decisions/0020-silver-only-combat-remove-searcher2-and-selfplay.md); also holds the retired `gate_stats` promotion rule |
| [Encounter marginalization final summary (2026-08-10)](encounter-marg-final-summary-2026-08-10.md) | KB root | Closed null result; synthesis in [encounter marginalization](../ooc/encounter-marginalization.md) |
| [Stale implementation audit (2026-08-11)](2026-08-11-stale-implementation-audit.md) | `investigations/` | Reachability map of the August tree; many candidates (Searcher2/3, self-play, datagen loops) were removed later by ADR-0019/0020 |

The stale implementation audit's former index entry, kept verbatim: ranked
cleanup candidates from a reachability + scientific-status map of `apps/`,
`src/`, `include/`, `bindings/`. Identified 14 high-confidence dead CLI modes,
2 load-only dead flags, and ~20 superseded-connected items. Recommends 6
sequential cleanup batches plus deferred items. **Phase 6 Batch 1 completed
2026-08-12:** the four server-dependent benchmark modes (`restbench`,
`shopbench`, `allbench`, `skipbench`) and their wrappers were removed; 10
high-confidence dead CLI modes remain for Batch 2. Corrected 2026-08-11 to fix
classification errors (datagen caller, S3_UNION_EXPAND behavior,
ENDTURN_MARGINALIZE behavior, missing reuse flags).

The stubs at the old paths of three pages keep links from pages this move did
not edit working. Once those links point here, the stubs can be deleted.
