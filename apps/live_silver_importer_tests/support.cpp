// Helper definitions for the live Silver importer test; see support.h.
#include "live_silver_importer_tests/support.h"

namespace live_silver_importer_test {

std::shared_ptr<SilverSearchSession> makeSilverSearchSession() {
    return std::make_shared<SilverSearchSession>();
}
SilverDecisionResult runSilverDecision(SilverSearchSession &session, const BattleStateWire &wire,
                                       const SilverSearchConfig &config) {
    auto decision = session.decide(wire, config.simulationsPerDecision);
    SilverDecisionResult out;
    out.accepted = decision.accepted;
    out.action = decision.action;
    out.rootActionSummaries = decision.rootActionSummaries;
    out.diagnostic = std::move(decision);
    return out;
}
SilverDecisionResult runSilverDecision(const BattleStateWire &wire, const SilverSearchConfig &config) {
    SilverSearchSession session;
    return runSilverDecision(session, wire, config);
}
std::vector<silver_bridge::SemanticAction> enumerateSilverLegalActions(const BattleStateWire &wire) {
    SilverSearchSession session;
    return session.decide(wire, 1).legalActions;
}
bool convertedStatesEqualForSearch(const BattleStateWire &a, const BattleStateWire &b) {
    try {
        return battleContextFromWire(a).equalForSearch(battleContextFromWire(b));
    } catch (const std::exception &) {
        return false;
    }
}
std::string semanticActionFingerprint(const silver_bridge::SemanticAction &action) {
    return semanticFingerprint(action);
}

const char *cardId(CardId id) {
    switch (id) {
    case CardId::BASH: return "Bash";
    case CardId::HEADBUTT: return "Headbutt";
    case CardId::DEFEND_RED: return "Defend_R";
    case CardId::STRIKE_RED: return "Strike_R";
    default: return "";
    }
}
int javaMove(MonsterMoveId move) {
    switch (move) {
    case MonsterMoveId::CULTIST_INCANTATION: return 3;
    case MonsterMoveId::CULTIST_DARK_STRIKE: return 1;
    case MonsterMoveId::JAW_WORM_CHOMP: return 1;
    case MonsterMoveId::JAW_WORM_BELLOW: return 2;
    case MonsterMoveId::JAW_WORM_THRASH: return 3;
    case MonsterMoveId::GREMLIN_NOB_BELLOW: return 3;
    case MonsterMoveId::GREMLIN_NOB_RUSH: return 1;
    case MonsterMoveId::GREMLIN_NOB_SKULL_BASH: return 2;
    default: return 0;
    }
}
const char *monsterName(MonsterId id) {
    switch (id) {
    case MonsterId::GREEN_LOUSE: return "FuzzyLouseDefensive";
    case MonsterId::RED_LOUSE: return "FuzzyLouseNormal";
    case MonsterId::CULTIST: return "Cultist";
    case MonsterId::JAW_WORM: return "JawWorm";
    case MonsterId::GREMLIN_NOB: return "GremlinNob";
    default: return "";
    }
}
const char *nativeJavaMonsterName(MonsterId id) {
    switch (id) {
    case MonsterId::ACID_SLIME_L: return "AcidSlime_L";
    case MonsterId::ACID_SLIME_M: return "AcidSlime_M";
    case MonsterId::ACID_SLIME_S: return "AcidSlime_S";
    case MonsterId::AWAKENED_ONE: return "AwakenedOne";
    case MonsterId::BEAR: return "BanditBear";
    case MonsterId::BLUE_SLAVER: return "SlaverBlue";
    case MonsterId::BOOK_OF_STABBING: return "BookOfStabbing";
    case MonsterId::BRONZE_AUTOMATON: return "BronzeAutomaton";
    case MonsterId::BRONZE_ORB: return "BronzeOrb";
    case MonsterId::BYRD: return "Byrd";
    case MonsterId::CENTURION: return "Centurion";
    case MonsterId::CHOSEN: return "Chosen";
    case MonsterId::CORRUPT_HEART: return "CorruptHeart";
    case MonsterId::CULTIST: return "Cultist";
    case MonsterId::DAGGER: return "SnakeDagger";
    case MonsterId::DARKLING: return "Darkling";
    case MonsterId::DECA: return "Deca";
    case MonsterId::DONU: return "Donu";
    case MonsterId::EXPLODER: return "Exploder";
    case MonsterId::FAT_GREMLIN: return "GremlinFat";
    case MonsterId::FUNGI_BEAST: return "FungiBeast";
    case MonsterId::GIANT_HEAD: return "GiantHead";
    case MonsterId::GREEN_LOUSE: return "FuzzyLouseDefensive";
    case MonsterId::GREMLIN_LEADER: return "GremlinLeader";
    case MonsterId::GREMLIN_NOB: return "GremlinNob";
    case MonsterId::GREMLIN_WIZARD: return "GremlinWizard";
    case MonsterId::HEXAGHOST: return "Hexaghost";
    case MonsterId::JAW_WORM: return "JawWorm";
    case MonsterId::LAGAVULIN: return "Lagavulin";
    case MonsterId::LOOTER: return "Looter";
    case MonsterId::MAD_GREMLIN: return "GremlinWarrior";
    case MonsterId::MUGGER: return "Mugger";
    case MonsterId::MYSTIC: return "Healer";
    case MonsterId::NEMESIS: return "Nemesis";
    case MonsterId::ORB_WALKER: return "Orb Walker";
    case MonsterId::POINTY: return "BanditPointy";
    case MonsterId::RED_LOUSE: return "FuzzyLouseNormal";
    case MonsterId::RED_SLAVER: return "SlaverRed";
    case MonsterId::REPTOMANCER: return "Reptomancer";
    case MonsterId::REPULSOR: return "Repulsor";
    case MonsterId::ROMEO: return "BanditLeader";
    case MonsterId::SENTRY: return "Sentry";
    case MonsterId::SHELLED_PARASITE: return "Shelled Parasite";
    case MonsterId::SHIELD_GREMLIN: return "GremlinTsundere";
    case MonsterId::SLIME_BOSS: return "SlimeBoss";
    case MonsterId::SNAKE_PLANT: return "SnakePlant";
    case MonsterId::SNEAKY_GREMLIN: return "GremlinThief";
    case MonsterId::SNECKO: return "Snecko";
    case MonsterId::SPHERIC_GUARDIAN: return "SphericGuardian";
    case MonsterId::SPIKER: return "Spiker";
    case MonsterId::SPIKE_SLIME_L: return "SpikeSlime_L";
    case MonsterId::SPIKE_SLIME_M: return "SpikeSlime_M";
    case MonsterId::SPIKE_SLIME_S: return "SpikeSlime_S";
    case MonsterId::SPIRE_GROWTH: return "Serpent";
    case MonsterId::SPIRE_SHIELD: return "SpireShield";
    case MonsterId::SPIRE_SPEAR: return "SpireSpear";
    case MonsterId::TASKMASTER: return "SlaverBoss";
    case MonsterId::THE_CHAMP: return "Champ";
    case MonsterId::THE_COLLECTOR: return "TheCollector";
    case MonsterId::THE_GUARDIAN: return "TheGuardian";
    case MonsterId::THE_MAW: return "Maw";
    case MonsterId::TIME_EATER: return "TimeEater";
    case MonsterId::TORCH_HEAD: return "TorchHead";
    case MonsterId::TRANSIENT: return "Transient";
    case MonsterId::WRITHING_MASS: return "WrithingMass";
    default: return "";
    }
}
int javaMoveByte(const char *name, MonsterMoveId nativeMove) {
    if (nativeMove == MonsterMoveId::INVALID) return -1;
    // The independent literal table above proves the Java byte -> native
    // direction.  This inverse is only a test renderer for native fixtures;
    // it is not production mapping logic.
    for (int byte = 0; byte <= 8; ++byte) {
        const auto mapped = one_combat::advisor::live_silver::monsterMove(name, byte);
        if (mapped && *mapped == nativeMove) return byte;
    }
    return -1;
}
const char *nativeMonsterPowerName(int status) {
    static constexpr const char *names[] = {
        "Artifact", "BlockReturnPower", "ChokedPower", "CorpseExplosionPower",
        "LockOnPower", "MarkPower", "Metallicize", "Plated Armor", "Poison",
        "Regeneration", "ShackledPower", "Strength", "Vulnerable", "Weak", "Angry",
        "BeatOfDeath", "Curiosity", "Curl Up", "Enrage", "Fading", "Flight",
        "GenericStrengthUp", "Intangible", "Malleable", "Mode Shift", "Ritual", "Slow",
        "Spore Cloud", "Thievery", "Thorns", "Time Warp", "Invincible", "Reactive",
        "Sharp Hide", "Asleep", "Barricade", "Minion", "MinionLeader", "PainfulStabs",
        "Regrow", "Shifting", "Stasis",
    };
    return status >= 0 && status < static_cast<int>(sizeof(names) / sizeof(names[0]))
        ? names[status] : "";
}
int nativeMonsterPowerAmount(const MonsterWire &monster, int status) {
    if (status == static_cast<int>(MonsterStatus::STRENGTH)) return monster.strength;
    if (status == static_cast<int>(MonsterStatus::VULNERABLE)) return monster.vulnerable;
    if (status == static_cast<int>(MonsterStatus::WEAK)) return monster.weak;
    if (status >= static_cast<int>(MonsterStatus::INVINCIBLE)
        && status <= static_cast<int>(MonsterStatus::SHARP_HIDE)) return monster.uniquePower1;
    if (status >= static_cast<int>(MonsterStatus::ANGRY)
        && status <= static_cast<int>(MonsterStatus::TIME_WARP)) return monster.uniquePower0;
    if (status < static_cast<int>(MonsterStatus::ARTIFACT)
        || status > static_cast<int>(MonsterStatus::SHACKLED)) return 1;
    return monster.smallPowers[static_cast<std::size_t>(status)];
}
json nativeMonsterPowers(const MonsterWire &monster) {
    json powers = json::array();
    for (int status = 0; status <= static_cast<int>(MonsterStatus::STASIS); ++status) {
        const bool active = status == static_cast<int>(MonsterStatus::STRENGTH)
            ? monster.strength != 0
            : (monster.statusBits & (1ULL << status)) != 0;
        if (!active) continue;
        const auto name = nativeMonsterPowerName(status);
        if (*name == '\0') throw std::runtime_error("native power renderer missing status name");
        json power = {{"id", name}, {"amount", nativeMonsterPowerAmount(monster, status)}};
        if (status == static_cast<int>(MonsterStatus::VULNERABLE)
            || status == static_cast<int>(MonsterStatus::WEAK)
            || status == static_cast<int>(MonsterStatus::RITUAL)) {
            const int bit = status == static_cast<int>(MonsterStatus::VULNERABLE) ? 63
                : status == static_cast<int>(MonsterStatus::WEAK) ? 62 : 61;
            power["justApplied"] = (monster.statusBits & (1ULL << bit)) != 0;
        }
        powers.push_back(std::move(power));
    }
    return powers;
}
json nativeObservation(const BattleStateWire &wire, const char *room, const char *instance) {
    const char *firstName = "Cultist";
    int firstMove = 3;
    for (int i = 0; i < wire.monsterCount; ++i) {
        if (wire.monsters[i].idx < 0) continue;
        firstName = nativeJavaMonsterName(static_cast<MonsterId>(wire.monsters[i].id));
        firstMove = javaMoveByte(firstName,
            static_cast<MonsterMoveId>(wire.monsters[i].moveHistory[0]));
        if (firstMove < 0) throw std::runtime_error("native sweep current move has no Java byte");
        break;
    }
    auto out = observation(wire, firstName, firstMove, room, 0, json::array());
    out["sequence"] = wire.observedGeneration;
    auto &root = out["silverRoot"];
    root["schemaVersion"] = 4;
    root.erase("decisionOrdinal");
    root.erase("firstDecision");
    root["decisionInTurn"] = 0;
    root["playerTurn"] = wire.turn + 1;
    root["combatInstance"] = instance;
    root["encounter"] = monsterEncounterEnumNames[wire.encounter];
    root["act"] = wire.act;
    root["floor"] = wire.floorNum;
    root["ascension"] = wire.ascension;
    root["hp"] = wire.player.curHp;
    root["maxHp"] = wire.player.maxHp;
    root["gold"] = wire.player.gold;
    root["potionCapacity"] = wire.potionCapacity;
    root["burningElite"] = false;
    auto &combat = root["combat"];
    combat["turn"] = wire.turn + 1;
    combat["energy"] = wire.player.energy;
    combat["block"] = wire.player.block;
    combat["cardsPlayedThisTurn"] = wire.player.cardsPlayedThisTurn;
    combat["attacksPlayedThisTurn"] = wire.player.attacksPlayedThisTurn;
    combat["skillsPlayedThisTurn"] = wire.player.skillsPlayedThisTurn;
    combat["cardsDiscardedThisTurn"] = wire.player.cardsDiscardedThisTurn;
    combat["lastAttackUnblockedDamage"] = wire.player.lastAttackUnblockedDamage;
    combat["timesDamagedThisCombat"] = wire.player.timesDamagedThisCombat;
    combat["lastTargetedMonster"] = wire.player.lastTargetedMonster;
    combat["energyPerTurn"] = wire.player.energyPerTurn;
    combat["cardDrawPerTurn"] = wire.player.cardDrawPerTurn;
    combat["artifact"] = wire.player.artifact;
    combat["dexterity"] = wire.player.dexterity;
    combat["focus"] = wire.player.focus;
    combat["strength"] = wire.player.strength;
    combat["stance"] = wire.player.stance;
    combat["orbSlots"] = wire.player.orbSlots;
    combat["statusBits0"] = wire.player.statusBits0;
    combat["statusBits1"] = wire.player.statusBits1;
    combat["justAppliedBits"] = wire.player.justAppliedBits;
    combat["statusMap"] = json::array();
    for (const auto &[status, amount] : wire.player.statusMap)
        combat["statusMap"].push_back(json::array({status, amount}));
    combat["playedThisTurn"] = json::array();
    combat["playerPowers"] = json::array();
    combat["loopCount"] = wire.loopCount;
    combat["cardsDrawn"] = wire.cardsDrawn;
    combat["energyWasted"] = wire.energyWasted;
    combat["monsterTurnIdx"] = wire.monsterTurnIdx;
    combat["outcome"] = wire.outcome;
    combat["endTurnQueued"] = wire.endTurnQueued;
    combat["turnHasEnded"] = wire.turnHasEnded;
    combat["skipMonsterTurn"] = wire.skipMonsterTurn;
    combat["miscBits"] = wire.miscBits;
    combat["extraRollMoveOnTurn"] = wire.extraRollMoveOnTurn;
    combat["skipMonsterTurnBits"] = wire.skipMonsterTurnBits;
    combat["monsterCount"] = wire.monsterCount;
    combat["monstersAlive"] = wire.monstersAlive;
    combat["stasis"] = json::array();
    for (std::size_t slot = 0; slot < wire.stasisCards.size(); ++slot) {
        const auto &card = wire.stasisCards[slot];
        if (card.id == static_cast<std::int16_t>(CardId::INVALID)) continue;
        auto serialized = cardJson(card);
        serialized["slot"] = slot;
        combat["stasis"].push_back(std::move(serialized));
    }
    combat["monsters"] = json::array();
    for (int i = 0; i < wire.monsterCount; ++i) {
        const auto &monster = wire.monsters[i];
        if (monster.idx < 0) continue;
        const auto id = static_cast<MonsterId>(monster.id);
        const auto name = nativeJavaMonsterName(id);
        if (*name == '\0') throw std::runtime_error("native sweep monster has no Java id");
        const auto current = javaMoveByte(name,
            static_cast<MonsterMoveId>(monster.moveHistory[0]));
        if (current < 0) throw std::runtime_error("native sweep current move is not mapped");
        json history = json::array();
        const auto previous = javaMoveByte(name,
            static_cast<MonsterMoveId>(monster.moveHistory[1]));
        if (previous >= 0) history.push_back(previous);
        history.push_back(current);
        auto powers = nativeMonsterPowers(monster);
        // Java marks the monster behind the Surrounded player with BackAttack.
        const auto &faced = wire.monsters[wire.player.lastTargetedMonster];
        if (((wire.player.statusBits0 >> static_cast<int>(PlayerStatus::SURROUNDED)) & 1ULL)
                && monster.curHp > 0 && monster.idx != wire.player.lastTargetedMonster && faced.curHp > 0)
            powers.push_back({{"id", "BackAttack"}, {"amount", -1}});
        combat["monsters"].push_back({
            {"id", name}, {"slot", monster.idx}, {"idx", monster.idx}, {"occupantGeneration",monster.occupantGeneration},
            {"hp", monster.curHp}, {"maxHp", monster.maxHp}, {"block", monster.block},
            {"dead", monster.curHp <= 0 || monster.isEscapingB},
            {"escaping", monster.isEscapingB}, {"halfDead", monster.halfDead},
            {"escapeNext", monster.escapeNext}, {"nextMove", current},
            {"moveHistory", std::move(history)}, {"statusBits", monster.statusBits},
            {"strength", monster.strength}, {"vulnerable", monster.vulnerable},
            {"weak", monster.weak}, {"uniquePower0", monster.uniquePower0},
            {"uniquePower1", monster.uniquePower1}, {"miscInfo", monster.miscInfo},
            {"powers", std::move(powers)}});
    }
    return out;
}
json javaLikeDynamicObservation(const BattleStateWire &wire, const char *room,
                                const char *instance) {
    auto out = nativeObservation(wire, room, instance);
    auto &monsters = out["silverRoot"]["combat"]["monsters"];
    for (auto &monster : monsters) {
        const auto id = monster.value("id", std::string());
        // These are native convenience fields, not fields emitted by the
        // Java observer.  Dynamic parity must cross the same public boundary
        // as production observations and reconstruct status bits from powers.
        const bool asleep = (monster.value("statusBits", 0ULL)
            & (1ULL << static_cast<int>(MonsterStatus::ASLEEP))) != 0;
        monster.erase("statusBits");
        monster.erase("strength");
        monster.erase("vulnerable");
        monster.erase("weak");
        monster.erase("uniquePower1");
        if (id != "Hexaghost") monster.erase("uniquePower0");
        if (id == "AwakenedOne") {
            const auto &powers = monster["powers"];
            const bool phase2 = std::any_of(powers.begin(), powers.end(), [](const json &power) {
                return power.value("id", std::string()) == "MinionLeader";
            });
            monster["miscInfo"] = phase2 ? 1 : 0;
        }
        // Java has no MinionLeader power; the importer restores the native
        // leader victory marker from the monster id and phase.
        auto &powers = monster["powers"];
        if (powers.is_array())
            powers.erase(std::remove_if(powers.begin(), powers.end(), [](const json &power) {
                return power.value("id", std::string()) == "MinionLeader";
            }), powers.end());
        // Ordinary BronzeOrb capture reads Java usedStasis, set when Stasis
        // is selected. Presence of the later Stasis power is not that flag.
        if (id == "Lagavulin") {
            // Java Lagavulin has no sleep power; its sleep shows publicly only
            // as IDLE (5). Native LAGAVULIN_SLEEP also encodes the post-wake
            // stun, which Java emits as OPEN (4), and a stun always follows
            // an idle turn.
            auto &powers = monster["powers"];
            powers.erase(std::remove_if(powers.begin(), powers.end(), [](const json &power) {
                return power.value("id", std::string()) == "Asleep";
            }), powers.end());
            auto &history = monster["moveHistory"];
            if (asleep) {
                for (auto &move : history) if (move == 4) move = 5;
                monster["nextMove"] = 5;
            } else if (history.size() == 2 && history[0] == 4) {
                history[0] = 5;
            }
        }
    }
    return out;
}
void normalizeFirstObservationIdentity(BattleStateWire &wire) {
    for (std::size_t i = 0; i < wire.drawPile.unknown.size(); ++i)
        wire.drawPile.unknown[i].uniqueId = static_cast<std::int16_t>(i);
    for (std::size_t i = 0; i < wire.hand.size(); ++i)
        wire.hand[i].uniqueId = static_cast<std::int16_t>(wire.drawPile.unknown.size() + i);
    wire.nextUniqueCardId = static_cast<int>(wire.drawPile.unknown.size() + wire.hand.size());
    wire.observedGeneration = 1;
    wire.limbo.assign(10, CardWire{});
    for (auto &card : wire.limbo) card.uniqueId = -1;
    wire.stasisCards.fill(CardWire{});
    for (auto &card : wire.stasisCards) {
        card.uniqueId = -1;
        card.cost = 1;
        card.costForTurn = 1;
    }
}
void normalizeDynamicObservationIdentity(BattleStateWire &wire) {
    int nextId = 0;
    const auto assign = [&nextId](auto &cards) {
        for (auto &card : cards) card.uniqueId = static_cast<std::int16_t>(nextId++);
    };
    assign(wire.drawPile.unknown);
    assign(wire.discardPile.unknown);
    assign(wire.exhaustPile.unknown);
    assign(wire.hand);
    wire.limbo.assign(10, CardWire{});
    for (auto &card : wire.limbo) card.uniqueId = -1;
    const auto stasisCards = wire.stasisCards;
    wire.stasisCards.fill(CardWire{});
    for (std::size_t i = 0; i < wire.stasisCards.size(); ++i) {
        auto &card = wire.stasisCards[i];
        card.uniqueId = -1;
        card.cost = 1;
        card.costForTurn = 1;
        if (stasisCards[i].id != static_cast<std::int16_t>(CardId::INVALID))
            card = stasisCards[i];
        if (card.id != static_cast<std::int16_t>(CardId::INVALID))
            card.uniqueId = static_cast<std::int16_t>(nextId++);
    }
    wire.nextUniqueCardId = nextId;
    wire.observedGeneration = 1;
}
void assertAbsentLimboAndStasisLayout(const BattleStateWire &wire, const char *source) {
    if (wire.limbo.size() != 10)
        throw std::runtime_error(std::string(source) + " limbo does not have ten native slots");
    for (std::size_t i = 0; i < wire.limbo.size(); ++i) {
        const auto &card = wire.limbo[i];
        if (card.id == static_cast<std::int16_t>(CardId::INVALID)
            && (card.uniqueId != -1 || card.cost != 0 || card.costForTurn != 0))
            throw std::runtime_error(std::string(source) + " absent limbo slot is not default-constructed");
    }
    for (std::size_t i = 0; i < wire.stasisCards.size(); ++i) {
        const auto &card = wire.stasisCards[i];
        if (card.id == static_cast<std::int16_t>(CardId::INVALID)
            && (card.uniqueId != -1 || card.cost != 1 || card.costForTurn != 1))
            throw std::runtime_error(std::string(source) + " absent stasis slot has the wrong sentinel");
    }
}
void resolveMonsterTransition(BattleContext &live, int monsterIdx) {
    if (monsterIdx < 0 || monsterIdx >= live.monsters.monsterCount)
        throw std::runtime_error("dynamic transition monster index is out of range");
    live.setState(InputState::EXECUTING_ACTIONS);
    live.monsterTurnIdx = monsterIdx;
    live.monsters.arr[monsterIdx].takeTurn(live);
    // The transition under test is the selected monster's action.  Skip the
    // remaining monster turns and drain its queued actions to reach the next
    // ordinary player decision boundary.
    live.monsterTurnIdx = live.monsters.monsterCount;
    live.setState(InputState::EXECUTING_ACTIONS);
    live.executeActions();
    if (live.inputState != InputState::PLAYER_NORMAL)
        throw std::runtime_error("dynamic transition did not reach PLAYER_NORMAL");
}
void assertDynamicParity(const char *name, BattleContext &live, CombatKnowledgeState &knowledge,
                         const GameContext &game) {
    auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game), live.seed);
    if (!wire.valid) throw std::runtime_error(std::string(name) + " native conversion failed");
    normalizeDynamicObservationIdentity(wire);
    const auto rendered = javaLikeDynamicObservation(wire, "MONSTER", name);
    one_combat::advisor::SilverImportContext context;
    context.session = "dynamic-transition";
    const auto imported = one_combat::advisor::importSilverRoot(rendered, context);
    if (!imported.ok)
        throw std::runtime_error(std::string(name) + " Java-like observation rejected: "
            + imported.reason);
    assertAbsentLimboAndStasisLayout(imported.wire, name);
    auto canonical = wire;
    canonical.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(canonical, imported.wire))
        throw std::runtime_error(std::string(name) + " dynamic search-state parity failed: native="
            + battleStateWireEnvelope(canonical).dump() + " imported="
            + battleStateWireEnvelope(imported.wire).dump());
    SilverSearchConfig config;
    config.simulationsPerDecision = 1;
    config.adaptiveEnabled = false;
    config.exactVisitLockEnabled = false;
    config.rhoRacingEnabled = false;
    const auto decision = runSilverDecision(imported.wire, config);
    if (!decision.accepted)
        throw std::runtime_error(std::string(name) + " dynamic Silver decision was rejected");
}
void verifyDynamicTransitionCorpus() {
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD506u, 0);
        game.act = 3; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::GIANT_HEAD);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        if (!live.monsters.arr[0].hasStatus<MonsterStatus::SLOW>()
            || live.monsters.arr[0].getStatus<MonsterStatus::SLOW>() != 0)
            throw std::runtime_error("Giant Head did not expose active Slow(0)");
        assertDynamicParity("GIANT_HEAD_SLOW_ZERO", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD507u, 0);
        game.act = 3; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::TIME_EATER);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        if (!live.monsters.arr[0].hasStatus<MonsterStatus::TIME_WARP>()
            || live.monsters.arr[0].getStatus<MonsterStatus::TIME_WARP>() != 0)
            throw std::runtime_error("Time Eater did not expose active Time Warp(0)");
        assertDynamicParity("TIME_EATER_TIME_WARP_ZERO", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD508u, 0);
        game.act = 3; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::WRITHING_MASS);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        if (!live.monsters.arr[0].hasStatus<MonsterStatus::REACTIVE>()
            || live.monsters.arr[0].getStatus<MonsterStatus::REACTIVE>() != 0)
            throw std::runtime_error("Writhing Mass did not expose active Reactive(0)");
        assertDynamicParity("WRITHING_MASS_REACTIVE_ZERO", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD509u, 0);
        game.act = 1; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::CULTIST);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        // This is the native effect queued by CardId::DISARM.  Apply the
        // effect directly so the producer-shaped root remains a starter-deck
        // observation rather than introducing a non-starter card into the
        // exhaust pile solely for this transition fixture.
        live.setState(InputState::EXECUTING_ACTIONS);
        live.addToBot(Actions::DebuffEnemy<MonsterStatus::STRENGTH>(0, -2, false));
        live.executeActions();
        if (live.inputState != InputState::PLAYER_NORMAL
            || live.monsters.arr[0].strength != -2)
            throw std::runtime_error("Disarm did not produce native Strength -2 state");
        assertDynamicParity("DISARM_NEGATIVE_STRENGTH", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD501u, 0);
        game.act = 1; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::LARGE_SLIME);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        const auto split = live.monsters.arr[0].id == MonsterId::ACID_SLIME_L
            ? MonsterMoveId::ACID_SLIME_L_SPLIT : MonsterMoveId::SPIKE_SLIME_L_SPLIT;
        live.monsters.arr[0].moveHistory[0] = split;
        resolveMonsterTransition(live, 0);
        if (live.monsters.monsterCount != 2 || live.monsters.arr[0].idx != 0
            || live.monsters.arr[1].idx != 1
            || live.monsters.arr[0].id != live.monsters.arr[1].id)
            throw std::runtime_error("Large Slime split did not occupy native slots 0/1");
        assertDynamicParity("LARGE_SLIME_SPLIT", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD502u, 0);
        game.act = 2; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::REPTOMANCER);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        live.monsters.arr[2].moveHistory[0] = MonsterMoveId::REPTOMANCER_SUMMON;
        resolveMonsterTransition(live, 2);
        if (live.monsters.monsterCount != 5 || live.monsters.arr[3].id != MonsterId::DAGGER)
            throw std::runtime_error("Reptomancer summon did not preserve native slot 3");
        assertDynamicParity("REPTOMANCER_SUMMON", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD503u, 0);
        game.act = 3; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::THREE_DARKLINGS);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        if (!live.monsters.arr[0].hasStatus<MonsterStatus::REGROW>())
            throw std::runtime_error("Darkling root did not expose Java Regrow power");
        live.setState(InputState::EXECUTING_ACTIONS);
        live.addToBot(Actions::DamageEnemy(0, 9999));
        live.executeActions();
        if (live.inputState != InputState::PLAYER_NORMAL
            || !live.monsters.arr[0].isHalfDead()
            || live.monsters.arr[0].moveHistory[0] != MonsterMoveId::DARKLING_REGROW)
            throw std::runtime_error("Darkling Regrow transition did not produce public state");
        assertDynamicParity("DARKLING_REGROW", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD504u, 0);
        game.act = 2; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::AUTOMATON);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        live.monsters.arr[1].moveHistory[0] = MonsterMoveId::BRONZE_AUTOMATON_SPAWN_ORBS;
        resolveMonsterTransition(live, 1);
        live.monsters.arr[0].moveHistory[0] = MonsterMoveId::BRONZE_ORB_STASIS;
        resolveMonsterTransition(live, 0);
        if (live.cards.stasisCards[0].id == CardId::INVALID
            || !live.monsters.arr[0].hasStatus<MonsterStatus::STASIS>())
            throw std::runtime_error("Bronze Orb Stasis transition did not produce public state");
        assertDynamicParity("BRONZE_ORB_STASIS", live, knowledge, game);
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0xD505u, 0);
        game.act = 3; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::AWAKENED_ONE);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        live.setState(InputState::EXECUTING_ACTIONS);
        live.addToBot(Actions::DamageEnemy(2, 9999));
        live.addToBot(Actions::DamageEnemy(0, 9999));
        live.addToBot(Actions::DamageEnemy(1, 9999));
        live.executeActions();
        live.monsters.arr[2].takeTurn(live);
        live.monsterTurnIdx = live.monsters.monsterCount;
        live.setState(InputState::EXECUTING_ACTIONS);
        live.executeActions();
        if (live.inputState != InputState::PLAYER_NORMAL
            || live.monsters.arr[2].isHalfDead()
            || !live.monsters.arr[2].hasStatus<MonsterStatus::MINION_LEADER>())
            throw std::runtime_error("Awakened One stage-2 transition did not produce public state");
        assertDynamicParity("AWAKENED_ONE_STAGE2", live, knowledge, game);
    }
    // Killing a leader ends the fight in Java (GremlinLeader.die escapes the
    // others; Reptomancer/TheCollector/BronzeAutomaton.die kill them).
    for (const auto encounter : {MonsterEncounter::GREMLIN_LEADER, MonsterEncounter::REPTOMANCER,
                                 MonsterEncounter::COLLECTOR, MonsterEncounter::AUTOMATON}) {
        GameContext game(CharacterClass::IRONCLAD, 0xD507u, 0);
        game.act = encounter == MonsterEncounter::REPTOMANCER ? 3 : 2; game.floorNum = 1;
        BattleContext live;
        live.init(game, encounter);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game), live.seed);
        if (!wire.valid) throw std::runtime_error("leader fixture conversion failed");
        normalizeDynamicObservationIdentity(wire);
        int leader = -1;
        for (int i = 0; i < wire.monsterCount; ++i)
            if (wire.monsters[i].statusBits & (1ULL << static_cast<int>(MonsterStatus::MINION_LEADER))) leader = i;
        if (leader < 0) throw std::runtime_error("leader fixture has no native MINION_LEADER");
        const auto rendered = javaLikeDynamicObservation(wire, "MONSTER", "minion-leader");
        for (const char *flag : {"1", "0"}) {
            setenv("STS_IMPORTER_MINION_LEADER_FIX", flag, 1);
            const auto imported = one_combat::advisor::importSilverRoot(rendered);
            if (!imported.ok) throw std::runtime_error("leader import failed: " + imported.reason);
            const bool fixed = std::string(flag) == "1";
            auto expected = wire;
            if (!fixed) expected.monsters[leader].statusBits &= ~(1ULL << static_cast<int>(MonsterStatus::MINION_LEADER));
            expected.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
            if (!convertedStatesEqualForSearch(expected, imported.wire))
                throw std::runtime_error(std::string("leader import parity failed, flag=") + flag);
            auto battle = battleContextFromWire(imported.wire);
            battle.monsters.arr[leader].curHp = 0;
            battle.monsters.arr[leader].die(battle);
            const bool othersAlive = battle.monsters.monstersAlive > 0;
            if ((battle.outcome == Outcome::PLAYER_VICTORY) != (fixed || !othersAlive))
                throw std::runtime_error(std::string("leader death outcome wrong, flag=") + flag);
        }
        unsetenv("STS_IMPORTER_MINION_LEADER_FIX");
    }
    {
        // Overnight live parity 2026-10-19 problem 3: the Java observation
        // carries Lagavulin's sleep only as its IDLE intent.
        GameContext game(CharacterClass::IRONCLAD, 0xD50Au, 0);
        game.act = 1; game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::LAGAVULIN);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        auto &laga = live.monsters.arr[0];
        if (!laga.hasStatus<MonsterStatus::ASLEEP>() || laga.getStatus<MonsterStatus::METALLICIZE>() != 8
            || laga.moveHistory[0] != MonsterMoveId::LAGAVULIN_SLEEP)
            throw std::runtime_error("Lagavulin root did not start asleep with Metallicize 8");
        assertDynamicParity("LAGAVULIN_ASLEEP", live, knowledge, game);
        {
            // STS_IMPORTER_LAGAVULIN_SLEEP_FIX=0 restores the legacy import
            // without ASLEEP; every other field is unchanged.
            auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game), live.seed);
            normalizeDynamicObservationIdentity(wire);
            const auto rendered = javaLikeDynamicObservation(wire, "MONSTER", "LAGAVULIN_ASLEEP_FLAG");
            const auto asleepBit = 1ULL << static_cast<int>(MonsterStatus::ASLEEP);
            for (const char *flag : {"1", "0"}) {
                setenv("STS_IMPORTER_LAGAVULIN_SLEEP_FIX", flag, 1);
                const auto imported = one_combat::advisor::importSilverRoot(rendered);
                if (!imported.ok) throw std::runtime_error("Lagavulin flag import failed: " + imported.reason);
                auto expected = wire;
                if (std::string(flag) == "0") expected.monsters[0].statusBits &= ~asleepBit;
                expected.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
                if (!convertedStatesEqualForSearch(expected, imported.wire)
                        || ((imported.wire.monsters[0].statusBits & asleepBit) != 0) != (std::string(flag) == "1"))
                    throw std::runtime_error(std::string("Lagavulin sleep flag parity failed, flag=") + flag);
            }
            unsetenv("STS_IMPORTER_LAGAVULIN_SLEEP_FIX");
        }
        resolveMonsterTransition(live, 0);
        if (!laga.hasStatus<MonsterStatus::ASLEEP>() || laga.moveHistory[0] != MonsterMoveId::LAGAVULIN_SLEEP)
            throw std::runtime_error("Lagavulin idle turn did not keep it asleep");
        assertDynamicParity("LAGAVULIN_IDLE", live, knowledge, game);
        live.setState(InputState::EXECUTING_ACTIONS);
        live.addToBot(Actions::DamageEnemy(0, 30));
        live.executeActions();
        if (live.inputState != InputState::PLAYER_NORMAL || laga.hasStatus<MonsterStatus::ASLEEP>()
            || laga.hasStatus<MonsterStatus::METALLICIZE>() || laga.moveHistory[0] != MonsterMoveId::LAGAVULIN_SLEEP)
            throw std::runtime_error("Lagavulin damage wake did not produce the stunned awake state");
        assertDynamicParity("LAGAVULIN_DAMAGE_WAKE", live, knowledge, game);
    }
    std::cout << "live Silver dynamic transition corpus passed: split/summon/regrow/stasis/phase/zero-powers/negative-strength/leader-death/lagavulin-sleep\n";
}
std::string uuid(const CardWire &c) { return "card-" + std::to_string(c.uniqueId); }
json cardJson(const CardWire &c) {
    return {{"id", cardId(static_cast<CardId>(c.id))}, {"uuid", uuid(c)},
            {"misc", c.specialData}, {"cost", c.cost}, {"costForTurn", c.costForTurn},
            {"upgraded", c.upgraded}, {"freeToPlayOnce", c.freeToPlayOnce}, {"retain", c.retain}};
}
json pileJson(const std::vector<CardWire> &cards) {
    json out = json::array();
    for (const auto &c : cards) out.push_back(cardJson(c));
    return out;
}
json observation(const BattleStateWire &w, const char *name, int move, const char *room,
                 int ordinal, json played) {
    json monsters = json::array();
    const auto &m = w.monsters[0];
    monsters.push_back({{"id", name}, {"hp", m.curHp}, {"maxHp", m.maxHp},
                        {"block", m.block}, {"nextMove", move},
                        {"moveHistory", json::array({move})}, {"miscInfo", m.miscInfo},
                        {"powers", json::array()}});
    if (m.occupantGeneration > 0)
        monsters[0]["occupantGeneration"] = m.occupantGeneration;
    json potions = json::array();
    for (int i = 0; i < w.potionCapacity; ++i)
        potions.push_back({{"slot", i}, {"id", "Potion Slot"}});
    json combat = {
        {"turn", 1}, {"energy", w.player.energy}, {"block", w.player.block},
        {"cardsPlayedThisTurn", w.player.cardsPlayedThisTurn}, {"cardSelect", false},
        {"resolving", false}, {"runicDome", false}, {"frozenEye", false},
        {"damageTrackingExact", true},
        {"lastAttackUnblockedDamage", w.player.lastAttackUnblockedDamage},
        {"timesDamagedThisCombat", w.player.timesDamagedThisCombat},
        {"playedThisTurn", std::move(played)}, {"playerPowers", json::array()},
        {"hand", pileJson(w.hand)}, {"limbo", json::array()}, {"stasis", json::array()},
        {"draw", pileJson(w.drawPile.unknown)},
        {"discard", pileJson(w.discardPile.unknown)}, {"exhaust", pileJson(w.exhaustPile.unknown)},
        {"relics", json::array({json{{"id", "Burning Blood"}, {"counter", 0}, {"usedUp", false}}})},
        {"potions", std::move(potions)}, {"monsters", std::move(monsters)}};
    return {{"boundary", "combat"}, {"character", "IRONCLAD"},
        {"observationHash", std::string("parity-") + name},
        {"combatEntryHash", std::string("entry-") + name},
        {"silverRoot", {{"schemaVersion", 2}, {"decisionOrdinal", ordinal},
            {"firstDecision", ordinal == 0},
            {"character", "IRONCLAD"}, {"ascension", w.ascension}, {"act", w.act},
            {"floor", w.floorNum}, {"hp", w.player.curHp}, {"maxHp", w.player.maxHp},
            {"gold", w.player.gold}, {"potionCapacity", w.potionCapacity},
            {"burningElite", false}, {"roomClass", room}, {"combat", std::move(combat)}}}};
}

