// combatevalgen: runCombatEvalGenSeed, combatEvalGen and its selftests.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

CombatEvalSeedResult runCombatEvalGenSeed(std::uint64_t seed, int sims, int asc,
                                                 const WholeCombatTeacher &teacher,
                                                 bool captureCombat,
                                                 VwinCollector *vwin,
                                                 const VwinBranchStart *branch,
                                                 bool forceMissingCombatDecisionHookForTest) {
    trainingRunStart();
    const int sourceHealthFailures = search::g_simHealthFailureCount;
    GameContext gc = branch
        ? detachedCounterfactualCopy(*branch->decision->pre)
        : GameContext(CharacterClass::IRONCLAD, seed, asc);
    search::ScumSearchAgent2 agent;
    if (branch) {
        agent = branch->decision->agentAfter;
    } else {
        agent.simulationCountBase = sims;
        agent.rng = std::default_random_engine(seed);
    }
    PathHistory path;
    int fightIdx = 0;
    if (branch) {
        path = branch->decision->path;
        one_combat::restoreOocPolicyThreadState(branch->decision->policyAfter);
        fightIdx = branch->decision->fightIdx;
    } else {
        one_combat::resetPathPolicyState();
        t_actFightProbeDecisionIdx = 0;
        t_tokCheckPending = g_oocStrategicTokCheck;
        t_shopV = true;
    }
    t_curPath = &path;
    std::ostringstream out; bool sourceValid = true;
    int invalidCombatRows = 0;
    bool fatalFailure = false;
    if (vwin) {
        vwin->sourceSeed = seed;
        vwin->fightIdx = fightIdx;
        vwin->decisionIdx = branch ? branch->decision->decisionIdx + 1 : 0;
        vwin->mapRowIdx = 0;
        vwin->rawRowIdx = 0;
        vwin->pendingAction.reset();
        vwin->pendingRawIndex = -1;
        vwin->rawCaptureCount = 0;
        vwin->winCount = 0;
        if (branch) {
            VwinDecisionRow row;
            row.branchId = vwin->branchId;
            row.deviationIdx = vwin->deviationIdx;
            row.decisionIdx = branch->decision->decisionIdx;
            row.act = gc.act;
            row.floor = gc.floorNum;
            row.screen = static_cast<int>(gc.screenState);
            row.type = branch->decision->type;
            row.chosenKey = branch->option.key;
            row.supported = row.complete = true;
            for (const auto &option : branch->decision->options)
                row.candidateKeys.push_back(option.key);
            vwin->decisions.push_back(std::move(row));
            if (gc.screenState == ScreenState::MAP_SCREEN) {
                vwin->mapRows.push_back({vwin->branchId, vwin->deviationIdx,
                    vwin->mapRowIdx++, gc.act, gc.floorNum, gc.curMapNodeX,
                    gc.curMapNodeY, richRow(gc, path)});
            }
            vwin->trace.push_back("D:" + std::to_string(branch->decision->decisionIdx)
                                  + ":" + branch->option.key);
            if (branch->futureSeed && branch->redrawBeforeOption) {
                // GEN=2: the option's own randomness is part of the sampled
                // future. The redraw must leave the published screen intact.
                const auto rowBefore = richRow(gc, path);
                const auto screenBefore = vwinDecisionScreenContents(gc, branch->decision->options).dump();
                std::mt19937_64 future(*branch->futureSeed);
                one_combat::resampleCounterfactualFuture(gc, future);
                // The four HIDDEN_FUTURE rich fields (#397) read the redrawn
                // queues and may change; every other field must not.
                const auto split = [](const std::string &row) {
                    std::vector<std::string> cells;
                    std::stringstream in(row);
                    for (std::string cell; std::getline(in, cell, ',');) cells.push_back(cell);
                    return cells;
                };
                const auto names = split(richStateHeader());
                const auto before = split(rowBefore), after = split(richRow(gc, path));
                if (before.size() != names.size() || after.size() != names.size())
                    throw std::runtime_error("ooc cf pilot: rich row width mismatch");
                static const std::set<std::string> hiddenFuture = {
                    "nextEliteId", "nextFight0", "nextFight1", "nextFight2"};
                for (std::size_t i = 0; i < names.size(); ++i)
                    if (before[i] != after[i] && !hiddenFuture.count(names[i]))
                        throw std::runtime_error("ooc cf pilot: future redraw changed public feature "
                                                 + names[i]);
                if (vwinDecisionScreenContents(gc, branch->decision->options).dump() != screenBefore)
                    throw std::runtime_error("ooc cf pilot: future redraw changed the published decision screen");
            }
            const int healthBefore = search::g_simHealthFailureCount;
            auto previous = std::move(search::g_onGameActionExecute);
            search::g_onGameActionExecute = {};
            try {
                if (branch->option.mapPrimitive) {
                    search::GameAction(branch->option.primitiveBits).execute(gc);
                } else if (branch->option.semantic) {
                    const auto executed = search::executeOocSemanticAction(gc, *branch->option.semantic);
                    if (!executed.ok || executed.executedPrimitiveBits.empty())
                        throw std::runtime_error("vwin refresh: branch semantic action failed: "
                                                 + executed.error);
                    if (vwin->captureDecisionSink)
                        vwinCaptureForcedDecision(*vwin,
                            detachedCounterfactualCopy(*branch->decision->pre), path,
                            executed.executedPrimitiveBits, branch->decision->decisionIdx);
                } else {
                    throw std::runtime_error("vwin refresh: branch option has no executable action");
                }
                search::g_onGameActionExecute = std::move(previous);
            } catch (...) {
                search::g_onGameActionExecute = std::move(previous);
                throw;
            }
            if (healthBefore != search::g_simHealthFailureCount)
                throw std::runtime_error("vwin refresh: health failure during forced branch action");
            if (branch->horizon) branch->horizon->afterFeatures = richRow(gc, path);
            if (branch->futureSeed && !branch->redrawBeforeOption) {
                std::mt19937_64 future(*branch->futureSeed);
                one_combat::resampleCounterfactualFuture(gc, future);
            }
        }
    }

    if (branch && vwin)
        vwinResumeContinuation(*branch->decision, *vwin, gc, path, agent);

    auto finishPendingDecision = [&] {
        if (!vwin || !vwin->pendingAction) return;
        auto pending = std::move(*vwin->pendingAction);
        vwin->pendingAction.reset();
        vwinFinishDecision(*vwin, std::move(pending), agent,
                           one_combat::captureOocPolicyThreadState());
    };

    while (gc.outcome == GameOutcome::UNDECIDED) {
        path.update(gc);
        if (branch && branch->horizon && branch->horizon->fullRun && !branch->horizon->mapRecorded
            && gc.screenState == ScreenState::MAP_SCREEN) {
            auto &h = *branch->horizon;
            h.mapRecorded = true;
            h.mapAct = gc.act;
            h.mapFloor = gc.floorNum;
            h.mapFeatures = richRow(gc, path);
        }
        if (gc.screenState == ScreenState::BATTLE) {
            const int act = gc.act, floor = gc.floorNum, room = (int)gc.curRoom;
            const MonsterEncounter encounter = gc.info.encounter;
            const int encounterIndex = static_cast<int>(encounter);
            const bool representableEncounter = encounterIndex >= 0 && encounterIndex < static_cast<int>(sizeof(monsterEncounterStrings) / sizeof(monsterEncounterStrings[0]));
            const std::string features = captureCombat ? vFeatCsv(gc) : std::string{};
            int hooks = 0;
            const bool captureEntry = vwin && vwin->captureBoss
                && (gc.curRoom == Room::BOSS || vwin->captureAllCombatEntries);
            const bool captureActions = vwin && (vwin->captureRefresh || captureEntry);
            const int bossEntryIdx = captureEntry
                ? static_cast<int>(vwin->bossEntries.size()) : -1;
            if (captureActions) {
                agent.recordActions = true;
                agent.gameActionHistory.clear();
            }
            if (bossEntryIdx >= 0) {
                VwinBossEntry entry;
                entry.pre = std::make_unique<GameContext>(detachedCounterfactualCopy(gc));
                entry.path = path;
                entry.agent = agent;
                entry.policy = one_combat::captureOocPolicyThreadState();
                entry.fightIdx = fightIdx;
                entry.act = act;
                entry.floor = floor;
                entry.encounter = representableEncounter ? monsterEncounterStrings[encounterIndex] : "INVALID";
                entry.roomClass = combatEvalRoomClass(static_cast<Room>(room));
                vwin->bossEntries.push_back(std::move(entry));
            }
            BattleContext bc;
            const int healthBefore = search::g_simHealthFailureCount;
            std::unique_ptr<CombatEvalDecisionScope> decisionScope;
            if ((captureCombat || (vwin && vwin->captureBoss))
                && !forceMissingCombatDecisionHookForTest)
                decisionScope = std::make_unique<CombatEvalDecisionScope>(true);
            std::unique_ptr<one_combat::CombatTransitionRawObserverScope> rawScope;
            const int rawCaptureBefore = vwin ? vwin->rawCaptureCount : 0;
            const int preHp = gc.curHp, preMaxHp = gc.maxHp, prePotions = gc.potionCount, preGold = gc.gold;
            const int mapX = gc.curMapNodeX, mapY = gc.curMapNodeY;
            if (vwin && (vwin->captureRefresh || (vwin->captureRawCombatEntries && bossEntryIdx >= 0))) {
                rawScope = std::make_unique<one_combat::CombatTransitionRawObserverScope>(
                    [&](const BattleContext &ended, GameContext &raw) {
                        if (vwin->captureRawCombatEntries && bossEntryIdx >= 0) {
                            auto &entry = vwin->bossEntries[bossEntryIdx];
                            ++entry.rawCaptureCount;
                            if (!entry.rawPost) entry.rawPost = one_combat::captureCombatTransitionState(raw);
                        }
                        if (!vwin->captureRefresh || ended.outcome != Outcome::PLAYER_VICTORY) return;
                        VwinRawRow row;
                        row.branchId = vwin->branchId;
                        row.deviationIdx = vwin->deviationIdx;
                        row.rowIdx = vwin->rawRowIdx++;
                        row.act = act;
                        row.floor = floor;
                        row.mapX = mapX;
                        row.mapY = mapY;
                        row.roomClass = combatEvalRoomClass(static_cast<Room>(room));
                        row.encounter = representableEncounter ? monsterEncounterStrings[encounterIndex] : "INVALID";
                        row.features = richRow(raw, path);
                        row.actBoss = static_cast<Room>(room) == Room::BOSS ? 1 : 0;
                        row.preHp = preHp;
                        row.preMaxHp = preMaxHp;
                        row.prePotions = prePotions;
                        row.preGold = preGold;
                        vwin->rawRows.push_back(std::move(row));
                        vwin->pendingRawIndex = static_cast<int>(vwin->rawRows.size()) - 1;
                        ++vwin->rawCaptureCount;
                        ++vwin->winCount;
                    });
            }
            agent.playoutBattle(gc, bc);
            if (decisionScope) hooks = decisionScope->hooks;
            const bool initializationTerminal = !forceMissingCombatDecisionHookForTest && hooks == 0
                && bc.turn == 0 && bc.outcome != Outcome::UNDECIDED;
            const auto label = (captureCombat || (vwin && vwin->captureBoss))
                ? combatEvalTerminal(bc, encounter, hooks, healthBefore, search::g_simHealthFailureCount,
                                     initializationTerminal)
                : CombatEvalLabel{};
            const bool labelValid = captureCombat && label.labelValid;
            const bool healthOk = (captureCombat || (vwin && vwin->captureBoss))
                ? label.healthOk : search::g_simHealthFailureCount == healthBefore;
            if (vwin && captureActions) {
                for (const int bits : agent.gameActionHistory)
                    vwin->trace.push_back("A:" + std::to_string(fightIdx) + ":" + std::to_string(bits));
            }
            if (vwin && bossEntryIdx >= 0) {
                auto &entry = vwin->bossEntries.at(static_cast<std::size_t>(bossEntryIdx));
                entry.firstActionBits = agent.gameActionHistory.empty()
                    ? -1 : agent.gameActionHistory.front();
                entry.sourceWon = bc.outcome == Outcome::PLAYER_VICTORY ? 1
                    : bc.outcome == Outcome::PLAYER_LOSS ? 0 : -1;
                entry.terminalHp = bc.player.curHp;
                entry.signedOutcome = label.signedOutcome;
                entry.labelValid = label.labelValid;
            }
            if (captureCombat && (!vwin || vwin->captureRefresh)) {
                if (vwin && vwin->captureRefresh) {
                    out << seed << ',' << vwin->branchId << ',' << vwin->deviationIdx << ','
                        << fightIdx << ',' << act << ',' << floor << ','
                        << combatEvalRoomClass(static_cast<Room>(room)) << ','
                        << csvQuote(representableEncounter ? monsterEncounterStrings[encounterIndex] : "INVALID")
                        << ',' << teacher.id << ',' << richRow(gc, path) << ',';
                    label.write(out); out << '\n';
                } else {
                out << seed << ',' << fightIdx << ',' << act << ',' << floor << ',' << combatEvalRoomClass(static_cast<Room>(room)) << ','
                    << csvQuote(representableEncounter ? monsterEncounterStrings[encounterIndex] : "INVALID") << ',' << teacher.id << ',' << features << ',';
                label.write(out); out << '\n';
                }
            }
            // Keep every completed terminal as an auditable row.  A simulator
            // or hook failure cannot safely advance the run; ordinary
            // non-death terminations can be exited and the next fight may be
            // collected, while the contract/trainer excludes this row.
            if (captureCombat && !labelValid) { sourceValid = false; ++invalidCombatRows; }
            if ((captureCombat && !labelValid && (!healthOk || !hooks || !representableEncounter))
                || (vwin && (bc.outcome == Outcome::UNDECIDED || !healthOk))) {
                fatalFailure = true;
                search::g_onGameActionExecute = {}; t_curPath = nullptr;
                const int healthFailures = std::max(0, search::g_simHealthFailureCount - sourceHealthFailures);
                if (vwin) for (auto &entry : vwin->bossEntries) entry.sourceTrajectoryValid = false;
                if (vwin) vwin->combatRows = out.str();
                return {out.str(), seed, gc.outcome, gc.floorNum, gc.curHp, fightIdx + 1,
                        invalidCombatRows, healthFailures, false, false, false, fatalFailure};
            }
            bc.exitBattle(gc);
            decisionScope.reset();
            rawScope.reset();
            if (vwin && vwin->captureRefresh) {
                if (bc.outcome == Outcome::PLAYER_VICTORY
                    && vwin->rawCaptureCount != rawCaptureBefore + 1)
                    throw std::runtime_error("vwin refresh: victory did not produce exactly one WIN_RAW row");
                if (vwin->pendingRawIndex >= 0) {
                    vwin->rawRows.at(static_cast<std::size_t>(vwin->pendingRawIndex)).postAfterBattleHp = gc.curHp;
                    vwin->pendingRawIndex = -1;
                }
                vwin->trace.push_back("C:" + std::to_string(fightIdx) + ":"
                    + std::to_string(static_cast<int>(bc.outcome)) + ":"
                    + std::to_string(bc.player.curHp) + ":" + std::to_string(gc.curHp));
            }
            if (vwin && bossEntryIdx >= 0) {
                auto &entry = vwin->bossEntries.at(static_cast<std::size_t>(bossEntryIdx));
                entry.postAfterBattleHp = gc.curHp;
                if (vwin->captureRawCombatEntries && !entry.labelValid)
                    entry.labelValid = ctmTeacherA20ValidEscape(label.reason, entry.sourceWon,
                        entry.terminalHp, entry.rawPost, entry.rawCaptureCount);
            }
            if (captureActions) {
                agent.recordActions = false;
                agent.gameActionHistory.clear();
            }
            ++fightIdx;
            if (vwin) vwin->fightIdx = fightIdx;
            if (branch && branch->horizon) {
                auto &h = *branch->horizon;
                ++h.fights;
                if (static_cast<Room>(room) == Room::BOSS) {
                    const bool won = bc.outcome == Outcome::PLAYER_VICTORY;
                    if (won) ++h.bossesBeaten;
                    h.hp = gc.curHp; h.maxHp = gc.maxHp; h.act = act; h.floor = floor;
                    if (h.firstBossWon < 0) {
                        h.firstBossWon = won ? 1 : 0;
                        h.firstBossHp = won ? gc.curHp : 0;
                        h.firstBossMaxHp = gc.maxHp;
                        h.firstBossAct = act;
                    }
                    // Stop after the last horizon boss, on a loss, or when the
                    // run ends with this boss (act 3, keys off).
                    if (!won || h.bossesBeaten >= h.bosses || gc.outcome != GameOutcome::UNDECIDED) {
                        h.reached = true;
                        h.bossWon = won ? 1 : 0;
                        break;
                    }
                }
            }
        } else {
            if (!vwin || !vwin->captureRefresh) {
                // Same order as runFullRunOOC without live OOC MCTS: a pending Heart key, then
                // STS_OOC_HEART1 (student C), then the chain for choices it does not encode.
                // Before this, the policy specification recorded ooc_heart1 but the chain played.
                if (!search::heartKeyAction(gc, g_collectKeys) && one_combat::heart1::enabled()
                        && !one_combat::liveOocMctsEnabled() && one_combat::heart1::policyStep(gc)) {
                } else {
                    runFullRunOocPolicyStep(gc, agent, false, true);
                }
            } else {
                vwinRefreshRunPolicyStep(*vwin, gc, path, agent);
            }
        }
    }
    finishPendingDecision();
    if (vwin) vwinFinishDecisionSink(*vwin, nullptr, true);
    search::g_onCombatDecision = nullptr;
    t_curPath = nullptr;
    if (branch && branch->horizon && !branch->horizon->reached
        && gc.outcome == GameOutcome::PLAYER_LOSS) {
        auto &h = *branch->horizon;
        h.reached = h.diedBeforeBoss = true;
        h.bossWon = 0; h.hp = 0; h.maxHp = gc.maxHp; h.act = gc.act; h.floor = gc.floorNum;
    }
    if (branch && branch->horizon && branch->horizon->fullRun)
        branch->horizon->finalWon = combatEvalFinalWon(gc.outcome);
    const bool complete = gc.outcome != GameOutcome::UNDECIDED;
    const int healthFailures = std::max(0, search::g_simHealthFailureCount - sourceHealthFailures);
    const bool trajectoryValid = complete && healthFailures == 0 && !fatalFailure;
    if (vwin) for (auto &entry : vwin->bossEntries) entry.sourceTrajectoryValid = trajectoryValid;
    if (vwin) vwin->combatRows = out.str();
    return {out.str(), seed, gc.outcome, gc.floorNum, gc.curHp, fightIdx,
            invalidCombatRows, healthFailures, sourceValid, complete,
            trajectoryValid, fatalFailure};
}

