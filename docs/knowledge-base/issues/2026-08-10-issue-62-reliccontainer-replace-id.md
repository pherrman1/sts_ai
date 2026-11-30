# Issue 62: `RelicContainer::replaceRelic` compares wrong ID

- **Status:** **OPEN** — real engine bug, still present at `b78188e`
  (2026-11-30): `src/game/Game.cpp:33` compares `relic.id == r`.
- **Tier:** Medium
- **Date:** 2026-08-10
- **Last verified:** 2026-11-30 against `b78188e`
- **Source:** Investigator audit 2026-08-10, `src/game/Game.cpp:29-36`

## Current state (2026-11-30)

- The wrong comparison is unchanged: `src/game/Game.cpp:29-37`
  (`RelicContainer::replaceRelic`, declared `include/game/RelicContainer.h:38`).
- **Latent, not reachable by default:** no code outside the definition calls
  `replaceRelic` (`rg replaceRelic` over the repository excluding `docs/` finds
  only the declaration and definition). The Forgotten Altar Golden Idol →
  Bloody Idol path now uses `relics.remove(RelicId::GOLDEN_IDOL)` followed by
  `obtainRelic(...)` (`src/game/GameContext.cpp:3228-3229`), so the stale-entry
  symptom below is not produced by current default play. Any future caller
  would hit the bug.
- Fixing the comparison is an engine change: it needs the independent review
  required for engine fixes (AGENTS.md "Verification tiers").
- The line numbers in the sections below describe the 2026-08-10 code.

## Symptom

`RelicContainer::replaceRelic` checks `if (relic.id == r)` instead of
`if (relic.id == o)`. The Golden Idol→Bloody Idol event leaves a stale
GOLDEN_IDOL entry (bits cleared but still in the `relics` vector). Visible
to `size()`, N'loth's relic shuffle, and `getRelicValue`.

## Evidence

- `Game.cpp:29-36`: `relic.id == r` should be `relic.id == o`.
- `GameContext.cpp:2792`: Golden Idol→Bloody Idol event.
- `GameContext.cpp:2795-2800`: N'loth's relic shuffle reads `size()`.

## Why it matters

The stale entry persists and affects any logic that iterates relics, including
N'loth's event and relic counting.

## Candidate fix directions

Fix the comparison: `if (relic.id == o)`.

## Relevant code

- `src/game/Game.cpp:33`