Fixture successorFixture(const Fixture &root, CardId wanted, int occurrence) {
    GameContext game(CharacterClass::IRONCLAD, root.wire.isolatedSearchSeed, 0);
    game.act = 1;
    game.floorNum = 1;
    BattleContext live;
    live.init(game, static_cast<MonsterEncounter>(root.wire.encounter));
    live.monsters.arr[0].moveHistory[0] = static_cast<MMID>(root.wire.monsters[0].moveHistory[0]);
    CombatKnowledgeState knowledge;
    knowledge.initializeFromLiveBattle(live);
    int handIndex = -1;
    for (int i = 0, seen = 0; i < live.cards.cardsInHand; ++i) {
        if (live.cards.hand[i].id != wanted) continue;
        if (seen++ == occurrence) { handIndex = i; break; }
    }
    if (handIndex < 0) throw std::runtime_error("successor card not in native hand");
    const int target = wanted == CardId::STRIKE_RED ? 0 : 0;
    sts::search::Action(sts::search::ActionType::CARD, handIndex, target).execute(live);
    auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game),
                                           root.wire.isolatedSearchSeed);
    if (!wire.valid) throw std::runtime_error("native successor conversion failed");
    const auto id = cardId(wanted);
    const auto playedUuid = uuid(wire.curCardQueueItem.card);
    return {root.name, root.move, root.room, wire,
            observation(wire, root.name, root.move, root.room, 1,
                        json::array({{{"id", id}, {"uuid", playedUuid}, {"upgraded", false}}}))};
}

