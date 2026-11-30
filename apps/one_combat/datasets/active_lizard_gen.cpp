// Active-Lizard combat-transition generation, pair generation and selftest.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"



// Active Lizard Tail shadow and paired counterfactual collection modes.
static std::string runActiveLizardTransitionGenSeed(
    std::uint64_t seed, int sims, int asc, const WholeCombatTeacher &teacher,
    nlohmann::json &interventionRows) {
    trainingRunStart();
    GameContext gc(CharacterClass::IRONCLAD, seed, asc);
    search::ScumSearchAgent2 sourceAgent;
    sourceAgent.simulationCountBase = sims;
    sourceAgent.rng = std::default_random_engine(seed);
    PathHistory path;
    t_curPath = &path;
    std::ostringstream out;
    int fightIdx = 0;
    using RT = search::GameAction::RewardsActionType;
    while (gc.outcome == GameOutcome::UNDECIDED) {
        path.update(gc);
        if (gc.screenState == ScreenState::BATTLE) {
            const int battleAct = gc.act;
            const int battleFloor = gc.floorNum;
            const Room battleRoom = gc.curRoom;
            const int battleEncounter = static_cast<int>(gc.info.encounter);

            // Mark of the Bloom already disables both Fairy and Lizard revival;
            // it is covered by the ordinary exact/copy-through path.
            if (!gc.hasRelic(RelicId::MARK_OF_THE_BLOOM)) {
                const std::string sourceBefore = one_combat::combatTransitionFingerprint(gc);
                GameContext shadow = detachedCounterfactualCopy(gc);
                if (!shadow.hasRelic(RelicId::LIZARD_TAIL))
                    shadow.obtainRelic(RelicId::LIZARD_TAIL);
                shadow.relics.getRelicValueRef(RelicId::LIZARD_TAIL) = 1;
                if (!shadow.hasRelic(RelicId::LIZARD_TAIL) ||
                    shadow.relics.getRelicValue(RelicId::LIZARD_TAIL) != 1)
                    throw std::runtime_error("active Lizard shadow intervention failed");
                const GameContext shadowPre = detachedCounterfactualCopy(shadow);

                const double shadowPotionKeepValue = potionKeepValue(shadow);
                const auto predictorInput = one_combat::combatPredictorInputJson(
                    one_combat::captureCombatPredictorInput(
                        shadow, static_cast<MonsterEncounter>(battleEncounter),
                        shadowPotionKeepValue));
                std::optional<one_combat::CombatTransitionRecord> record;
                int rawCaptureCount = 0;
                search::ScumSearchAgent2 shadowAgent;
                shadowAgent.simulationCountBase = sims;
                shadowAgent.rng = std::default_random_engine(seed);
                BattleContext shadowBattle;
                {
                    one_combat::CombatTransitionRawObserverScope scope(
                        [&](const BattleContext &ended, GameContext &raw) {
                            ++rawCaptureCount;
                            if (rawCaptureCount == 1)
                                record = one_combat::captureCombatTransition(shadowPre, ended, raw);
                        });
                    shadowAgent.playoutBattle(shadow, shadowBattle);
                    const bool decided = shadowBattle.outcome != Outcome::UNDECIDED;
                    const bool valid = trainingRunValid(decided);
                    shadowBattle.exitBattle(shadow);
                    auto row = combatTransitionRowJson(
                        seed, fightIdx, battleAct, battleFloor, battleRoom,
                        battleEncounter, teacher.id, valid, decided, rawCaptureCount,
                        record, predictorInput);
                    out << row.dump() << '\n';
                    interventionRows.push_back({{"sourceSeed", seed},
                                                {"fightIdx", fightIdx},
                                                {"activeLizard", true}});
                }
                if (one_combat::combatTransitionFingerprint(gc) != sourceBefore)
                    throw std::runtime_error("active Lizard shadow mutated source GameContext");
            }

            // Continue the untouched source trajectory with its own teacher
            // search object and original relic state.
            BattleContext sourceBattle;
            sourceAgent.playoutBattle(gc, sourceBattle);
            const bool sourceRunValid = trainingRunValid(
                sourceBattle.outcome != Outcome::UNDECIDED);
            sourceBattle.exitBattle(gc);
            if (!sourceRunValid) {
                t_curPath = nullptr;
                return {};
            }
            ++fightIdx;
        } else if (gc.screenState == ScreenState::MAP_SCREEN && gc.curMapNodeY < 14) {
            search::GameAction(one_combat::chooseMapAction(gc)).execute(gc);
        } else if (gc.screenState == ScreenState::REWARDS) {
            auto &r = gc.info.rewardsContainer;
            if (r.goldRewardCount > 0) search::GameAction(RT::GOLD, 0).execute(gc);
            else if (r.relicCount > 0) search::GameAction(RT::RELIC, 0).execute(gc);
            else if (r.potionCount > 0 && gc.potionCount < gc.potionCapacity)
                search::GameAction(RT::POTION, 0).execute(gc);
            else if (g_collectKeys && r.emeraldKey) search::GameAction(RT::KEY, 0).execute(gc);
            else if (g_collectKeys && r.sapphireKey) search::GameAction(RT::KEY, 0).execute(gc);
            else if (r.cardRewardCount == 0) search::GameAction(RT::SKIP).execute(gc);
            else evalCardRewardPolicy(gc);
        } else {
            sourceAgent.stepOutOfCombatPolicy(gc);
        }
    }
    t_curPath = nullptr;
    return out.str();
}

