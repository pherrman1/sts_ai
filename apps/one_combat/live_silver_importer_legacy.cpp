#include "live_silver_importer_detail.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <limits>
#include <iterator>
#include <optional>
#include <utility>

#include "constants/CharacterClasses.h"
#include "constants/Relics.h"
#include "constants/MonsterIds.h"
#include "constants/MonsterMoves.h"
#include "constants/SaveFileMappings.h"
#include "constants/Potions.h"
#include "constants/PlayerStatusEffects.h"
#include "combat/CardSelectInfo.h"
#include "combat/InputState.h"
#include "combat/CardInstance.h"
#include "combat/CardQueue.h"
#include "combat/PublicDamageBelief.h"
#include "combat/Monster.h"
#include "combat/BattleContext.h"
#include "live_silver_mapping.h"

namespace one_combat::advisor {

SilverRootImportResult importSilverRootLegacy(const json &observation) {
    SilverRootImportResult result;
    auto &wire = result.wire;
    const auto unsupported = [&](const char *reason) { result.reason = fail(reason); return result; };
    if (!observation.contains("silverRoot") || !observation.at("silverRoot").is_object()) return unsupported("silver_root_missing");
    const auto &root = observation.at("silverRoot");
    if (hasForbiddenRngField(observation) || hasForbiddenRngField(root)) return unsupported("silver_rng_field");
    int schema = 0, decisionOrdinal = -1, act = 0, floor = 0, ascension = 0;
    int hp = 0, maxHp = 0, gold = 0, potionCapacity = 0;
    bool firstDecision = false, burningElite = false;
    if (!requiredInt(root, "schemaVersion", schema) || schema != 2) return unsupported("silver_schema_version");
    if (!requiredInt(root, "decisionOrdinal", decisionOrdinal)
        || (decisionOrdinal != 0 && decisionOrdinal != 1)) return unsupported("silver_decision_ordinal");
    if (!requiredBool(root, "firstDecision", firstDecision)
        || firstDecision != (decisionOrdinal == 0)) return unsupported("silver_first_decision_flag");
    result.decisionOrdinal = decisionOrdinal;
    result.playerTurn = 1;
    result.decisionInTurn = decisionOrdinal;
    if (!requiredInt(root, "act", act) || act != 1) return unsupported("silver_act");
    if (!requiredInt(root, "floor", floor) || floor < 1) return unsupported("silver_floor");
    if (!requiredInt(root, "ascension", ascension) || !requiredInt(root, "hp", hp)
        || !requiredInt(root, "maxHp", maxHp) || !requiredInt(root, "gold", gold)
        || !requiredInt(root, "potionCapacity", potionCapacity)
        || !requiredBool(root, "burningElite", burningElite)) return unsupported("silver_root_state");
    if (burningElite) return unsupported("silver_burning_elite");
    if (!root.contains("roomClass") || !root.at("roomClass").is_string()) return unsupported("silver_room_class");
    if (observation.value("character", std::string()) != "IRONCLAD"
        || !root.contains("character") || !root.at("character").is_string()
        || root.at("character").get<std::string>() != "IRONCLAD") return unsupported("silver_character");
    if (!root.contains("combat") || !root.at("combat").is_object()) return unsupported("silver_combat_missing");
    const auto &combat = root.at("combat");
    if (hasForbiddenRngField(combat)) return unsupported("silver_rng_field");
    bool runicDome = false, frozenEye = false, cardSelect = false, resolving = false;
    int cardsPlayed = 0;
    if (!requiredBool(combat, "runicDome", runicDome) || runicDome) return unsupported("silver_runic_dome");
    if (!requiredBool(combat, "frozenEye", frozenEye) || frozenEye) return unsupported("silver_frozen_eye");
    if (!requiredInt(combat, "cardsPlayedThisTurn", cardsPlayed)
        || cardsPlayed != decisionOrdinal) return unsupported("silver_cards_played_history");
    if (!combat.contains("playedThisTurn") || !combat.at("playedThisTurn").is_array()
        || combat.at("playedThisTurn").size() != static_cast<std::size_t>(decisionOrdinal))
        return unsupported("silver_played_history");
    if (!combat.contains("playerPowers") || !combat.at("playerPowers").is_array()
        || !combat.at("playerPowers").empty()) return unsupported("silver_unmapped_player_power");
    if (!requiredBool(combat, "cardSelect", cardSelect) || !requiredBool(combat, "resolving", resolving)
        || cardSelect || resolving) return unsupported("silver_card_select");
    int turn = 0, energy = 0, block = 0;
    // Java's GameActionManager is one-based at the first actionable decision;
    // the native simulator's equivalent BattleContext root is zero-based.
    if (!requiredInt(combat, "turn", turn) || !requiredInt(combat, "energy", energy) || !requiredInt(combat, "block", block) || turn != 1)
        return unsupported("silver_first_turn_invariant");
    if (potionCapacity != 3 || !combat.contains("hand") || !combat.contains("draw")
        || !combat.contains("discard") || !combat.contains("exhaust") || !combat.contains("monsters")
        || !combat.contains("relics") || !combat.contains("potions")) return unsupported("silver_missing_state");

    std::vector<CardRecord> cards;
    if (!parseCards(combat.at("hand"), "HAND", cards)
        || !parseCards(combat.at("draw"), "DRAW", cards)
        || !parseCards(combat.at("discard"), "DISCARD", cards)
        || !parseCards(combat.at("exhaust"), "EXHAUST", cards)) return unsupported("silver_unknown_card");
    if (std::any_of(cards.begin(), cards.end(), [](const auto &card) {
            return isOffColorIroncladCard(card.wire);
        }))
        return unsupported("silver_off_color_card");
    if (cards.size() != 10) return unsupported("silver_nonstarter_deck");
    int strikes = 0, defends = 0, bashes = 0;
    for (const auto &card : cards) {
        const auto id = static_cast<sts::CardId>(card.wire.id);
        if (id == sts::CardId::STRIKE_RED) ++strikes;
        else if (id == sts::CardId::DEFEND_RED) ++defends;
        else if (id == sts::CardId::BASH) ++bashes;
        else return unsupported("silver_nonstarter_deck");
        const int expectedCost = id == sts::CardId::BASH ? 2 : 1;
        if (card.wire.upgraded || card.wire.specialData != 0
            || card.wire.cost != expectedCost || card.wire.costForTurn != expectedCost
            || card.wire.freeToPlayOnce || card.wire.retain)
            return unsupported("silver_nonstarter_deck");
    }
    if (strikes != 5 || defends != 4 || bashes != 1)
        return unsupported("silver_nonstarter_deck");
    std::sort(cards.begin(), cards.end(), [](const CardRecord &a, const CardRecord &b) { return a.uuid < b.uuid; });
    std::set<std::string> uuids;
    for (int i = 0; i < static_cast<int>(cards.size()); ++i) {
        if (!uuids.insert(cards[i].uuid).second || cards[i].uuid.empty()) return unsupported("silver_card_identity");
        cards[i].wire.uniqueId = static_cast<std::int16_t>(i);
    }
    if (combat.at("hand").size() != static_cast<std::size_t>(5 - decisionOrdinal))
        return unsupported("silver_hand_size");
    wire.nextUniqueCardId = static_cast<int>(cards.size());
    // Reparse by source so the UUID mapping above is applied without exposing pile order.
    std::unordered_map<std::string, silver_bridge::CardWire> byUuid;
    for (const auto &card : cards) byUuid.emplace(card.uuid, card.wire);
    const auto appendPile = [&](const char *name, std::vector<silver_bridge::CardWire> &target,
                                bool canonicalize) {
        for (const auto &item : combat.value(name, json::array())) {
            const auto uuid = item.value("uuid", std::string());
            target.push_back(byUuid.at(uuid));
        }
        if (canonicalize) std::sort(target.begin(), target.end(), cardLess);
    };
    appendPile("hand", wire.hand, false);
    appendPile("draw", wire.drawPile.unknown, true);
    appendPile("discard", wire.discardPile.unknown, true); appendPile("exhaust", wire.exhaustPile.unknown, true);
    wire.drawPile.valid = wire.discardPile.valid = wire.exhaustPile.valid = true;
    wire.drawPile.fullOrderObserved = wire.discardPile.fullOrderObserved = wire.exhaustPile.fullOrderObserved = false;
    const auto countWire = [](const std::vector<silver_bridge::CardWire> &pile,
                              bool (*predicate)(const silver_bridge::CardWire &)) {
        int count = 0;
        for (const auto &card : pile) if (predicate(card)) ++count;
        return count;
    };
    wire.strikeCount = 0;
    for (const auto &card : cards) if (isStrike(card.wire)) ++wire.strikeCount;
    wire.handNormalityCount = countWire(wire.hand, isNormality);
    wire.handPainCount = countWire(wire.hand, isPain);
    wire.handBloodCardCount = countWire(wire.hand, isBlood);
    wire.drawPileBloodCardCount = countWire(wire.drawPile.unknown, isBlood);
    wire.discardPileBloodCardCount = countWire(wire.discardPile.unknown, isBlood);

    wire.version = silver_bridge::BattleStateWire::kVersion;
    wire.valid = true; wire.fullDrawOrderObserved = false; wire.intentsHidden = false;
    wire.floorNum = floor; wire.act = act; wire.ascension = ascension;
    // BattleContext::init reaches PLAYER_NORMAL after two executeActions loop
    // iterations: the initial draw and the final decision-boundary check.
    wire.turn = 0; wire.cardsDrawn = 5; wire.loopCount = decisionOrdinal == 0 ? 2 : 0; wire.energyWasted = 0;
    wire.outcome = 0; wire.inputState = 1; // PLAYER_NORMAL, proven by the live decision gate
    wire.monsterTurnIdx = 6; wire.endTurnQueued = false; wire.turnHasEnded = false; wire.skipMonsterTurn = false;
    wire.potionCapacity = potionCapacity; wire.potionCount = 0;
    wire.potions.fill(static_cast<std::int16_t>(sts::Potion::EMPTY_POTION_SLOT));
    wire.player.characterClass = static_cast<std::int16_t>(sts::CharacterClass::IRONCLAD);
    wire.player.curHp = hp; wire.player.maxHp = maxHp; wire.player.gold = gold;
    wire.player.energy = energy; wire.player.energyPerTurn = 3; wire.player.cardDrawPerTurn = 5;
    wire.player.lastTargetedMonster = 1; wire.player.block = block;
    wire.player.cardsPlayedThisTurn = static_cast<std::int16_t>(decisionOrdinal);
    wire.player.attacksPlayedThisTurn = 0;
    wire.player.skillsPlayedThisTurn = 0; wire.player.cardsDiscardedThisTurn = 0;
    wire.player.lastAttackUnblockedDamage = 0; wire.player.timesDamagedThisCombat = 0;
    const int burningBlood = static_cast<int>(sts::RelicId::BURNING_BLOOD);
    wire.player.relicBits0 = burningBlood < 64 ? (1ULL << burningBlood) : 0;
    wire.player.relicBits1 = burningBlood >= 64 ? (1ULL << (burningBlood - 64)) : 0;
    if (!combat.at("relics").is_array() || combat.at("relics").size() != 1
        || !combat.at("relics")[0].is_object()
        || combat.at("relics")[0].value("id", std::string()) != "Burning Blood"
        || !combat.at("relics")[0].contains("counter")
        || !combat.at("relics")[0].at("counter").is_number_integer())
        return unsupported("silver_unmapped_relic_state");
    if (!combat.at("potions").is_array() || combat.at("potions").size() != static_cast<std::size_t>(potionCapacity))
        return unsupported("silver_unmapped_potion_state");
    for (std::size_t i = 0; i < combat.at("potions").size(); ++i) {
        const auto &potion = combat.at("potions")[i];
        if (!potion.is_object() || potion.value("slot", -1) != static_cast<int>(i)
            || potion.value("id", std::string()) != "Potion Slot") return unsupported("silver_unmapped_potion_state");
    }

    const auto monsters = combat.value("monsters", json::array());
    if (!monsters.is_array() || monsters.size() != 1) return unsupported("silver_unknown_monster");
    const std::string roomClass = root.at("roomClass").get<std::string>();
    wire.monsterCount = wire.monstersAlive = static_cast<int>(monsters.size());
    for (std::size_t i = 0; i < monsters.size(); ++i) {
        const auto &item = monsters[i];
        if (!item.is_object() || !item.contains("id") || !item.at("id").is_string()
            || !requiredInt(item, "hp", wire.monsters[i].curHp)
            || !requiredInt(item, "maxHp", wire.monsters[i].maxHp)
            || !requiredInt(item, "block", wire.monsters[i].block)
            || !item.contains("nextMove") || !item.at("nextMove").is_number_integer())
            return unsupported("silver_monster_state");
        const auto id = item.at("id").get<std::string>();
        const int canonical = monsterId(id), move = moveId(id, item.at("nextMove").get<int>());
        if (canonical == 0) return unsupported("silver_unknown_monster");
        if (move == 0) return unsupported("silver_unknown_move");
        if ((id == "Gremlin Nob" || id == "GremlinNob") ? roomClass != "ELITE" : roomClass != "MONSTER")
            return unsupported("silver_room_class");
        if (!item.contains("powers") || !item.at("powers").is_array()
            || !item.at("powers").empty()) return unsupported("silver_unmapped_monster_power");
        auto &monster = wire.monsters[i]; monster.idx = static_cast<int>(i); monster.id = canonical;
        if (item.contains("occupantGeneration")) {
            if (!item.at("occupantGeneration").is_number_integer()
                || item.at("occupantGeneration") < 1 || item.at("occupantGeneration") > 1000000)
                return unsupported("silver_monster_occupant_binding");
            monster.occupantGeneration = item.at("occupantGeneration").get<std::uint32_t>();
        }
        monster.moveHistory = {static_cast<std::int16_t>(move), 0};
    }
    if (monsters.size() == 1) {
        const auto id = monsters.front().value("id", std::string());
        if (id == "Cultist") wire.encounter = static_cast<int>(sts::MonsterEncounter::CULTIST);
        else if (id == "JawWorm") wire.encounter = static_cast<int>(sts::MonsterEncounter::JAW_WORM);
        else if (id == "Gremlin Nob" || id == "GremlinNob") wire.encounter = static_cast<int>(sts::MonsterEncounter::GREMLIN_NOB);
    }
    for (auto &stasis : wire.stasisCards) {
        stasis.uniqueId = -1;
        // CardManager initializes the two inactive stasis slots with the
        // default card cost sentinel used by the native first root.
        stasis.cost = 1;
        stasis.costForTurn = 1;
    }
    // CardManager::limbo is a fixed ten-slot array, not a sized container;
    // native first-root conversion therefore carries ten default card slots.
    // Preserve that materialized invariant even though the public observer has
    // no meaningful limbo payload at PLAYER_NORMAL.
    wire.limbo.assign(10, silver_bridge::CardWire{});
    for (auto &card : wire.limbo) card.uniqueId = -1;
    wire.curCardQueueItem.card.uniqueId = -1;
    if (decisionOrdinal == 1) {
        const auto &played = combat.at("playedThisTurn")[0];
        if (!played.is_object() || !played.contains("id") || !played.at("id").is_string()
            || !played.contains("uuid") || !played.at("uuid").is_string()
            || !played.contains("upgraded") || !played.at("upgraded").is_boolean())
            return unsupported("silver_played_card");
        const auto playedId = played.at("id").get<std::string>();
        if (playedId != "Strike_R" && playedId != "Defend_R")
            return unsupported("silver_unsupported_continuation");
        if (played.at("upgraded").get<bool>()) return unsupported("silver_played_card");
        const auto playedUuid = played.at("uuid").get<std::string>();
        const auto mapped = byUuid.find(playedUuid);
        if (playedUuid.empty() || mapped == byUuid.end()) return unsupported("silver_played_card");
        const auto expectedId = playedId == "Strike_R" ? sts::CardId::STRIKE_RED : sts::CardId::DEFEND_RED;
        if (mapped->second.id != static_cast<std::int16_t>(expectedId) || mapped->second.upgraded)
            return unsupported("silver_played_card");
        int discardMatches = 0;
        for (const auto &item : combat.at("discard"))
            if (item.is_object() && item.value("uuid", std::string()) == playedUuid) ++discardMatches;
        if (discardMatches != 1) return unsupported("silver_played_card");
        wire.curCardQueueItem.card = mapped->second;
        wire.curCardQueueItem.target = 0;
        wire.curCardQueueItem.energyOnUse = energy + 1;
        wire.player.lastTargetedMonster = playedId == "Strike_R" ? 0 : 1;
        wire.player.attacksPlayedThisTurn = playedId == "Strike_R" ? 1 : 0;
        wire.player.skillsPlayedThisTurn = playedId == "Defend_R" ? 1 : 0;
        wire.loopCount = 6;
    }
    const auto combatEntryHash = observation.value("combatEntryHash", std::string());
    if (combatEntryHash.empty()) return unsupported("silver_combat_entry_hash");
    wire.isolatedSearchSeed = fnv1a(combatEntryHash + ":silver-live-v2");
    wire.observedGeneration = static_cast<std::uint64_t>(decisionOrdinal + 1);
    result.ok = true;
    return result;
}

} // namespace one_combat::advisor