Fixture successorForSemantic(const Fixture &root,
                             const silver_bridge::SemanticAction &semantic,
                             bool differentEquivalentCopy) {
    if (semantic.type != silver_bridge::SemanticActionType::CARD)
        throw std::runtime_error("semantic successor requires a card action");
    const auto wanted = static_cast<CardId>(semantic.card.id);
    GameContext game(CharacterClass::IRONCLAD, root.wire.isolatedSearchSeed, 0);
    game.act = 1;
    game.floorNum = 1;
    BattleContext live;
    live.init(game, static_cast<MonsterEncounter>(root.wire.encounter));
    live.monsters.arr[0].moveHistory[0] = static_cast<MMID>(root.wire.monsters[0].moveHistory[0]);
    CombatKnowledgeState knowledge;
    knowledge.initializeFromLiveBattle(live);
    int handIndex = -1;
    int selectedNativeUniqueId = semantic.card.uniqueId;
    const auto &combat = root.observation["silverRoot"]["combat"];
    const int handBase = static_cast<int>(combat.value("draw", json::array()).size()
        + combat.value("discard", json::array()).size()
        + combat.value("exhaust", json::array()).size());
    const int protocolHandIndex = semantic.card.uniqueId - handBase;
    if (protocolHandIndex >= 0 && protocolHandIndex < static_cast<int>(root.wire.hand.size()))
        selectedNativeUniqueId = root.wire.hand[protocolHandIndex].uniqueId;
    for (int i = 0; i < live.cards.cardsInHand; ++i) {
        const auto &candidate = live.cards.hand[i];
        if (candidate.id != wanted) continue;
        const bool selectedIdentity = candidate.uniqueId == selectedNativeUniqueId;
        if ((!differentEquivalentCopy && selectedIdentity)
            || (differentEquivalentCopy && !selectedIdentity)) {
            handIndex = i;
            break;
        }
    }
    if (handIndex < 0) throw std::runtime_error("requested semantic card copy is absent");
    const auto rawAction = semantic.target >= 0
        ? sts::search::Action(sts::search::ActionType::CARD, handIndex, semantic.target)
        : sts::search::Action(sts::search::ActionType::CARD, handIndex);
    rawAction.execute(live);
    auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game),
                                           root.wire.isolatedSearchSeed);
    if (!wire.valid) throw std::runtime_error("semantic successor conversion failed");
    Fixture successor{root.name, root.move, root.room, wire,
        observation(wire, root.name, root.move, root.room, 1,
                    json::array({{{"id", cardId(wanted)},
                                  {"uuid", uuid(wire.curCardQueueItem.card)},
                                  {"upgraded", false}}}))};
    // The retained-branch tests intentionally use the producer-shaped v4
    // boundary.  The older schema-v2 path has a synthetic queue item and
    // cannot prove that Java's public CardQueueItem was preserved.
    const auto entry = root.observation.value("combatEntryHash", "entry-v4");
    successor.observation = genericObservation(successor, entry.c_str());
    return successor;
}
Fixture fixture(MonsterEncounter encounter, const char *name, int move,
                const char *room, std::uint64_t seed) {
    GameContext game(CharacterClass::IRONCLAD, seed, 0);
    game.act = 1;
    game.floorNum = 1;
    BattleContext live;
    live.init(game, encounter);
    live.monsters.arr[0].moveHistory[0] = static_cast<MMID>(
        encounter == MonsterEncounter::CULTIST ? MonsterMoveId::CULTIST_INCANTATION :
        encounter == MonsterEncounter::JAW_WORM ? MonsterMoveId::JAW_WORM_CHOMP :
        MonsterMoveId::GREMLIN_NOB_BELLOW);
    CombatKnowledgeState knowledge;
    knowledge.initializeFromLiveBattle(live);
    auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game), seed);
    if (!wire.valid) throw std::runtime_error("native fixture conversion failed");
    return {name, move, room, wire, observation(wire, name, move, room)};
}
Fixture multiFixture() {
    GameContext game(CharacterClass::IRONCLAD, 0x1A11u, 0);
    game.act = 1;
    game.floorNum = 1;
    BattleContext live;
    live.init(game, MonsterEncounter::THREE_CULTIST);
    CombatKnowledgeState knowledge;
    knowledge.initializeFromLiveBattle(live);
    auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game), 0x1A11u);
    if (!wire.valid || wire.monsterCount != 3) throw std::runtime_error("three-cultist native fixture failed");
    // A first live observation allocates persistent UUIDs in the producer's
    // visible-pile order.  Give this native fixture the same assignment.
    normalizeFirstObservationIdentity(wire);
    auto out = observation(wire, monsterName(static_cast<MonsterId>(wire.monsters[0].id)),
                           javaMove(static_cast<MonsterMoveId>(wire.monsters[0].moveHistory[0])),
                           "MONSTER");
    auto &root = out["silverRoot"];
    root["schemaVersion"] = 4;
    root.erase("decisionOrdinal");
    root.erase("firstDecision");
    root["decisionInTurn"] = 0;
    root["playerTurn"] = wire.turn + 1;
    root["combatInstance"] = "three-cultist-entry";
    root["encounter"] = "THREE_CULTIST";
    auto &combat = root["combat"];
    combat["turn"] = wire.turn + 1;
    combat["loopCount"] = wire.loopCount;
    combat["cardsDrawn"] = wire.cardsDrawn;
    combat["energyWasted"] = wire.energyWasted;
    combat["monsterTurnIdx"] = wire.monsterTurnIdx;
    combat["lastTargetedMonster"] = wire.player.lastTargetedMonster;
    combat["monsters"] = json::array();
    for (int i = 0; i < wire.monsterCount; ++i) {
        const auto &monster = wire.monsters[i];
        const auto current = javaMove(static_cast<MonsterMoveId>(monster.moveHistory[0]));
        if (current == 0) throw std::runtime_error("three-cultist current move mapping missing");
        json history = json::array();
        const auto previous = javaMove(static_cast<MonsterMoveId>(monster.moveHistory[1]));
        if (previous != 0) history.push_back(previous);
        history.push_back(current);
        json powers = json::array();
        if (monster.uniquePower0 != 0)
            powers.push_back({{"id", "Curl Up"}, {"amount", monster.uniquePower0},
                              {"justApplied", false}});
        json monsterJson = {
            {"id", monsterName(static_cast<MonsterId>(monster.id))},
            {"idx", monster.idx}, {"occupantGeneration",monster.occupantGeneration}, {"hp", monster.curHp}, {"maxHp", monster.maxHp},
            {"block", monster.block}, {"dead", monster.curHp <= 0 || monster.isEscapingB},
            {"nextMove", current}, {"moveHistory", history},
            {"miscInfo", monster.miscInfo}, {"powers", std::move(powers)}};
        combat["monsters"].push_back(std::move(monsterJson));
    }
    return {"ThreeCultist", 3, "MONSTER", wire, std::move(out)};
}
Fixture multiHitFixture() {
    GameContext game(CharacterClass::IRONCLAD, 0xD1A3u, 0);
    game.act = 1;
    game.floorNum = 1;
    BattleContext live;
    live.init(game, MonsterEncounter::CULTIST);
    CombatKnowledgeState knowledge;
    knowledge.initializeFromLiveBattle(live);
    for (const int damage : {2, 3, 4, 5, 6, 4})
        live.player.attacked(live, 0, damage);
    auto wire = makeSilverBattleStateWire(live, knowledge, makeSilverRunContext(game), 0xD1A3u);
    if (!wire.valid || wire.player.timesDamagedThisCombat != 6
        || wire.player.lastAttackUnblockedDamage != 4)
        throw std::runtime_error("native multi-hit damage fixture failed");
    normalizeFirstObservationIdentity(wire);
    return {"CultistMultiHit", 3, "MONSTER", wire,
            observation(wire, "Cultist", 3, "MONSTER")};
}
void verifyRuntimeMoveBoundary() {
    using one_combat::advisor::live_silver::monsterMove;
    const auto expect = [](const char *id, int javaByte, MonsterMoveId native) {
        const auto actual = monsterMove(id, javaByte);
        if (!actual || *actual != native)
            throw std::runtime_error(std::string("runtime move mapping failed: ")
                + id + ":" + std::to_string(javaByte));
    };
    // These bytes are the actual constants used by the installed vanilla
    // classes and by the PR 248 producer, not values generated by this table.
    expect("Cultist", 3, MonsterMoveId::CULTIST_INCANTATION);
    expect("Cultist", 1, MonsterMoveId::CULTIST_DARK_STRIKE);
    expect("JawWorm", 1, MonsterMoveId::JAW_WORM_CHOMP);
    expect("JawWorm", 2, MonsterMoveId::JAW_WORM_BELLOW);
    expect("JawWorm", 3, MonsterMoveId::JAW_WORM_THRASH);
    expect("GremlinNob", 1, MonsterMoveId::GREMLIN_NOB_RUSH);
    expect("GremlinNob", 2, MonsterMoveId::GREMLIN_NOB_SKULL_BASH);
    expect("GremlinNob", 3, MonsterMoveId::GREMLIN_NOB_BELLOW);

    // Literal byte constants from desktop-1.0.jar (verified with javap -p
    // -constants).  This table is intentionally independent of the
    // production mapping implementation; reverse-generating bytes from
    // MonsterMoveId would only test that the two sides agree with themselves.
    expect("AcidSlime_L", 1, MonsterMoveId::ACID_SLIME_L_CORROSIVE_SPIT);
    expect("AcidSlime_L", 2, MonsterMoveId::ACID_SLIME_L_TACKLE);
    expect("AcidSlime_L", 3, MonsterMoveId::ACID_SLIME_L_SPLIT);
    expect("AcidSlime_L", 4, MonsterMoveId::ACID_SLIME_L_LICK);
    expect("AcidSlime_M", 1, MonsterMoveId::ACID_SLIME_M_CORROSIVE_SPIT);
    expect("AcidSlime_M", 2, MonsterMoveId::ACID_SLIME_M_TACKLE);
    expect("AcidSlime_M", 4, MonsterMoveId::ACID_SLIME_M_LICK);
    expect("AcidSlime_S", 1, MonsterMoveId::ACID_SLIME_S_TACKLE);
    expect("AcidSlime_S", 2, MonsterMoveId::ACID_SLIME_S_LICK);
    expect("FungiBeast", 1, MonsterMoveId::FUNGI_BEAST_BITE);
    expect("FungiBeast", 2, MonsterMoveId::FUNGI_BEAST_GROW);
    expect("GremlinFat", 2, MonsterMoveId::FAT_GREMLIN_SMASH);
    expect("GremlinThief", 1, MonsterMoveId::SNEAKY_GREMLIN_PUNCTURE);
    expect("GremlinTsundere", 1, MonsterMoveId::SHIELD_GREMLIN_PROTECT);
    expect("GremlinTsundere", 2, MonsterMoveId::SHIELD_GREMLIN_SHIELD_BASH);
    expect("GremlinWarrior", 1, MonsterMoveId::MAD_GREMLIN_SCRATCH);
    expect("GremlinWizard", 1, MonsterMoveId::GREMLIN_WIZARD_ULTIMATE_BLAST);
    expect("GremlinWizard", 2, MonsterMoveId::GREMLIN_WIZARD_CHARGING);
    expect("Hexaghost", 1, MonsterMoveId::HEXAGHOST_DIVIDER);
    expect("Hexaghost", 2, MonsterMoveId::HEXAGHOST_TACKLE);
    expect("Hexaghost", 3, MonsterMoveId::HEXAGHOST_INFLAME);
    expect("Hexaghost", 4, MonsterMoveId::HEXAGHOST_SEAR);
    expect("Hexaghost", 5, MonsterMoveId::HEXAGHOST_ACTIVATE);
    expect("Hexaghost", 6, MonsterMoveId::HEXAGHOST_INFERNO);
    expect("Lagavulin", 1, MonsterMoveId::LAGAVULIN_SIPHON_SOUL);
    expect("Lagavulin", 3, MonsterMoveId::LAGAVULIN_ATTACK);
    expect("Lagavulin", 4, MonsterMoveId::LAGAVULIN_SLEEP);
    expect("Lagavulin", 5, MonsterMoveId::LAGAVULIN_SLEEP);
    expect("Lagavulin", 6, MonsterMoveId::LAGAVULIN_SLEEP);
    expect("Looter", 1, MonsterMoveId::LOOTER_MUG);
    expect("Looter", 2, MonsterMoveId::LOOTER_SMOKE_BOMB);
    expect("Looter", 3, MonsterMoveId::LOOTER_ESCAPE);
    expect("Looter", 4, MonsterMoveId::LOOTER_LUNGE);
    expect("FuzzyLouseDefensive", 3, MonsterMoveId::GREEN_LOUSE_BITE);
    expect("FuzzyLouseDefensive", 4, MonsterMoveId::GREEN_LOUSE_SPIT_WEB);
    expect("FuzzyLouseNormal", 3, MonsterMoveId::RED_LOUSE_BITE);
    expect("FuzzyLouseNormal", 4, MonsterMoveId::RED_LOUSE_GROW);
    expect("Sentry", 3, MonsterMoveId::SENTRY_BOLT);
    expect("Sentry", 4, MonsterMoveId::SENTRY_BEAM);
    expect("SlaverBlue", 1, MonsterMoveId::BLUE_SLAVER_STAB);
    expect("SlaverBlue", 4, MonsterMoveId::BLUE_SLAVER_RAKE);
    expect("SlaverRed", 1, MonsterMoveId::RED_SLAVER_STAB);
    expect("SlaverRed", 2, MonsterMoveId::RED_SLAVER_ENTANGLE);
    expect("SlaverRed", 3, MonsterMoveId::RED_SLAVER_SCRAPE);
    expect("SlimeBoss", 1, MonsterMoveId::SLIME_BOSS_SLAM);
    expect("SlimeBoss", 2, MonsterMoveId::SLIME_BOSS_PREPARING);
    expect("SlimeBoss", 3, MonsterMoveId::SLIME_BOSS_SPLIT);
    expect("SlimeBoss", 4, MonsterMoveId::SLIME_BOSS_GOOP_SPRAY);
    expect("SpikeSlime_L", 1, MonsterMoveId::SPIKE_SLIME_L_FLAME_TACKLE);
    expect("SpikeSlime_L", 3, MonsterMoveId::SPIKE_SLIME_L_SPLIT);
    expect("SpikeSlime_L", 4, MonsterMoveId::SPIKE_SLIME_L_LICK);
    expect("SpikeSlime_M", 1, MonsterMoveId::SPIKE_SLIME_M_FLAME_TACKLE);
    expect("SpikeSlime_M", 4, MonsterMoveId::SPIKE_SLIME_M_LICK);
    expect("SpikeSlime_S", 1, MonsterMoveId::SPIKE_SLIME_S_TACKLE);
    expect("TheGuardian", 1, MonsterMoveId::THE_GUARDIAN_DEFENSIVE_MODE);
    expect("TheGuardian", 2, MonsterMoveId::THE_GUARDIAN_FIERCE_BASH);
    expect("TheGuardian", 3, MonsterMoveId::THE_GUARDIAN_ROLL_ATTACK);
    expect("TheGuardian", 4, MonsterMoveId::THE_GUARDIAN_TWIN_SLAM);
    expect("TheGuardian", 5, MonsterMoveId::THE_GUARDIAN_WHIRLWIND);
    expect("TheGuardian", 6, MonsterMoveId::THE_GUARDIAN_CHARGING_UP);
    expect("TheGuardian", 7, MonsterMoveId::THE_GUARDIAN_VENT_STEAM);
    expect("AwakenedOne", 1, MonsterMoveId::AWAKENED_ONE_SLASH);
    expect("AwakenedOne", 2, MonsterMoveId::AWAKENED_ONE_SOUL_STRIKE);
    expect("AwakenedOne", 3, MonsterMoveId::AWAKENED_ONE_REBIRTH);
    expect("AwakenedOne", 5, MonsterMoveId::AWAKENED_ONE_DARK_ECHO);
    expect("AwakenedOne", 6, MonsterMoveId::AWAKENED_ONE_SLUDGE);
    expect("AwakenedOne", 8, MonsterMoveId::AWAKENED_ONE_TACKLE);
    expect("Darkling", 1, MonsterMoveId::DARKLING_CHOMP);
    expect("Darkling", 2, MonsterMoveId::DARKLING_HARDEN);
    expect("Darkling", 3, MonsterMoveId::DARKLING_NIP);
    expect("Darkling", 4, MonsterMoveId::DARKLING_REGROW);
    expect("Darkling", 5, MonsterMoveId::DARKLING_REINCARNATE);
    expect("Deca", 0, MonsterMoveId::DECA_BEAM);
    expect("Deca", 2, MonsterMoveId::DECA_SQUARE_OF_PROTECTION);
    expect("Donu", 0, MonsterMoveId::DONU_BEAM);
    expect("Donu", 2, MonsterMoveId::DONU_CIRCLE_OF_POWER);
    expect("Exploder", 1, MonsterMoveId::EXPLODER_SLAM);
    expect("Exploder", 2, MonsterMoveId::EXPLODER_EXPLODE);
    expect("GiantHead", 1, MonsterMoveId::GIANT_HEAD_GLARE);
    expect("GiantHead", 2, MonsterMoveId::GIANT_HEAD_IT_IS_TIME);
    expect("GiantHead", 3, MonsterMoveId::GIANT_HEAD_COUNT);
    expect("GremlinLeader", 2, MonsterMoveId::GREMLIN_LEADER_RALLY);
    expect("GremlinLeader", 3, MonsterMoveId::GREMLIN_LEADER_ENCOURAGE);
    expect("GremlinLeader", 4, MonsterMoveId::GREMLIN_LEADER_STAB);
    expect("Mugger", 1, MonsterMoveId::MUGGER_MUG);
    expect("Mugger", 2, MonsterMoveId::MUGGER_SMOKE_BOMB);
    expect("Mugger", 3, MonsterMoveId::MUGGER_ESCAPE);
    expect("Mugger", 4, MonsterMoveId::MUGGER_LUNGE);
    expect("Nemesis", 2, MonsterMoveId::NEMESIS_ATTACK);
    expect("Nemesis", 3, MonsterMoveId::NEMESIS_SCYTHE);
    expect("Nemesis", 4, MonsterMoveId::NEMESIS_DEBUFF);
    expect("Orb Walker", 1, MonsterMoveId::ORB_WALKER_LASER);
    expect("Orb Walker", 2, MonsterMoveId::ORB_WALKER_CLAW);
    expect("Reptomancer", 1, MonsterMoveId::REPTOMANCER_SNAKE_STRIKE);
    expect("Reptomancer", 2, MonsterMoveId::REPTOMANCER_SUMMON);
    expect("Reptomancer", 3, MonsterMoveId::REPTOMANCER_BIG_BITE);
    expect("Repulsor", 1, MonsterMoveId::REPULSOR_REPULSE);
    expect("Repulsor", 2, MonsterMoveId::REPULSOR_BASH);
    expect("Spiker", 1, MonsterMoveId::SPIKER_CUT);
    expect("Spiker", 2, MonsterMoveId::SPIKER_SPIKE);
    expect("Serpent", 1, MonsterMoveId::SPIRE_GROWTH_QUICK_TACKLE);
    expect("Serpent", 2, MonsterMoveId::SPIRE_GROWTH_CONSTRICT);
    expect("Serpent", 3, MonsterMoveId::SPIRE_GROWTH_SMASH);
    expect("TimeEater", 2, MonsterMoveId::TIME_EATER_REVERBERATE);
    expect("TimeEater", 3, MonsterMoveId::TIME_EATER_RIPPLE);
    expect("TimeEater", 4, MonsterMoveId::TIME_EATER_HEAD_SLAM);
    expect("TimeEater", 5, MonsterMoveId::TIME_EATER_HASTE);
    expect("Transient", 1, MonsterMoveId::TRANSIENT_ATTACK);
    expect("WrithingMass", 0, MonsterMoveId::WRITHING_MASS_STRONG_STRIKE);
    expect("WrithingMass", 1, MonsterMoveId::WRITHING_MASS_MULTI_STRIKE);
    expect("WrithingMass", 2, MonsterMoveId::WRITHING_MASS_FLAIL);
    expect("WrithingMass", 3, MonsterMoveId::WRITHING_MASS_WITHER);
    expect("WrithingMass", 4, MonsterMoveId::WRITHING_MASS_IMPLANT);
    expect("BookOfStabbing", 1, MonsterMoveId::BOOK_OF_STABBING_MULTI_STAB);
    expect("BookOfStabbing", 2, MonsterMoveId::BOOK_OF_STABBING_SINGLE_STAB);
    expect("BronzeAutomaton", 1, MonsterMoveId::BRONZE_AUTOMATON_FLAIL);
    expect("BronzeAutomaton", 2, MonsterMoveId::BRONZE_AUTOMATON_HYPER_BEAM);
    expect("BronzeAutomaton", 3, MonsterMoveId::BRONZE_AUTOMATON_STUNNED);
    expect("BronzeAutomaton", 4, MonsterMoveId::BRONZE_AUTOMATON_SPAWN_ORBS);
    expect("BronzeAutomaton", 5, MonsterMoveId::BRONZE_AUTOMATON_BOOST);
    expect("BronzeOrb", 1, MonsterMoveId::BRONZE_ORB_BEAM);
    expect("BronzeOrb", 2, MonsterMoveId::BRONZE_ORB_SUPPORT_BEAM);
    expect("BronzeOrb", 3, MonsterMoveId::BRONZE_ORB_STASIS);
    expect("Byrd", 1, MonsterMoveId::BYRD_PECK);
    expect("Byrd", 2, MonsterMoveId::BYRD_FLY);
    expect("Byrd", 3, MonsterMoveId::BYRD_SWOOP);
    expect("Byrd", 4, MonsterMoveId::BYRD_STUNNED);
    expect("Byrd", 5, MonsterMoveId::BYRD_HEADBUTT);
    expect("Byrd", 6, MonsterMoveId::BYRD_CAW);
    expect("Centurion", 1, MonsterMoveId::CENTURION_SLASH);
    expect("Centurion", 2, MonsterMoveId::CENTURION_DEFEND);
    expect("Centurion", 3, MonsterMoveId::CENTURION_FURY);
    expect("Chosen", 1, MonsterMoveId::CHOSEN_ZAP);
    expect("Chosen", 2, MonsterMoveId::CHOSEN_DRAIN);
    expect("Chosen", 3, MonsterMoveId::CHOSEN_DEBILITATE);
    expect("Chosen", 4, MonsterMoveId::CHOSEN_HEX);
    expect("Chosen", 5, MonsterMoveId::CHOSEN_POKE);
    expect("CorruptHeart", 1, MonsterMoveId::CORRUPT_HEART_BLOOD_SHOTS);
    expect("CorruptHeart", 2, MonsterMoveId::CORRUPT_HEART_ECHO);
    expect("CorruptHeart", 3, MonsterMoveId::CORRUPT_HEART_DEBILITATE);
    expect("CorruptHeart", 4, MonsterMoveId::CORRUPT_HEART_BUFF);
    expect("Dagger", 1, MonsterMoveId::DAGGER_STAB);
    expect("Dagger", 2, MonsterMoveId::DAGGER_EXPLODE);
    expect("Healer", 1, MonsterMoveId::MYSTIC_ATTACK_DEBUFF);
    expect("Healer", 2, MonsterMoveId::MYSTIC_HEAL);
    expect("Healer", 3, MonsterMoveId::MYSTIC_BUFF);
    expect("Mystic", 1, MonsterMoveId::MYSTIC_ATTACK_DEBUFF);
    expect("Mystic", 2, MonsterMoveId::MYSTIC_HEAL);
    expect("Mystic", 3, MonsterMoveId::MYSTIC_BUFF);
    expect("SlaverBoss", 2, MonsterMoveId::TASKMASTER_SCOURING_WHIP);
    expect("Shelled Parasite", 1, MonsterMoveId::SHELLED_PARASITE_FELL);
    expect("Shelled Parasite", 2, MonsterMoveId::SHELLED_PARASITE_DOUBLE_STRIKE);
    expect("Shelled Parasite", 3, MonsterMoveId::SHELLED_PARASITE_SUCK);
    expect("Shelled Parasite", 4, MonsterMoveId::SHELLED_PARASITE_STUNNED);
    expect("SnakePlant", 1, MonsterMoveId::SNAKE_PLANT_CHOMP);
    expect("SnakePlant", 2, MonsterMoveId::SNAKE_PLANT_ENFEEBLING_SPORES);
    expect("Snecko", 1, MonsterMoveId::SNECKO_PERPLEXING_GLARE);
    expect("Snecko", 2, MonsterMoveId::SNECKO_BITE);
    expect("Snecko", 3, MonsterMoveId::SNECKO_TAIL_WHIP);
    expect("SphericGuardian", 1, MonsterMoveId::SPHERIC_GUARDIAN_SLAM);
    expect("SphericGuardian", 2, MonsterMoveId::SPHERIC_GUARDIAN_ACTIVATE);
    expect("SphericGuardian", 3, MonsterMoveId::SPHERIC_GUARDIAN_HARDEN);
    expect("SphericGuardian", 4, MonsterMoveId::SPHERIC_GUARDIAN_ATTACK_DEBUFF);
    expect("SpireShield", 1, MonsterMoveId::SPIRE_SHIELD_BASH);
    expect("SpireShield", 2, MonsterMoveId::SPIRE_SHIELD_FORTIFY);
    expect("SpireShield", 3, MonsterMoveId::SPIRE_SHIELD_SMASH);
    expect("SpireSpear", 1, MonsterMoveId::SPIRE_SPEAR_BURN_STRIKE);
    expect("SpireSpear", 2, MonsterMoveId::SPIRE_SPEAR_PIERCER);
    expect("SpireSpear", 3, MonsterMoveId::SPIRE_SPEAR_SKEWER);
    expect("Champ", 1, MonsterMoveId::THE_CHAMP_HEAVY_SLASH);
    expect("Champ", 2, MonsterMoveId::THE_CHAMP_DEFENSIVE_STANCE);
    expect("Champ", 3, MonsterMoveId::THE_CHAMP_EXECUTE);
    expect("Champ", 4, MonsterMoveId::THE_CHAMP_FACE_SLAP);
    expect("Champ", 5, MonsterMoveId::THE_CHAMP_GLOAT);
    expect("Champ", 6, MonsterMoveId::THE_CHAMP_TAUNT);
    expect("Champ", 7, MonsterMoveId::THE_CHAMP_ANGER);
    expect("TheCollector", 1, MonsterMoveId::THE_COLLECTOR_SPAWN);
    expect("TheCollector", 2, MonsterMoveId::THE_COLLECTOR_FIREBALL);
    expect("TheCollector", 3, MonsterMoveId::THE_COLLECTOR_BUFF);
    expect("TheCollector", 4, MonsterMoveId::THE_COLLECTOR_MEGA_DEBUFF);
    expect("TheCollector", 5, MonsterMoveId::THE_COLLECTOR_SPAWN);
    expect("Maw", 2, MonsterMoveId::THE_MAW_ROAR);
    expect("Maw", 3, MonsterMoveId::THE_MAW_SLAM);
    expect("Maw", 4, MonsterMoveId::THE_MAW_DROOL);
    expect("Maw", 5, MonsterMoveId::THE_MAW_NOM);
    expect("TorchHead", 1, MonsterMoveId::TORCH_HEAD_TACKLE);
    expect("BanditLeader", 1, MonsterMoveId::ROMEO_CROSS_SLASH);
    expect("BanditLeader", 2, MonsterMoveId::ROMEO_MOCK);
    expect("BanditLeader", 3, MonsterMoveId::ROMEO_AGONIZING_SLASH);
    expect("BanditBear", 1, MonsterMoveId::BEAR_MAUL);
    expect("BanditBear", 2, MonsterMoveId::BEAR_BEAR_HUG);
    expect("BanditBear", 3, MonsterMoveId::BEAR_LUNGE);
    expect("Pointy", 1, MonsterMoveId::POINTY_ATTACK);
    if (monsterMove("JawWorm", 4) || monsterMove("Hexaghost", 7)
        || monsterMove("BookOfStabbing", 3) || monsterMove("Donu", 1))
        throw std::runtime_error("invalid or unqualified monster move was accepted");
}