static nlohmann::json runActiveLizardPairSeed(
    std::uint64_t seed, int sims, int asc, const WholeCombatTeacher &teacher,
    const nlohmann::json &target, nlohmann::json &pairMeta) {
    trainingRunStart();
    GameContext gc(CharacterClass::IRONCLAD, seed, asc);
    search::ScumSearchAgent2 sourceAgent;
    sourceAgent.simulationCountBase = sims;
    sourceAgent.rng = std::default_random_engine(seed);
    PathHistory path;
    PathHistory selectedPath;
    t_curPath = &path;
    int fightIdx = 0;
    int selectedFightIdx = -1;
    int selectedAct = 0;
    int selectedFloor = 0;
    Room selectedRoom = Room::NONE;
    int selectedEncounter = 0;
    std::uint64_t selectedEligibleOrdinal = 0;
    std::uint64_t eligibleBattles = 0;
    std::optional<GameContext> selectedPre;
    const int targetFightIdx = target.at("fightIdx").get<int>();
    using RT = search::GameAction::RewardsActionType;
    while (gc.outcome == GameOutcome::UNDECIDED) {
        path.update(gc);
        if (gc.screenState == ScreenState::BATTLE) {
            if (!gc.hasRelic(RelicId::MARK_OF_THE_BLOOM) &&
                !gc.hasRelic(RelicId::LIZARD_TAIL)) {
                ++eligibleBattles;
                if (fightIdx == targetFightIdx) {
                    selectedPre = detachedCounterfactualCopy(gc);
                    selectedPath = path;
                    selectedEligibleOrdinal = eligibleBattles;
                    selectedFightIdx = fightIdx;
                    selectedAct = gc.act;
                    selectedFloor = gc.floorNum;
                    selectedRoom = gc.curRoom;
                    selectedEncounter = static_cast<int>(gc.info.encounter);
                }
            }

            // Continue the untouched source trajectory. The selected fight
            // index was fixed from a separate pre-outcome risk-scoring pass.
            BattleContext sourceBattle;
            sourceAgent.playoutBattle(gc, sourceBattle);
            const bool sourceValid = trainingRunValid(
                sourceBattle.outcome != Outcome::UNDECIDED);
            sourceBattle.exitBattle(gc);
            if (!sourceValid) {
                t_curPath = nullptr;
                return nlohmann::json::object();
            }
            ++fightIdx;
        } else if (gc.screenState == ScreenState::MAP_SCREEN && gc.curMapNodeY < 14) {
            search::GameAction(one_combat::chooseMapAction(gc)).execute(gc);
        } else if (gc.screenState == ScreenState::REWARDS) {
            auto &r = gc.info.rewardsContainer;
            if (r.goldRewardCount > 0) search::GameAction(RT::GOLD, 0).execute(gc);
            else if (r.relicCount > 0) search::GameAction(RT::RELIC, 0).execute(gc);
            else if (r.potionCount > 0 && gc.potionCount < gc.potionCapacity)
                search::GameAction(RT::POTION, 0).execute(gc);
            else if (g_collectKeys && r.emeraldKey) search::GameAction(RT::KEY, 0).execute(gc);
            else if (g_collectKeys && r.sapphireKey) search::GameAction(RT::KEY, 0).execute(gc);
            else if (r.cardRewardCount == 0) search::GameAction(RT::SKIP).execute(gc);
            else evalCardRewardPolicy(gc);
        } else {
            sourceAgent.stepOutOfCombatPolicy(gc);
        }
    }
    if (selectedPre) {
        t_curPath = &selectedPath;
        const std::string sourceBefore = one_combat::combatTransitionFingerprint(*selectedPre);
        GameContext noTail = detachedCounterfactualCopy(*selectedPre);
        GameContext activeTail = detachedCounterfactualCopy(noTail);
        activeTail.obtainRelic(RelicId::LIZARD_TAIL);
        activeTail.relics.getRelicValueRef(RelicId::LIZARD_TAIL) = 1;
        GameContext normalizedActive = detachedCounterfactualCopy(activeTail);
        normalizedActive.relics.remove(RelicId::LIZARD_TAIL);
        const std::string sourceState = one_combat::combatTransitionFingerprint(noTail);
        if (one_combat::combatTransitionFingerprint(normalizedActive) != sourceState)
            throw std::runtime_error("Lizard pair branches differ beyond the injected relic");

        auto runBranch = [&](GameContext &branch) {
            const GameContext pre = detachedCounterfactualCopy(branch);
            const double branchPotionKeepValue = potionKeepValue(branch);
            const auto predictorInput = one_combat::combatPredictorInputJson(
                one_combat::captureCombatPredictorInput(
                    branch, static_cast<MonsterEncounter>(selectedEncounter),
                    branchPotionKeepValue));
            std::optional<one_combat::CombatTransitionRecord> record;
            int rawCaptureCount = 0;
            search::ScumSearchAgent2 branchAgent;
            branchAgent.simulationCountBase = sims;
            branchAgent.rng = std::default_random_engine(seed);
            branchAgent.recordActions = true;
            BattleContext battle;
            {
                one_combat::CombatTransitionRawObserverScope scope(
                    [&](const BattleContext &ended, GameContext &raw) {
                        ++rawCaptureCount;
                        if (rawCaptureCount == 1)
                            record = one_combat::captureCombatTransition(pre, ended, raw);
                    });
                branchAgent.playoutBattle(branch, battle);
                const bool decided = battle.outcome != Outcome::UNDECIDED;
                const bool valid = trainingRunValid(decided);
                battle.exitBattle(branch);
                auto row = combatTransitionRowJson(
                    seed, selectedFightIdx, selectedAct, selectedFloor, selectedRoom,
                    selectedEncounter, teacher.id, valid, decided,
                    rawCaptureCount, record, predictorInput);
                nlohmann::json actionTrace = nlohmann::json::array();
                for (const int bits : branchAgent.gameActionHistory)
                    actionTrace.push_back(static_cast<std::uint32_t>(bits));
                row["silverActionTraceBits"] = std::move(actionTrace);
                row["silverFirstActionBits"] = branchAgent.gameActionHistory.empty()
                    ? nlohmann::json(nullptr)
                    : nlohmann::json(static_cast<std::uint32_t>(branchAgent.gameActionHistory.front()));
                return row;
            }
        };

        const nlohmann::json noTailRow = runBranch(noTail);
        const nlohmann::json activeTailRow = runBranch(activeTail);
        if (noTailRow["predictorInput"] != target.at("predictorInput"))
            throw std::runtime_error("targeted pair pre-state differs from risk-scored candidate");
        if (noTailRow["transition"]["pre"] != target.at("preState"))
            throw std::runtime_error("targeted pair hidden pre-state differs from risk-scored candidate");
        if (one_combat::combatTransitionFingerprint(*selectedPre) != sourceBefore)
            throw std::runtime_error("paired Lizard shadows mutated selected source GameContext");
        pairMeta = {
            {"sourceSeed", seed}, {"fightIdx", selectedFightIdx},
            {"act", selectedAct}, {"floor", selectedFloor},
            {"roomClass", noTailRow["roomClass"]},
            {"encounter", selectedEncounter},
            {"eligibleBattlesInSource", eligibleBattles},
            {"selectedEligibleOrdinal", selectedEligibleOrdinal},
            {"targetRiskBand", target.at("riskBand")},
            {"targetPDeath", target.at("pDeath")},
            {"sourceStateFingerprint", sourceState},
            {"noTailOutcome", noTailRow["transition"]["combatOutcome"]},
            {"activeTailOutcome", activeTailRow["transition"]["combatOutcome"]},
            {"activeTailPostData", [&]() {
                const auto &relics = activeTailRow["transition"]["post"]["relics"];
                for (const auto &relic : relics)
                    if (relic["id"] == static_cast<int>(RelicId::LIZARD_TAIL))
                        return relic["data"];
                throw std::runtime_error("paired active row omitted RAW Lizard post-state");
            }()}
        };
        t_curPath = nullptr;
        return {{"noTail", noTailRow}, {"activeTail", activeTailRow}};
    }
    t_curPath = nullptr;
    return nlohmann::json::object();
}

static void installDirectSnapshotPostBattleAction(GameContext &gc) {
    // Direct snapshots restore persistent precombat fields, not the transient
    // callback installed by initFromSave. A won branch still needs the normal
    // post-battle continuation when BattleContext::exitBattle calls
    // regainControl() after RAW capture.
    if (gc.curRoom == Room::EVENT) {
        // Event snapshots omit curEvent and the option-specific callback (which
        // may also capture transient reward state). Calling afterBattle() here
        // would see an unknown event and recursively call regainControl(). RAW
        // combat labels have already been captured before this continuation, so
        // finish the direct replay without fabricating event rewards.
        gc.regainControlAction = [](GameContext &context) {
            context.screenState = ScreenState::MAP_SCREEN;
            context.regainControlAction = nullptr;
        };
        return;
    }
    gc.regainControlAction = [](GameContext &context) { context.afterBattle(); };
}

