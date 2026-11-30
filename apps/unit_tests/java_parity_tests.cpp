// Moved verbatim from apps/test.cpp (unit-test target); see unit_tests.h.
#include "unit_tests.h"

using namespace sts;

// Ironclad card properties and effects audited against the pinned STS1 V2.3.4
// reference: each case is a card where the simulator differed.
int testIroncladCardJavaParity() {
    auto fail = [&](const std::string &msg) {
        std::cout << "ironclad_card_java_parity FAIL: " << msg << '\n';
        return 1;
    };

    // Costs: Rage is 0; Infernal Blade is 1, 0 when upgraded.
    if (CardInstance(CardId::RAGE).cost != 0 || CardInstance(CardId::RAGE, true).cost != 0) {
        return fail("Rage does not cost 0");
    }
    if (CardInstance(CardId::INFERNAL_BLADE).cost != 1 || CardInstance(CardId::INFERNAL_BLADE, true).cost != 0) {
        return fail("Infernal Blade cost is not 1/0");
    }

    // Seeing Red exhausts when played.
    if (!CardInstance(CardId::SEEING_RED).doesExhaust() || !CardInstance(CardId::SEEING_RED, true).doesExhaust()) {
        return fail("Seeing Red does not exhaust");
    }

    // Live parity problem 48 (seed 111200438, floor 32, release 0582219a):
    // Java's MummifiedHand.onUseCard drops every cardQueue card from its
    // candidates, and the played Power's queue item is still in cardQueue, so
    // the Power itself is never a candidate. Game picks: Inflame+ zeroed
    // Sentinel, then Metallicize zeroed the first Defend.
    // STS_MUMMIFIED_HAND_PLAYED_CARD_FIX=0 keeps the legacy candidate set.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_MUMMIFIED_HAND_PLAYED_CARD_FIX");
        else setenv("STS_MUMMIFIED_HAND_PLAYED_CARD_FIX", "0", 1);
        auto zeroedAfterPlay = [](std::initializer_list<CardInstance> hand, int playIdx, int rngCounter) {
            BattleContext bc = simulatorCorrectnessBattle({RelicId::MUMMIFIED_HAND}, Card(CardId::DEFEND_RED), 10);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            while (bc.cards.cardsInHand > 0) bc.cards.removeFromHandAtIdx(bc.cards.cardsInHand - 1);
            for (const auto &c : hand) bc.cards.createTempCardInHand(c);
            bc.player.energy = 10;
            bc.cardRandomRng = Random(111200438ULL + 32, rngCounter);
            std::vector<std::int16_t> before;
            for (int i = 0; i < bc.cards.cardsInHand; ++i) {
                if (bc.cards.hand[i].costForTurn > 0) before.push_back(bc.cards.hand[i].getUniqueId());
            }
            simulatorCorrectnessPlay(bc, playIdx, 0);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            for (int i = 0; i < bc.cards.cardsInHand; ++i) {
                const auto &c = bc.cards.hand[i];
                if (c.costForTurn == 0 && std::find(before.begin(), before.end(), c.getUniqueId()) != before.end()) {
                    return i;
                }
            }
            return -1;
        };
        CardInstance sentinelFree(CardId::SENTINEL);
        sentinelFree.setCostForTurn(0);
        const int first = zeroedAfterPlay({CardInstance(CardId::DEFEND_RED), CardInstance(CardId::DEFEND_RED),
                                           CardInstance(CardId::SENTINEL), CardInstance(CardId::SECOND_WIND),
                                           CardInstance(CardId::INFLAME, true), CardInstance(CardId::METALLICIZE)}, 4, 0);
        const int second = zeroedAfterPlay({CardInstance(CardId::DEFEND_RED), CardInstance(CardId::DEFEND_RED),
                                            sentinelFree, CardInstance(CardId::SECOND_WIND),
                                            CardInstance(CardId::METALLICIZE)}, 4, 1);
        unsetenv("STS_MUMMIFIED_HAND_PLAYED_CARD_FIX");
        // The legacy pick at the first step is the live native one (the
        // second Defend); at the second it zeroes the played Metallicize.
        if (fix ? (first != 2 || second != 0) : (first != 1 || second != -1)) {
            return fail("Mummified Hand did not reproduce the game's picks");
        }
    }

    // Live problem 100 (seed 111200621): playing Corruption, Mummified Hand never
    // picked a Skill in the game. Java's ApplyPowerAction constructor sets every
    // Skill to cost 0 before the UseCardAction constructor runs the relic, so
    // only Attacks/Powers are candidates, and with none left it does not roll
    // (step 835: cardRandomRng 30 -> 30). STS_CORRUPTION_IMMEDIATE_COST_FIX=0
    // restores the legacy pool, which still held the Skills.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_CORRUPTION_IMMEDIATE_COST_FIX");
        else setenv("STS_CORRUPTION_IMMEDIATE_COST_FIX", "0", 1);
        auto playCorruption = [](std::initializer_list<CardInstance> hand, int rngCounter, int &rolls) {
            BattleContext bc = simulatorCorrectnessBattle({RelicId::MUMMIFIED_HAND}, Card(CardId::DEFEND_RED), 10);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            while (bc.cards.cardsInHand > 0) bc.cards.removeFromHandAtIdx(bc.cards.cardsInHand - 1);
            for (const auto &c : hand) bc.cards.createTempCardInHand(c);
            bc.player.energy = 10;
            bc.cardRandomRng = Random(111200621ULL, rngCounter);
            int corruptionIdx = -1;
            for (int i = 0; i < bc.cards.cardsInHand; ++i) {
                if (bc.cards.hand[i].getId() == CardId::CORRUPTION) corruptionIdx = i;
            }
            simulatorCorrectnessPlay(bc, corruptionIdx, 0);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            rolls = bc.cardRandomRng.counter - rngCounter;
            for (int i = 0; i < bc.cards.cardsInHand; ++i) {
                if (bc.cards.hand[i].getId() == CardId::STRIKE_RED) return static_cast<int>(bc.cards.hand[i].costForTurn);
            }
            return -1;
        };
        int strikeKept = 0;
        for (int counter = 0; counter < 10; ++counter) {
            int rolls = 0;
            const int strikeCost = playCorruption({CardInstance(CardId::DEFEND_RED), CardInstance(CardId::SHRUG_IT_OFF),
                                                   CardInstance(CardId::CORRUPTION), CardInstance(CardId::DISARM),
                                                   CardInstance(CardId::STRIKE_RED)}, counter, rolls);
            if (strikeCost != 0) ++strikeKept;
            if (rolls != 1) {
                unsetenv("STS_CORRUPTION_IMMEDIATE_COST_FIX");
                return fail("Mummified Hand on Corruption did not roll exactly once");
            }
        }
        int skillOnlyRolls = 0;
        playCorruption({CardInstance(CardId::DEFEND_RED), CardInstance(CardId::CORRUPTION)}, 0, skillOnlyRolls);
        unsetenv("STS_CORRUPTION_IMMEDIATE_COST_FIX");
        if (fix ? (strikeKept != 0 || skillOnlyRolls != 0) : (strikeKept == 0 || skillOnlyRolls != 1)) {
            return fail(std::string(fix ? "Mummified Hand on Corruption picked a Skill"
                                        : "STS_CORRUPTION_IMMEDIATE_COST_FIX=0 did not restore the Skill pool")
                        + " (Strike kept in " + std::to_string(strikeKept) + "/10, skill-only rolls "
                        + std::to_string(skillOnlyRolls) + ")");
        }
    }

    // Live parity problem 64b (seed 111200459, Colosseum Nobs): Gremlin Nob
    // with Anger 3 sits in slot 1 behind the Taskmaster; a played Skill gave
    // it Strength 3 in the game, 0 natively. STS_ENRAGE_ALL_MONSTERS_FIX=0
    // keeps the legacy slot-0-only check.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_ENRAGE_ALL_MONSTERS_FIX");
        else setenv("STS_ENRAGE_ALL_MONSTERS_FIX", "0", 1);
        BattleContext bc = simulatorCorrectnessBattle({}, Card(CardId::DEFEND_RED), 10,
                                                      MonsterEncounter::COLOSSEUM_EVENT_NOBS);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        Monster &nob = bc.monsters.arr[1];
        const bool layout = bc.monsters.arr[0].id == MonsterId::TASKMASTER && nob.id == MonsterId::GREMLIN_NOB;
        nob.buff<MS::ENRAGE>(3);
        const int before = nob.getStatus<MS::STRENGTH>();
        bc.player.energy = 10;
        simulatorCorrectnessPlay(bc, 0, 0);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        const int gained = nob.getStatus<MS::STRENGTH>() - before;
        unsetenv("STS_ENRAGE_ALL_MONSTERS_FIX");
        if (!layout || gained != (fix ? 3 : 0)) {
            return fail(fix ? "Gremlin Nob in slot 1 did not gain Anger Strength from a Skill"
                            : "STS_ENRAGE_ALL_MONSTERS_FIX=0 did not restore the slot-0-only check");
        }
    }

    // Disarm+ removes 3 Strength.
    {
        BattleContext bc = simulatorCorrectnessBattle({}, Card(CardId::DISARM, 1), 10);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        const int strengthBefore = bc.monsters.arr[0].strength;
        simulatorCorrectnessPlay(bc, 0, 0);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        if (bc.monsters.arr[0].strength != strengthBefore - 3) return fail("Disarm+ did not remove 3 Strength");
    }

    // Live problem 97 (seed 111200587, step 564): Dark Shackles left the
    // monster at Strength -9 with Shackled 9 in the game, +9 and no Shackled
    // natively. Java applies StrengthPower(-9), and GainStrengthPower(9) only
    // when the target has no Artifact; Artifact blocks the Strength loss.
    // STS_DARK_SHACKLES_FIX=0 restores the inverted legacy card.
    for (const bool fix : {true, false}) {
        for (const bool artifact : {false, true}) {
            if (fix) unsetenv("STS_DARK_SHACKLES_FIX");
            else setenv("STS_DARK_SHACKLES_FIX", "0", 1);
            BattleContext bc = simulatorCorrectnessBattle({}, Card(CardId::DARK_SHACKLES), 10);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            Monster &worm = bc.monsters.arr[0];
            if (artifact) worm.buff<MS::ARTIFACT>(1);
            const int before = worm.getStatus<MS::STRENGTH>();
            simulatorCorrectnessPlay(bc, 0, 0);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            const int strength = worm.getStatus<MS::STRENGTH>() - before;
            const int shackled = worm.getStatus<MS::SHACKLED>();
            const int artifactLeft = worm.getStatus<MS::ARTIFACT>();
            worm.applyEndOfTurnTriggers(bc);
            const int restored = worm.getStatus<MS::STRENGTH>() - before;
            unsetenv("STS_DARK_SHACKLES_FIX");
            const int wantStrength = artifact ? 0 : (fix ? -9 : 9);
            const int wantShackled = fix ? (artifact ? 0 : 9) : (artifact ? 9 : 0);
            const int wantRestored = wantStrength + wantShackled;
            if (strength != wantStrength || shackled != wantShackled || artifactLeft != 0
                    || restored != wantRestored) {
                return fail(std::string(fix ? "Dark Shackles" : "STS_DARK_SHACKLES_FIX=0")
                            + (artifact ? " with Artifact" : "") + ": Str " + std::to_string(strength)
                            + ", Shackled " + std::to_string(shackled) + ", Artifact " + std::to_string(artifactLeft)
                            + ", Str after end of turn " + std::to_string(restored));
            }
        }
    }

    // Live problem 98 (seed 111200587, step 531): Impatience drew 2 natively
    // with Attacks in hand (game: no draw; hand 6 vs 8). Java draws only when
    // no card in hand is an Attack. STS_IMPATIENCE_FIX=0 restores the
    // legacy always-draw.
    for (const bool fix : {true, false}) {
        for (const bool attack : {true, false}) {
            if (fix) unsetenv("STS_IMPATIENCE_FIX");
            else setenv("STS_IMPATIENCE_FIX", "0", 1);
            BattleContext bc = simulatorCorrectnessBattle({}, Card(CardId::IMPATIENCE), 10);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            if (attack) bc.cards.hand[1] = CardInstance(CardId::STRIKE_RED);
            const int before = bc.cards.cardsInHand;
            simulatorCorrectnessPlay(bc, 0, 0);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            const int drawn = bc.cards.cardsInHand - (before - 1);
            unsetenv("STS_IMPATIENCE_FIX");
            const int want = (attack && fix) ? 0 : 2;
            if (drawn != want) {
                return fail(std::string(fix ? "Impatience" : "STS_IMPATIENCE_FIX=0")
                            + (attack ? " with an Attack in hand" : " without an Attack") + " drew "
                            + std::to_string(drawn) + ", want " + std::to_string(want));
            }
        }
    }

    // Brutality and Pain lose HP as self-damage, which triggers Rupture.
    for (const bool pain : {false, true}) {
        BattleContext bc = simulatorCorrectnessBattle({}, Card(CardId::DEFEND_RED), 10);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        bc.player.buff<PS::RUPTURE>(1);
        const int strengthBefore = bc.player.getStatus<PS::STRENGTH>();
        if (pain) {
            bc.cards.handPainCount = 1;
            bc.triggerOnOtherCardPlayed(CardInstance(CardId::DEFEND_RED));
        } else {
            bc.player.buff<PS::BRUTALITY>(1);
            bc.player.applyStartOfTurnPostDrawPowers(bc);
        }
        while (!bc.actionQueue.isEmpty()) bc.actionQueue.popFront()(bc);
        if (bc.player.getStatus<PS::STRENGTH>() != strengthBefore + 1) {
            return fail(pain ? "Pain HP loss did not trigger Rupture" : "Brutality HP loss did not trigger Rupture");
        }
    }

    // Monster Intangible (Nemesis) caps card damage at 1, keeps 0 at 0, and
    // also caps thorns-type damage (Nemesis.damage override).
    {
        BattleContext bc = simulatorCorrectnessBattle({}, Card(CardId::DEFEND_RED), 10);
        Monster &m = bc.monsters.arr[0];
        m.buff<MS::INTANGIBLE>(1);
        m.block = 0;
        if (bc.calculateCardDamage(CardInstance(CardId::STRIKE_RED), 0, 10) != 1
                || bc.calculateCardDamage(CardInstance(CardId::STRIKE_RED), 0, 0) != 0) {
            return fail("Intangible card damage is not capped at 1 (with 0 kept)");
        }
        const int hpBefore = m.curHp;
        Actions::DamageAllEnemy(5)(bc);
        if (hpBefore - m.curHp != 1) return fail("Intangible did not cap thorns-type damage at 1");
    }

    // Save loading retains both Wing Boots charges and the Tea Set's charged
    // sentinel when the relics are present together.
    for (int teaCounter : {-2, -1}) {
        SaveFile save;
        save.relics = {RelicId::WING_BOOTS, RelicId::ANCIENT_TEA_SET};
        save.relic_counters = {2, teaCounter};
        GameContext restored(CharacterClass::IRONCLAD, 100123, 0);
        restored.initRelicsFromSave(save);
        if (restored.wingBootsCharges != 2
                || restored.relics.getRelicValue(RelicId::WING_BOOTS) != 0
                || restored.relics.getRelicValue(RelicId::ANCIENT_TEA_SET) != (teaCounter == -2 ? 1 : 0)) {
            return fail("save loading lost Wing Boots or Ancient Tea Set state");
        }
    }

    // Ancient Tea Set: charged on entering any rest site, spent by the next
    // combat's first turn, even with other rooms in between.
    {
        GameContext gc(CharacterClass::IRONCLAD, 100123, 0);
        gc.relics.add({RelicId::ANCIENT_TEA_SET, 0});
        gc.map->getNode(0, gc.curMapNodeY + 1).room = Room::REST;
        gc.transitionToMapNode(0);
        if (gc.relics.getRelicValue(RelicId::ANCIENT_TEA_SET) != 1) {
            return fail("Ancient Tea Set was not charged by a rest site");
        }
        gc.curRoom = Room::MONSTER;
        gc.lastRoom = Room::EVENT;
        BattleContext bc;
        bc.init(gc, MonsterEncounter::JAW_WORM);
        if (bc.player.energy != bc.player.energyPerTurn + 2) {
            return fail("charged Ancient Tea Set did not give 2 energy after a non-rest room");
        }
        bc.updateRelicsOnExit(gc);
        if (gc.relics.getRelicValue(RelicId::ANCIENT_TEA_SET) != 0) {
            return fail("Ancient Tea Set charge was not spent by combat");
        }
        BattleContext again;
        again.init(gc, MonsterEncounter::JAW_WORM);
        if (again.player.energy != again.player.energyPerTurn) {
            return fail("spent Ancient Tea Set still gave energy");
        }
    }

    std::cout << "ironclad_card_java_parity PASS\n";
    return 0;
}

