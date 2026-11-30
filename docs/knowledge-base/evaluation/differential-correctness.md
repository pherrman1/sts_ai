# Java/native differential correctness

Last verified: 2026-11-30 for the folded engine fix switches (refactor W4-P2); 2026-11-03 for the out-of-combat relic and event rules section against its unit tests and the pinned-jar javap; 2026-11-02 for the lethal-heal, empty-pile and blocked-hit Thorns paragraph against its unit tests (Java semantics recalled, not re-read from bytecode); 2026-09-28 against the native adapter and a bounded live capture; parity probe section 2026-10-19 against its unit tests; Mayhem paragraph 2026-10-19 against the pinned bytecode; Magnetism paragraph 2026-10-20 against its unit test and the live verdicts (Java semantics recalled, not re-read from bytecode); unplayable-autoplay paragraph 2026-10-20 against the pinned-jar javap.

**Folded switches (2026-11-30).** The engine `STS_*_FIX` kill-switches named
on this page were removed in refactor W4-P2: each fix is unconditional, and
"default on, `=0` restores" describes the removed switch, not a current
option. Setting one of those names now stops `one_combat` and the az run
driver ([environment variables](../operations/environment-variables.md)).
`STS_NEOW_TRANSFORM_CURSE_FIX` (ADR-0038) still exists.

## Purpose

The differential harness is a debug correctness boundary between a fixed-seed
vanilla Ironclad run and sts_lightspeed. It records stable MCP decision
boundaries as versioned JSONL and lets a native adapter compare state,
re-enumerated legal semantic actions, and the selected action without
resynchronizing random streams.

## Current implementation

tools/live_game_driver.py --differential-trace adapts the existing live
driver. The ordinary Silver/OOC provider and deterministic fallback policy are
unchanged. Run-control actions execute without requiring a native decision identity or
post-action canonical state. Their rows are excluded; each stable decision contains
normalized pre/post state, the complete captured legal candidate set, the
canonical selected identity, and the concrete MCP tool call.

Combat identities use the existing Silver fingerprint. OOC identities use the
provider's existing semanticKey; MAP retains its primitive x,y identity.
The trace records the OOC policy in header provenance and each OOC decision;
missing, unknown, or conflicting policy tags fail closed. MCTS retains its
semantic target candidates, while V4 uses its current-screen primitive
identities. Replay applies only the selected source primitive, leaving any
following selector to its own recorded decision. Each OOC decision also records
whether it uses a fresh policy score or the advisor's retained compound target.
Retained selectors enumerate all physical card occurrences; independently
scored MCTS selectors group equivalent copies just as the provider does.
An action without a native-replayable identity is recorded as
UNSUPPORTED_BOUNDARY instead of being guessed.

tools/differential_replay.py consumes a trace and a native JSONL adapter. The
adapter receives one decision row at a time and returns state, legalActions,
after, and optionally rng/postRng. The replay compares the pre-action state,
legal identity set, unique selected-action resolution, and post-action state,
stopping at the first difference. It reports STATE_DIVERGENCE,
RNG_CONSUMPTION_DIVERGENCE, LEGAL_ACTION_SET_DIVERGENCE,
RECORDED_ACTION_NOT_FOUND, RECORDED_ACTION_AMBIGUOUS,
UNSUPPORTED_BOUNDARY, or BOUNDED_PREFIX_EQUIVALENT. Replay requires one header,
one closing summary, consistent trace identities, increasing decision indices,
and a matching summary count and content hash. A trace with no decision records
fails with TRACE_OR_SCHEMA_ERROR (`no_decisions_captured`). An errored or
truncated capture cannot report equivalence; capture exceptions retain an
explicit failed boundary, including failures after a command executes.

Only a successfully bounded capture (`outcome=max_steps`) can return
BOUNDED_PREFIX_EQUIVALENT. It does not claim complete-run parity. Terminal
post-states currently have no qualified shared representation and are recorded
as `UNSUPPORTED_BOUNDARY: terminal_state_unqualified`, instead of comparing raw
MCP output with native canonical state. No full-run equivalent result is emitted.

Hidden RNG is separate from public observations. --capture-hidden-rng records
only an inspector-supplied debugRng object under the differential trace
record. tools/differential_rng.py verifies the installed vanilla
Random.counter, RandomXS128.seed0/seed1, and getState(int) contract. No RNG
values are imported into Silver, OOC observations, policy scoring, or native
execution.

Canonical OOC comparison excludes reward-pity counters, including
importer placeholders, and room fields the public importer does not populate. Details are restricted to the active screen, and sold
shop slots use a common unavailable representation. This is a public-state
projection, not equality of hidden counters or stale simulator storage.

## Verification

Focused checks:

    python3 -m unittest tests.test_differential_trace tests.test_live_game_driver tests.test_live_game_driver_ooc -q
    ctest --test-dir <build-dir> -R differential_trace --output-on-failure

The trace test replays a native self-fixture and covers precise state diffs,
RNG-only diagnostics, missing and ambiguous identities, legal-set mismatch,
schema round-trip, hidden-RNG isolation, and vanilla-JAR preflight.