void verifyEncounterManifestAndNativeSweep() {
    const auto &manifest = one_combat::advisor::live_silver::encounterSupportManifest();
    const auto &exclusions = one_combat::advisor::live_silver::encounterExclusionManifest();
    if (exclusions.size() != 1 || std::string(exclusions[0].encounterName) != "FOUR_BYRDS"
        || std::string(exclusions[0].reason).empty())
        throw std::runtime_error("non-native encounter exclusion manifest is incomplete");
    const auto expectedCount = sizeof(monsterEncounterEnumNames)
        / sizeof(monsterEncounterEnumNames[0]);
    if (manifest.size() != expectedCount)
        throw std::runtime_error("encounter manifest does not cover every native enum value");
    std::set<int> seen;
    int supported = 0, excluded = 0;
    SilverSearchConfig sweepConfig;
    sweepConfig.simulationsPerDecision = 1;
    sweepConfig.adaptiveEnabled = false;
    sweepConfig.exactVisitLockEnabled = false;
    sweepConfig.rhoRacingEnabled = false;
    for (const auto &entry : manifest) {
        const int value = static_cast<int>(entry.encounter);
        if (!seen.insert(value).second || value < 0 || value >= static_cast<int>(expectedCount))
            throw std::runtime_error("encounter manifest has duplicate or invalid value");
        if (std::string(entry.enumName) != monsterEncounterEnumNames[value]
            || !entry.reason || std::string(entry.reason).empty())
            throw std::runtime_error("encounter manifest entry is not self-describing");
        if (!entry.supported) {
            ++excluded;
            continue;
        }
        ++supported;
        if (entry.encounter == MonsterEncounter::INVALID)
            throw std::runtime_error("INVALID cannot be marked live-supported");

        // This is a native state-construction sweep, not a policy benchmark:
        // every declared live encounter must at least construct its physical
        // monster slots and cross the ordinary Silver conversion boundary.
        GameContext game(CharacterClass::IRONCLAD, 0x51L + value, 0);
        game.act = value <= static_cast<int>(MonsterEncounter::HEXAGHOST) ? 1
            : value <= static_cast<int>(MonsterEncounter::CHAMP) ? 2
            : value <= static_cast<int>(MonsterEncounter::DONU_AND_DECA) ? 3
            : 4;
        game.floorNum = 1;
        BattleContext battle;
        battle.init(game, entry.encounter);
        if (battle.monsters.monsterCount <= 0 || battle.monsters.monsterCount > 5)
            throw std::runtime_error("native encounter did not construct bounded monster slots: "
                + std::string(entry.enumName));
        for (int i = 0; i < battle.monsters.monsterCount; ++i) {
            const auto &monster = battle.monsters.arr[i];
            if (monster.idx != -1 && monster.idx != i)
                throw std::runtime_error("native encounter changed initial slot identity: "
                    + std::string(entry.enumName));
        }
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(battle);
        const auto wire = makeSilverBattleStateWire(
            battle, knowledge, makeSilverRunContext(game), 0x510000ULL + value);
        if (!wire.valid || wire.encounter != value
            || wire.outcome != static_cast<int>(Outcome::UNDECIDED)
            || wire.inputState != static_cast<int>(InputState::PLAYER_NORMAL))
            throw std::runtime_error("native encounter failed Silver wire conversion: "
                + std::string(entry.enumName));
        auto normalized = wire;
        normalizeFirstObservationIdentity(normalized);
        // The simulator's JAW_WORM_HORDE fixture can retain a stale previous
        // move byte in the fresh reserved array.  A Java first observation has
        // no previous move at this boundary, so model the public state as an
        // absent history entry rather than inventing an impossible Jaw Worm
        // byte.
        if (entry.encounter == MonsterEncounter::JAW_WORM_HORDE) {
            for (int i = 0; i < normalized.monsterCount; ++i)
                if (normalized.monsters[i].idx >= 0)
                    normalized.monsters[i].moveHistory[1] = static_cast<std::int16_t>(MonsterMoveId::INVALID);
        }
        const auto rendered = nativeObservation(normalized, "MONSTER", entry.enumName);
        one_combat::advisor::SilverImportContext context;
        context.session = "native-sweep";
        const auto imported = one_combat::advisor::importSilverRoot(rendered, context);
        if (!imported.ok) {
            throw std::runtime_error("native encounter observation was not importable: "
                + std::string(entry.enumName) + " reason=" + imported.reason
                + " nativeCount=" + std::to_string(normalized.monsterCount)
                + " renderedCount=" + std::to_string(rendered["silverRoot"]["combat"]["monsters"].size())
                + " slots=" + rendered["silverRoot"]["combat"]["monsters"].dump());
        }
        assertAbsentLimboAndStasisLayout(imported.wire, entry.enumName);
        auto canonical = normalized;
        canonical.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
        if (!convertedStatesEqualForSearch(canonical, imported.wire)) {
            throw std::runtime_error("native encounter observation lost search state: "
                + std::string(entry.enumName) + " canonical="
                + battleStateWireEnvelope(canonical).dump()
                + " imported=" + battleStateWireEnvelope(imported.wire).dump());
        }
        const auto decision = runSilverDecision(imported.wire, sweepConfig);
        if (!decision.accepted)
            throw std::runtime_error("native encounter could not reach a Silver decision: "
                + std::string(entry.enumName));
    }
    if (static_cast<int>(seen.size()) != static_cast<int>(expectedCount)
        || supported + excluded != static_cast<int>(expectedCount)
        || excluded != 1)
        throw std::runtime_error("encounter manifest counts are inconsistent");
    std::cout << "live Silver encounter manifest/native sweep passed: supported="
              << supported << " excluded=" << excluded << '\n';
}
// Java has no miscBits: a thief's stolen gold (Looter/Mugger stolenGold, native
// miscInfo) must set the native stolen-gold check bit on import
// (STS_IMPORTER_THIEF_GOLD_FIX, default on; =0 restores the legacy importer).
void verifyThiefStolenGoldFlag() {
    GameContext game(CharacterClass::IRONCLAD, 0x51L + static_cast<int>(MonsterEncounter::TWO_THIEVES), 0);
    game.act = 2;
    game.floorNum = 1;
    BattleContext battle;
    battle.init(game, MonsterEncounter::TWO_THIEVES);
    CombatKnowledgeState knowledge;
    knowledge.initializeFromLiveBattle(battle);
    auto wire = makeSilverBattleStateWire(battle, knowledge, makeSilverRunContext(game), 0x51A000ULL);
    if (!wire.valid) throw std::runtime_error("thief fixture conversion failed");
    normalizeFirstObservationIdentity(wire);
    int mugger = -1;
    for (int i = 0; i < wire.monsterCount; ++i)
        if (static_cast<MonsterId>(wire.monsters[i].id) == MonsterId::MUGGER) mugger = i;
    if (mugger < 0 || wire.miscBits != 0) throw std::runtime_error("thief fixture has no fresh Mugger");
    for (const int stolen : {0, 15}) {
        auto stateWire = wire;
        stateWire.monsters[mugger].miscInfo = stolen;
        auto rendered = nativeObservation(stateWire, "MONSTER", "thief-stolen-gold");
        rendered["silverRoot"]["combat"].erase("miscBits");
        for (const char *flag : {"1", "0"}) {
            setenv("STS_IMPORTER_THIEF_GOLD_FIX", flag, 1);
            one_combat::advisor::SilverImportContext context;
            context.session = "thief-stolen-gold";
            const auto imported = one_combat::advisor::importSilverRoot(rendered, context);
            if (!imported.ok) throw std::runtime_error("thief import failed: " + imported.reason);
            auto expected = stateWire;
            expected.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
            if (stolen > 0 && std::string(flag) == "1") expected.miscBits |= 1U;
            if (!convertedStatesEqualForSearch(expected, imported.wire))
                throw std::runtime_error("thief stolen-gold flag parity failed, stolen="
                    + std::to_string(stolen) + " flag=" + flag + " miscBits="
                    + std::to_string(imported.wire.miscBits));
        }
    }
    unsetenv("STS_IMPORTER_THIEF_GOLD_FIX");
    std::cout << "live Silver thief stolen-gold flag passed\n";
}
json genericObservation(const Fixture &fixture, const char *instance) {
    auto out = fixture.observation;
    out["sequence"] = 1;
    auto &root = out["silverRoot"];
    root["schemaVersion"] = 4;
    root.erase("decisionOrdinal");
    root.erase("firstDecision");
    root["decisionInTurn"] = fixture.wire.player.cardsPlayedThisTurn;
    root["playerTurn"] = fixture.wire.turn + 1;
    root["combatInstance"] = instance;
    root["encounter"] = std::string(fixture.name).rfind("Cultist", 0) == 0 ? "CULTIST"
        : (std::string(fixture.name) == "JawWorm" ? "JAW_WORM" : "GREMLIN_NOB");
    root["combat"]["turn"] = fixture.wire.turn + 1;
    root["combat"]["loopCount"] = fixture.wire.loopCount;
    root["combat"]["cardsDrawn"] = fixture.wire.cardsDrawn;
    root["combat"]["energyWasted"] = fixture.wire.energyWasted;
    root["combat"]["monsterTurnIdx"] = fixture.wire.monsterTurnIdx;
    root["combat"]["lastTargetedMonster"] = fixture.wire.player.lastTargetedMonster;
    setProducerV4CardObservation(out, fixture.wire);
    return out;
}
json producerQueueJson(const CardQueueItemWire &queue) {
    json out = { {"card", nullptr},
        {"target", queue.target}, {"energyOnUse", queue.energyOnUse},
        {"isEndTurn", queue.isEndTurn}, {"triggerOnUse", queue.triggerOnUse},
        {"ignoreEnergyTotal", queue.ignoreEnergyTotal},
        {"freeToPlay", queue.freeToPlay}, {"randomTarget", queue.randomTarget},
        {"autoplay", queue.autoplay}, {"regretCardCount", queue.regretCardCount},
        {"purgeOnUse", queue.purgeOnUse}, {"exhaustOnUse", queue.exhaustOnUse} };
    if (queue.card.id != static_cast<std::int16_t>(CardId::INVALID))
        out["card"] = cardJson(queue.card);
    return out;
}
json producerCleanupJson(const json &queue) {
    return json{{"kind","USE_CARD"},{"uuid",queue.at("card").at("uuid")},
        {"actionClass","com.megacrit.cardcrawl.actions.utility.UseCardAction"},
        {"unstarted",true},{"returnToHand",false},{"reboundCard",false},{"triggerOnUse",true},
        {"exhaustOnUse",queue.at("exhaustOnUse")},{"purgeOnUse",queue.at("purgeOnUse")},{"autoplay",queue.at("autoplay")}};
}
void setProducerV4CardObservation(json &observationJson, const BattleStateWire &wire) {
    auto &root = observationJson["silverRoot"];
    auto &combat = root["combat"];
    root["decisionInTurn"] = wire.player.cardsPlayedThisTurn;
    combat["cardsPlayedThisTurn"] = wire.player.cardsPlayedThisTurn;
    combat["attacksPlayedThisTurn"] = wire.player.attacksPlayedThisTurn;
    combat["skillsPlayedThisTurn"] = wire.player.skillsPlayedThisTurn;
    combat["lastTargetedMonster"] = wire.player.lastTargetedMonster;
    combat["curCardQueueItem"] = producerQueueJson(wire.curCardQueueItem);
    if (wire.curCardQueueItem.card.id == static_cast<std::int16_t>(CardId::INVALID)) {
        combat["lastCard"] = nullptr;
        return;
    }
    json played = cardJson(wire.curCardQueueItem.card);
    combat["playedThisTurn"] = json::array({played});
    combat["lastCard"] = played;
    combat["lastCard"]["target"] = wire.curCardQueueItem.target;
    combat["lastCard"]["energyOnUse"] = wire.curCardQueueItem.energyOnUse;
}
bool sameSummaries(const std::vector<SilverRootActionSummary> &a,
                   const std::vector<SilverRootActionSummary> &b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (semanticActionFingerprint(a[i].action) != semanticActionFingerprint(b[i].action)
            || a[i].edgeVisits != b[i].edgeVisits
            || a[i].selectionQValid != b[i].selectionQValid
            || (a[i].selectionQValid && std::abs(a[i].selectionQ - b[i].selectionQ) > 1e-12))
            return false;
    }
    return true;
}
int cardActionCount(const std::vector<silver_bridge::SemanticAction> &actions, CardId id) {
    return static_cast<int>(std::count_if(actions.begin(), actions.end(), [id](const auto &action) {
        return action.type == silver_bridge::SemanticActionType::CARD
            && action.card.id == static_cast<std::int16_t>(id);
    }));
}

}  // namespace live_silver_importer_test