int vwinRefreshFatalRunoutCountSelfTest(std::uint64_t seed, int sims) {
    if (sims < 1) throw std::runtime_error("vwin fatal runout selftest: SIMS must be positive");
    const auto savedActionHook = std::move(search::g_onGameActionExecute);
    const auto savedCombatHook = std::move(search::g_onCombatDecision);
    const auto savedPolicy = one_combat::captureOocPolicyThreadState();
    search::g_onGameActionExecute = {};
    search::g_onCombatDecision = {};

    CombatEvalSeedResult generated;
    try {
        const WholeCombatTeacher fixture{"vwin-fatal-runout-count-selftest",
                                         nlohmann::json::object()};
        generated = runCombatEvalGenSeed(seed, sims, 0, fixture, true, nullptr, nullptr, true);
    } catch (...) {
        search::g_onGameActionExecute = savedActionHook;
        search::g_onCombatDecision = savedCombatHook;
        one_combat::restoreOocPolicyThreadState(savedPolicy);
        throw;
    }
    search::g_onGameActionExecute = savedActionHook;
    search::g_onCombatDecision = savedCombatHook;
    one_combat::restoreOocPolicyThreadState(savedPolicy);

    const auto combatRows = static_cast<int>(std::count(generated.rows.begin(),
                                                         generated.rows.end(), '\n'));
    if (!generated.fatalFailure || generated.invalidCombatRows != 1 || combatRows != 1)
        throw std::runtime_error("vwin fatal runout selftest: fixture did not produce one fatal combat row");
    if (generated.fightCount != combatRows)
        throw std::runtime_error("vwin fatal runout selftest: runout fightCount differs from combat row count");
    std::cout << "vwin fatal runout contract: fatal fightCount matches its emitted combat row\n";
    return 0;
}