static nlohmann::json runActiveLizardPairFromSnapshot(
    std::uint64_t seed, int sims, int asc, const WholeCombatTeacher &teacher,
    const nlohmann::json &target, nlohmann::json &pairMeta) {
    trainingRunStart();
    const auto &frozenInput = target.at("predictorInput");
    const auto &globals = frozenInput.at("globals");
    const int act = globals.at("act").get<int>();
    const int floor = globals.at("floor").get<int>();
    const auto encounter = static_cast<MonsterEncounter>(globals.at("encounter").get<int>());
    const auto room = static_cast<Room>(globals.at("roomClass").get<int>());
    const auto lastRoom = static_cast<Room>(globals.at("lastRoom").get<int>());
    if (globals.at("characterClass").get<int>() != static_cast<int>(CharacterClass::IRONCLAD)
        || globals.at("ascension").get<int>() != asc
        || globals.at("isBurningElite").get<bool>())
        throw std::runtime_error("direct snapshot replay requires a non-burning Ironclad target at the requested ascension");

    GameContext source(CharacterClass::IRONCLAD, seed, asc);
    source.act = act;
    source.floorNum = floor;
    source.curRoom = room;
    source.lastRoom = lastRoom;
    source.info.encounter = encounter;
    source.screenState = ScreenState::BATTLE;
    source.outcome = GameOutcome::UNDECIDED;
    source.skipBattles = false;
    source.curMapNodeX = 0;
    source.curMapNodeY = 0;
    source.map = std::make_shared<Map>(Map::fromSeed(seed, asc, act, false));
    source.map->burningEliteX = -1;
    source.map->burningEliteY = -1;
    source.map->burningEliteBuff = -1;
    one_combat::applyCombatTransitionState(
        source, one_combat::combatTransitionStateFromJson(target.at("preState")));
    installDirectSnapshotPostBattleAction(source);
    const double frozenPotionKeep = globals.at("potionKeepValue").get<double>();
    const auto reproducedInput = one_combat::combatPredictorInputJson(
        one_combat::captureCombatPredictorInput(source, encounter, frozenPotionKeep));
    if (reproducedInput != frozenInput)
        throw std::runtime_error("direct snapshot replay did not reproduce the archived predictor input");
    const auto sourceBefore = one_combat::combatTransitionFingerprint(source);
    if (sourceBefore != target.at("preState").dump())
        throw std::runtime_error("direct snapshot replay did not reproduce the archived persistent state");

    PathHistory selectedPath;
    t_curPath = &selectedPath;
    GameContext noTail = detachedCounterfactualCopy(source);
    GameContext activeTail = detachedCounterfactualCopy(noTail);
    activeTail.obtainRelic(RelicId::LIZARD_TAIL);
    activeTail.relics.getRelicValueRef(RelicId::LIZARD_TAIL) = 1;
    GameContext normalizedActive = detachedCounterfactualCopy(activeTail);
    normalizedActive.relics.remove(RelicId::LIZARD_TAIL);
    if (one_combat::combatTransitionFingerprint(normalizedActive) != sourceBefore)
        throw std::runtime_error("direct Lizard pair differs beyond the injected relic");

    auto runBranch = [&](GameContext &branch) {
        const GameContext pre = detachedCounterfactualCopy(branch);
        const auto predictorInput = one_combat::combatPredictorInputJson(
            one_combat::captureCombatPredictorInput(
                branch, static_cast<MonsterEncounter>(globals.at("encounter").get<int>()),
                frozenPotionKeep));
        std::optional<one_combat::CombatTransitionRecord> record;
        int rawCaptureCount = 0;
        search::ScumSearchAgent2 branchAgent;
        branchAgent.simulationCountBase = sims;
        branchAgent.rng = std::default_random_engine(seed);
        branchAgent.recordActions = true;
        BattleContext battle;
        {
            one_combat::CombatTransitionRawObserverScope scope(
                [&](const BattleContext &ended, GameContext &raw) {
                    ++rawCaptureCount;
                    if (rawCaptureCount == 1)
                        record = one_combat::captureCombatTransition(pre, ended, raw);
                });
            branchAgent.playoutBattle(branch, battle);
            const bool decided = battle.outcome != Outcome::UNDECIDED;
            const bool valid = trainingRunValid(decided);
            battle.exitBattle(branch);
            auto row = combatTransitionRowJson(
                seed, target.at("fightIdx").get<int>(), act, floor, room,
                static_cast<int>(encounter),
                teacher.id, valid, decided, rawCaptureCount, record, predictorInput);
            nlohmann::json actionTrace = nlohmann::json::array();
            for (const int bits : branchAgent.gameActionHistory)
                actionTrace.push_back(static_cast<std::uint32_t>(bits));
            row["silverActionTraceBits"] = std::move(actionTrace);
            row["silverFirstActionBits"] = branchAgent.gameActionHistory.empty()
                ? nlohmann::json(nullptr)
                : nlohmann::json(static_cast<std::uint32_t>(branchAgent.gameActionHistory.front()));
            return row;
        }
    };

    const auto noTailRow = runBranch(noTail);
    const auto activeTailRow = runBranch(activeTail);
    if (noTailRow["predictorInput"] != frozenInput)
        throw std::runtime_error("direct replay ordinary predictor input differs from the archived target");
    if (noTailRow["transition"]["pre"] != target.at("preState"))
        throw std::runtime_error("direct replay ordinary hidden pre-state differs from the archived target");
    if (one_combat::combatTransitionFingerprint(source) != sourceBefore)
        throw std::runtime_error("direct paired branches mutated the archived source snapshot");

    const auto &activeRelics = activeTailRow["transition"]["post"]["relics"];
    int activeTailPostData = -1;
    for (const auto &relic : activeRelics)
        if (relic["id"] == static_cast<int>(RelicId::LIZARD_TAIL))
            activeTailPostData = relic["data"];
    if (activeTailPostData < 0)
        throw std::runtime_error("direct paired active row omitted the raw Lizard post-state");
    pairMeta = nlohmann::json::object();
    pairMeta["sourceSeed"] = seed;
    pairMeta["fightIdx"] = target.at("fightIdx");
    pairMeta["act"] = act;
    pairMeta["floor"] = floor;
    pairMeta["roomClass"] = noTailRow["roomClass"];
    pairMeta["encounter"] = globals.at("encounter");
    pairMeta["eligibleBattlesInSource"] = 0;
    pairMeta["selectedEligibleOrdinal"] = 0;
    pairMeta["replayMode"] = "direct_archived_snapshot";
    pairMeta["targetRiskBand"] = target.at("riskBand");
    pairMeta["targetPDeath"] = target.at("pDeath");
    pairMeta["sourceStateFingerprint"] = sourceBefore;
    pairMeta["noTailOutcome"] = noTailRow["transition"]["combatOutcome"];
    pairMeta["activeTailOutcome"] = activeTailRow["transition"]["combatOutcome"];
    pairMeta["activeTailPostData"] = activeTailPostData;
    t_curPath = nullptr;
    return nlohmann::json{{"noTail", noTailRow}, {"activeTail", activeTailRow}};
}