void verifyGuardianProducerThresholds() {
    // Values are shaped by the verified Java fields, not copied from wire miscInfo.
    for (int ascension : {0, 9, 19, 20}) for (int phase = 0; phase < 3; ++phase) {
        // Keep the existing starter-card fixture and vary only Guardian's
        // ascension rules; native curse costs are not Java card projections.
        GameContext game(CharacterClass::IRONCLAD, 0, 0);
        game.ascension = ascension;
        game.floorNum = 16;
        BattleContext battle;
        battle.init(game, MonsterEncounter::THE_GUARDIAN);
        auto &guardian = battle.monsters.arr[0];
        const bool javaOpen = phase != 1;
        const int initialThreshold = ascension >= 19 ? 40 : ascension >= 9 ? 35 : 30;
        const int javaThreshold = initialThreshold + (phase == 0 ? 0 : 10);
        guardian.miscInfo = initialThreshold + (phase == 2 ? 10 : 0);
        if (phase == 0) guardian.setStatus<MonsterStatus::MODE_SHIFT>(12);
        else if (phase == 1) {
            guardian.removeStatus<MonsterStatus::MODE_SHIFT>();
            guardian.buff<MonsterStatus::SHARP_HIDE>(ascension >= 19 ? 4 : 3);
            guardian.setMove(MonsterMoveId::THE_GUARDIAN_ROLL_ATTACK);
        } else {
            guardian.setStatus<MonsterStatus::MODE_SHIFT>(initialThreshold + 10);
            guardian.setMove(MonsterMoveId::THE_GUARDIAN_WHIRLWIND);
        }
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(battle);
        auto expected = makeSilverBattleStateWire(battle, knowledge, makeSilverRunContext(game), 1);
        normalizeFirstObservationIdentity(expected);
        auto observation = nativeObservation(expected, "MONSTER", "THE_GUARDIAN");
        observation["silverRoot"]["combat"]["monsters"][0]["miscInfo"] =
            javaThreshold - (javaOpen ? 0 : 10);
        one_combat::advisor::SilverImportContext context;
        context.session = "guardian-producer";
        const auto imported = one_combat::advisor::importSilverRoot(observation, context);
        if (!imported.ok) throw std::runtime_error("Guardian producer import: A"
            + std::to_string(ascension) + " phase=" + std::to_string(phase) + ": " + imported.reason);
        expected.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
        if (!convertedStatesEqualForSearch(expected, imported.wire))
            throw std::runtime_error("Guardian producer threshold lost phase parity");
    }
}