int oocPolicyParitySelfTest(std::uint64_t seed, int sims, int asc) {
    using OocAction = std::pair<int, std::uint32_t>;
    auto traceRun = [](const auto &run) {
        std::vector<OocAction> trace;
        auto previous = std::move(search::g_onGameActionExecute);
        search::g_onGameActionExecute = [&](std::uint32_t bits, const GameContext *target) {
            if (target) trace.emplace_back(static_cast<int>(target->screenState), bits);
        };
        const auto result = run();
        search::g_onGameActionExecute = std::move(previous);
        return std::make_pair(result, std::move(trace));
    };

    const auto normal = traceRun([&] {
        return runFullRunOOC(seed, sims, asc, false, true, false);
    });
    WholeCombatTeacher parityTeacher{"ooc-policy-parity", nlohmann::json::object()};
    const auto captured = traceRun([&] {
        return runCombatEvalGenSeed(seed, sims, asc, parityTeacher, false);
    });
    const auto &specialized = captured.first;
    const bool sameOutcome = normal.first.won == (specialized.finalOutcome == GameOutcome::PLAYER_VICTORY)
        && normal.first.floor == specialized.finalFloor
        && normal.first.hpEnd == specialized.finalHp;
    if (!sameOutcome || normal.second != captured.second) {
        std::cerr << "ooc policy parity failed: seed=" << seed
                  << " normal=(" << normal.first.won << ',' << normal.first.floor << ',' << normal.first.hpEnd
                  << ") specialized=(" << static_cast<int>(specialized.finalOutcome) << ',' << specialized.finalFloor
                  << ',' << specialized.finalHp << ") actions=" << normal.second.size()
                  << '/' << captured.second.size() << '\n';
        return 1;
    }
    std::cout << "ooc policy parity: seed=" << seed << " actions=" << normal.second.size()
              << " outcome=" << (normal.first.won ? "PLAYER_VICTORY" : "PLAYER_LOSS")
              << " floor=" << normal.first.floor << " hp=" << normal.first.hpEnd << "\n";
    return 0;
}