void activeLizardPairTransitionGen(
    int nSeeds, int sims, int asc, const std::string &outfile,
    const std::string &targetPath, const std::string &teacherPath,
    const std::string &baselineSha, const std::string &collectorSha) {
    if (nSeeds < 1 || nSeeds > 320)
        throw std::runtime_error("targeted Lizard pilot requires 1..320 pairs");
    if (sims != 10000)
        throw std::runtime_error("paired Lizard pilot requires exact-10k Silver");
    auto validSha = [](const std::string &s) {
        return s.size() == 40 && std::all_of(s.begin(), s.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
    };
    if (!validSha(baselineSha) || !validSha(collectorSha))
        throw std::runtime_error("paired Lizard pilot requires full baseline and collector SHAs");
    trainingCampaignStart();
    const auto teacher = loadWholeCombatTeacher(teacherPath, sims, true);
    const auto targetSpec = nlohmann::json::parse(std::ifstream(targetPath));
    const bool directSnapshotReplay = targetSpec.value("schema", std::string{})
        == "lizard_tail_direct_snapshot_replay_plan_v1";
    nlohmann::json selection;
    std::filesystem::path selectionPath;
    std::vector<nlohmann::json> replayTargets;
    nlohmann::json excludedTargets = nlohmann::json::array();
    if (directSnapshotReplay) {
        if (targetSpec.value("replayMode", std::string{}) != "persistent_snapshot_direct"
            || !targetSpec.contains("archivedTargetSelection")
            || !targetSpec.at("archivedTargetSelection").is_object()
            || !targetSpec.contains("excludedBurningEliteTargets")
            || !targetSpec.at("excludedBurningEliteTargets").is_array())
            throw std::runtime_error("invalid direct snapshot replay plan");
        if (targetSpec.value("baselineGitSha", std::string{}) != baselineSha
            || targetSpec.value("collectorGitSha", std::string{}) != collectorSha
            || targetSpec.value("collectorExecutableSha256", std::string{})
                != fileSha256(g_mainBinaryPath))
            throw std::runtime_error("direct replay plan collector or baseline provenance mismatch");
        if (!targetSpec.contains("nativeTeacherManifest")
            || !targetSpec.at("nativeTeacherManifest").is_object())
            throw std::runtime_error("direct replay plan is missing native teacher provenance");
        const auto planDirectory = std::filesystem::path(targetPath).parent_path();
        auto resolvePlanPath = [&](const nlohmann::json &artifact) {
            std::filesystem::path path = artifact.at("path").get<std::string>();
            if (path.is_relative()) path = planDirectory / path;
            return std::filesystem::weakly_canonical(path);
        };
        const auto plannedTeacherPath = resolvePlanPath(targetSpec.at("nativeTeacherManifest"));
        if (plannedTeacherPath != std::filesystem::weakly_canonical(teacherPath)
            || fileSha256(plannedTeacherPath.string())
                != targetSpec.at("nativeTeacherManifest").at("sha256").get<std::string>()
            || targetSpec.at("nativeTeacherManifest").value("identity", std::string{}) != teacher.id
            || teacher.specification.value("git_sha", std::string{}) != collectorSha
            || teacher.specification.value("executable_sha256", std::string{})
                != fileSha256(g_mainBinaryPath))
            throw std::runtime_error("direct replay plan native teacher provenance mismatch");
        selectionPath = targetSpec.at("archivedTargetSelection").at("path").get<std::string>();
        if (selectionPath.is_relative())
            selectionPath = planDirectory / selectionPath;
        selectionPath = std::filesystem::weakly_canonical(selectionPath);
        if (!std::filesystem::is_regular_file(selectionPath)
            || fileSha256(selectionPath.string()) != targetSpec.at("archivedTargetSelection").at("sha256").get<std::string>())
            throw std::runtime_error("direct replay plan does not resolve to its pinned archived target selection");
        selection = nlohmann::json::parse(std::ifstream(selectionPath));
        if (selection.value("schema", std::string{}) != "lizard_tail_risk_target_selection_v1"
            || !selection.contains("targets") || !selection.at("targets").is_array())
            throw std::runtime_error("direct replay plan points to an invalid archived target selection");

        static const std::array<std::pair<long long, int>, 9> expectedExclusions = {{
            {4201016, 12}, {4201026, 5}, {4201030, 12}, {4201031, 20},
            {4201055, 20}, {4201070, 4}, {4201089, 16}, {4201103, 14},
            {4201113, 6}
        }};
        std::set<std::pair<long long, int>> excluded;
        for (const auto &item : targetSpec.at("excludedBurningEliteTargets")) {
            if (!item.is_object() || item.size() != 2 || !item.contains("sourceSeed")
                || !item.contains("fightIdx"))
                throw std::runtime_error("direct replay plan has malformed excluded target identity");
            excluded.emplace(item.at("sourceSeed").get<long long>(), item.at("fightIdx").get<int>());
        }
        const std::set<std::pair<long long, int>> expected(expectedExclusions.begin(), expectedExclusions.end());
        if (excluded != expected || excluded.size() != targetSpec.at("excludedBurningEliteTargets").size())
            throw std::runtime_error("direct replay plan burning-elite exclusions differ from the preregistered target set");
        for (const auto &target : selection.at("targets")) {
            const auto identity = std::make_pair(target.at("sourceSeed").get<long long>(),
                                                 target.at("fightIdx").get<int>());
            const bool burning = target.at("predictorInput").at("globals").at("isBurningElite").get<bool>();
            if (excluded.count(identity)) {
                if (!burning) throw std::runtime_error("direct replay exclusion is not an archived burning-elite target");
                excludedTargets.push_back({{"sourceSeed", identity.first},
                                           {"fightIdx", identity.second}});
            } else {
                if (burning) throw std::runtime_error("direct replay found an unregistered burning-elite target");
                replayTargets.push_back(target);
            }
        }
        if (excluded.size() != expectedExclusions.size()
            || excludedTargets.size() != expectedExclusions.size()
            || replayTargets.size() != static_cast<std::size_t>(nSeeds)
            || selection.at("targets").size() != replayTargets.size() + excludedTargets.size())
            throw std::runtime_error("direct replay plan does not partition the archived targets exactly");
    } else {
        selectionPath = std::filesystem::weakly_canonical(targetPath);
        selection = targetSpec;
        if (!selection.contains("targets") || !selection.at("targets").is_array())
            throw std::runtime_error("targeted Lizard pilot selection lacks targets");
        replayTargets = selection.at("targets").get<std::vector<nlohmann::json>>();
    }
    if (selection.value("schema", std::string{}) != "lizard_tail_risk_target_selection_v1" ||
        replayTargets.size() != static_cast<std::size_t>(nSeeds))
        throw std::runtime_error("targeted Lizard pilot selection schema/count mismatch");
    if (!selection.contains("stateSelection") || !selection["stateSelection"].is_string() ||
        selection["stateSelection"].get<std::string>().empty())
        throw std::runtime_error("targeted Lizard pilot requires a frozen state-selection label");
    const std::string stateSelection = directSnapshotReplay
        ? "direct_archived_snapshot_replay_nonburning_subset_v1"
        : selection["stateSelection"].get<std::string>();
    const long long seedOffset = replayTargets.front().at("sourceSeed").get<long long>();
    std::vector<long long> targetSeeds;
    targetSeeds.reserve(nSeeds);
    for (const auto &target : replayTargets)
        targetSeeds.push_back(target.at("sourceSeed").get<long long>());
    if (!std::is_sorted(targetSeeds.begin(), targetSeeds.end()) ||
        std::adjacent_find(targetSeeds.begin(), targetSeeds.end()) != targetSeeds.end())
        throw std::runtime_error("target selection source seeds must be unique and ascending");
    if (directSnapshotReplay) {
        std::vector<long long> plannedSeeds;
        for (const auto &source : targetSpec.at("sourceSelection").at("replaySourceSeeds"))
            plannedSeeds.push_back(source.get<long long>());
        if (plannedSeeds != targetSeeds)
            throw std::runtime_error("direct replay source list differs from the preregistered plan");
    }
    std::vector<nlohmann::json> pairRows(nSeeds);
    std::vector<int> completedByTarget(nSeeds, 0);
    std::vector<std::string> errors(nSeeds);
    std::filesystem::path checkpointDirectory;
    std::string directPlanSha;
    std::string teacherManifestSha;
    std::string producerExecutableSha;
    int resumedPairCount = 0;
#ifndef _WIN32
    struct CheckpointRunLock {
        int descriptor = -1;
        explicit CheckpointRunLock(const std::filesystem::path &path) {
            descriptor = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
            if (descriptor < 0)
                throw std::runtime_error("cannot open direct replay lock: " + path.string());
            if (::flock(descriptor, LOCK_EX | LOCK_NB) != 0) {
                const int savedError = errno;
                ::close(descriptor);
                descriptor = -1;
                throw std::runtime_error("another direct replay collector holds lock "
                                         + path.string() + ": " + std::strerror(savedError));
            }
        }
        ~CheckpointRunLock() {
            if (descriptor >= 0) {
                ::flock(descriptor, LOCK_UN);
                ::close(descriptor);
            }
        }
    };
    std::unique_ptr<CheckpointRunLock> checkpointRunLock;
#endif
    auto writeTextFile = [](const std::filesystem::path &path, const std::string &text) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file) throw std::runtime_error("cannot open temporary output: " + path.string());
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file) throw std::runtime_error("cannot flush temporary output: " + path.string());
        file.close();
        if (!file) throw std::runtime_error("cannot close temporary output: " + path.string());
