// Generic schema-v4 import (UUID registry, hidden draw multiset) and monster-specific import checks.
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runGenericImportChecks(const std::vector<Fixture> &fixtures) {

    // Protocol v4 is deliberately exercised with a non-starter card,
    // upgraded state, a public power, a real potion, and the persistent
    // UUID registry.  The draw array is an information-state multiset;
    // swapping it must not change the imported search state.
    auto general = fixtures[0].observation;
    auto &generalRoot = general["silverRoot"];
    generalRoot["schemaVersion"] = 4;
    generalRoot.erase("decisionOrdinal");
    generalRoot.erase("firstDecision");
    generalRoot["decisionInTurn"] = 0;
    generalRoot["combatInstance"] = "generic-entry";
    generalRoot["playerTurn"] = 4;
    generalRoot["encounter"] = "CULTIST";
    generalRoot["combat"]["relics"][0]["usedUp"] = false;
    generalRoot["combat"]["playerPowers"] = json::array({
        json{{"id", "Metallicize"}, {"amount", 2}}});
    generalRoot["combat"]["potions"][0] = json{{"slot", 0}, {"id", "Strength Potion"}};
    generalRoot["combat"]["relics"].push_back(
        json{{"id", "Happy Flower"}, {"counter", 2}, {"usedUp", false}});
    generalRoot["combat"]["draw"].push_back(json{
        {"id", "Shrug It Off"}, {"uuid", "generated-shrug"}, {"upgraded", true},
        {"misc", 0}, {"cost", 1}, {"costForTurn", 1},
        {"freeToPlayOnce", false}, {"retain", false}});
    one_combat::advisor::SilverImportContext generalContext;
    generalContext.session = "generic-session";
    general["session"] = "generic-session";
    auto generalImported = one_combat::advisor::importSilverRoot(general, generalContext);
    if (!generalImported.ok) throw std::runtime_error("schema-v4 import failed: " + generalImported.reason);
    if (generalImported.wire.inputState != static_cast<int>(InputState::PLAYER_NORMAL)
        || generalImported.wire.potionCount != 1
        || generalImported.wire.player.statusMap.empty()
        || generalImported.wire.nextUniqueCardId <= 10)
        throw std::runtime_error("schema-v4 state fields were not materialized: potion="
            + std::to_string(generalImported.wire.potionCount) + " powers="
            + std::to_string(generalImported.wire.player.statusMap.size()) + " next="
            + std::to_string(generalImported.wire.nextUniqueCardId));
    if (generalImported.wire.extraRollMoveOnTurn != 0
        || generalImported.wire.skipMonsterTurnBits != 0)
        throw std::runtime_error("explicit stable-boundary group state was not preserved");
    // Literal vanilla POWER_IDs, independently verified with javap.
    // The older native-name corpus alone cannot catch spelling gaps.
    const std::pair<const char *, PlayerStatus> rawPlayerPowers[] = {
        {"Flame Barrier", PlayerStatus::FLAME_BARRIER},
        {"Double Tap", PlayerStatus::DOUBLE_TAP}, {"Brutality", PlayerStatus::BRUTALITY},
        {"Constricted", PlayerStatus::CONSTRICTED},
        {"Next Turn Block", PlayerStatus::NEXT_TURN_BLOCK},
        {"DexLoss", PlayerStatus::LOSE_DEXTERITY}, {"Regeneration", PlayerStatus::REGEN},
        {"Ritual", PlayerStatus::RITUAL}, {"Magnetism", PlayerStatus::MAGNETISM},
        {"Mayhem", PlayerStatus::MAYHEM}, {"Sadistic", PlayerStatus::SADISTIC},
        {"IntangiblePlayer", PlayerStatus::INTANGIBLE},
        {"Double Damage", PlayerStatus::DOUBLE_DAMAGE}};
    for (const auto &[name, status] : rawPlayerPowers) {
        auto raw = general;
        raw["silverRoot"]["combat"]["playerPowers"] = json::array({
            json{{"id", name}, {"amount", 2}, {"justApplied", true}}});
        const auto imported = one_combat::advisor::importSilverRoot(raw);
        const auto expected = std::make_pair(static_cast<std::int16_t>(status), std::int16_t{2});
        if (!imported.ok || std::find(imported.wire.player.statusMap.begin(),
                imported.wire.player.statusMap.end(), expected) == imported.wire.player.statusMap.end())
            throw std::runtime_error(std::string("raw player power failed: ") + name + ": " + imported.reason);
        if (status == PlayerStatus::INTANGIBLE || status == PlayerStatus::DOUBLE_DAMAGE) {
            if (!(imported.wire.player.justAppliedBits & (1U << static_cast<int>(status))))
                throw std::runtime_error("raw timed player power lost justApplied");
            raw["silverRoot"]["combat"]["playerPowers"][0].erase("justApplied");
            if (one_combat::advisor::importSilverRoot(raw).reason != "silver_unmapped_player_power")
                throw std::runtime_error("raw timed player power bypassed lifetime qualification");
        }
    }
    auto confusion = general;
    confusion["silverRoot"]["combat"]["playerPowers"] = json::array({
        json{{"id", "Confusion"}, {"amount", -1}}});
    const auto confused = one_combat::advisor::importSilverRoot(confusion);
    if (!confused.ok || !(confused.wire.player.statusBits0
            & (1ULL << static_cast<int>(PlayerStatus::CONFUSED))))
        throw std::runtime_error("raw Confusion presence was not imported");
    for (const int baseEnergy : {3, 4}) {
        auto berserk = general;
        auto &combat = berserk["silverRoot"]["combat"];
        combat["energyPerTurn"] = baseEnergy;
        combat["playerPowers"] = json::array({json{{"id", "Berserk"}, {"amount", 2}}});
        const auto imported = one_combat::advisor::importSilverRoot(berserk);
        if (!imported.ok || imported.wire.player.energyPerTurn != baseEnergy + 2
            || imported.wire.player.energy != generalImported.wire.player.energy)
            throw std::runtime_error("Berserk did not add only to future turn energy");
        for (const int invalid : {-1, 0, 128}) {
            combat["playerPowers"][0]["amount"] = invalid;
            if (one_combat::advisor::importSilverRoot(berserk).reason != "silver_unmapped_player_power")
                throw std::runtime_error("invalid Berserk amount accepted");
        }
        combat["playerPowers"][0]["amount"] = 1;
        combat.erase("energyPerTurn");
        if (one_combat::advisor::importSilverRoot(berserk).reason != "silver_unmapped_player_power")
            throw std::runtime_error("Berserk accepted without captured base turn energy");
    }
    for (const json invalidEnergy : {json(-1), json(128), json(4294967300LL), json("4")}) {
        auto invalid = general;
        invalid["silverRoot"]["combat"]["energyPerTurn"] = invalidEnergy;
        if (one_combat::advisor::importSilverRoot(invalid).reason != "silver_unmapped_player_power")
            throw std::runtime_error("invalid turn energy was narrowed or accepted");
    }
    const std::pair<const char *, MonsterStatus> rawMonsterPowers[] = {
        {"Shackled", MonsterStatus::SHACKLED},
        {"Generic Strength Up Power", MonsterStatus::GENERIC_STRENGTH_UP},
        {"Regenerate", MonsterStatus::REGEN},
        {"Painful Stabs", MonsterStatus::PAINFUL_STABS}, {"Life Link", MonsterStatus::REGROW}};
    for (const auto &[name, status] : rawMonsterPowers) {
        auto raw = general;
        const int amount = sts::isBooleanPower(status) ? -1 : 2;
        raw["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
            json{{"id", name}, {"amount", amount}}});
        const auto imported = one_combat::advisor::importSilverRoot(raw);
        if (!imported.ok || !(imported.wire.monsters[0].statusBits & (1ULL << static_cast<int>(status))))
            throw std::runtime_error(std::string("raw monster power failed: ") + name + ": " + imported.reason);
        if (status == MonsterStatus::SHACKLED && imported.wire.monsters[0].smallPowers[10] != amount)
            throw std::runtime_error("Shackled lost temporary strength restoration");
        if (status == MonsterStatus::REGEN && imported.wire.monsters[0].smallPowers[9] != amount)
            throw std::runtime_error("Regenerate lost healing amount");
    }
    auto awakened = general;
    awakened["silverRoot"]["encounter"] = "AWAKENED_ONE";
    auto &awakenedMonster = awakened["silverRoot"]["combat"]["monsters"][0];
    awakenedMonster["id"] = "AwakenedOne";
    awakenedMonster["miscInfo"] = 0;
    awakenedMonster["moveHistory"] = json::array({1});
    awakenedMonster["powers"] = json::array({json{{"id", "Unawakened"}, {"amount", -1}}});
    const auto unawakened = one_combat::advisor::importSilverRoot(awakened);
    if (!unawakened.ok || unawakened.wire.monsters[0].miscInfo != 0
            || unawakened.wire.monsters[0].statusBits != 0)
        throw std::runtime_error("Unawakened did not preserve native phase without adding a status");
    awakenedMonster["miscInfo"] = 1;
    if (one_combat::advisor::importSilverRoot(awakened).reason != "silver_unmapped_monster_power")
        throw std::runtime_error("Unawakened accepted in phase two");
    awakenedMonster["powers"] = json::array();
    awakenedMonster["moveHistory"] = json::array({5});
    const auto phaseTwo = one_combat::advisor::importSilverRoot(awakened);
    if (!phaseTwo.ok || !(phaseTwo.wire.monsters[0].statusBits
            & (1ULL << static_cast<int>(MonsterStatus::MINION_LEADER))))
        throw std::runtime_error("Awakened phase two lost native leader victory rule");
    auto withCultist = phaseTwo.wire;
    withCultist.monsters[1] = generalImported.wire.monsters[0];
    withCultist.monsters[1].idx = 1;
    withCultist.monsterCount = withCultist.monstersAlive = 2;
    auto phaseTwoBattle = battleContextFromWire(withCultist);
    phaseTwoBattle.monsters.arr[0].die(phaseTwoBattle);
    if (phaseTwoBattle.outcome != Outcome::PLAYER_VICTORY)
        throw std::runtime_error("Awakened phase two death did not end combat with a Cultist alive");
    awakenedMonster["halfDead"] = true;
    if (one_combat::advisor::importSilverRoot(awakened).reason != "silver_unmapped_monster_state")
        throw std::runtime_error("Awakened phase two accepted contradictory half-dead state");
    awakenedMonster["halfDead"] = false;
    awakenedMonster["moveHistory"] = json::array({1});
    awakenedMonster["powers"] = json::array({json{{"id", "Unawakened"}, {"amount", -1}}});
    awakenedMonster["miscInfo"] = 0;
    awakenedMonster["id"] = "Cultist";
    if (one_combat::advisor::importSilverRoot(awakened).reason != "silver_unmapped_monster_power")
        throw std::runtime_error("Unawakened accepted on the wrong monster");
    for (const int turnsLeft : {3, 2, 1}) {
        auto explosive = general;
        explosive["silverRoot"]["encounter"] = "THREE_SHAPES";
        auto &monster = explosive["silverRoot"]["combat"]["monsters"][0];
        monster["id"] = "Exploder";
        monster["miscInfo"] = 0;
        monster["moveHistory"] = turnsLeft == 3 ? json::array({1})
            : turnsLeft == 2 ? json::array({1, 1}) : json::array({1, 2});
        monster["powers"] = json::array({json{{"id", "Explosive"}, {"amount", turnsLeft}}});
        const auto imported = one_combat::advisor::importSilverRoot(explosive);
        if (!imported.ok || imported.wire.monsters[0].statusBits != 0)
            throw std::runtime_error("Explosive countdown failed to match native moves: " + imported.reason);
        monster["powers"][0]["amount"] = turnsLeft + 1;
        if (one_combat::advisor::importSilverRoot(explosive).reason != "silver_unmapped_monster_power")
            throw std::runtime_error("contradictory Explosive countdown accepted");
    }
    auto compulsive = general;
    compulsive["silverRoot"]["encounter"] = "WRITHING_MASS";
    auto &writhing = compulsive["silverRoot"]["combat"]["monsters"][0];
    writhing["id"] = "WrithingMass";
    writhing["miscInfo"] = 0;
    writhing["moveHistory"] = json::array({javaMoveByte("WrithingMass", MonsterMoveId::WRITHING_MASS_FLAIL)});
    writhing["powers"] = json::array({json{{"id", "Compulsive"}, {"amount", -1}}});
    const auto reactive = one_combat::advisor::importSilverRoot(compulsive);
    if (!reactive.ok || reactive.wire.monsters[0].uniquePower1 != 0
            || !(reactive.wire.monsters[0].statusBits & (1ULL << static_cast<int>(MonsterStatus::REACTIVE))))
        throw std::runtime_error("Compulsive marker did not map to resolved native reactive state: " + reactive.reason);
    writhing["uniquePower1"] = 1;
    if (one_combat::advisor::importSilverRoot(compulsive).reason != "silver_unmapped_monster_power")
        throw std::runtime_error("Compulsive accepted with an unresolved native roll");
    auto ritualPower = general;
    ritualPower["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
        json{{"id", "Ritual"}, {"amount", 3}, {"justApplied", false}}});
    auto ritualImported = one_combat::advisor::importSilverRoot(ritualPower);
    if (!ritualImported.ok
        || ritualImported.wire.monsters[0].uniquePower0 != 3
        || !(ritualImported.wire.monsters[0].statusBits
            & (1ULL << static_cast<int>(MonsterStatus::RITUAL)))
        || (ritualImported.wire.monsters[0].statusBits & (1ULL << 61)))
        throw std::runtime_error("monster Ritual false justApplied parity failed");
    ritualPower["silverRoot"]["combat"]["monsters"][0]["powers"][0]["justApplied"] = true;
    ritualImported = one_combat::advisor::importSilverRoot(ritualPower);
    if (!ritualImported.ok
        || !(ritualImported.wire.monsters[0].statusBits & (1ULL << 61)))
        throw std::runtime_error("monster Ritual true justApplied parity failed");
    auto weakenedPower = general;
    weakenedPower["silverRoot"]["combat"]["playerPowers"] = json::array({
        json{{"id", "Weakened"}, {"amount", 1}, {"justApplied", true}}});
    auto weakenedImported = one_combat::advisor::importSilverRoot(weakenedPower);
    bool weakenedMapped = false;
    for (const auto &[status, amount] : weakenedImported.wire.player.statusMap)
        weakenedMapped |= status == static_cast<std::int16_t>(PlayerStatus::WEAK) && amount == 1;
    if (!weakenedImported.ok || !weakenedMapped
        || !(weakenedImported.wire.player.justAppliedBits
            & (1U << static_cast<int>(PlayerStatus::WEAK))))
        throw std::runtime_error("player Weakened alias/justApplied parity failed");
    auto flexPower = general;
    flexPower["silverRoot"]["combat"]["playerPowers"] = json::array({
        json{{"id", "Flex"}, {"amount", 5}}});
    const auto flexImported = one_combat::advisor::importSilverRoot(flexPower);
    bool flexMapped = false;
    for (const auto &[status, amount] : flexImported.wire.player.statusMap)
        flexMapped |= status == static_cast<std::int16_t>(PlayerStatus::LOSE_STRENGTH) && amount == 5;
    if (!flexImported.ok || !flexMapped)
        throw std::runtime_error("player Flex temporary-strength-loss parity failed");
    auto blueSlaver = general;
    blueSlaver["silverRoot"]["encounter"] = "BLUE_SLAVER";
    auto &blueSlaverMonster = blueSlaver["silverRoot"]["combat"]["monsters"][0];
    blueSlaverMonster["id"] = "SlaverBlue";
    blueSlaverMonster["nextMove"] = javaMoveByte("SlaverBlue", MonsterMoveId::BLUE_SLAVER_STAB);
    blueSlaverMonster["moveHistory"] = json::array({blueSlaverMonster["nextMove"]});
    blueSlaverMonster["powers"] = json::array();
    blueSlaverMonster["miscInfo"] = 0;
    const auto blueSlaverImported = one_combat::advisor::importSilverRoot(blueSlaver);
    if (!blueSlaverImported.ok || blueSlaverImported.wire.monsters[0].miscInfo != 0)
        throw std::runtime_error("Blue Slaver zero miscInfo parity failed: reason="
            + blueSlaverImported.reason + " move="
            + std::to_string(blueSlaverMonster["nextMove"].get<int>()));
    const char *offColorLocations[] = {"hand", "draw", "discard", "exhaust"};
    const char *offColorCards[] = {"Neutralize", "Zap", "Eruption", "Neutralize"};
    const auto placeOffColorCard = [&](json &combat, const char *location, const char *cardName) {
        auto &pile = combat[location];
        json card = combat["hand"].at(0);
        card["id"] = cardName;
        card["uuid"] = std::string("off-color-") + location;
        if (pile.is_array()) {
            if (pile.empty()) pile.push_back(std::move(card));
            else pile[0] = std::move(card);
        } else {
            auto &unknown = pile["unknown"];
            if (!unknown.is_array()) unknown = json::array();
            if (unknown.empty()) unknown.push_back(std::move(card));
            else unknown[0] = std::move(card);
        }
    };
    for (int i = 0; i < 4; ++i) {
        auto offColor = general;
        placeOffColorCard(offColor["silverRoot"]["combat"], offColorLocations[i], offColorCards[i]);
        const auto imported = one_combat::advisor::importSilverRoot(offColor);
        if (imported.ok || imported.reason != "silver_off_color_card")
            throw std::runtime_error(std::string("off-color ") + offColorLocations[i]
                + " was not rejected before Silver search: " + imported.reason);
    }
    auto redAndColorless = general;
    redAndColorless["silverRoot"]["combat"]["hand"][0]["id"] = "Strike_R";
    redAndColorless["silverRoot"]["combat"]["draw"][0]["id"] = "Dramatic Entrance";
    const auto redAndColorlessImported = one_combat::advisor::importSilverRoot(redAndColorless);
    if (!redAndColorlessImported.ok)
        throw std::runtime_error("RED/COLORLESS cards were rejected: " + redAndColorlessImported.reason);
    auto burningGeneric = general;
    burningGeneric["silverRoot"]["burningElite"] = true;
    const auto burningImported = one_combat::advisor::importSilverRoot(burningGeneric);
    if (!burningImported.ok)
        throw std::runtime_error("fully represented generic burning-elite state was rejected: "
            + burningImported.reason);
    auto fourByrds = general;
    fourByrds["silverRoot"]["encounter"] = "FOUR_BYRDS";
    if (one_combat::advisor::importSilverRoot(fourByrds).reason
        != "silver_unsupported_four_byrds")
        throw std::runtime_error("FOUR_BYRDS exclusion was not reported explicitly");
    auto powerBits = general;
    powerBits["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
        json{{"id", "Vulnerable"}, {"amount", 2}, {"justApplied", false}}});
    const auto powerImported = one_combat::advisor::importSilverRoot(powerBits);
    if (!powerImported.ok || powerImported.wire.monsters[0].vulnerable != 2
        || !(powerImported.wire.monsters[0].statusBits
            & (1ULL << static_cast<int>(MonsterStatus::VULNERABLE))))
        throw std::runtime_error("monster Vulnerable amount/activation parity failed");
    auto weakenedAlias = general;
    weakenedAlias["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
        json{{"id", "Weakened"}, {"amount", 1}, {"justApplied", true}}});
    const auto weakenedMonsterImported = one_combat::advisor::importSilverRoot(weakenedAlias);
    if (!weakenedMonsterImported.ok || weakenedMonsterImported.wire.monsters[0].weak != 1
        || !(weakenedMonsterImported.wire.monsters[0].statusBits
            & (1ULL << static_cast<int>(MonsterStatus::WEAK))))
        throw std::runtime_error("monster Weakened alias/activation parity failed");
    const char *booleanPowerNames[] = {"Minion", "Asleep", "Regrow", "Stasis", "PainfulStabs"};
    const MonsterStatus booleanPowerStatuses[] = {
        MonsterStatus::MINION, MonsterStatus::ASLEEP, MonsterStatus::REGROW,
        MonsterStatus::STASIS, MonsterStatus::PAINFUL_STABS};
    for (int i = 0; i < 5; ++i) {
        auto booleanPower = general;
        booleanPower["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
            json{{"id", booleanPowerNames[i]}, {"amount", -1}}});
        const auto imported = one_combat::advisor::importSilverRoot(booleanPower);
        if (!imported.ok || !(imported.wire.monsters[0].statusBits
                & (1ULL << static_cast<int>(booleanPowerStatuses[i]))))
            throw std::runtime_error(std::string("negative boolean power was discarded: ")
                + booleanPowerNames[i] + " reason=" + imported.reason);
    }
    auto invalidNegativePower = general;
    invalidNegativePower["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
        json{{"id", "Slow"}, {"amount", -1}}});
    if (one_combat::advisor::importSilverRoot(invalidNegativePower).reason
        != "silver_unmapped_monster_power")
        throw std::runtime_error("negative numeric monster power was silently accepted");
    auto missingMisc = general;
    missingMisc["silverRoot"]["combat"]["monsters"][0].erase("miscInfo");
    if (one_combat::advisor::importSilverRoot(missingMisc).reason
        != "silver_unmapped_monster_state")
        throw std::runtime_error("missing monster miscInfo was accepted");
    auto missingRelicState = general;
    missingRelicState["silverRoot"]["combat"]["relics"][0].erase("usedUp");
    if (one_combat::advisor::importSilverRoot(missingRelicState).reason
        != "silver_unmapped_relic_state")
        throw std::runtime_error("missing relic usedUp state was accepted");
    auto missingDamageTracking = general;
    missingDamageTracking["silverRoot"]["combat"].erase("damageTrackingExact");
    if (one_combat::advisor::importSilverRoot(missingDamageTracking).reason
        != "silver_damage_tracking")
        throw std::runtime_error("missing exact damage tracking was accepted");
    const auto generatedId = generalContext.cardIds.at("generated-shrug");
    auto generalAgain = general;
    std::swap(generalAgain["silverRoot"]["combat"]["draw"][0],
              generalAgain["silverRoot"]["combat"]["draw"][1]);
    auto generalAgainImported = one_combat::advisor::importSilverRoot(generalAgain, generalContext);
    if (!generalAgainImported.ok || generalAgainImported.wire.drawPile.unknown.empty()
        || generalContext.cardIds.at("generated-shrug") != generatedId
        || !convertedStatesEqualForSearch(generalImported.wire, generalAgainImported.wire))
        throw std::runtime_error("schema-v4 UUID or hidden draw contract failed");
    general["silverRoot"]["combat"]["frozenEye"] = true;
    general["silverRoot"]["combat"]["draw"] = json::array({
        json{{"id", "Strike_R"}, {"uuid", "eye-a"}, {"upgraded", false}, {"cost", 1}, {"costForTurn", 1}},
        json{{"id", "Defend_R"}, {"uuid", "eye-b"}, {"upgraded", false}, {"cost", 1}, {"costForTurn", 1}}});
    one_combat::advisor::SilverImportContext eyeContext;
    eyeContext.session = "eye-session";
    auto eyeImported = one_combat::advisor::importSilverRoot(general, eyeContext);
    if (!eyeImported.ok || !eyeImported.wire.fullDrawOrderObserved
        || eyeImported.wire.drawPile.knownTop.size() != 2
        || eyeImported.wire.drawPile.knownTop[0].uniqueId
            == eyeImported.wire.drawPile.knownTop[1].uniqueId)
        throw std::runtime_error("Frozen Eye order/identity contract failed: ok="
            + std::to_string(eyeImported.ok) + " reason=" + eyeImported.reason
            + " full=" + std::to_string(eyeImported.wire.fullDrawOrderObserved)
            + " size=" + std::to_string(eyeImported.wire.drawPile.knownTop.size()));
    assertAbsentLimboAndStasisLayout(eyeImported.wire, "Frozen Eye");
    auto stasis = general;
    stasis["silverRoot"]["encounter"] = "AUTOMATON";
    stasis["silverRoot"]["combat"]["monsters"][0]["id"] = "BronzeOrb";
    stasis["silverRoot"]["combat"]["monsters"][0]["nextMove"] = 3;
    stasis["silverRoot"]["combat"]["monsters"][0]["moveHistory"] = json::array({3});
    stasis["silverRoot"]["combat"]["monsters"][0]["miscInfo"] = 1;
    stasis["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
        json{{"id", "Stasis"}, {"amount", 1}}});
    stasis["silverRoot"]["combat"]["stasis"] = json::array({
        json{{"id", "Strike_R"}, {"uuid", "stasis-card"}, {"slot", 0}, {"upgraded", false},
             {"misc", 0}, {"cost", 1}, {"costForTurn", 1},
             {"freeToPlayOnce", false}, {"retain", false}}});
    const auto stasisImported = one_combat::advisor::importSilverRoot(stasis);
    if (!stasisImported.ok || stasisImported.wire.stasisCards[0].id
            != static_cast<std::int16_t>(CardId::STRIKE_RED)
        || !(stasisImported.wire.monsters[0].statusBits
            & (1ULL << static_cast<int>(MonsterStatus::STASIS))))
        throw std::runtime_error("Bronze Orb Stasis card/state was not imported exactly");
    // Java StasisPower.onDeath returns the card with its UUID while the
    // dead orb still lists the same card in its Stasis power.
    auto returnedStasis = stasis;
    returnedStasis["silverRoot"]["combat"]["monsters"][0]["hp"] = 0;
    returnedStasis["silverRoot"]["combat"]["monsters"][0]["dead"] = true;
    returnedStasis["silverRoot"]["combat"]["hand"].push_back(
        returnedStasis["silverRoot"]["combat"]["stasis"][0]);
    returnedStasis["silverRoot"]["combat"]["hand"].back().erase("slot");
    const auto returnedImported = one_combat::advisor::importSilverRoot(returnedStasis);
    if (!returnedImported.ok || returnedImported.wire.stasisCards[0].id
            != static_cast<std::int16_t>(CardId::INVALID)
        || returnedImported.wire.stasisCards[0].uniqueId != -1
        || std::count_if(returnedImported.wire.hand.begin(), returnedImported.wire.hand.end(),
               [](const auto &card) { return card.id == static_cast<std::int16_t>(CardId::STRIKE_RED); })
            != std::count_if(stasisImported.wire.hand.begin(), stasisImported.wire.hand.end(),
               [](const auto &card) { return card.id == static_cast<std::int16_t>(CardId::STRIKE_RED); }) + 1)
        throw std::runtime_error("dead Bronze Orb's returned Stasis card was not imported once: ok="
            + std::to_string(returnedImported.ok) + " reason=" + returnedImported.reason);
    auto aliveDuplicate = returnedStasis;
    aliveDuplicate["silverRoot"]["combat"]["monsters"][0]["hp"] = 20;
    aliveDuplicate["silverRoot"]["combat"]["monsters"][0]["dead"] = false;
    if (one_combat::advisor::importSilverRoot(aliveDuplicate).reason != "silver_card_identity")
        throw std::runtime_error("live Bronze Orb Stasis card duplicated in hand was accepted");
    general["silverRoot"]["combat"]["cardSelect"] = json{
        {"task", "EXHAUST_ONE"}, {"cards", json::array({"Strike_R"})},
        {"pickCount", 1}, {"canPickZero", false}};
    auto selectionImported = one_combat::advisor::importSilverRoot(general, eyeContext);
    if (!selectionImported.ok || selectionImported.wire.inputState
            != static_cast<int>(InputState::CARD_SELECT)
        || selectionImported.wire.cardSelect.task
            != static_cast<std::int16_t>(CardSelectTask::EXHAUST_ONE))
        throw std::runtime_error("schema-v4 card-select contract failed");
}