// Loader-only checks for the learned-stop teacher contract (#418). Runs no
// seeds: it installs Silver with production learned stopping and verifies
// which teacher specifications loadWholeCombatTeacher accepts.
int learnedStopTeacherSelfTest() {
    for (const auto &[name, value] : std::vector<std::pair<const char *, const char *>>{
             {"STS_FAIR", "1"}, {"STS_SEARCHER3", "0"}, {"STS_SILVER_SEARCH", "1"},
             {"STS_SILVER_EXACT_ROOT_BUDGETS", "0"}, {"STS_SILVER_REUSE_CAP_MODE", "allocated"},
             {"STS_SILVER_ADAPTIVE", "0"}, {"STS_SILVER_VNET_LEAF_DIRECT", "0"},
             {"STS_SILVER_LEARNED_STOP", "1"}})
        setenv(name, value, 1);
    unsetenv("STS_SILVER_LEARNED_STOP_THRESHOLD");
    unsetenv("STS_SILVER_LEARNED_STOP_BOSS_FALLBACK");
    unsetenv("STS_SILVER_LEARNED_STOP_BOSS_MAX");
    search::installNativeSilverBackend();
    const std::filesystem::path teacherPath = std::filesystem::temp_directory_path()
        / ("sts_learned_stop_teacher_" + trainingExecutableGitSha() + "_"
           + std::to_string(::getpid()) + ".json");
    const nlohmann::json base = {
        {"teacher_id", "learned-stop-selftest"},
        {"git_sha", trainingExecutableGitSha()},
        {"executable_sha256", fileSha256(g_mainBinaryPath)},
        {"combat_backend", "native_silver"},
        {"rng_regime", "project_fair"},
        {"search_configuration", {
            {"budget_policy", "learned_stop"},
            {"learned_stop_model", search::nativeSilverStopModelId()},
            {"learned_stop_threshold", search::nativeSilverLearnedStopThreshold()},
            {"simulation_budgets", {10000}}, {"exploration_parameter", 25.0},
            {"exploration_parameter_chance", 25.0}, {"chance_widening_c", 3.7028},
            {"chance_widening_alpha", 0.52389}, {"end_turn_widening_c", 3.7028},
            {"end_turn_widening_alpha", 0.52389}, {"reuse_cap_mode", "allocated"},
            {"reuse_cap", 32768}, {"sequential_halving", false}, {"pruning", false},
            {"learned_visit_puct", false}, {"direct_learned_leaf", false}, {"adaptive", false},
        }},
        {"environment", {
            {"STS_FAIR", "1"}, {"STS_SEARCHER3", "0"}, {"STS_SILVER_SEARCH", "1"},
            {"STS_SILVER_EXACT_ROOT_BUDGETS", "0"}, {"STS_SILVER_REUSE_CAP_MODE", "allocated"},
            {"STS_SILVER_ADAPTIVE", "0"}, {"STS_SILVER_VNET_LEAF_DIRECT", "0"},
            {"STS_SILVER_LEARNED_STOP", "1"},
        }},
        {"model_artifacts", nlohmann::json::array()},
    };
    const auto loads = [&](const nlohmann::json &teacher, bool allowLearnedStop) {
        { std::ofstream out(teacherPath); out << teacher.dump(); }
        try {
            loadWholeCombatTeacher(teacherPath.string(), 10000, false, false, allowLearnedStop);
            return true;
        } catch (const std::runtime_error &) {
            return false;
        }
    };
    int failures = 0;
    const auto expect = [&](const char *name, bool actual, bool expected) {
        if (actual != expected) {
            ++failures;
            std::cerr << "learnedstopteacherselftest FAIL: " << name << '\n';
        }
    };
    expect("accepts learned-stop teacher when allowed", loads(base, true), true);
    expect("rejects learned-stop teacher when not allowed", loads(base, false), false);
    // Silver leaf settings (ADR-0035/0036/0040): a recorded block or field must match.
    auto withLeaf = base;
    withLeaf["search_configuration"]["silver_leaf"] = effectiveSilverLeafSpecification();
    withLeaf["search_configuration"]["a20_boss_heal_fix"] = true;
    expect("accepts matching Silver leaf settings", loads(withLeaf, true), true);
    auto wrongEscape = withLeaf;
    wrongEscape["search_configuration"]["silver_leaf"]["escape_penalty"] = {0.0, 0.0};
    expect("rejects escape-penalty mismatch", loads(wrongEscape, true), false);
    auto wrongTable = withLeaf;
    wrongTable["search_configuration"]["silver_leaf"]["rollout_card_table"] = "hand_written";
    expect("rejects rollout card table mismatch", loads(wrongTable, true), false);
    auto wrongCap = withLeaf;
    wrongCap["search_configuration"]["silver_leaf"]["rollout_action_cap"] = 0;
    expect("rejects rollout action cap mismatch", loads(wrongCap, true), false);
    auto wrongHeal = base;
    wrongHeal["search_configuration"]["a20_boss_heal_fix"] = false;
    expect("rejects A20 boss heal fix mismatch", loads(wrongHeal, true), false);
    auto wrongModel = base;
    wrongModel["search_configuration"]["learned_stop_model"] = "gbt-000000000000";
    expect("rejects stop-model mismatch", loads(wrongModel, true), false);
    auto wrongThreshold = base;
    wrongThreshold["search_configuration"]["learned_stop_threshold"] = 0.5;
    expect("rejects threshold mismatch", loads(wrongThreshold, true), false);
    auto unknownPolicy = base;
    unknownPolicy["search_configuration"]["budget_policy"] = "adaptive";
    expect("rejects unknown budget policy", loads(unknownPolicy, true), false);
    auto exactEnv = base;
    exactEnv["environment"]["STS_SILVER_EXACT_ROOT_BUDGETS"] = "1";
    expect("rejects exact-root-budget environment", loads(exactEnv, true), false);
    auto exactTeacher = base;
    exactTeacher["search_configuration"].erase("budget_policy");
    exactTeacher["environment"].erase("STS_SILVER_LEARNED_STOP");
    expect("rejects exact-10k teacher under learned-stop Silver", loads(exactTeacher, true), false);
    // Searching one-action roots changes play but not the teacher spec.
    setenv("STS_SILVER_SEARCH_SINGLETON_ROOTS", "1", 1);
    search::installNativeSilverBackend();
    expect("rejects searched singleton roots", loads(base, true), false);
    unsetenv("STS_SILVER_SEARCH_SINGLETON_ROOTS");
    search::installNativeSilverBackend();
    std::error_code ignored;
    std::filesystem::remove(teacherPath, ignored);
    if (failures == 0) std::cout << "learnedstopteacherselftest PASS\n";
    return failures == 0 ? 0 : 1;
}