#ifndef _WIN32
        const int descriptor = ::open(path.c_str(), O_RDONLY);
        if (descriptor < 0)
            throw std::runtime_error("cannot open temporary output for sync: " + path.string());
        const int syncResult = ::fsync(descriptor);
        const int closeResult = ::close(descriptor);
        if (syncResult != 0 || closeResult != 0)
            throw std::runtime_error("cannot durably sync temporary output: " + path.string());
#endif
    };
    auto renameCompletedFile = [](const std::filesystem::path &temporary,
                                  const std::filesystem::path &destination) {
        std::error_code error;
        std::filesystem::rename(temporary, destination, error);
        if (error)
            throw std::runtime_error("atomic rename failed for " + destination.string()
                                     + ": " + error.message());
#if defined(__linux__)
        auto parent = destination.parent_path();
        if (parent.empty()) parent = ".";
        const int directoryDescriptor = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY);
        if (directoryDescriptor < 0)
            throw std::runtime_error("cannot open output directory for sync: " + parent.string());
        const int syncResult = ::fsync(directoryDescriptor);
        const int closeResult = ::close(directoryDescriptor);
        if (syncResult != 0 || closeResult != 0)
            throw std::runtime_error("cannot durably sync output directory: " + parent.string());
#endif
    };
    auto retainOrCreateFinalFile = [&](const std::filesystem::path &temporary,
                                       const std::filesystem::path &destination) {
        if (std::filesystem::exists(destination)) {
            if (fileSha256(temporary.string()) != fileSha256(destination.string())) {
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
                throw std::runtime_error("refusing to overwrite different completed output: "
                                         + destination.string());
            }
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return;
        }
        renameCompletedFile(temporary, destination);
    };
    auto checkpointPathFor = [&](int index) {
        const long long sourceSeed = targetSeeds.at(index);
        const int fightIdx = replayTargets.at(index).at("fightIdx").get<int>();
        return checkpointDirectory / ("source_" + std::to_string(sourceSeed)
                                      + "_fight_" + std::to_string(fightIdx) + ".json");
    };
    auto validateCheckpointRow = [&](const nlohmann::json &row, int index) {
        const auto &target = replayTargets.at(index);
        const long long sourceSeed = targetSeeds.at(index);
        const int fightIdx = target.at("fightIdx").get<int>();
        if (!row.is_object() || !row.contains("pair") || !row.contains("noTail")
            || !row.contains("activeTail") || !row.at("pair").is_object())
            throw std::runtime_error("checkpoint pair row has an invalid shape");
        const auto &pairMeta = row.at("pair");
        if (pairMeta.value("sourceSeed", std::numeric_limits<long long>::min()) != sourceSeed
            || pairMeta.value("fightIdx", std::numeric_limits<int>::min()) != fightIdx
            || pairMeta.value("replayMode", std::string{}) != "direct_archived_snapshot"
            || pairMeta.value("sourceStateFingerprint", std::string{})
                != target.at("preState").dump())
            throw std::runtime_error("checkpoint target identity or archived state mismatch");
        const auto &noTailRow = row.at("noTail");
        const auto &activeTailRow = row.at("activeTail");
        for (const auto *armRow : {&noTailRow, &activeTailRow})
            if (!armRow->is_object()
                || armRow->value("sourceSeed", std::numeric_limits<long long>::min()) != sourceSeed
                || armRow->value("fightIdx", std::numeric_limits<int>::min()) != fightIdx
                || !armRow->contains("predictorInput")
                || !armRow->contains("transition"))
                throw std::runtime_error("checkpoint arm identity or predictor input missing");
        if (noTailRow.at("predictorInput") != target.at("predictorInput"))
            throw std::runtime_error("checkpoint no-Tail predictor input differs from archived target");
        auto strippedActiveInput = activeTailRow.at("predictorInput");
        if (!strippedActiveInput.is_object() || !strippedActiveInput.contains("relics")
            || !strippedActiveInput.at("relics").is_array())
            throw std::runtime_error("checkpoint active-Tail predictor input has an invalid shape");
        nlohmann::json activeRelics = nlohmann::json::array();
        int injectedTailCount = 0;
        for (const auto &relic : strippedActiveInput.at("relics")) {
            if (relic.value("relicId", -1) == static_cast<int>(RelicId::LIZARD_TAIL)) {
                if (relic.value("data", -1) != 1)
                    throw std::runtime_error("checkpoint active-Tail predictor input has the wrong Tail data");
                ++injectedTailCount;
            } else {
                activeRelics.push_back(relic);
            }
        }
        if (injectedTailCount != 1)
            throw std::runtime_error("checkpoint active-Tail predictor input lacks exactly one injected Tail");
        strippedActiveInput["relics"] = std::move(activeRelics);
        if (strippedActiveInput != target.at("predictorInput"))
            throw std::runtime_error("checkpoint active-Tail predictor input differs beyond injected Tail");
        const auto &noTailTransition = noTailRow.at("transition");
        if (noTailTransition.is_object()
            && noTailTransition.at("pre") != target.at("preState"))
            throw std::runtime_error("checkpoint no-Tail pre-state differs from archived snapshot");
    };

    if (directSnapshotReplay) {
        directPlanSha = fileSha256(targetPath);
        teacherManifestSha = fileSha256(teacherPath);
        producerExecutableSha = fileSha256(g_mainBinaryPath);
        checkpointDirectory = std::filesystem::path(outfile + ".checkpoints");
        std::filesystem::create_directories(checkpointDirectory);
#ifndef _WIN32
        checkpointRunLock = std::make_unique<CheckpointRunLock>(
            checkpointDirectory / ".collector.lock");
#endif
        for (int s = 0; s < nSeeds; ++s) {
            const auto checkpointPath = checkpointPathFor(s);
            if (!std::filesystem::exists(checkpointPath)) continue;
            std::ifstream checkpointFile(checkpointPath, std::ios::binary);
            if (!checkpointFile)
                throw std::runtime_error("cannot read pair checkpoint: " + checkpointPath.string());
            const auto checkpoint = nlohmann::json::parse(checkpointFile);
            if (checkpoint.value("schema", std::string{})
                    != "lizard_direct_snapshot_pair_checkpoint_v1"
                || checkpoint.value("planSha256", std::string{}) != directPlanSha
                || checkpoint.value("teacherManifestSha256", std::string{}) != teacherManifestSha
                || checkpoint.value("collectorGitSha", std::string{}) != collectorSha
                || checkpoint.value("producerExecutableSha256", std::string{})
                    != producerExecutableSha
                || checkpoint.value("simulationBudget", -1) != sims
                || checkpoint.value("ascension", -1) != asc
                || checkpoint.value("sourceSeed", std::numeric_limits<long long>::min())
                    != targetSeeds.at(s)
                || checkpoint.value("fightIdx", std::numeric_limits<int>::min())
                    != replayTargets.at(s).at("fightIdx").get<int>()
                || !checkpoint.contains("pairRow"))
                throw std::runtime_error("pair checkpoint provenance mismatch: "
                                         + checkpointPath.string());
            const auto &row = checkpoint.at("pairRow");
            validateCheckpointRow(row, s);
            const auto payloadPath = std::filesystem::path(checkpointPath.string() + ".verify.tmp");
            writeTextFile(payloadPath, row.dump());
            const auto payloadSha = fileSha256(payloadPath.string());
            std::error_code ignored;
            std::filesystem::remove(payloadPath, ignored);
            if (checkpoint.value("pairRowSha256", std::string{}) != payloadSha)
                throw std::runtime_error("pair checkpoint payload checksum mismatch: "
                                         + checkpointPath.string());
            pairRows[s] = row;
            completedByTarget[s] = 1;
            ++resumedPairCount;
        }
        std::cout << "lizard direct-snapshot resume loaded=" << resumedPairCount
                  << '/' << nSeeds << " checkpoint_directory="
                  << checkpointDirectory.string() << std::endl;
    }
    std::atomic<int> completedPairCount{resumedPairCount};
    const auto collectionStart = std::chrono::steady_clock::now();
    #pragma omp parallel for schedule(dynamic)
    for (int s = 0; s < nSeeds; ++s) {
        if (completedByTarget[s]) continue;
#ifdef _OPENMP
        const int workerCount = omp_get_num_threads();
#else
        const int workerCount = 1;
#endif
        const auto pairStart = std::chrono::steady_clock::now();
        try {
            const auto &target = replayTargets[s];
            const long long sourceSeed = targetSeeds.at(s);
            nlohmann::json pairMeta;
            const nlohmann::json pair = directSnapshotReplay
                ? runActiveLizardPairFromSnapshot(sourceSeed, sims, asc, teacher, target, pairMeta)
                : runActiveLizardPairSeed(sourceSeed, sims, asc, teacher, target, pairMeta);
            if (pair.contains("noTail") && pair.contains("activeTail")) {
                pairRows[s] = nlohmann::json({{"pair", pairMeta}, {"noTail", pair["noTail"]},
                                              {"activeTail", pair["activeTail"]}});
                if (directSnapshotReplay) {
                    validateCheckpointRow(pairRows[s], s);
                    const auto checkpointPath = checkpointPathFor(s);
                    const auto payloadPath = std::filesystem::path(checkpointPath.string()
                                                                   + ".payload.tmp");
                    const std::string pairRowText = pairRows[s].dump();
                    writeTextFile(payloadPath, pairRowText);
                    const auto pairRowSha = fileSha256(payloadPath.string());
                    const auto checkpoint = nlohmann::json({
                        {"schema", "lizard_direct_snapshot_pair_checkpoint_v1"},
                        {"planSha256", directPlanSha},
                        {"teacherManifestSha256", teacherManifestSha},
                        {"collectorGitSha", collectorSha},
                        {"producerExecutableSha256", producerExecutableSha},
                        {"simulationBudget", sims}, {"ascension", asc},
                        {"sourceSeed", sourceSeed},
                        {"fightIdx", target.at("fightIdx")},
                        {"pairRowSha256", pairRowSha}, {"pairRow", pairRows[s]}
                    });
                    const auto temporaryCheckpointPath = std::filesystem::path(
                        checkpointPath.string() + ".tmp");
                    writeTextFile(temporaryCheckpointPath, checkpoint.dump(2) + "\n");
                    renameCompletedFile(temporaryCheckpointPath, checkpointPath);
                    std::error_code ignored;
                    std::filesystem::remove(payloadPath, ignored);
                }
                completedByTarget[s] = 1;
                if (directSnapshotReplay) {
                    const int completed = completedPairCount.fetch_add(1) + 1;
                    const auto pairElapsed = std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now() - pairStart).count();
                    const auto totalElapsed = std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now() - collectionStart).count();
                    #pragma omp critical(lizard_pair_progress_log)
                    {
                        std::cout << "lizard pair completed=" << completed << '/' << nSeeds
                                  << " source=" << sourceSeed
                                  << " fight=" << target.at("fightIdx")
                                  << " pair_elapsed_s=" << pairElapsed
                                  << " total_elapsed_s=" << totalElapsed
                                  << " omp_threads=" << workerCount
                                  << " checkpoint=" << checkpointPathFor(s).string()
                                  << std::endl;
                    }
                }
            } else {
                errors[s] = "selected fight not found or source trajectory incomplete";
            }
        } catch (const std::exception &error) {
            errors[s] = error.what();
            #pragma omp critical(lizard_pair_progress_log)
            {
                std::cout << "lizard pair failed source=" << targetSeeds.at(s)
                          << " error=" << errors[s] << std::endl;
            }
        }
    }
    for (int s = 0; s < nSeeds; ++s) {
        if (!errors[s].empty())
            throw std::runtime_error("targeted Lizard pair failed for source "
                                     + std::to_string(targetSeeds[s]) + ": " + errors[s]);
    }
    long long pairs = 0;
    if (directSnapshotReplay) {
        if (completedPairCount.load() != nSeeds)
            throw std::runtime_error("direct snapshot replay ended without all pair checkpoints");
        const auto outputTemporary = std::filesystem::path(outfile + ".assembling.tmp");
        std::ofstream f(outputTemporary, std::ios::binary | std::ios::trunc);
        if (!f) throw std::runtime_error("paired Lizard pilot: cannot open assembled output");
        for (int s = 0; s < nSeeds; ++s) {
            if (!completedByTarget[s])
                throw std::runtime_error("direct snapshot replay is missing a completed target checkpoint");
            f << pairRows[s].dump() << '\n';
            ++pairs;
        }
        f.flush();
        if (!f) throw std::runtime_error("paired Lizard pilot: cannot flush assembled output");
        f.close();
        if (!f) throw std::runtime_error("paired Lizard pilot: cannot close assembled output");
        retainOrCreateFinalFile(outputTemporary, outfile);
    } else {
        std::ofstream f(outfile);
        if (!f) throw std::runtime_error("paired Lizard pilot: cannot open output");
        for (int s = 0; s < nSeeds; ++s) {
            if (!completedByTarget[s]) continue;
            f << pairRows[s].dump() << '\n';
            ++pairs;
        }
        f.close();
    }
    const int completed = static_cast<int>(pairs);
    if (!directSnapshotReplay) producerExecutableSha = fileSha256(g_mainBinaryPath);
    nlohmann::json manifest = {
        {"schema", directSnapshotReplay
             ? "lizard_tail_direct_snapshot_paired_transition_diagnostic_v1"
             : "lizard_tail_targeted_paired_transition_pilot_v1"},
        {"rowSchemaVersion", one_combat::COMBAT_TRANSITION_ROW_SCHEMA},
        {"predictorInputSchemaVersion", one_combat::CombatPredictorInputV1::SCHEMA},
        {"predictorInputFieldSchemaHash", one_combat::combatPredictorInputFieldSchemaHash()},
        {"format", "jsonl"}, {"producerGitSha", collectorSha},
        {"producerExecutableSha256", producerExecutableSha},
        {"baselineGitSha", baselineSha}, {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()},
        {"combatTeacherManifestSha256", fileSha256(teacherPath)},
        {"seedSpec", {{"start", seedOffset}, {"count", nSeeds}}},
        {"sourceSeeds", targetSeeds},
        {"targetSelection", {{"path", selectionPath.string()},
                               {"sha256", fileSha256(selectionPath.string())}}},
        {"jsonl", {{"path", std::filesystem::absolute(outfile).string()},
                     {"sha256", fileSha256(outfile)}}},
        {"integrity", {{"requestedSeeds", nSeeds}, {"completedSeeds", completed},
                        {"quarantinedSeeds", nSeeds - completed}, {"pairs", pairs}}},
        {"protocol", {{"samePrecombatContext", true}, {"sameSilverSearchRngSeed", true},
                       {"ordinaryBranchLizard", "absent"},
                       {"interventionBranchLizard", "active_data_1"},
                       {"stateSelection", stateSelection},
                       {"markOfBloom", "eligible_states_excluded"},
                       {"sourceTrajectory", directSnapshotReplay
                            ? "not_replayed_direct_snapshot"
                            : "untouched_normal_policy"}}}
    };
    if (directSnapshotReplay) {
        manifest["directReplayPlan"] = {
            {"path", std::filesystem::absolute(targetPath).string()},
            {"sha256", fileSha256(targetPath)},
            {"mode", "persistent_snapshot_direct"},
            {"excludedBurningEliteTargets", std::move(excludedTargets)}
        };
        manifest["pairCheckpointing"] = {
            {"schema", "lizard_direct_snapshot_pair_checkpoint_v1"},
            {"directory", std::filesystem::absolute(checkpointDirectory).string()},
            {"atomicWritePerCompletedPair", true},
            {"exclusiveCollectorLock", true},
            {"resumeValidatesPlanTeacherCollectorAndRowChecksum", true}
        };
    }
    const std::string manifestPath = outfile + ".manifest.json";
    if (directSnapshotReplay) {
        const std::string manifestText = manifest.dump(2) + "\n";
        const auto manifestTemporary = std::filesystem::path(manifestPath + ".tmp");
        writeTextFile(manifestTemporary, manifestText);
        retainOrCreateFinalFile(manifestTemporary, manifestPath);
    } else {
        std::ofstream mf(manifestPath);
        if (!mf) throw std::runtime_error("paired Lizard pilot: cannot write manifest");
        mf << manifest.dump(2) << '\n';
    }
    std::cout << "combattransitionlizardpairgen teacher=" << teacher.id
              << " completed=" << completed << '/' << nSeeds << " pairs=" << pairs
              << " -> " << outfile << '\n';
    writeTrainingProvenance(outfile, "combattransitionlizardtargetpairgen", nSeeds,
                            completed, nSeeds - completed,
                            g_trainingHealthFailures.load(), pairs, seedOffset, sims, asc);
}

