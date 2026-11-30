// Root-summary duplicate cards, player powers, relics and other combat mechanics.
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runSearchSummaryAndMechanicsChecks(const std::vector<Fixture> &fixtures, const SilverSearchConfig &config) {
    bool duplicateStrikeSummariesCovered = false;
    bool duplicateDefendSummariesCovered = false;
    for (const auto &source : {fixtures[0].observation,
                              genericObservation(fixtures[0], "generation-binding")}) {
        auto absent = source;
        absent["silverRoot"]["combat"]["monsters"][0].erase("occupantGeneration");
        const auto old = one_combat::advisor::importSilverRoot(absent);
        if (!old.ok || old.wire.monsters[0].occupantGeneration != 0)
            throw std::runtime_error("absent occupant generation legacy default changed");
        auto supplied = source;
        supplied["silverRoot"]["combat"]["monsters"][0]["occupantGeneration"] = 7;
        const auto bound = one_combat::advisor::importSilverRoot(supplied);
        if (!bound.ok || bound.wire.monsters[0].occupantGeneration != 7)
            throw std::runtime_error("supplied occupant generation was not preserved");
        for (const auto &invalid : {json(0), json(-1), json(1000001), json(1.5), json(true), json("1")}) {
            supplied["silverRoot"]["combat"]["monsters"][0]["occupantGeneration"] = invalid;
            const auto rejected = one_combat::advisor::importSilverRoot(supplied);
            if (rejected.ok || rejected.reason != "silver_monster_occupant_binding")
                throw std::runtime_error("invalid occupant generation accepted or misclassified");
        }
    }
    for (const auto &f : fixtures) {
        auto imported = one_combat::advisor::importSilverRoot(f.observation);
        if (!imported.ok) throw std::runtime_error("import failed: " + imported.reason);
        auto canonical = f.wire;
        canonical.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
        if (!convertedStatesEqualForSearch(canonical, imported.wire))
            throw std::runtime_error(std::string("search parity failed: ") + f.name + " "
                + json::diff(battleStateWireEnvelope(canonical),
                             battleStateWireEnvelope(imported.wire)).dump());
        if (imported.wire.cardsDrawn != 5 || imported.wire.strikeCount != 5
            || imported.wire.hand != canonical.hand
            || imported.wire.handNormalityCount != canonical.handNormalityCount
            || imported.wire.handPainCount != canonical.handPainCount
            || imported.wire.handBloodCardCount != canonical.handBloodCardCount
            || imported.wire.drawPileBloodCardCount != canonical.drawPileBloodCardCount
            || imported.wire.discardPileBloodCardCount != canonical.discardPileBloodCardCount)
            throw std::runtime_error(std::string("first-root fields failed: ") + f.name);
        // The public observation cannot prove that its omitted queues
        // were empty. Compare search under the same conservative policy.
        if (!canonical.historicalQueueItemAtSource
            || imported.wire.historicalQueueItemAtSource)
            throw std::runtime_error("live queue provenance boundary changed");
        canonical.historicalQueueItemAtSource = imported.wire.historicalQueueItemAtSource;
        auto a = runSilverDecision(canonical, config);
        auto b = runSilverDecision(imported.wire, config);
        if (!a.accepted || !b.accepted
            || semanticActionFingerprint(a.action) != semanticActionFingerprint(b.action)
            || !sameSummaries(a.rootActionSummaries, b.rootActionSummaries))
            throw std::runtime_error(std::string("search result parity failed: ") + f.name);
        for (const auto id : {CardId::STRIKE_RED, CardId::DEFEND_RED}) {
            const int physical = static_cast<int>(std::count_if(
                imported.wire.hand.begin(), imported.wire.hand.end(), [id](const auto &card) {
                    return card.id == static_cast<std::int16_t>(id);
                }));
            const int summaries = static_cast<int>(std::count_if(
                b.rootActionSummaries.begin(), b.rootActionSummaries.end(), [id](const auto &summary) {
                    return summary.action.type == silver_bridge::SemanticActionType::CARD
                        && summary.action.card.id == static_cast<std::int16_t>(id);
                }));
            if (physical > 1) {
                if (summaries != 1)
                    throw std::runtime_error(std::string("duplicate root summaries: ") + cardId(id));
                if (id == CardId::STRIKE_RED) duplicateStrikeSummariesCovered = true;
                else duplicateDefendSummariesCovered = true;
            }
        }
        for (const auto &summary : b.rootActionSummaries) {
            if (summary.action.type == silver_bridge::SemanticActionType::CARD
                && summary.action.card.id == static_cast<std::int16_t>(CardId::DEFEND_RED)
                && summary.action.target != -1)
                throw std::runtime_error(std::string("Defend retained packed target: ") + f.name);
        }
    }
    if (!duplicateStrikeSummariesCovered || !duplicateDefendSummariesCovered)
        throw std::runtime_error("starter fixtures did not cover duplicate Strike and Defend summaries");

    // The v4 corpus must compare imported mechanics against a matching
    // native wire, not only check that JSON fields were accepted.
    auto mechanics = genericObservation(fixtures[0], "native-mechanics-entry");
    mechanics["silverRoot"]["combat"]["playerPowers"] = json::array({
        json{{"id", "Metallicize"}, {"amount", 2}}});
    mechanics["silverRoot"]["combat"]["potions"][0] =
        json{{"slot", 0}, {"id", "Strength Potion"}};
    mechanics["silverRoot"]["combat"]["relics"].push_back(
        json{{"id", "Happy Flower"}, {"counter", 2}, {"usedUp", false}});
    auto mechanicsImported = one_combat::advisor::importSilverRoot(mechanics);
    if (!mechanicsImported.ok)
        throw std::runtime_error("native power/relic/potion import failed: " + mechanicsImported.reason);
    auto mechanicsNative = fixtures[0].wire;
    normalizeFirstObservationIdentity(mechanicsNative);
    mechanicsNative.player.statusBits1 |=
        1U << (static_cast<int>(PlayerStatus::METALLICIZE) - 64);
    mechanicsNative.player.statusMap.emplace_back(
        static_cast<std::int16_t>(PlayerStatus::METALLICIZE), 2);
    mechanicsNative.potions[0] = static_cast<std::int16_t>(Potion::STRENGTH_POTION);
    mechanicsNative.potionCount = 1;
    mechanicsNative.player.relicBits0 |=
        1ULL << static_cast<int>(RelicId::HAPPY_FLOWER);
    mechanicsNative.player.relicCounters[0] = 2;
    mechanicsNative.isolatedSearchSeed = mechanicsImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(mechanicsNative, mechanicsImported.wire))
        throw std::runtime_error("native power/relic/potion parity failed");

    const auto verifyPlayerPowerParity = [&](const char *name, json power,
                                             const auto &materialize) {
        auto observation = genericObservation(fixtures[0], name);
        observation["silverRoot"]["combat"]["playerPowers"] = json::array({std::move(power)});
        auto imported = one_combat::advisor::importSilverRoot(observation);
        if (!imported.ok)
            throw std::runtime_error(std::string("player power import failed: ")
                + name + ":" + imported.reason);
        auto expected = fixtures[0].wire;
        normalizeFirstObservationIdentity(expected);
        materialize(expected.player);
        expected.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
        if (!convertedStatesEqualForSearch(expected, imported.wire))
            throw std::runtime_error(std::string("player power parity failed: ") + name);
    };
    verifyPlayerPowerParity("barricade-parity", json{{"id", "Barricade"}, {"amount", -1}},
        [](auto &player) { player.statusBits0 |= 1ULL << static_cast<int>(PlayerStatus::BARRICADE); });
    verifyPlayerPowerParity("corruption-parity", json{{"id", "Corruption"}, {"amount", -1}},
        [](auto &player) { player.statusBits0 |= 1ULL << static_cast<int>(PlayerStatus::CORRUPTION); });
    verifyPlayerPowerParity("confused-parity", json{{"id", "Confused"}, {"amount", -1}},
        [](auto &player) { player.statusBits0 |= 1ULL << static_cast<int>(PlayerStatus::CONFUSED); });
    verifyPlayerPowerParity("hex-parity", json{{"id", "Hex"}, {"amount", 1}},
        [](auto &player) { player.statusBits0 |= 1ULL << static_cast<int>(PlayerStatus::HEX); });
    verifyPlayerPowerParity("pen-nib-parity", json{{"id", "Pen Nib"}, {"amount", 1}},
        [](auto &player) { player.statusBits0 |= 1ULL << static_cast<int>(PlayerStatus::PEN_NIB); });
    auto drawReduction = genericObservation(fixtures[0], "draw-reduction-parity");
    drawReduction["silverRoot"]["combat"]["cardDrawPerTurn"] = 4;
    drawReduction["silverRoot"]["combat"]["playerPowers"] = json::array({
        json{{"id", "DrawReductionPower"}, {"amount", 1}, {"justApplied", true}}});
    auto drawReductionImported = one_combat::advisor::importSilverRoot(drawReduction);
    if (!drawReductionImported.ok)
        throw std::runtime_error("draw reduction import failed: " + drawReductionImported.reason);
    auto drawReductionExpected = fixtures[0].wire;
    normalizeFirstObservationIdentity(drawReductionExpected);
    drawReductionExpected.player.cardDrawPerTurn = 4;
    drawReductionExpected.player.statusBits0 |= 1ULL << static_cast<int>(PlayerStatus::DRAW_REDUCTION);
    drawReductionExpected.player.justAppliedBits |= 1U << static_cast<int>(PlayerStatus::DRAW_REDUCTION);
    drawReductionExpected.isolatedSearchSeed = drawReductionImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(drawReductionExpected, drawReductionImported.wire))
        throw std::runtime_error("draw reduction parity failed");
    verifyPlayerPowerParity("bomb-parity", json{{"id", "TheBomb0"}, {"amount", 3}, {"bombDamage", 40}},
        [](auto &player) { player.bombs[2] = 40; });
    // Java PanachePower.amount is the countdown; damage is separate.
    verifyPlayerPowerParity("panache-parity", json{{"id", "Panache"}, {"amount", 3}, {"panacheDamage", 14}},
        [](auto &player) {
            static_assert(static_cast<int>(PlayerStatus::PANACHE) >= 64);
            player.statusBits1 |= 1U << (static_cast<int>(PlayerStatus::PANACHE) - 64);
            player.statusMap.emplace_back(static_cast<std::int16_t>(PlayerStatus::PANACHE), 14);
            player.panacheCounter = 3;
        });
    for (const auto &bad : {json{{"id", "Panache"}, {"amount", 5}},
                            json{{"id", "Panache"}, {"amount", 0}, {"panacheDamage", 10}},
                            json{{"id", "Panache"}, {"amount", 5}, {"panacheDamage", 0}}}) {
        auto observation = genericObservation(fixtures[0], "panache-refused");
        observation["silverRoot"]["combat"]["playerPowers"] = json::array({bad});
        if (one_combat::advisor::importSilverRoot(observation).ok)
            throw std::runtime_error("Panache without a valid damage/countdown must be refused");
    }
    auto penNibRelic = genericObservation(fixtures[0], "pen-nib-relic-parity");
    penNibRelic["silverRoot"]["combat"]["relics"].push_back(
        json{{"id", "Pen Nib"}, {"counter", 9}, {"usedUp", false}});
    auto penNibRelicImported = one_combat::advisor::importSilverRoot(penNibRelic);
    if (!penNibRelicImported.ok)
        throw std::runtime_error("Pen Nib relic import failed: " + penNibRelicImported.reason);
    auto penNibRelicExpected = fixtures[0].wire;
    normalizeFirstObservationIdentity(penNibRelicExpected);
    penNibRelicExpected.player.relicBits0 |= 1ULL << static_cast<int>(RelicId::PEN_NIB);
    penNibRelicExpected.player.relicCounters[5] = -1;
    penNibRelicExpected.player.statusBits0 |= 1ULL << static_cast<int>(PlayerStatus::PEN_NIB);
    penNibRelicExpected.isolatedSearchSeed = penNibRelicImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(penNibRelicExpected, penNibRelicImported.wire))
        throw std::runtime_error("Pen Nib relic parity failed");

    // Problem 32 (live seed 111200414): the mod now exports Orange Pellets'
    // played types; STS_IMPORTER_ORANGE_PELLETS_FIX=0 restores the old 0.
    for (const char *flag : {"1", "0"}) {
        auto pellets = genericObservation(fixtures[0], "orange-pellets-parity");
        pellets["silverRoot"]["combat"]["relics"].push_back(
            json{{"id", "OrangePellets"}, {"counter", -1}, {"usedUp", false}});
        pellets["silverRoot"]["combat"]["orangePelletsCardTypesPlayed"] = 5;
        setenv("STS_IMPORTER_ORANGE_PELLETS_FIX", flag, 1);
        const auto pelletsImported = one_combat::advisor::importSilverRoot(pellets);
        unsetenv("STS_IMPORTER_ORANGE_PELLETS_FIX");
        if (!pelletsImported.ok)
            throw std::runtime_error("Orange Pellets import failed: " + pelletsImported.reason);
        auto pelletsExpected = fixtures[0].wire;
        normalizeFirstObservationIdentity(pelletsExpected);
        pelletsExpected.player.relicBits0 |= 1ULL << static_cast<int>(RelicId::ORANGE_PELLETS);
        pelletsExpected.player.orangePelletsCardTypesPlayed = std::string(flag) == "1" ? 5 : 0;
        pelletsExpected.isolatedSearchSeed = pelletsImported.wire.isolatedSearchSeed;
        if (!convertedStatesEqualForSearch(pelletsExpected, pelletsImported.wire))
            throw std::runtime_error(std::string("Orange Pellets parity failed, flag=") + flag
                + " imported=" + std::to_string(pelletsImported.wire.player.orangePelletsCardTypesPlayed));
    }

    // Relics with enum index >= 128 (Thread and Needle, Maw Bank) have no
    // combat bit; the legacy importer aliased them onto index - 64.
    auto highRelic = genericObservation(fixtures[0], "high-relic-parity");
    highRelic["silverRoot"]["combat"]["relics"].push_back(
        json{{"id", "Thread and Needle"}, {"counter", -1}, {"usedUp", false}});
    highRelic["silverRoot"]["combat"]["relics"].push_back(
        json{{"id", "MawBank"}, {"counter", -1}, {"usedUp", false}});
    auto highRelicExpected = fixtures[0].wire;
    normalizeFirstObservationIdentity(highRelicExpected);
    for (const char *flag : {"1", "0"}) {
        setenv("STS_IMPORTER_HIGH_RELIC_FIX", flag, 1);
        auto imported = one_combat::advisor::importSilverRoot(highRelic);
        if (!imported.ok) throw std::runtime_error("high relic import failed: " + imported.reason);
        auto expected = highRelicExpected;
        if (std::string(flag) == "0") {
            expected.player.relicBits1 |= 1ULL << (static_cast<int>(RelicId::STRIKE_DUMMY) - 64);
            expected.player.relicBits1 |= 1ULL << (static_cast<int>(RelicId::WRIST_BLADE) - 64);
        }
        expected.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
        if (!convertedStatesEqualForSearch(expected, imported.wire))
            throw std::runtime_error(std::string("high relic parity failed, flag=") + flag);
    }
    unsetenv("STS_IMPORTER_HIGH_RELIC_FIX");

    // Centennial Puzzle: vanilla keeps the relic (usedUp false) after the
    // once-per-combat draw; native marks it used by clearing the bit.
    const auto centennialBit = 1ULL << static_cast<int>(RelicId::CENTENNIAL_PUZZLE);
    const auto centennialObservation = [&](const char *label, std::optional<bool> used) {
        auto obs = genericObservation(fixtures[0], label);
        json relic{{"id", "Centennial Puzzle"}, {"counter", -1}, {"usedUp", false}};
        if (used) relic["usedThisCombat"] = *used;
        obs["silverRoot"]["combat"]["relics"].push_back(relic);
        return obs;
    };
    for (const char *flag : {"1", "0"}) {
        setenv("STS_IMPORTER_CENTENNIAL_USED_FIX", flag, 1);
        const bool fix = std::string(flag) == "1";
        for (const bool used : {false, true}) {
            auto imported = one_combat::advisor::importSilverRoot(
                centennialObservation("centennial-parity", used));
            if (!imported.ok) throw std::runtime_error("Centennial import failed: " + imported.reason);
            const bool armed = (imported.wire.player.relicBits0 & centennialBit) != 0;
            if (armed != (!fix || !used))
                throw std::runtime_error(std::string("Centennial relic bit wrong, flag=") + flag
                    + " used=" + (used ? "1" : "0"));
        }
        auto missing = one_combat::advisor::importSilverRoot(
            centennialObservation("centennial-missing", std::nullopt));
        if (missing.ok == fix || (fix && missing.reason != "silver_unmapped_relic_state"))
            throw std::runtime_error(std::string("Centennial without usedThisCombat, flag=") + flag
                + ": " + missing.reason);
    }
    unsetenv("STS_IMPORTER_CENTENNIAL_USED_FIX");

    // Necronomicon (problem 96): vanilla's private activated is true while
    // the turn's copy is still available, i.e. not yet used this turn.
    const auto necronomiconObservation = [&](const char *field, bool activated) {
        auto obs = genericObservation(fixtures[0], "necronomicon-ready");
        obs["silverRoot"]["combat"]["relics"].push_back(
            json{{"id", "Necronomicon"}, {"counter", -1}, {"usedUp", false}, {field, activated}});
        return obs;
    };
    for (const char *flag : {"1", "0"}) {
        setenv("STS_IMPORTER_NECRONOMICON_READY_FIX", flag, 1);
        const bool fix = std::string(flag) == "1";
        for (const char *field : {"activated", "usedThisTurn"})
            for (const bool activated : {false, true}) {
                auto imported = one_combat::advisor::importSilverRoot(necronomiconObservation(field, activated));
                if (!imported.ok) throw std::runtime_error("Necronomicon import failed: " + imported.reason);
                if (imported.wire.player.haveUsedNecronomiconThisTurn != (fix ? !activated : activated))
                    throw std::runtime_error(std::string("Necronomicon used flag wrong, flag=") + flag
                        + " field=" + field + " activated=" + (activated ? "1" : "0"));
            }
    }
    unsetenv("STS_IMPORTER_NECRONOMICON_READY_FIX");

    // A recounted strikeCount skips exhausted Strikes (Java
    // PerfectedStrike.countCards reads hand, draw and discard only); the
    // legacy recount included them, so Perfected Strike hit 2 harder.
    {
        auto exhausted = genericObservation(fixtures[0], "strike-count-exhaust");
        auto &combat = exhausted["silverRoot"]["combat"];
        auto perfected = combat["hand"][0];
        perfected["id"] = cardStringIds[static_cast<int>(CardId::PERFECTED_STRIKE)];
        perfected["upgraded"] = false; perfected["misc"] = 0;
        perfected["cost"] = perfected["costForTurn"] = 2;
        combat["hand"][0] = perfected;
        auto exhaustedStrike = perfected;
        exhaustedStrike["id"] = "Strike_R"; exhaustedStrike["cost"] = exhaustedStrike["costForTurn"] = 1;
        exhaustedStrike["uuid"] = "exhausted-strike";
        combat["exhaust"] = json{{"unknown", json::array({exhaustedStrike})}};
        combat.erase("strikeCount");
        std::array<int, 2> counts {}, damages {};
        for (int fix : {1, 0}) {
            setenv("STS_STRIKE_COUNT_FIX", fix ? "1" : "0", 1);
            const auto imported = one_combat::advisor::importSilverRoot(exhausted);
            if (!imported.ok) throw std::runtime_error("strike count import failed: " + imported.reason);
            auto battle = battleContextFromWire(imported.wire);
            counts[fix] = battle.cards.strikeCount;
            if (fix) {
                int live = 0;
                for (int i = 0; i < battle.cards.cardsInHand; ++i) live += battle.cards.hand[i].isStrikeCard();
                for (const auto &c : battle.cards.drawPile) live += c.isStrikeCard();
                for (const auto &c : battle.cards.discardPile) live += c.isStrikeCard();
                if (battle.cards.exhaustPile.size() != 1 || counts[fix] != live)
                    throw std::runtime_error("strikeCount counted the exhaust pile");
            }
            const auto hp = battle.monsters.arr[0].curHp;
            sts::search::Action(sts::search::ActionType::CARD, 0, 0).execute(battle);
            damages[fix] = hp - battle.monsters.arr[0].curHp;
        }
        unsetenv("STS_STRIKE_COUNT_FIX");
        if (counts[0] != counts[1] + 1 || damages[0] != damages[1] + 2)
            throw std::runtime_error("strike count flag parity failed");
    }

    auto nativePower = genericObservation(fixtures[0], "native-power-entry");
    nativePower["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
        json{{"id", "Vulnerable"}, {"amount", 2}, {"justApplied", false}}});
    auto nativePowerImported = one_combat::advisor::importSilverRoot(nativePower);
    if (!nativePowerImported.ok)
        throw std::runtime_error("native monster power import failed: " + nativePowerImported.reason);
    auto nativePowerExpected = fixtures[0].wire;
    normalizeFirstObservationIdentity(nativePowerExpected);
    nativePowerExpected.monsters[0].vulnerable = 2;
    nativePowerExpected.monsters[0].statusBits |=
        1ULL << static_cast<int>(MonsterStatus::VULNERABLE);
    nativePowerExpected.isolatedSearchSeed = nativePowerImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(nativePowerExpected, nativePowerImported.wire))
        throw std::runtime_error("native monster power parity failed");

    auto negativeStrength = genericObservation(fixtures[0], "negative-strength-entry");
    negativeStrength["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({
        json{{"id", "Strength"}, {"amount", -2}}});
    auto negativeStrengthImported = one_combat::advisor::importSilverRoot(negativeStrength);
    if (!negativeStrengthImported.ok)
        throw std::runtime_error("negative Strength import failed: " + negativeStrengthImported.reason);
    auto negativeStrengthExpected = fixtures[0].wire;
    normalizeFirstObservationIdentity(negativeStrengthExpected);
    negativeStrengthExpected.monsters[0].strength = -2;
    negativeStrengthExpected.isolatedSearchSeed = negativeStrengthImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(negativeStrengthExpected, negativeStrengthImported.wire))
        throw std::runtime_error("negative Strength parity failed");
}