## Native replay and current boundary

`one_combat differentialreplay` now constructs an Ironclad run from the trace's
numeric seed and ascension, resolves recorded semantic actions uniquely, and
steps the current native simulator. Combat legal actions use native Silver's
root enumeration without running search. OOC source identities share the live
policy's identity contract. A trace must start at the initial Neow
boundary; replay does not reconstruct an arbitrary resumed run.

Set `STS_DIFFERENTIAL_TRACE=1` in the advisor environment to emit canonical
comparison states. It is off by default. Set `STS_DIFFERENTIAL_DEBUG_RNG=1` in
the game's environment when requesting hidden-RNG diagnostics. RNG tuples are
captured on the game thread with the immutable observation and retained when
its asynchronous advisor response arrives; they never enter the public
observation, its hash, or the advisor request.

The focused `native_differential_replay` check exercises native self-replay.
It establishes adapter plumbing, not Java/native equivalence. Live capture
must retain the first precise mismatch or unsupported boundary; do not change
simulator semantics or resynchronize RNG to make the harness pass.

The real Java fixture `tests/fixtures/differential/neow-intro-unsupported.jsonl`
records seed 0 / A0 stopping at the initial Neow Talk page with
`EVENT_PHASE_UNREPRESENTABLE:Neow:1`. Two native replays return the identical
unsupported result. There is one captured boundary and zero compared supported
decisions. This is evidence for precise failure reporting, not Java/native
parity or a complete-run pass. The adjacent receipt records executable hashes.

## Exact one-step combat parity probe

The whole-run replay above stops at its first difference and has compared no
real decision yet. The combat parity probe instead restarts every step from
the game's own state, so one difference does not end the comparison.

- Recording: run the game with `STS_DIFFERENTIAL_DEBUG_RNG=1` and the driver
  with `--parity-trace`. Each advisor row then keeps the raw observation, all
  12 RNG streams and, in the same `debugRng` envelope, `drawPileUuids`: the
  true draw-pile order, bottom to top. The public observation still sorts the
  draw pile, and decisions are unchanged.
- Replay: `combat_parity_probe` imports each Silver combat decision with the
  live importer and reorders the draw, discard and exhaust piles into the true
  order. It then seeds the six combat RNG streams from the game, applies the
  recorded action with `ScumSearchAgent2::takeAction`, and projects the result
  with `wireFromSearchState`. The next recorded observation is imported and
  projected the same way. Fields that round-trip through the importer on both
  sides are comparable. Native bookkeeping that Java never exports is not:
  the importer fills a default on the game side while the engine evolves it.
  These are `loopCount`, `cardsDrawn`, `energyWasted`, `monsterTurnIdx` and
  `curCardQueueItem`, listed in `UNOBSERVABLE_FIELDS` and reported in their
  own section, never in verdicts. Before projecting, both sides drop payloads
  whose flag is off, because the engine clears some states by their bit only
  and a fresh import starts from zero: `statusMap` entries of inactive player
  statuses, `uniquePower0` of a monster with no status from `ANGRY` to
  `TIME_WARP` (Hexaghost keeps its orb counter), and `cardSelect` outside
  `CARD_SELECT`. No Draw's amount is set to 0 (native stores 1, Java -1;
  only its presence is read).
- Action identity: the recorded fingerprint embeds importer card ids, which
  depend on which rows were imported. The probe matches without those ids
  and picks the copy by the Java UUID the driver clicked.