int activeLizardTransitionSelfTest() {
    GameContext forcedTail(CharacterClass::IRONCLAD, 920260922u, 0);
    if (!installRunForcedRelic(forcedTail, RelicId::LIZARD_TAIL) ||
        forcedTail.relics.getRelicValue(RelicId::LIZARD_TAIL) != 1)
        throw std::runtime_error("active Lizard selftest: forced Tail was not initialized active");
    BattleContext forcedTailBattle;
    forcedTailBattle.init(forcedTail, MonsterEncounter::CULTIST);
    if (!forcedTailBattle.player.hasRelic<RelicId::LIZARD_TAIL>())
        throw std::runtime_error("active Lizard selftest: forced Tail missing from battle state");

    GameContext forcedAnchor(CharacterClass::IRONCLAD, 920260921u, 0);
    if (!installRunForcedRelic(forcedAnchor, RelicId::ANCHOR) ||
        forcedAnchor.relics.getRelicValue(RelicId::ANCHOR) != 0)
        throw std::runtime_error("active Lizard selftest: ordinary forced relic data changed");

    GameContext source(CharacterClass::IRONCLAD, 920260923u, 0);
    source.screenState = ScreenState::BATTLE;
    source.curRoom = Room::MONSTER;
    source.info.encounter = MonsterEncounter::CULTIST;
    const std::string sourceFingerprint = one_combat::combatTransitionFingerprint(source);
    GameContext shadow = detachedCounterfactualCopy(source);
    shadow.obtainRelic(RelicId::LIZARD_TAIL);
    if (shadow.relics.getRelicValue(RelicId::LIZARD_TAIL) != 1 ||
        source.hasRelic(RelicId::LIZARD_TAIL) ||
        one_combat::combatTransitionFingerprint(source) != sourceFingerprint)
        throw std::runtime_error("active Lizard selftest: acquire/shadow isolation failed");

    GameContext restored(CharacterClass::IRONCLAD, 920260924u, 0);
    restored.screenState = ScreenState::BATTLE;
    restored.curRoom = Room::MONSTER;
    restored.info.encounter = MonsterEncounter::CULTIST;
    installDirectSnapshotPostBattleAction(restored);
    BattleContext restoredVictory;
    restoredVictory.init(restored, MonsterEncounter::CULTIST);
    restoredVictory.outcome = Outcome::PLAYER_VICTORY;
    restoredVictory.exitBattle(restored);
    if (restored.screenState != ScreenState::REWARDS)
        throw std::runtime_error("active Lizard selftest: direct snapshot victory continuation failed");

    // The archived event snapshot does not carry curEvent or its transient
    // option callback. Its victory continuation must go directly to the map;
    // calling afterBattle() here would recurse through regainControl().
    GameContext restoredEvent(CharacterClass::IRONCLAD, 920260925u, 0);
    restoredEvent.screenState = ScreenState::BATTLE;
    restoredEvent.curRoom = Room::EVENT;
    restoredEvent.curEvent = Event::INVALID;
    restoredEvent.info.encounter = MonsterEncounter::CULTIST;
    installDirectSnapshotPostBattleAction(restoredEvent);
    BattleContext restoredEventVictory;
    restoredEventVictory.init(restoredEvent, MonsterEncounter::CULTIST);
    restoredEventVictory.outcome = Outcome::PLAYER_VICTORY;
    restoredEventVictory.exitBattle(restoredEvent);
    if (restoredEvent.screenState != ScreenState::MAP_SCREEN
        || restoredEvent.regainControlAction != nullptr)
        throw std::runtime_error("active Lizard selftest: event snapshot victory continuation failed");

    GameContext fairy = detachedCounterfactualCopy(shadow);
    fairy.potions[0] = Potion::FAIRY_POTION;
    fairy.potionCount = 1;
    BattleContext fairyBattle;
    fairyBattle.init(fairy, MonsterEncounter::CULTIST);
    fairyBattle.player.curHp = 1;
    fairyBattle.player.wouldDie(fairyBattle);
    if (fairyBattle.player.curHp <= 0 ||
        fairyBattle.potions[0] != Potion::EMPTY_POTION_SLOT ||
        !fairyBattle.player.hasRelic<RelicId::LIZARD_TAIL>())
        throw std::runtime_error("active Lizard selftest: Fairy Potion precedence failed");

    GameContext lizardOnly = detachedCounterfactualCopy(shadow);
    BattleContext lizardBattle;
    lizardBattle.init(lizardOnly, MonsterEncounter::CULTIST);
    lizardBattle.player.curHp = 1;
    lizardBattle.player.wouldDie(lizardBattle);
    if (lizardBattle.player.curHp != std::max(1, lizardBattle.player.maxHp / 2) ||
        lizardBattle.player.hasRelic<RelicId::LIZARD_TAIL>())
        throw std::runtime_error("active Lizard selftest: native revival/consumption failed");

    GameContext bloom = detachedCounterfactualCopy(shadow);
    bloom.obtainRelic(RelicId::MARK_OF_THE_BLOOM);
    BattleContext bloomBattle;
    bloomBattle.init(bloom, MonsterEncounter::CULTIST);
    bloomBattle.player.curHp = 1;
    bloomBattle.player.wouldDie(bloomBattle);
    if (bloomBattle.player.curHp != 0 || bloomBattle.outcome != Outcome::PLAYER_LOSS ||
        !bloomBattle.player.hasRelic<RelicId::LIZARD_TAIL>())
        throw std::runtime_error("active Lizard selftest: Mark of the Bloom semantics failed");
    return 0;
}

