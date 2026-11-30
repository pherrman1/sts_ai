// Live Silver importer test: main() runs the test families in apps/live_silver_importer_tests/ in a fixed order.
#include "live_silver_importer_tests/support.h"

int main(int argc, char **argv) {
    verifyGuardianProducerThresholds();
    verifyRunicDomeAct4Heart();
    try {
        runCapturedFixtureChecks(argc, argv);
        verifyRuntimeMoveBoundary();
        verifyEncounterManifestAndNativeSweep();
        verifyThiefStolenGoldFlag();
        verifyDynamicTransitionCorpus();
        const std::vector<Fixture> fixtures = {
            fixture(MonsterEncounter::CULTIST, "Cultist", 3, "MONSTER", 0xC011u),
            fixture(MonsterEncounter::JAW_WORM, "JawWorm", 1, "MONSTER", 0xA01u),
            fixture(MonsterEncounter::GREMLIN_NOB, "Gremlin Nob", 3, "ELITE", 0xB003u)};
        runCardMiscAndRunicDomeChecks(fixtures);
        runMultiMonsterChecks(fixtures);
        SilverSearchConfig config;
        config.simulationsPerDecision = 1000;
        config.collectRootActionSummaries = true;
        config.collectDecisionDiagnostics = true;
        config.adaptiveEnabled = false;
        config.exactVisitLockEnabled = false;
        config.rhoRacingEnabled = false;
        runSearchSummaryAndMechanicsChecks(fixtures, config);
        runCardSelectionChecks(fixtures);
        runHeadbuttGridChecks();
        runSuccessorAndRootReuseChecks(fixtures, config);
        auto hand = fixtures[0].observation;
        std::swap(hand["silverRoot"]["combat"]["hand"][0], hand["silverRoot"]["combat"]["hand"][1]);
        auto original = one_combat::advisor::importSilverRoot(fixtures[0].observation);
        auto handSwap = one_combat::advisor::importSilverRoot(hand);
        if (!original.ok || !handSwap.ok || original.wire.hand == handSwap.wire.hand)
            throw std::runtime_error("visible hand permutation was discarded");
        auto draw = fixtures[0].observation;
        std::swap(draw["silverRoot"]["combat"]["draw"][0], draw["silverRoot"]["combat"]["draw"][1]);
        auto drawSwap = one_combat::advisor::importSilverRoot(draw);
        if (!drawSwap.ok || !convertedStatesEqualForSearch(original.wire, drawSwap.wire))
            throw std::runtime_error("hidden draw permutation changed search state");
        auto reject = fixtures[0].observation;
        reject["silverRoot"]["combat"]["runicDome"] = true;
        if (one_combat::advisor::importSilverRoot(reject).reason != "silver_runic_dome") return 2;
        reject = fixtures[0].observation;
        reject["silverRoot"]["combat"]["frozenEye"] = true;
        if (one_combat::advisor::importSilverRoot(reject).reason != "silver_frozen_eye") return 3;
        reject = fixtures[0].observation;
        reject["silverRoot"]["burningElite"] = true;
        if (one_combat::advisor::importSilverRoot(reject).reason != "silver_burning_elite") return 4;
        reject = fixtures[0].observation;
        reject["silverRoot"]["combat"]["rng"] = 1;
        if (one_combat::advisor::importSilverRoot(reject).reason != "silver_rng_field") return 5;
        reject = fixtures[1].observation;
        reject["silverRoot"]["combat"]["monsters"][0]["nextMove"] = 4;
        if (one_combat::advisor::importSilverRoot(reject).ok) return 6;
        reject = fixtures[2].observation;
        reject["silverRoot"]["combat"]["monsters"][0]["nextMove"] = 4;
        if (one_combat::advisor::importSilverRoot(reject).ok) return 7;
        reject = fixtures[0].observation;
        reject["silverRoot"]["combat"]["turn"] = 2;
        if (one_combat::advisor::importSilverRoot(reject).ok) return 8;
        runGenericImportChecks(fixtures);
        one_combat::advisor::SilverImportContext loweringContext;
        loweringContext.cardIds = {{"copy-a", 17}, {"copy-b", 23}};
        silver_bridge::SemanticAction loweringAction;
        loweringAction.type = silver_bridge::SemanticActionType::CARD;
        loweringAction.card.uniqueId = 23;
        loweringAction.target = 1;
        const auto targetObservation = json{{"combat", json{{"monsters", json::array({
            json{{"name", "Cultist"}, {"dead", true}},
            json{{"name", "Louse"}, {"dead", false}},
            json{{"name", "Slaver"}, {"dead", false}}})}}}};
        const auto lowered = one_combat::advisor::selectedLiveAction(
            loweringAction, loweringContext, targetObservation);
        if (lowered.value("kind", std::string()) != "card"
            || lowered.value("cardUuid", std::string()) != "copy-b"
            || lowered.value("targetIndex", 0) != 1)
            throw std::runtime_error("selectedLiveAction did not preserve physical card UUID and target");
        loweringAction.target = 2;
        const auto secondTarget = one_combat::advisor::selectedLiveAction(
            loweringAction, loweringContext, targetObservation);
        if (secondTarget.value("targetIndex", 0) != 2)
            throw std::runtime_error("selectedLiveAction did not compact the second live target");
        loweringAction.target = 0;
        if (!one_combat::advisor::selectedLiveAction(
                loweringAction, loweringContext, targetObservation).is_null())
            throw std::runtime_error("dead Silver target was not rejected");
        loweringAction.type = silver_bridge::SemanticActionType::SINGLE_CARD_SELECT;
        if (!one_combat::advisor::selectedLiveAction(
                loweringAction, loweringContext, targetObservation).is_null())
            throw std::runtime_error("unsupported single-card selection was lowered as executable");
        loweringAction.type = silver_bridge::SemanticActionType::POTION;
        loweringAction.potionSlot = 0;
        loweringAction.target = 1;
        loweringAction.discardPotion = false;
        const auto potionTarget = one_combat::advisor::selectedLiveAction(
            loweringAction, loweringContext, targetObservation);
        if (potionTarget.value("targetIndex", 0) != 1)
            throw std::runtime_error("targeted potion did not compact the Silver target");
        loweringAction.target = 2;
        const auto secondPotionTarget = one_combat::advisor::selectedLiveAction(
            loweringAction, loweringContext, targetObservation);
        if (secondPotionTarget.value("targetIndex", 0) != 2)
            throw std::runtime_error("targeted potion did not compact the second live target");
        std::cout << "live Silver native first-turn parity checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "live Silver parity FAIL: " << e.what() << '\n';
        return 1;
    }
}