// Runic Dome Act 4 (STS_IMPORTER_RUNIC_DOME_ACT4): bound history rows for the
// Corrupt Heart / Spire Shield and Spear cycles. `known` is the proven next move
// (0 = one hidden random roll).
json act4DomeRow(const json &monster,int slot,const std::string &id,int turn,const std::vector<int> &moves,int known,int firstHp,int firstMaxHp,int alive) {
    const int completed=turn-1;
    json executed=json::array();
    for(std::size_t i=moves.size()>2?moves.size()-2:0;i<moves.size();++i)executed.push_back(moves[i]);
    return {{"schemaVersion",4},{"historySchemaVersion",3},{"epoch",1},{"generation",2*completed+1},{"complete",true},
        {"monsterId",id},{"slot",slot},{"completedTurns",completed},{"executedMoves",executed},{"pendingMoveRolls",known?0:1},
        {"rollHp",monster["hp"]},{"rollMaxHp",monster["maxHp"]},{"publicMisc",0},{"firstHp",firstHp},{"firstMaxHp",firstMaxHp},
        {"firstAlive",true},{"aliveCount",alive},{"pendingAttackPredicates",json::array()},{"playerConstricted",false},
        {"occupantGeneration",1},{"birthGlobalTurn",0},{"birthKind","initial"},{"birthParentSlot",-1},{"birthParentGeneration",0},
        {"lastExecutionGlobalTurn",completed==0?-1:completed},{"rollGlobalTurn",completed},{"totalRolls",completed+1},{"knownTransitions",0},
        {"knownNextMove",known?json{{"kind","act4_public_cycle"},{"move",known}}:json(nullptr)},{"knownRollPredecessor",nullptr}};
}
void makeAct4Dome(json &observation,int turn,const json &rows) {
    auto &root=observation["silverRoot"];auto &combat=root["combat"];
    root["playerTurn"]=turn;combat["turn"]=turn;combat["runicDome"]=true;
    combat["relics"].push_back({{"id","Runic Dome"},{"counter",0},{"usedUp",false}});
    for(auto &monster:combat["monsters"])
        for(const char *hidden:{"nextMove","moveHistory","previousMove","intent","intentDamage","uniquePower0","uniquePower1"})monster.erase(hidden);
    combat["runicDomeKnowledge"]={{"schemaVersion",3},{"epoch",1},{"complete",true},{"monsters",rows}};
}
void verifyRunicDomeAct4Heart() {
    GameContext game(CharacterClass::IRONCLAD, 0, 0);
    game.ascension = 20; game.act = 4; game.floorNum = 55;
    BattleContext battle;
    battle.init(game, MonsterEncounter::THE_HEART);
    CombatKnowledgeState knowledge;
    knowledge.initializeFromLiveBattle(battle);
    auto expected = makeSilverBattleStateWire(battle, knowledge, makeSilverRunContext(game), 1);
    normalizeFirstObservationIdentity(expected);
    const auto base = nativeObservation(expected, "MONSTER", "THE_HEART");
    const auto plain = one_combat::advisor::importSilverRoot(base);
    if (!plain.ok) throw std::runtime_error("Act 4 Heart fixture import: " + plain.reason);
    const auto heart = [&](int turn, const std::vector<int> &moves, int known) {
        auto obs = base;
        const auto &m = obs["silverRoot"]["combat"]["monsters"][0];
        makeAct4Dome(obs, turn, json::array({act4DomeRow(m, 0, "CorruptHeart", turn, moves, known, m["hp"], m["maxHp"], 1)}));
        return obs;
    };
    // Debilitate opener; random Blood Shots/Echo; the other one; Buff; random again.
    struct Case { int turn; std::vector<int> moves; int known; MonsterMoveId last; };
    for (const Case &c : {Case{1, {}, 3, MonsterMoveId::INVALID}, Case{2, {3}, 0, MonsterMoveId::CORRUPT_HEART_DEBILITATE},
            Case{3, {3, 1}, 2, MonsterMoveId::CORRUPT_HEART_BLOOD_SHOTS}, Case{4, {3, 1, 2}, 4, MonsterMoveId::CORRUPT_HEART_ECHO},
            Case{5, {3, 1, 2, 4}, 0, MonsterMoveId::CORRUPT_HEART_BUFF}, Case{6, {3, 1, 2, 4, 2}, 1, MonsterMoveId::CORRUPT_HEART_ECHO}}) {
        const auto imported = one_combat::advisor::importSilverRoot(heart(c.turn, c.moves, c.known));
        if (!imported.ok) throw std::runtime_error("Dome Heart turn " + std::to_string(c.turn) + ": " + imported.reason);
        const auto root = battleContextFromWire(imported.wire);
        const auto &m = root.monsters.arr[0];
        const auto knownMove = c.known ? *one_combat::advisor::live_silver::monsterMove("CorruptHeart", c.known) : MonsterMoveId::INVALID;
        if (!root.intentsHidden || m.pendingMoveRolls != (c.known ? 0 : 1)
                || static_cast<MonsterMoveId>(m.moveHistory[c.known ? 1 : 0]) != c.last
                || (c.known && static_cast<MonsterMoveId>(m.moveHistory[0]) != knownMove))
            throw std::runtime_error("Dome Heart turn " + std::to_string(c.turn) + " cycle state");
        if (c.turn == 2) {
            SilverSearchSession session;
            const auto decision = session.decide(imported.wire, 1000);
            if (!decision.accepted) throw std::runtime_error("Dome Heart search: " + decision.failureReason);
        }
    }
    // A wrong proof, a missing proof, and a random roll claimed as known all fail closed.
    if (one_combat::advisor::importSilverRoot(heart(3, {3, 1}, 1)).reason != "silver_runic_dome_known_next_schema")
        throw std::runtime_error("Dome Heart accepted the wrong successor");
    if (one_combat::advisor::importSilverRoot(heart(3, {3, 1}, 0)).reason != "silver_runic_dome_history_gap")
        throw std::runtime_error("Dome Heart accepted a hidden roll at a public cycle position");
    if (one_combat::advisor::importSilverRoot(heart(2, {3}, 1)).ok)
        throw std::runtime_error("Dome Heart accepted a proof for its random roll");
    if (one_combat::advisor::importSilverRoot(heart(3, {1, 1}, 2)).ok)
        throw std::runtime_error("Dome Heart accepted a non-Debilitate opener");
    setenv("STS_IMPORTER_RUNIC_DOME_ACT4", "0", 1);
    const auto legacy = one_combat::advisor::importSilverRoot(heart(1, {}, 3));
    unsetenv("STS_IMPORTER_RUNIC_DOME_ACT4");
    if (legacy.ok || legacy.reason != "silver_runic_dome_encounter_domain")
        throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_ACT4=0 must restore the Act 4 refusal: " + legacy.reason);
    std::cout << "Runic Dome Act 4 Heart cycle import passed\n";
}