void combatEvalGen(int nSeeds, int sims, int asc, const std::string &outfile,
                          long long seedOffset, const std::string &teacherPath,
                          const std::string &runoutPath) {
    trainingCampaignStart(); const auto teacher = loadWholeCombatTeacher(teacherPath, sims, false,
                                                                           !runoutPath.empty());
    std::ofstream f(outfile); if (!f) throw std::runtime_error("combatevalgen: cannot open output");
    std::ofstream runout;
    if (!runoutPath.empty()) {
        runout.open(runoutPath);
        if (!runout) throw std::runtime_error("combatevalgen: cannot open runout output");
        runout << "sourceSeed,finalOutcome,finalWon,finalFloor,finalHp,fightCount,trajectoryComplete,trajectoryValid,combatRows,invalidCombatRows,teacherId,simulatorHealthFailures,fatalFailure\n";
    }
    f << "sourceSeed,fightIdx,act,floor,roomClass,encounter,teacherId," << richStateHeader()
      << ',' << combatEvalLabelHeader() << '\n';
    long long rows = 0; int completed = 0;
    #pragma omp parallel for schedule(dynamic)
    for (int s = 0; s < nSeeds; ++s) {
        const CombatEvalSeedResult generated = runCombatEvalGenSeed(seedOffset + s, sims, asc, teacher);
        #pragma omp critical(combat_eval_write)
        {
            f << generated.rows; f.flush();
            rows += std::count(generated.rows.begin(), generated.rows.end(), '\n');
            if (generated.sourceValid) ++completed; else ++g_trainingInvalidRuns;
            g_trainingInvalidBranches += generated.invalidCombatRows;
            if (!runoutPath.empty()) {
                runout << generated.sourceSeed << ',' << combatEvalGameOutcome(generated.finalOutcome) << ','
                       << combatEvalFinalWon(generated.finalOutcome) << ',' << generated.finalFloor << ','
                       << generated.finalHp << ',' << generated.fightCount << ','
                       << (generated.trajectoryComplete ? 1 : 0) << ','
                       << (generated.trajectoryValid ? 1 : 0) << ','
                       << std::count(generated.rows.begin(), generated.rows.end(), '\n') << ','
                       << generated.invalidCombatRows << ',' << teacher.id << ','
                       << generated.simulatorHealthFailures << ',' << (generated.fatalFailure ? 1 : 0) << '\n';
                runout.flush();
            }
        }
    }
    std::cout << "combatevalgen teacher=" << teacher.id << " completed=" << completed << '/' << nSeeds << " quarantined=" << nSeeds-completed << " rows=" << rows << " -> " << outfile << '\n';
    writeTrainingProvenance(outfile, "combatevalgen", nSeeds, completed, nSeeds-completed, g_trainingHealthFailures.load(), rows, seedOffset, sims, asc);
}