void activeLizardCombatTransitionGen(
    int nSeeds, int sims, int asc, const std::string &outfile,
    long long seedOffset, const std::string &teacherPath,
    const std::string &baselineSha, const std::string &collectorSha) {
    if (sims != 10000)
        throw std::runtime_error("active Lizard collector requires exact-10k Silver");
    auto validSha = [](const std::string &s) {
        return s.size() == 40 && std::all_of(s.begin(), s.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
    };
    if (!validSha(baselineSha) || !validSha(collectorSha))
        throw std::runtime_error("active Lizard collector requires full baseline and collector SHAs");
    trainingCampaignStart();
    const auto teacher = loadWholeCombatTeacher(teacherPath, sims, true);
    std::ofstream f(outfile);
    if (!f) throw std::runtime_error("active Lizard collector: cannot open output");
    std::vector<nlohmann::json> activeRows;
    long long rows = 0;
    int completed = 0;
    for (int s = 0; s < nSeeds; ++s) {
        nlohmann::json seedRows = nlohmann::json::array();
        const std::string generated = runActiveLizardTransitionGenSeed(
            seedOffset + s, sims, asc, teacher, seedRows);
        f << generated;
        f.flush();
        rows += std::count(generated.begin(), generated.end(), '\n');
        if (!generated.empty()) {
            activeRows.insert(activeRows.end(), seedRows.begin(), seedRows.end());
            ++completed;
        }
    }
    f.close();
    const auto producerExecutableSha = fileSha256(g_mainBinaryPath);
    nlohmann::json manifest = {
        {"schemaVersion", one_combat::CombatTransitionRecord::SCHEMA},
        {"rowSchemaVersion", one_combat::COMBAT_TRANSITION_ROW_SCHEMA},
        {"predictorInputSchemaVersion", one_combat::CombatPredictorInputV1::SCHEMA},
        {"predictorInputFieldSchemaHash", one_combat::combatPredictorInputFieldSchemaHash()},
        {"format", "jsonl"}, {"producerGitSha", collectorSha},
        {"producerExecutableSha256", producerExecutableSha},
        {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()},
        {"seedSpec", {{"start", seedOffset}, {"count", nSeeds}}},
        {"csv", {{"path", std::filesystem::absolute(outfile).string()},
                  {"sha256", fileSha256(outfile)}}},
        {"integrity", {{"requestedSeeds", nSeeds}, {"completedSeeds", completed},
                        {"quarantinedSeeds", nSeeds - completed}, {"rows", rows}}},
        {"lizardIntervention", {{"schema", "active_lizard_shadow_intervention_v1"},
                                 {"activeLizard", true},
                                 {"baselineGitSha", baselineSha},
                                 {"collectorGitSha", collectorSha},
                                 {"collectorExecutableSha256", producerExecutableSha},
                                 {"teacherId", teacher.id},
                                 {"teacherManifestSha256", fileSha256(teacherPath)},
                                 {"teacherGitSha", teacher.specification.at("git_sha")},
                                 {"teacherExecutableSha256", teacher.specification.at("executable_sha256")},
                                 {"teacherModelArtifacts", teacher.specification.at("model_artifacts")},
                                 {"predictorInputFieldSchemaHash", one_combat::combatPredictorInputFieldSchemaHash()},
                                 {"sourceSeedStart", seedOffset},
                                 {"sourceSeedCount", nSeeds},
                                 {"activeLizardRows", activeRows},
                                 {"sourceTrajectory", "untouched_normal_policy"},
                                 {"markOfBloomRows", "excluded"}}}
    };
    const std::string manifestPath = outfile + ".manifest.json";
    std::ofstream mf(manifestPath);
    if (!mf) throw std::runtime_error("active Lizard collector: cannot write manifest");
    mf << manifest.dump(2) << '\n';
    std::cout << "combattransitionlizardgen teacher=" << teacher.id << " completed="
              << completed << '/' << nSeeds << " quarantined=" << nSeeds - completed
              << " rows=" << rows << " -> " << outfile << '\n';
    writeTrainingProvenance(outfile, "combattransitionlizardgen", nSeeds, completed,
                            nSeeds - completed, g_trainingHealthFailures.load(),
                            rows, seedOffset, sims, asc);
}