- Comparison: `tools/combat_parity.py run TRACE --probe BIN --out-dir OUT`
  diffs every other field (ignoring only `uniqueId`, `isolatedSearchSeed`,
  `observedGeneration` and `nextUniqueCardId`) plus the six RNG counters and
  seeds. The exhaust pile is compared as a multiset, because Java exhausts
  end-of-turn ethereal cards in an unseeded shuffled order
  ([Java reference audit](../behavior/java-reference-audit.md#ethereal-exhaust-order-at-end-of-turn-parity-not-reproducible)). A change in any of the six Java streams with no native combat
  counterpart (`cardRng`, `eventRng`, `merchantRng`, `monsterRng`,
  `relicRng`, `treasureRng`) during a combat step is a mismatch. It writes `verdicts.jsonl`, `summary.json` and `REPORT.md` with
  mismatched fields, skip reasons and coverage per action, encounter, relic,
  potion, power and card. A step whose next state is out of combat compares
  only the outcome; the HP difference is informational, because post-combat
  heals apply first in Java.
- A mismatch is an engine, importer or exporter defect, or a representation
  gap; triage each one with the Java reference audit before changing the
  simulator. Runic Dome steps, steps without RNG or draw order, selections
  holding cards outside the piles (Exhume, Armaments, Dual Wield), fallback
  actions, rows without `post_screen_kind`, and actions the native root
  cannot resolve are skipped by reason.
- Known limit: at a mid-card selection, `battleContextFromWire` replays the
  interrupted card before the game RNG is applied, so that replay uses the
  isolated search seed. Its effects already happened in Java and are in the
  imported state; only RNG drawn by the replay itself is not the game's.

`tests/test_combat_parity.py` (ctest `combat_parity`) uses a real
observation fixture with synthetic RNG and draw order. It proves the
plumbing (draws follow the given order, RNG comes from the game, skip
reasons) and has a positive control: Defend with a hand-written correct
successor gives MATCH, and one wrong field gives exactly that mismatch. It
does not prove parity.

The first canary (§531; 2026-10-18, one A20 run on the PC, 69 steps, 3 encounters)
compared 34 combat steps: 26 matched, 8 mismatched, 2 were skipped. Seven
mismatches were the export leftovers above. One was an engine difference:
when Uppercut kills its target, the game applies no Weak or Vulnerable to the
dead monster, while the engine did. `STS_DEAD_TARGET_DEBUFF_FIX` (default on,
`=0` restores) now makes a debuff or buff on a dead, half-dead or escaped
monster do nothing, matching the guard read from the bytecode (see the
[Java reference audit](../behavior/java-reference-audit.md#powers-on-dead-targets-mismatch-fixed)).
**Inference:** this matters only where a dead monster's powers survive, such
as a Darkling or Awakened One coming back. The canary
stopped on a driver mapping bug: MCP lists the untargeted Explosive Potion
once per monster. The driver now takes the first of those identical
candidates when Silver gives no target. Parity traces also drop the Silver
search tree (about 85 MB per combat row).

The flag-only clearing behind those leftovers is harmless for game rules,
because re-applying a power overwrites the old amount. It did reach the combat
net features: `powerVal` read the leftover amount, so a spent Vigor or an
ended Flame Barrier kept its old value for the root prior and root table nets.
`STS_ACTIVE_POWER_FEATURES` (default on, `=0` restores) reads 0 for a power
whose flag is off.

The second canary (§536; 2026-10-18, a full A20 run on the PC that reached
floor 16 in Act 1, 9 encounters) compared 135 combat steps: 126 matched and 9
did not. The probe now also ignores a dead monster's powers, because Java
clears them only in `updateDeathAnimation`. `STS_CURL_UP_LETHAL_FIX` (default
on, `=0` restores) stops native Curl Up on a lethal hit. Still open:

- A Discovery pick leaves `cardRandomRng` at counter 184 in Java and 3
  natively.
- A card whose cost was set to 0 for the turn keeps `costForTurn` 0 in the
  discard pile natively; Java resets it. Fixed by `STS_PILE_COST_RESET_FIX`
  (see below).
- Perfected Strike counts one Strike fewer after Havoc exhausts a Strike
  (fixed, §556 below).
- Havoc's random target differs (`lastTargetedMonster`).
- Hexaghost records Inferno twice in Java's move history (resolved below).

The run ended on a live advisor crash, not a parity issue. The live importer
sent every reward exit to the map, but after an act 1 or 2 boss the player
sits on map row 15, which has no node to pick. An OOC rollout from the boss
card reward then reached a map screen with no legal action, and
`ScumSearchAgent2::stepRandom` read past the empty list. Leaving those
rewards now opens the boss chest, as native `afterBattle` does, and
`stepRandom` throws instead of reading out of bounds
(`tests/fixtures/live_act1_boss_card_reward.json`, checked by
`live_ooc_parity`).

Continuing canary 2 past the crash (after #672, #676 and #677) reached floor
29 in Act 2, with 260 matching and 30 mismatching steps in total. It found one
more engine bug: a Blood Potion drunk in combat healed 40% of max HP without
Sacred Bark and 20% with it, the reverse of the game.
`STS_BLOOD_POTION_HEAL_FIX` (default on, `=0` restores) fixes it. Also open:
- Java draws one more `aiRng` value when Blood for Blood kills a Mugger.
- Native sets a `miscBits` flag in the Two Thieves' turn that Java has not.
- After a Discovery, end-of-turn draws differ by one `shuffleRng` draw and
  an upgrade flag sits on another copy. Not Discovery: the old importer
  aliased Matryoshka onto Warped Tongs, which upgrades a random hand card with
  `shuffleRng` at the start of the turn. Re-running these steps with the
  `STS_IMPORTER_HIGH_RELIC_FIX` probe (below) matches; with `=0` it
  reproduces the mismatch.
- The run stopped on a Headbutt selection with pending actions
  (`silver_selection_pending_actions`). Cause (javap of the pinned JAR):
  the Headbutt hit's monster reactions are still queued with `addToBot`
  behind the open grid (Shelled Parasite `ReducePowerAction` Plated Armor;
  Writhing Mass Malleable `GainBlockAction` and Reactive `RollMoveAction`,
  also overnight seed 111194455 floor 38; defensive Guardian Sharp Hide
  thorns, seed 111200382 floor 16; Byrd Flight `ReducePowerAction`, seed
  111200385 floor 21; offensive Guardian crossing Mode Shift, `VFXAction` and
  `ChangeStateAction` "Defensive Mode", seed 111200388 floor 16; louse Curl Up
  `ChangeStateAction` "CLOSED", `GainBlockAction` and `RemoveSpecificPowerAction`,
  seed 111200389 floor 5; Headbutt killing a Darkling to half-dead, its queued
  Regrow `SetMoveAction`, seed 111200400 floor 35; a lethal Headbutt into a Byrd,
  whose Flight `ReducePowerAction` stays queued, seed 111200421 floor 28; Headbutt
  removing Donu's last Plated Armor, seed 111200422 floor 50). The producer now emits them and
  the importer imports them; see live-model-inspector.md.
- The run stopped on a Discovery choice under Hex
  (`silver_card_reward_pending_actions`, seed 111200415 floor 21, Chosen and
  Byrds): `HexPower.onUseCard` queues `MakeTempCardInDrawPileAction(Dazed)`
  behind the choice. The producer now emits it as `SHUFFLE_DAZED` and the
  importer imports it; see live-model-inspector.md.
- Same stop on a Colorless Potion offer (seed 111200417 floor 37, Transient):
  Toy Ornithopter's `HealAction(5)` is queued behind the choice. The offer now
  carries it as a `public_actions` tail.

Overnight live play on 2026-10-19 (seeds 111194452-460) found that the live
importer gave the player phantom relics. The combat `Player` has 128 relic
bits, but `importSilverRoot` shifted every relic id, so ids >= 128 set the bit
of id - 64: Thread and Needle became Strike Dummy (+3 on Strikes), Maw Bank
became Wrist Blade (+4 on 0-cost attacks). This affected the live advisor and the
parity probe, not the simulator's own `GameContext` path.
`STS_IMPORTER_HIGH_RELIC_FIX` (default on, `=0` restores) gives those relics no
combat bit; no combat code reads them.
The same importer also lacked the native leader victory rule: Java has no
power for it (`GremlinLeader.die` makes the other monsters escape;
`Reptomancer`, `TheCollector` and `BronzeAutomaton.die` kill them), so killing
the Gremlin Leader with a minion alive returned `UNDECIDED` natively where the
game returned victory. `STS_IMPORTER_MINION_LEADER_FIX` (default on, `=0`
restores) sets native `MINION_LEADER` on those four monsters at import.
The same night, on seed 111194455, player Thorns killed a Byrd partway
through its Peck; the game skipped its remaining pecks and native landed them
(46 vs 44 HP). `STS_DYING_ATTACKER_FIX` (default on, `=0` restores) cancels a
dead or half-dead monster's queued hits, as Java's `DamageAction` does.

The same overnight runs (problem 10) showed Perfected Strike hitting harder
natively (53 -> 26 HP vs 29 in the game: one more Strike counted). Java
`PerfectedStrike.countCards` counts Strike-tagged cards in hand, draw and
discard only. The live importer recounted `strikeCount` over every imported
card, including the exhaust pile and Stasis cards, while native combat drops a
Strike from the count when it is exhausted or taken by Stasis. So every Strike
exhausted earlier (Havoc, Fiend Fire) added one, and the probe's post-step
recount showed the canary's "game 5 / native 4" after Havoc exhausted a
Strike. Also, a Perfected Strike autoplayed by Havoc or Mayhem is off the draw
pile when its damage is calculated (`PlayTopCardAction` moves it to limbo and
`UnlimboAction` removes it before it is queued), so Java does not count it;
natively it counted itself. `STS_STRIKE_COUNT_FIX` (default on, `=0`
restores) fixes both. Havoc's `lastTargetedMonster` difference is a separate
issue: Java's `PlayTopCardAction` writes no last-target field.

Four smaller monster-side differences from the same overnight list and the
canary 2 carry-overs are fixed behind default-on flags (`=0` restores):
`STS_SLIME_SPLIT_RNG_FIX` (native drew two extra `aiRng` rolls on a large
slime split), `STS_MUGGER_DEATH_RNG_FIX` (the game draws `aiRng` for the
Mugger's death sound), `STS_DEAD_MONSTER_BLOCK_FIX` (Curl Up block queued
before a later hit killed the louse) and `STS_IMPORTER_THIEF_GOLD_FIX` (the
importer never set the native stolen-gold bit, so the probe reported
`miscBits` 0 vs 1 in Two Thieves). After a split the game reports
`lastTargetedMonster` 1 when the targeted slime is gone (the inspector's
default for a target it no longer emits); native keeps 0. Only the Shield
and Spear fight reads that field, so it is left as a known
representation-only difference.

Live parity problem 29 (seed 111200385, Two Thieves) stopped Silver with
`silver_live_action_lowering` after the Looter fled. The inspector's `dead` is
`isDeadOrEscaped()`, which includes `isEscaping`, but its `escaping` field is
`AbstractMonster.escaped`, which Java sets only when the escape animation ends.
In between, the importer kept the 14-HP Looter as a targetable live monster,
while the live target list had already dropped it, so an action aimed at it had
no live target. `STS_IMPORTER_ESCAPING_MONSTER_FIX` (default on, `=0` restores)
imports a `dead` monster with HP left that is not half dead as escaping.
**Inference:** the state cleared after a game restart because the reloaded
combat no longer contains the fled monster.

The same night showed Blessing of the Forge upgrading Ascender's Bane natively
but not in the game (seed 111194457). The engine's upgrade-all-in-hand action
(Blessing of the Forge, Armaments+) upgraded every card, while Apotheosis,
Warped Tongs and the Armaments choice already skipped cards that cannot be
upgraded. `STS_HAND_UPGRADE_ALL_FIX` (default on, `=0` restores) skips them
there too, so a Burn in hand no longer becomes Burn+. **Inference:** the game
skips statuses here for the same reason it skips curses (its `canUpgrade`
rule); only the curse case was observed live.

The same overnight runs showed Mayhem playing the wrong card natively (seed
111194457: Reptomancer and Jaw Worm horde). The game plays the top card after
the start-of-turn draw (`MayhemPower$1` queues `PlayTopCardAction` at the
bottom when it runs, behind `DrawCardAction`); the engine played the pre-draw
top, so Burning Pact's hand selection never opened and a pre-draw Clothesline+
won a fight the game had not ended. `STS_MAYHEM_AFTER_DRAW_FIX` (default on,
`=0` restores) plays it after the draw.

A run on 2026-10-20 (seed 111200435, problem 41) showed the game's exhaust
pile one card longer than native after four Havoc+ plays; each time the card
Havoc played was unplayable (Burn, Burn+, Clash+ with a non-attack in hand).
The engine dropped an autoplayed card that failed `canUse`, so it reached no
pile. In the game (pinned-jar javap, `GameActionManager.getNextAction`), such
a card is removed from the queue and, because it is in autoplay, gets
`dontTriggerOnUseCard = true` and a `UseCardAction` at the bottom: no `use`,
no `onUseCard`/`onAfterUseCard` hooks, but the action still routes it
(exhaust when `exhaustOnUseOnce || exhaust`, Strange Spoon on cardRandomRng
for non-powers, otherwise discard; powers leave combat).
`STS_UNPLAYABLE_AUTOPLAY_FIX` (default on, `=0` restores) does this
(`tests/unplayable_autoplay_test.cpp`). Java `cardPlayable` also rejects a
targeted card whose target `isDying` (or when every monster is dying or
escaping), so an autoplay at an already-dead target takes the same path. It
does not reject a half-dead (Darkling, Awakened One; `isDying` stays false at
0 HP) or escaping target: the game uses that card normally. The engine does
not model that case and keeps its legacy behavior there (Open question for a
later fix). Problem 44 (seed 111200436, Distilled
Chaos over Ascender's Bane, Defend, Shrug It Off) hit the same path and showed
a second difference: the game discarded Bane, Defend, Shrug, native Shrug then
Defend. `PlayTopCardAction` queues `NewQueueCardAction(card, target, false,
true)`, whose `addCardQueueItem(item, false)` appends, so autoplayed cards
play first-in first-out; the engine pushed each to the front of the card
queue. `STS_AUTOPLAY_QUEUE_ORDER_FIX` (default on, `=0` restores) appends.
Problem 55 (seed 111200445, Velvet Choker, Rupture played as the sixth card
under Duplication) showed the game resolving one play (cardsPlayedThisTurn 6,
one Bird-Faced Urn heal) while native also played the copy. The same javap
shows `getNextAction`'s `canPlayCard = canUse || dontTriggerOnUseCard` with
no `purgeOnUse` exception, so a replay copy must pass `canUse` (Choker's
`canPlay`, a dying target, ...) and otherwise only poofs; the engine let
every purge copy skip `canUse`. `STS_PURGE_COPY_CAN_USE_FIX` (default on,
`=0` restores) applies `canUse` to copies
(`tests/purge_copy_can_use_test.cpp`).

A run on 2026-10-20 (seed 111200447, floor 8, problem 58) woke a sleeping
Lagavulin with Metallicize 12 by a Strike: the game kept Metallicize 4, native
removed it. The pinned-jar javap shows both wakes running
`changeState("OPEN")`, which queues `ReducePowerAction(Metallicize, 8)`; the
engine already subtracted 8 on the natural wake but removed the power on the
damage wake. `STS_LAGAVULIN_WAKE_METALLICIZE_FIX` (default on, `=0`
restores) subtracts 8 (`tests/lagavulin_wake_metallicize_test.cpp`).

A run on 2026-10-20 (seed 111200429, The Guardian, problem 39) played
Magnetism on turn 1; every later end-turn verdict had a six-card game hand
against a five-card native hand, with cardRandomRng diverging at the same
steps. The engine never implemented `MagnetismPower.atStartOfTurn` (the case
was a commented-out no-op), so it neither added the card nor rolled
cardRandomRng. The game, unless the monsters are basically dead, rolls
`returnTrulyRandomColorlessCardInCombat()` (cardRandomRng, the 34-card
non-healing colorless pool) once per stack immediately and queues
`MakeTempCardInHandAction` at the bottom, ahead of the turn's draw; Master
Reality upgrades the card and a full hand sends it to the discard pile.
`STS_MAGNETISM_FIX` (default on, `=0` restores) implements this
(`tests/magnetism_start_of_turn_test.cpp`).

A run on 2026-10-20 (seed 111200456, Slime Boss, problem 62) showed
`monsterCount` game 3 against native 4 after the Spike Slime (L) split at
s217; every later step matched. Java never prunes or reuses monster slots:
`SuicideAction` leaves the parent in `MonsterGroup.monsters` and each
`SpawnMonsterAction` with smart positioning inserts at the number of monsters
(dead ones included) left of the child's drawX, so the raw list there has 5
entries. The inspector emits the fixed native layout (0,1,2, replaced slime
parents dropped) and reports 3. Native put the children in slots 0 and 1 (the
dead boss's) but still grew the count by one, leaving an always-dead empty
slot 3. The alive monsters and their order are the same in all three views and
every loop over `monsterCount` skips dead slots, so the difference is
representational. `STS_SLIME_SPLIT_MONSTER_COUNT_FIX` (default on, `=0`
restores) grows the count only to `placeIdx+2`
(`tests/slime_split_monster_count_test.cpp`). The same step's
`endHpGameMinusNative` of 6 at s221 is Burning Blood healing after combat,
which Java applies before the inspector's post snapshot.

Runs on 2026-10-20 (seed 111200436, problem 45; seed 111200459, problem 65)
showed the Awakened One's Strength game N+2 against native N after every
Power play. Native never implemented `CuriosityPower.onUseCard` (the hook in
`onUsePowerCard` was commented out). Live decisions re-import the game state,
so the gap reset at the next import; it persisted when native carried the
state on (#65). `STS_CURIOSITY_FIX` (default on, `=0` restores) queues
Strength equal to Curiosity at the bottom for each monster holding it on
every Power use, copies included (`tests/curiosity_power_play_test.cpp`).

A run on 2026-10-20 (seed 111200459, Awakened One, problem 64(d)) played
Purity as the last card in hand on Letter Opener's third skill. The game
finished the play at once (no selection, every monster 5 HP lower); native
opened an empty `EXHAUST_MANY` selection with Letter Opener's damage queued
behind it. Java `ExhaustAction.update` sets `isDone` when the hand is empty
before any screen opens; native `ExhaustMany` had no such guard.
`STS_EXHAUST_EMPTY_HAND_FIX` (default on, `=0` restores) adds it
(`tests/exhaust_empty_hand_test.cpp`).

A run on 2026-10-19 (seed 111194463, Act 3) stopped when the bot played
Panache, because the live importer refused it. Java `PanachePower.amount` is
the cards-left countdown and the damage is a private `damage` field, which the
producer did not send. The engine also differed: a new Panache started its
countdown at 0, so it dealt damage on the next card, and the countdown never
went back to 5, so it dealt damage on every later card that turn. The
producer now sends `panacheDamage`, the importer maps it, and
`STS_PANACHE_FIX` (default on, `=0` restores) makes the engine count from 5,
reset after damage, and let a second copy add damage only.

Live play on 2026-10-19 (seed 111200384, Slime Boss) stopped twice on a
Gambler's Brew hand selection as `silver_selection_pending_actions`. Toy
Ornithopter's `onUsePotion` queues `RelicAboveCreatureAction` and
`HealAction(p, p, 5)` behind the Brew's `GamblingChipAction` (game bytecode,
jar sha256 cfad868a…1673), so the heal is still in `actionManager.actions`
while the selection is open. The engine queues the same heal after the potion
effect in `drinkPotion`. The inspector now carries it as the public pending
action `HEAL_PLAYER` (amount 5, Toy Ornithopter only), and the importer
accepts it under `STS_SELECTION_TOY_HEAL_FIX` (default on, `=0` restores the
refusal). A refused pending queue now also names the blocking state and
action classes in `pendingActionsBlocker`.

The Discovery mismatches from canary 2 were read from the pinned JAR with
`javap` (2026-10-19):

- `DiscoveryAction.update` calls its card generator on every frame before it
  checks its duration. The choice screen pauses the action queue, so the
  first frame draws the three offered cards. After the pick, the action keeps
  ticking until its 0.25 s duration runs out and draws a fresh set of three on
  every frame, which it throws away. At the game's 240 fps limit that is about
  180 extra `cardRandomRng` draws (185, 187 and 194 were seen), and the count
  depends on frame timing. Native draws one set. The probe reports
  `cardRandomRng` on a Discovery pick as unobservable; the next step starts
  from the game's own RNG again. **Inference:** fair play is unaffected,
  because nothing reads that stream between the pick and the next observation.
- The copy itself matches: Java sets its turn cost to 0, and with a full hand
  `ShowCardAndAddToDiscardEffect` adds a stat-equivalent copy (turn cost 0)
  straight to the discard pile. The `costForTurn` mismatch was the played copy:
  `CardGroup.moveToDiscardPile` hands the card to a `Soul`, and when it lands
  `Soul.update` calls `clearPowers`, which calls `resetAttributes` (turn cost
  back to cost). The draw-pile soul paths (`shuffle`, `onToDeck`) and
  `ExhaustCardEffect.update` do the same. `STS_PILE_COST_RESET_FIX` (default
  on, `=0` restores) resets the turn cost on those native pile moves.

Seed 111194465 showed Centennial Puzzle still armed in every imported root
after it fired (all 39 `player.relicBits0` mismatches, bit 8). Vanilla keeps
the relic with `usedUp` false and records the once-per-combat draw in
`usedThisCombat`; native clears the relic bit when it draws, so the engine
semantics agree but the importer never saw the used state. Live Silver roots
therefore expected another free 3-card draw on the next HP loss. The mod now
emits `usedThisCombat` for Centennial Puzzle, and
`STS_IMPORTER_CENTENNIAL_USED_FIX` (default on, `=0` restores) requires it and
gives a used puzzle no combat bit. Traces recorded with an older mod lack the
field and are rejected as `silver_unmapped_relic_state` unless run with `=0`.

A Darkling killed into half-dead kept its Vulnerable and Weak amounts
natively (overnight, 9 diffs). Java `Darkling.damage` clears its powers;
native cleared only the status bits, and a later debuff on the revived
Darkling added to the old amount. `STS_HALF_DEAD_POWER_RESET_FIX` (default on,
`=0` restores) clears the amounts too. The probe ignores two
representation-only differences that no native decision reads:
- `cardSelect.pickCount` outside Exhaust-many and Liquid Memories (Exhume and
  Warcry 1 in Java, 0 natively), and the Exhaust-many count above the
  10-card hand (Elixir 99 in Java, 10 natively).
- The move before last of Hexaghost, Taskmaster and Fat Gremlin. Java appends
  a move on every `setMove` (Hexaghost sets Inferno twice), while native skips
  the roll of a single-move monster.

Seed 111200436 (live problem 43, four steps): under Confusion, Anger's
discard copy cost 1/1 in the game and 0/0 natively. Java `Anger.use` queues
`makeStatEquivalentCopy()`, which copies `cost` and `costForTurn`; native
built a fresh base-cost Anger. `STS_ANGER_COPY_COST_FIX` (default on, `=0`
restores) copies both costs from the played card. **Open question:**
`makeStatEquivalentCopy` also copies `freeToPlayOnce`; native does not, and no
live trace has shown a free Anger copy yet.

Seed 111200508 (live problem 83, 73 verdicts): under Snecko Eye and
Corruption, skills made in hand by Dead Branch cost 0/0 in the game and
base/0 natively. Java `ShowCardAndAddToHandEffect` adds the card, then calls
`AbstractPlayer.onCardDrawOrDiscard`, whose Corruption loop runs
`modifyCostForCombat(-9)` on every hand SKILL with `costForTurn != 0` (this
zeroes `cost` for the rest of the combat), and only then its own
`setCostForTurn(-9)`. Native zeroed only `costForTurn`.
`STS_CORRUPTION_HAND_COST_FIX` (default on, `=0` restores) runs the pass for
`MakeTempCardInHand` and Discovery-style choices. **Open:** Java also runs the
pass after every `draw()` and discard, which matters only for a hand skill with
`costForTurn != 0` under Corruption (none seen live; Exhume sets it to 0 too).

Seed 111200448 (live problem 59): Armaments+ upgraded a Blood for Blood whose
cost a hit had reduced to 3. The game ended at 2/2 (Java `BloodForBlood.upgrade`
calls `upgradeBaseCost(cost - 1)`), native at 3/3, because the generic upgrade
path reset both costs to the upgraded base. `STS_UPGRADE_COST_DELTA_FIX`
(default on, `=0` restores) follows Java `upgradeBaseCost` for every in-combat
upgrade (Armaments, Apotheosis, ...): Blood for Blood keeps its reduction, and a
cost-changing upgrade keeps the card's `costForTurn - cost` difference.

Seed 111200445 (live problem 54): a Headbutt that moved Pen Nib's counter
from 8 to 9 imported with the Pen Nib status bit already set, while native
still held its `BuffPlayer<PEN_NIB>` behind the Headbutt grid. The importer
turned the counter-9 sentinel into the bit even though the game's PenNibPower
was only queued. `STS_IMPORTER_PEN_NIB_PENDING_FIX` (default on, `=0`
restores) leaves the bit clear while a pending Pen Nib buff is queued and no
Pen Nib power is present.

Seed 111200436 (live problem 42): Fiend Fire grounded a Byrd at 1 HP, and
native kept the Flight status bit at amount 0 (`monsters[0].statusBits` bit
20). Java `ReducePowerAction` removes the power, so the grounded Byrd takes
full damage and gets no Flight back at its next start of turn; native still
halved damage and `applyStartOfTurnPowers` reset Flight to 3/4.
`STS_BYRD_GROUNDED_FLIGHT_FIX` (default on, `=0` restores) removes the status.

## Out-of-combat relic and event rules (2026-11-02)

A read-only review of `GameContext.cpp` found out-of-combat rules that
differed from the game. Each is fixed behind a default-on flag (`=0`
restores the legacy rule; see
[environment-variables](../operations/environment-variables.md)) with a unit
test under `tests/`. Every rule below was checked with `javap` against the
pinned jar on 2026-11-03 (rows in the
[Java reference audit](../behavior/java-reference-audit.md)); that check
overturned three of the recalled rules, which were corrected before merge.

Fixes that change the replay of recorded seeds past the point they apply:

- `STS_MATRYOSHKA_COUNTER_FIX`: Matryoshka's counter starts at 2, so the next
  two non-boss chests roll one extra `relicRng` tier and pop one extra relic
  from that pool. Every later relic draw of the run shifts.
- `STS_NLOTHS_FACE_COUNTER_FIX`: N'loth's Hungry Face's counter starts at 1.
  The next non-boss chest still pops its relic from the pool; then the first
  relic reward is removed (Matryoshka's, when it added one, otherwise the
  chest relic together with its linked sapphire key). Only runs that owned
  the face (or imported its counter) differ.
- `STS_OOC_ENTROPIC_BREW_FIX`: with Sozu no `potionRng` draw happens;
  otherwise the same unlimited draws fill the first empty slots in order, so
  the potions held afterwards differ.
- `Deck::removeAllMatching` (no flag, memory safety): the loop started one
  past the end of the fixed list; when that stale slot matched, the real last
  card was dropped. Only Vampires uses it; legacy replays where a removed
  Strike sat in the stale slot lost a card.

Fixes that change amounts only, not RNG consumption or sequences:
`STS_OLD_COIN_GOLD_FIX` (+300 gold on pickup through `gainGold`, so
Ectoplasm and Bloody Idol apply), `STS_GOLD_REWARD_IDOL_FIX` (Golden Idol's
`round(25%)` on Tiny House and event-fight gold rewards; Java skips it in a
`TreasureRoom`, so chest gold stays unboosted) and
`STS_ASTROLABE_COLORLESS_UPGRADE_FIX` (a transformed colorless card is
upgraded). Freeze files and teacher captures recorded before 2026-11-03 that
compare gold, deck contents or relic sequences must set the affected flags to
`0`.

Checked and kept:

- Vampires removes only `CardTags.STARTER_STRIKE` cards, which the engine's
  `isStarterStrike` already matched; the proposed STRIKE-tag fix was dropped.
- `returnRandomScreenlessRelic` (event relics, Calling Bell) redraws with
  `returnRandomRelicKey` while the relic is a Bottled relic or Whetstone, so
  the skipped relics leave the pool for the run, as in the engine.
  `tests/screenless_relic_pool_test.cpp` pins the contract.

Code review of the victory path (2026-11-02, no live problem number) found
three rule gaps, each fixed behind a default-on flag with a unit test:

- A lethal Reaper or Bite dropped its heal. The engine queued `HealPlayer`
  without `executeAfterCombatVictory`, and since issue 85 `executeActions`
  runs only flagged actions once the outcome is decided. Java's `ReaperAction`
  and `Bite` queue a `HealAction` behind the damage, and
  `AbstractMonster.die` -> `clearPostCombatActions` keeps `HealAction`, so the
  game heals. `STS_POST_VICTORY_HEAL_FIX` (default on, `=0` restores) flags
  both heals, and the post-victory drain now runs every flagged action in
  queue order instead of the first one only. Thorns retaliation from the
  killing blow is still dropped (`tests/post_victory_heal_test.cpp`, and the
  issue-85 `thorns_retaliation` check).
- The engine declared `PLAYER_LOSS` mid-turn when hand, draw and discard were
  all empty and the player had no Omega, Thorns or bomb. The game has no such
  rule: Combust, Juggernaut, Metallicize, Plated Armor, Mercury Hourglass,
  Stone Calendar, Poison already applied and damage potions can still win.
  `STS_EMPTY_PILE_LOSS_FIX` (default on, `=0` restores the legacy loss)
  removes it; the `STS_COMBAT_TURN_CAP` guard (500 by default) and Silver's no-progress loop guard bound
  a stalled fight (`tests/empty_pile_loss_test.cpp`).
- A fully blocked or zero-damage hit on a Thorns monster (Spiker; Guardian's Sharp Hide is a separate power)
  dealt no Thorns damage, because Thorns lives in
  `Monster::attackedUnblockedHelper`, which `attacked` entered only when
  post-block damage was above 0. Java `AbstractMonster.damage` runs every
  `onAttacked` after `decrementBlock` whatever the amount, and
  `ThornsPower.onAttacked` has no damage guard. `STS_THORNS_BLOCKED_HIT_FIX`
  (default on, `=0` restores) queues the retaliation on a blocked hit
  (`tests/thorns_blocked_hit_test.cpp`). Malleable and Reactive share the
  helper and are unchanged: **Open question** whether their `onAttacked` also
  runs on a blocked hit (believed so; not re-read from bytecode here).

For localizing a divergence against the pinned game bytecode, see the
[STS1 Java reference audit](../behavior/java-reference-audit.md).

Knowledge impact: documents the native replay connection, opt-in comparison
state, and separation between capture/replay plumbing and gameplay parity.