// Act 1 monster behavior audited against the pinned STS1 V2.3.4 reference
// (#348): each case reproduces a move roll or monster turn where the simulator differed.
int testMonsterAiJavaParity() {
    auto fail = [&](const std::string &msg) {
        std::cout << "monster_ai_java_parity FAIL: " << msg << '\n';
        return 1;
    };
    auto roll = [](int ascension, MonsterEncounter encounter, MonsterId id,
                   MMID last, MMID beforeLast, int miscInfo, int r) {
        GameContext gc(CharacterClass::IRONCLAD, 100123, ascension);
        gc.curRoom = Room::MONSTER;
        BattleContext bc;
        bc.init(gc, encounter);
        Monster &m = bc.monsters.arr[0];
        m.id = id;
        m.miscInfo = miscInfo;
        m.moveHistory[0] = last;
        m.moveHistory[1] = beforeLast;
        int monsterData = miscInfo;
        return m.getMoveForRoll(bc, m.captureRollInputs(bc), monsterData, r);
    };

    // Red Slaver repeats Stab after Entangle only on a roll of at least 55.
    for (const int asc : {0, 20}) {
        if (roll(asc, MonsterEncounter::RED_SLAVER, MonsterId::RED_SLAVER,
                 MMID::RED_SLAVER_STAB, MMID::RED_SLAVER_SCRAPE, 1, 52) != MMID::RED_SLAVER_SCRAPE) {
            return fail("Red Slaver stabbed on a roll below 55");
        }
    }

    // A17 slavers never repeat Scrape/Rake; below A17 only a third repeat is blocked.
    const struct { MonsterEncounter enc; MonsterId id; MMID repeat; MMID other; int misc; } slavers[] {
        {MonsterEncounter::RED_SLAVER, MonsterId::RED_SLAVER, MMID::RED_SLAVER_SCRAPE, MMID::RED_SLAVER_STAB, 1},
        {MonsterEncounter::BLUE_SLAVER, MonsterId::BLUE_SLAVER, MMID::BLUE_SLAVER_RAKE, MMID::BLUE_SLAVER_STAB, 0},
    };
    for (const auto &s : slavers) {
        if (roll(17, s.enc, s.id, s.repeat, s.other, s.misc, 10) != s.other) {
            return fail("A17 slaver repeated its debuff attack");
        }
        if (roll(16, s.enc, s.id, s.repeat, s.other, s.misc, 10) != s.repeat) {
            return fail("A16 slaver did not repeat its debuff attack once");
        }
    }

    // A18 Gremlin Nob: Skull Bash whenever neither of the last two moves was one.
    if (roll(18, MonsterEncounter::GREMLIN_NOB, MonsterId::GREMLIN_NOB,
             MMID::GREMLIN_NOB_BELLOW, MMID::INVALID, 0, 50) != MMID::GREMLIN_NOB_SKULL_BASH) {
        return fail("A18 Nob did not Skull Bash after Bellow");
    }
    if (roll(18, MonsterEncounter::GREMLIN_NOB, MonsterId::GREMLIN_NOB,
             MMID::GREMLIN_NOB_RUSH, MMID::GREMLIN_NOB_SKULL_BASH, 0, 50) != MMID::GREMLIN_NOB_RUSH) {
        return fail("A18 Nob Skull Bashed with one in its last two moves");
    }
    if (roll(18, MonsterEncounter::GREMLIN_NOB, MonsterId::GREMLIN_NOB,
             MMID::GREMLIN_NOB_RUSH, MMID::GREMLIN_NOB_RUSH, 0, 50) != MMID::GREMLIN_NOB_SKULL_BASH) {
        return fail("A18 Nob did not Skull Bash after two Rushes");
    }

    // A17 Acid Slime (L) never uses Corrosive Spit three times in a row.
    for (int r = 0; r < 40; ++r) {
        if (roll(17, MonsterEncounter::LARGE_SLIME, MonsterId::ACID_SLIME_L,
                 MMID::ACID_SLIME_L_CORROSIVE_SPIT, MMID::ACID_SLIME_L_CORROSIVE_SPIT, 0, r)
                == MMID::ACID_SLIME_L_CORROSIVE_SPIT) {
            return fail("A17 Acid Slime (L) used Corrosive Spit three times in a row");
        }
    }

    // Monster turns (takeTurn) checked against the same reference.
    auto battle = [](MonsterEncounter encounter, int ascension = 0) {
        GameContext gc(CharacterClass::IRONCLAD, 100123, ascension);
        gc.curRoom = Room::MONSTER;
        BattleContext bc;
        bc.init(gc, encounter);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        return bc;
    };
    auto drain = [](BattleContext &bc) {
        while (!bc.actionQueue.isEmpty()) {
            bc.actionQueue.popFront()(bc);
        }
    };

    // Entangle marks the Red Slaver so it never entangles again.
    {
        BattleContext bc = battle(MonsterEncounter::RED_SLAVER);
        Monster &m = bc.monsters.arr[0];
        m.moveHistory[0] = MMID::RED_SLAVER_ENTANGLE;
        m.miscInfo = 0;
        m.takeTurn(bc);
        drain(bc);
        m.moveHistory[0] = MMID::RED_SLAVER_STAB;
        m.moveHistory[1] = MMID::RED_SLAVER_ENTANGLE;
        int monsterData = m.miscInfo;
        if (m.miscInfo != 1
                || m.getMoveForRoll(bc, m.captureRollInputs(bc), monsterData, 80) != MMID::RED_SLAVER_STAB) {
            return fail("Red Slaver did not record its Entangle");
        }
    }

    // Lagavulin waking on its third sleeping turn loses Metallicize.
    {
        BattleContext bc = battle(MonsterEncounter::LAGAVULIN);
        Monster &m = bc.monsters.arr[0];
        if (!m.hasStatus<MS::ASLEEP>() || m.getStatus<MS::METALLICIZE>() != 8) {
            return fail("Lagavulin did not start asleep with Metallicize 8");
        }
        bc.turn = 2;
        m.moveHistory[0] = MMID::LAGAVULIN_SLEEP;
        m.takeTurn(bc);
        drain(bc);
        if (m.hasStatus<MS::ASLEEP>() || m.getStatus<MS::METALLICIZE>() != 0
                || !m.lastMove(MMID::LAGAVULIN_ATTACK)) {
            return fail("Lagavulin kept its sleeping Metallicize after waking");
        }
    }

    // Hexaghost Inferno upgrades Burns in the draw and discard piles (not the
    // hand) and adds three upgraded Burns to the discard pile.
    {
        BattleContext bc = battle(MonsterEncounter::HEXAGHOST);
        Monster &m = bc.monsters.arr[0];
        bc.cards.drawPile.addToTop(CardInstance(CardId::BURN));
        bc.cards.discardPile.clear();
        bc.cards.discardPile.push_back(CardInstance(CardId::BURN));
        bc.cards.hand[bc.cards.cardsInHand++] = CardInstance(CardId::BURN);
        m.moveHistory[0] = MMID::HEXAGHOST_INFERNO;
        m.takeTurn(bc);
        drain(bc);
        int discardBurns = 0;
        for (const auto &c : bc.cards.discardPile) {
            if (c.getId() != CardId::BURN) continue;
            ++discardBurns;
            if (!c.isUpgraded()) return fail("Inferno left a discard-pile Burn unupgraded");
        }
        for (const auto &c : bc.cards.drawPile) {
            if (c.getId() == CardId::BURN && !c.isUpgraded()) {
                return fail("Inferno left a draw-pile Burn unupgraded");
            }
        }
        if (discardBurns != 4) return fail("Inferno did not add three Burns to the discard pile");
        if (bc.cards.hand[bc.cards.cardsInHand - 1].isUpgraded()) {
            return fail("Inferno upgraded a Burn in hand");
        }
    }

    // ---- Act 2 (monsters.city) ----

    // Mystic heals on the summed missing HP of living monsters (> 15 at A0),
    // but not after healing on each of its last two moves.
    {
        BattleContext bc = battle(MonsterEncounter::CENTURION_AND_HEALER);
        Monster &centurion = bc.monsters.arr[0];
        Monster &mystic = bc.monsters.arr[1];
        centurion.curHp = centurion.maxHp - 10;
        mystic.curHp = mystic.maxHp - 10;
        int monsterData = 0;
        mystic.moveHistory[0] = MMID::MYSTIC_BUFF;
        mystic.moveHistory[1] = MMID::MYSTIC_ATTACK_DEBUFF;
        if (mystic.getMoveForRoll(bc, mystic.captureRollInputs(bc), monsterData, 10) != MMID::MYSTIC_HEAL) {
            return fail("Mystic did not heal on 20 combined missing HP");
        }
        mystic.moveHistory[0] = MMID::MYSTIC_HEAL;
        mystic.moveHistory[1] = MMID::MYSTIC_HEAL;
        if (mystic.getMoveForRoll(bc, mystic.captureRollInputs(bc), monsterData, 10) == MMID::MYSTIC_HEAL) {
            return fail("Mystic healed three times in a row");
        }
    }

    // Centurion Defend gives a random other monster block, or itself if none.
    {
        BattleContext bc = battle(MonsterEncounter::CENTURION_AND_HEALER);
        Monster &centurion = bc.monsters.arr[0];
        bc.monsters.arr[1].curHp = 0;
        bc.monsters.monstersAlive = 1;
        const int blockBefore = centurion.block;
        centurion.moveHistory[0] = MMID::CENTURION_DEFEND;
        centurion.takeTurn(bc);
        drain(bc);
        if (centurion.block != blockBefore + 15) {
            return fail("Centurion Defend did not fall back to blocking itself");
        }
    }
    {
        BattleContext bc = battle(MonsterEncounter::CENTURION_AND_HEALER);
        Monster &centurion = bc.monsters.arr[0];
        Monster &mystic = bc.monsters.arr[1];
        const int blockBefore = mystic.block;
        const auto counterBefore = bc.aiRng.counter;
        centurion.moveHistory[0] = MMID::CENTURION_DEFEND;
        centurion.takeTurn(bc);
        drain(bc);
        // One draw picks the block target, one rolls the next move.
        if (mystic.block != blockBefore + 15 || bc.aiRng.counter != counterBefore + 2) {
            return fail("Centurion Defend did not pick its target with aiRng");
        }
    }

    // Book of Stabbing at A18 counts a single stab toward the multi-stab.
    for (const int asc : {0, 18}) {
        BattleContext bc = battle(MonsterEncounter::BOOK_OF_STABBING, asc);
        Monster &m = bc.monsters.arr[0];
        m.moveHistory[0] = MMID::BOOK_OF_STABBING_MULTI_STAB;
        m.moveHistory[1] = MMID::BOOK_OF_STABBING_MULTI_STAB;
        int stabCount = 2;
        const auto move = m.getMoveForRoll(bc, m.captureRollInputs(bc), stabCount, 50);
        if (move != MMID::BOOK_OF_STABBING_SINGLE_STAB || stabCount != (asc >= 18 ? 3 : 2)) {
            return fail("Book of Stabbing single stab miscounted at A" + std::to_string(asc));
        }
    }

    // Gremlin Leader with one gremlin after a Stab re-rolls 0..80, and 80 rolls again.
    {
        std::uint64_t seed = 0;
        for (std::uint64_t s = 1; s < 100000 && seed == 0; ++s) {
            Random r(s);
            if (r.random(0, 80) == 80 && r.random(0, 80) < 50) seed = s;
        }
        if (seed == 0) return fail("no Gremlin Leader test seed");
        BattleContext bc = battle(MonsterEncounter::GREMLIN_LEADER);
        Monster &leader = bc.monsters.arr[3];
        bc.monsters.arr[2].curHp = 0;
        --bc.monsters.monstersAlive;
        leader.moveHistory[0] = MMID::GREMLIN_LEADER_STAB;
        leader.moveHistory[1] = MMID::GREMLIN_LEADER_ENCOURAGE;
        bc.aiRng = Random(seed);
        int monsterData = 0;
        if (leader.getMoveForRoll(bc, leader.captureRollInputs(bc), monsterData, 90) != MMID::GREMLIN_LEADER_RALLY
                || bc.aiRng.counter != 2) {
            return fail("Gremlin Leader did not re-roll a nested 80");
        }
    }

    // Gremlin Leader Encourage gives minions 6 block below A18.
    {
        BattleContext bc = battle(MonsterEncounter::GREMLIN_LEADER, 3);
        Monster &leader = bc.monsters.arr[3];
        const int blockBefore = bc.monsters.arr[1].block;
        leader.moveHistory[0] = MMID::GREMLIN_LEADER_ENCOURAGE;
        leader.takeTurn(bc);
        drain(bc);
        if (bc.monsters.arr[1].block != blockBefore + 6) {
            return fail("A3 Gremlin Leader Encourage did not give 6 block");
        }
    }

    // Shelled Parasite: the re-roll after Fell decides the rest of the choice.
    {
        std::uint64_t seed = 0;
        for (std::uint64_t s = 1; s < 1000 && seed == 0; ++s) {
            Random r(s);
            if (r.random(20, 99) >= 60) seed = s;
        }
        if (seed == 0) return fail("no Shelled Parasite test seed");
        BattleContext bc = battle(MonsterEncounter::SHELL_PARASITE);
        Monster &m = bc.monsters.arr[0];
        m.moveHistory[0] = MMID::SHELLED_PARASITE_FELL;
        m.moveHistory[1] = MMID::SHELLED_PARASITE_DOUBLE_STRIKE;
        bc.aiRng = Random(seed);
        int monsterData = 0;
        if (m.getMoveForRoll(bc, m.captureRollInputs(bc), monsterData, 10) != MMID::SHELLED_PARASITE_SUCK) {
            return fail("Shelled Parasite ignored its re-roll after Fell");
        }
    }

    // A17 Snake Plant never Spores with Spores in either of its last two moves.
    if (roll(17, MonsterEncounter::SNAKE_PLANT, MonsterId::SNAKE_PLANT,
             MMID::SNAKE_PLANT_CHOMP, MMID::SNAKE_PLANT_ENFEEBLING_SPORES, 0, 80) != MMID::SNAKE_PLANT_CHOMP) {
        return fail("A17 Snake Plant used Spores one move after Spores");
    }

    // A19 Bronze Automaton: the Boost after Hyper Beam does not advance the cycle.
    {
        BattleContext bc = battle(MonsterEncounter::AUTOMATON, 19);
        Monster &m = bc.monsters.arr[1];
        m.moveHistory[0] = MMID::BRONZE_AUTOMATON_BOOST;
        m.moveHistory[1] = MMID::BRONZE_AUTOMATON_HYPER_BEAM;
        m.miscInfo = 0;
        m.takeTurn(bc);
        drain(bc);
        if (!m.lastMove(MMID::BRONZE_AUTOMATON_FLAIL) || m.miscInfo != 1) {
            return fail("A19 Automaton next Flail counter is not one");
        }
    }

    // Champ Gloat gains 2 Strength at A0.
    {
        BattleContext bc = battle(MonsterEncounter::CHAMP);
        Monster &m = bc.monsters.arr[0];
        const int strengthBefore = m.strength;
        m.moveHistory[0] = MMID::THE_CHAMP_GLOAT;
        m.takeTurn(bc);
        drain(bc);
        if (m.strength != strengthBefore + 2) return fail("Champ Gloat Strength is not 2 at A0");
    }

    // Collector Buff block is 15 below A9; Mega Debuff applies 5 at A19.
    {
        BattleContext bc = battle(MonsterEncounter::COLLECTOR, 4);
        Monster &m = bc.monsters.arr[2];
        const int blockBefore = m.block;
        m.moveHistory[0] = MMID::THE_COLLECTOR_BUFF;
        m.takeTurn(bc);
        drain(bc);
        if (m.block != blockBefore + 15) return fail("A4 Collector Buff block is not 15");
    }
    {
        BattleContext bc = battle(MonsterEncounter::COLLECTOR, 19);
        Monster &m = bc.monsters.arr[2];
        m.moveHistory[0] = MMID::THE_COLLECTOR_MEGA_DEBUFF;
        m.takeTurn(bc);
        drain(bc);
        if (bc.player.getStatus<PS::WEAK>() != 5 || bc.player.getStatus<PS::FRAIL>() != 5) {
            return fail("A19 Collector Mega Debuff is not 5");
        }
    }

    // A17 Romeo repeats Cross Slash once before Agonizing Slash.
    {
        BattleContext bc = battle(MonsterEncounter::MASKED_BANDITS_EVENT, 17);
        Monster &m = bc.monsters.arr[1];
        m.moveHistory[0] = MMID::ROMEO_CROSS_SLASH;
        m.moveHistory[1] = MMID::ROMEO_AGONIZING_SLASH;
        m.takeTurn(bc);
        drain(bc);
        if (!m.lastMove(MMID::ROMEO_CROSS_SLASH)) return fail("A17 Romeo did not repeat Cross Slash");
        m.takeTurn(bc);
        drain(bc);
        if (!m.lastMove(MMID::ROMEO_AGONIZING_SLASH)) return fail("A17 Romeo used Cross Slash three times");
    }

    // Torch Head consumes a discarded HP roll before its real one.
    {
        Random actual(7), expected(7);
        Monster m;
        m.id = MonsterId::TORCH_HEAD;
        m.initHp(actual, 0);
        expected.random(38, 40);
        const int hp = expected.random(38, 40);
        if (m.curHp != hp || actual.counter != expected.counter) {
            return fail("Torch Head HP did not discard the constructor roll");
        }
    }

    // HP ranges.
    if (monsterHpRange[static_cast<int>(MonsterId::BEAR)][0][1] != 42
            || monsterHpRange[static_cast<int>(MonsterId::CENTURION)][1][0] != 78) {
        return fail("Bear or Centurion HP range differs from the game");
    }

    // ---- Act 3 (monsters.beyond) ----

    // Spire Growth falls through to Constrict after two Quick Tackles.
    if (roll(0, MonsterEncounter::SPIRE_GROWTH, MonsterId::SPIRE_GROWTH,
             MMID::SPIRE_GROWTH_QUICK_TACKLE, MMID::SPIRE_GROWTH_QUICK_TACKLE, 0, 30)
            != MMID::SPIRE_GROWTH_CONSTRICT) {
        return fail("Spire Growth did not Constrict after two Quick Tackles");
    }

    // Writhing Mass after Flail on a high roll re-rolls 0..69.
    {
        std::uint64_t seed = 0;
        for (std::uint64_t s = 1; s < 1000 && seed == 0; ++s) {
            Random r(s);
            const int v = r.random(0, 69);
            if (v >= 40) seed = s;
        }
        if (seed == 0) return fail("no Writhing Mass test seed");
        BattleContext bc = battle(MonsterEncounter::WRITHING_MASS);
        Monster &m = bc.monsters.arr[0];
        m.moveHistory[0] = MMID::WRITHING_MASS_FLAIL;
        m.moveHistory[1] = MMID::WRITHING_MASS_WITHER;
        m.miscInfo = 1;
        bc.aiRng = Random(seed);
        int monsterData = 1;
        if (m.getMoveForRoll(bc, m.captureRollInputs(bc), monsterData, 80) != MMID::WRITHING_MASS_MULTI_STRIKE) {
            return fail("Writhing Mass did not re-roll after Flail");
        }
    }

    // Writhing Mass Flail block equals its damage (15 at A0).
    {
        BattleContext bc = battle(MonsterEncounter::WRITHING_MASS);
        Monster &m = bc.monsters.arr[0];
        const int blockBefore = m.block;
        m.moveHistory[0] = MMID::WRITHING_MASS_FLAIL;
        m.takeTurn(bc);
        drain(bc);
        if (m.block != blockBefore + 15) return fail("Writhing Mass Flail block is not 15 at A0");
    }

    // Nemesis may Scythe again once a different move came in between.
    if (roll(0, MonsterEncounter::NEMESIS, MonsterId::NEMESIS,
             MMID::NEMESIS_ATTACK, MMID::NEMESIS_SCYTHE, 0, 10) != MMID::NEMESIS_SCYTHE) {
        return fail("Nemesis Scythe was blocked two moves after the last Scythe");
    }
    {
        std::uint64_t seed = 0;
        for (std::uint64_t s = 1; s < 1000 && seed == 0; ++s) {
            Random r(s);
            if (r.randomBoolean()) seed = s;
        }
        if (seed == 0) return fail("no Nemesis test seed");
        BattleContext bc = battle(MonsterEncounter::NEMESIS);
        Monster &m = bc.monsters.arr[0];
        m.moveHistory[0] = MMID::NEMESIS_DEBUFF;
        m.moveHistory[1] = MMID::NEMESIS_SCYTHE;
        bc.aiRng = Random(seed);
        int monsterData = 0;
        if (m.getMoveForRoll(bc, m.captureRollInputs(bc), monsterData, 80) != MMID::NEMESIS_SCYTHE) {
            return fail("Nemesis high-roll Scythe was blocked two moves after the last Scythe");
        }
    }

    // Nemesis Debuff adds 3 Burns below A18.
    {
        BattleContext bc = battle(MonsterEncounter::NEMESIS, 3);
        Monster &m = bc.monsters.arr[0];
        bc.cards.discardPile.clear();
        m.moveHistory[0] = MMID::NEMESIS_DEBUFF;
        m.takeTurn(bc);
        drain(bc);
        int burns = 0;
        for (const auto &c : bc.cards.discardPile) burns += c.getId() == CardId::BURN;
        if (burns != 3) return fail("A3 Nemesis Debuff did not add 3 Burns");
    }

    // Reptomancer can summon with three daggers alive; at A18 it fills the one free slot.
    {
        for (const int asc : {0, 18}) {
            BattleContext bc = battle(MonsterEncounter::REPTOMANCER, asc);
            Monster &repto = bc.monsters.arr[2];
            bc.monsters.arr[0] = Monster();
            bc.monsters.arr[0].construct(bc, MonsterId::DAGGER, 0);
            ++bc.monsters.monstersAlive;
            repto.moveHistory[0] = MMID::REPTOMANCER_SNAKE_STRIKE;
            repto.moveHistory[1] = MMID::REPTOMANCER_BIG_BITE;
            int monsterData = 0;
            if (repto.getMoveForRoll(bc, repto.captureRollInputs(bc), monsterData, 50) != MMID::REPTOMANCER_SUMMON) {
                return fail("Reptomancer did not summon with three daggers alive");
            }
            repto.moveHistory[0] = MMID::REPTOMANCER_SUMMON;
            repto.takeTurn(bc);
            drain(bc);
            if (bc.monsters.monstersAlive != 5 || bc.monsters.arr[3].id != MonsterId::DAGGER
                    || !bc.monsters.arr[3].isAlive()) {
                return fail("Reptomancer did not fill the last free dagger slot");
            }
        }
    }

    // Darkling Chomp hits twice; Nip hits for its rolled damage.
    {
        BattleContext bc = battle(MonsterEncounter::THREE_DARKLINGS);
        Monster &m = bc.monsters.arr[0];
        bc.player.block = 0;
        const int hpBefore = bc.player.curHp;
        m.moveHistory[0] = MMID::DARKLING_CHOMP;
        m.takeTurn(bc);
        drain(bc);
        if (hpBefore - bc.player.curHp != 16) return fail("Darkling Chomp did not hit 8 twice");
        m.moveHistory[0] = MMID::DARKLING_CHOMP;
        const auto intent = m.getMoveBaseDamage(bc);
        if (intent.damage != 8 || intent.attackCount != 2) return fail("Darkling Chomp intent is not 8x2");
    }
    {
        BattleContext bc = battle(MonsterEncounter::THREE_DARKLINGS, 2);
        Monster &m = bc.monsters.arr[0];
        bc.player.block = 0;
        const int hpBefore = bc.player.curHp;
        m.moveHistory[0] = MMID::DARKLING_NIP;
        m.takeTurn(bc);
        drain(bc);
        if (hpBefore - bc.player.curHp != m.miscInfo || m.miscInfo < 9 || m.miscInfo > 13) {
            return fail("A2 Darkling Nip did not hit for its rolled damage");
        }
    }

    // A18 Giant Head counts down one turn sooner.
    {
        BattleContext bc = battle(MonsterEncounter::GIANT_HEAD, 18);
        Monster &m = bc.monsters.arr[0];
        bc.turn = 2;
        m.moveHistory[0] = MMID::GIANT_HEAD_COUNT;
        m.moveHistory[1] = MMID::GIANT_HEAD_GLARE;
        int monsterData = 0;
        if (m.getMoveForRoll(bc, m.captureRollInputs(bc), monsterData, 10) != MMID::GIANT_HEAD_IT_IS_TIME) {
            return fail("A18 Giant Head did not start It Is Time on turn 4");
        }
        bc.turn = 3;
        m.moveHistory[0] = MMID::GIANT_HEAD_IT_IS_TIME;
        if (m.getMoveBaseDamage(bc).damage != 40) return fail("A18 Giant Head first It Is Time is not 40");
        bc.player.block = 0;
        const int hpBefore = bc.player.curHp;
        m.takeTurn(bc);
        drain(bc);
        if (hpBefore - bc.player.curHp != 40) return fail("A18 Giant Head first It Is Time did not hit for 40");
    }

    // Deca and Donu end each turn with a move roll (one aiRng draw).
    {
        BattleContext bc = battle(MonsterEncounter::DONU_AND_DECA);
        Monster &donu = bc.monsters.arr[1];
        donu.moveHistory[0] = MMID::DONU_CIRCLE_OF_POWER;
        const auto counterBefore = bc.aiRng.counter;
        donu.takeTurn(bc);
        drain(bc);
        if (bc.aiRng.counter != counterBefore + 1 || !donu.lastMove(MMID::DONU_BEAM)) {
            return fail("Donu did not roll at the end of its turn");
        }
    }
    {
        BattleContext bc = battle(MonsterEncounter::DONU_AND_DECA);
        Monster &deca = bc.monsters.arr[0];
        for (const MMID move : {MMID::DECA_BEAM, MMID::DECA_SQUARE_OF_PROTECTION}) {
            deca.moveHistory[0] = move;
            const auto counterBefore = bc.aiRng.counter;
            deca.takeTurn(bc);
            drain(bc);
            if (bc.aiRng.counter != counterBefore + 1) return fail("Deca did not roll at the end of its turn");
        }
    }

    // Awakened One A9 HP is exactly 320; Jaw Worm Horde Bellow block is 6 at A0.
    if (monsterHpRange[static_cast<int>(MonsterId::AWAKENED_ONE)][1][0] != 320) {
        return fail("Awakened One A9 HP range differs from the game");
    }
    {
        BattleContext bc = battle(MonsterEncounter::JAW_WORM_HORDE);
        if (bc.monsters.arr[0].block != 6) return fail("Jaw Worm Horde block is not 6 at A0");
    }

    // Live problem 56 (seed 111200445, A20): Donu died during the player's
    // turn; Deca's Square of Protection then gave only Deca block and Plated
    // Armor (game: Donu block 0, no powers). STS_DEAD_ALLY_BLOCK_FIX=0
    // restores the legacy block on the dead ally.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_DEAD_ALLY_BLOCK_FIX");
        else setenv("STS_DEAD_ALLY_BLOCK_FIX", "0", 1);
        BattleContext bc = battle(MonsterEncounter::DONU_AND_DECA, 20);
        Monster &deca = bc.monsters.arr[0], &donu = bc.monsters.arr[1];
        donu.curHp = 0;
        deca.block = 1;
        deca.moveHistory[0] = MMID::DECA_SQUARE_OF_PROTECTION;
        deca.takeTurn(bc);
        drain(bc);
        const int donuBlock = fix ? 0 : 16, donuPlated = fix ? 0 : 3;
        if (deca.block != 17 || deca.getStatus<MS::PLATED_ARMOR>() != 3
                || donu.block != donuBlock || donu.getStatus<MS::PLATED_ARMOR>() != donuPlated) {
            unsetenv("STS_DEAD_ALLY_BLOCK_FIX");
            return fail(fix ? "Deca's Square of Protection shielded a dead Donu"
                            : "STS_DEAD_ALLY_BLOCK_FIX=0 did not restore the legacy dead-Donu block");
        }
    }
    unsetenv("STS_DEAD_ALLY_BLOCK_FIX");

    // Donu's Circle of Power skips a dead Deca's Strength (ApplyPowerAction on
    // a dead target); STS_DEAD_ALLY_STRENGTH_FIX=0 restores the legacy buff.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_DEAD_ALLY_STRENGTH_FIX");
        else setenv("STS_DEAD_ALLY_STRENGTH_FIX", "0", 1);
        BattleContext bc = battle(MonsterEncounter::DONU_AND_DECA, 20);
        Monster &deca = bc.monsters.arr[0], &donu = bc.monsters.arr[1];
        deca.curHp = 0;
        const int decaBefore = deca.getStatus<MS::STRENGTH>(), donuBefore = donu.getStatus<MS::STRENGTH>();
        donu.moveHistory[0] = MMID::DONU_CIRCLE_OF_POWER;
        donu.takeTurn(bc);
        drain(bc);
        if (donu.getStatus<MS::STRENGTH>() != donuBefore + 3
                || deca.getStatus<MS::STRENGTH>() != decaBefore + (fix ? 0 : 3)) {
            unsetenv("STS_DEAD_ALLY_STRENGTH_FIX");
            return fail(fix ? "Donu's Circle of Power buffed a dead Deca"
                            : "STS_DEAD_ALLY_STRENGTH_FIX=0 did not restore the legacy dead-Deca Strength");
        }
    }
    unsetenv("STS_DEAD_ALLY_STRENGTH_FIX");

    // Live problem 53 (seed 111200445, A20): Transient's Shifting stacked
    // Shackled 145 under Strength -147. Java's GainStrengthPower restores the
    // full 145 at the Transient's end of turn (Str -2), then 3 more damage
    // shifts it to Str -5 / Shackled 3. The 8-bit field wrapped 145 to -111
    // (Str -147 - 111 - 3 = -261, the live native value);
    // STS_SHACKLED_OVERFLOW_FIX=0 restores that wraparound.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_SHACKLED_OVERFLOW_FIX");
        else setenv("STS_SHACKLED_OVERFLOW_FIX", "0", 1);
        BattleContext bc = battle(MonsterEncounter::TRANSIENT, 20);
        Monster &transient = bc.monsters.arr[0];
        transient.setHasStatus<MS::SHIFTING>(true);
        transient.setStatus<MS::STRENGTH>(-2);
        transient.damage(bc, 142);
        transient.damage(bc, 3);
        const int stacked = transient.getStatus<MS::SHACKLED>();
        transient.applyEndOfTurnTriggers(bc);
        drain(bc);
        transient.damage(bc, 3);
        const int strength = transient.getStatus<MS::STRENGTH>();
        const int shackled = transient.getStatus<MS::SHACKLED>();
        if (stacked != (fix ? 145 : -111) || strength != (fix ? -5 : -261) || shackled != 3) {
            unsetenv("STS_SHACKLED_OVERFLOW_FIX");
            return fail(std::string(fix ? "Shackled 145 did not restore Transient's Strength"
                                        : "STS_SHACKLED_OVERFLOW_FIX=0 did not restore the 8-bit wraparound")
                        + " (stacked " + std::to_string(stacked) + ", Str " + std::to_string(strength)
                        + ", Shackled " + std::to_string(shackled) + ")");
        }
        if (fix) {
            transient.buff<MS::SHACKLED>(5000);
            if (transient.getStatus<MS::SHACKLED>() != 999) {
                unsetenv("STS_SHACKLED_OVERFLOW_FIX");
                return fail("Shackled does not clamp at Java's 999");
            }
        }
    }
    unsetenv("STS_SHACKLED_OVERFLOW_FIX");

    // ---- Act 4 (monsters.ending) ----

    // Spire Shield's Fortify skips a dead Spear (GainBlockAction on a dying
    // target); STS_DEAD_ALLY_BLOCK_FIX=0 restores the legacy block.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_DEAD_ALLY_BLOCK_FIX");
        else setenv("STS_DEAD_ALLY_BLOCK_FIX", "0", 1);
        BattleContext bc = battle(MonsterEncounter::SHIELD_AND_SPEAR, 20);
        Monster &shield = bc.monsters.arr[0], &spear = bc.monsters.arr[1];
        spear.curHp = 0;
        shield.block = 0;
        spear.block = 0;
        shield.moveHistory[0] = MMID::SPIRE_SHIELD_FORTIFY;
        shield.takeTurn(bc);
        drain(bc);
        if (shield.block != 30 || spear.block != (fix ? 0 : 30)) {
            unsetenv("STS_DEAD_ALLY_BLOCK_FIX");
            return fail(fix ? "Spire Shield's Fortify shielded a dead Spear"
                            : "STS_DEAD_ALLY_BLOCK_FIX=0 did not restore the legacy dead-Spear block");
        }
    }
    unsetenv("STS_DEAD_ALLY_BLOCK_FIX");

    // Spire Spear's Piercer skips a dead Shield's Strength (same shape).
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_DEAD_ALLY_STRENGTH_FIX");
        else setenv("STS_DEAD_ALLY_STRENGTH_FIX", "0", 1);
        BattleContext bc = battle(MonsterEncounter::SHIELD_AND_SPEAR, 20);
        Monster &shield = bc.monsters.arr[0], &spear = bc.monsters.arr[1];
        shield.curHp = 0;
        const int shieldBefore = shield.getStatus<MS::STRENGTH>(), spearBefore = spear.getStatus<MS::STRENGTH>();
        spear.moveHistory[0] = MMID::SPIRE_SPEAR_PIERCER;
        spear.takeTurn(bc);
        drain(bc);
        if (spear.getStatus<MS::STRENGTH>() != spearBefore + 2
                || shield.getStatus<MS::STRENGTH>() != shieldBefore + (fix ? 0 : 2)) {
            unsetenv("STS_DEAD_ALLY_STRENGTH_FIX");
            return fail(fix ? "Spire Spear's Piercer buffed a dead Shield"
                            : "STS_DEAD_ALLY_STRENGTH_FIX=0 did not restore the legacy dead-Shield Strength");
        }
    }
    unsetenv("STS_DEAD_ALLY_STRENGTH_FIX");

    // A18 Spire Spear Burn Strike puts two Burns on top of the draw pile.
    {
        BattleContext bc = battle(MonsterEncounter::SHIELD_AND_SPEAR, 18);
        Monster &spear = bc.monsters.arr[1];
        const int drawBefore = bc.cards.drawPile.size();
        spear.moveHistory[0] = MMID::SPIRE_SPEAR_BURN_STRIKE;
        spear.takeTurn(bc);
        drain(bc);
        const auto &pile = bc.cards.drawPile;
        if (pile.size() != drawBefore + 2 || pile[pile.size() - 1].getId() != CardId::BURN
                || pile[pile.size() - 2].getId() != CardId::BURN) {
            return fail("A18 Spire Spear did not put two Burns on top of the draw pile");
        }
    }

    std::cout << "monster_ai_java_parity PASS\n";
    return 0;
}
