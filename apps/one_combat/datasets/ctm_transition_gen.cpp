// CTM transition generation: forced setups, combattransitiongen and its fixture.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

nlohmann::json combatTransitionRowJson(
    std::uint64_t sourceSeed, int fightIdx, int act, int floor, Room room,
    int encounter, const std::string &teacherId, bool runValid,
    bool outcomeDecided,
    int rawCaptureCount,
    const std::optional<one_combat::CombatTransitionRecord> &record,
    const nlohmann::json &predictorInput) {
    const bool captureValid = rawCaptureCount == 1 && record.has_value();
    const bool rowValid = runValid && captureValid;
    const std::string quarantineReason =
        rawCaptureCount == 0 ? "missing_raw_capture" :
        rawCaptureCount > 1 ? "repeated_raw_capture" :
        !record ? "missing_raw_record" :
        !runValid ? (outcomeDecided ? "invalid_run" : "unresolved") : "";
    return {
        {"schemaVersion", one_combat::CombatTransitionRecord::SCHEMA},
        {"rowSchemaVersion", one_combat::COMBAT_TRANSITION_ROW_SCHEMA},
        {"sourceSeed", sourceSeed}, {"fightIdx", fightIdx},
        {"act", act}, {"floor", floor},
        {"roomClass", combatEvalRoomClass(room)}, {"encounter", encounter},
        {"teacherId", teacherId}, {"runValid", rowValid},
        {"quarantineReason", quarantineReason},
        {"captureCount", rawCaptureCount},
        {"captureStatus", rawCaptureCount == 0 ? "missing" :
                          rawCaptureCount == 1 ? "exactly_one" : "repeated"},
        {"predictorInput", predictorInput},
        {"transition", captureValid ? one_combat::combatTransitionRecordJson(*record)
                                     : nlohmann::json(nullptr)}
    };
}

// Capture one JSONL transition per real fight at the RAW persistent-transfer
// boundary. This is a data producer only: it never substitutes the snapshot
// for native continuation and is not part of the default gameplay path.
// #418 targeted CTM support collections. Each setup forces a rare state the
// ordinary corpus barely reaches; the manifest names the setup so its rows are
// qualified as their own slice, never mixed into the ordinary distribution.
enum class ForcedCtmSetup { NONE, RITUAL_WRITHING, CONTROLLED_RITUAL_WRITHING, HIGH_MAXHP, LIZARD_FAIRY, LIZARD_BREW, ACT4_FORK };

static ForcedCtmSetup parseForcedCtmSetup(const std::string &name) {
    if (name.empty()) return ForcedCtmSetup::NONE;
    if (name == "ritual_writhing") return ForcedCtmSetup::RITUAL_WRITHING;
    if (one_combat::parseRitualWrithingSetup(name)) return ForcedCtmSetup::CONTROLLED_RITUAL_WRITHING;
    if (name == "high_maxhp") return ForcedCtmSetup::HIGH_MAXHP;
    if (name == "lizard_fairy") return ForcedCtmSetup::LIZARD_FAIRY;
    if (name == "lizard_brew") return ForcedCtmSetup::LIZARD_BREW;
    if (name == "act4_fork") return ForcedCtmSetup::ACT4_FORK;
    throw std::runtime_error("combattransitionforcedgen: unknown setup " + name);
}

// Once, before the first fight: the persistent state the setup needs.
static void applyForcedCtmSetupOnce(ForcedCtmSetup setup, GameContext &gc, std::uint64_t seed) {
    switch (setup) {
        case ForcedCtmSetup::RITUAL_WRITHING:
        case ForcedCtmSetup::CONTROLLED_RITUAL_WRITHING:
            gc.deck.obtain(gc, CardId::RITUAL_DAGGER);
            break;
        case ForcedCtmSetup::HIGH_MAXHP: {
            // Max HP 150..220 at full HP, deterministic per seed (SplitMix64).
            std::uint64_t z = seed + 0x9e3779b97f4a7c15ULL;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            gc.maxHp = 150 + static_cast<int>((z ^ (z >> 31)) % 71);
            gc.curHp = gc.maxHp;
            break;
        }
        case ForcedCtmSetup::LIZARD_FAIRY:
        case ForcedCtmSetup::LIZARD_BREW:
            gc.obtainRelic(RelicId::LIZARD_TAIL);
            break;
        case ForcedCtmSetup::NONE:
        case ForcedCtmSetup::ACT4_FORK:
            break;
    }
}

// act4_fork: no CTM corpus has Act-4 rows (the Shield and Spear and Heart encounter
// embeddings of every shipped stack are untrained). At the first Act-3
// boss, before its fight, the run is sent into Act 4 as if the Act-3 boss fight(s) were
// won with all three keys held: the keys are granted, the A20 second boss's floor is
// counted, then the native Act-3 victory room runs (floor, relic hooks, Act-4
// transition with its heal). The boss fights, their combat-end effects and the key
// costs are skipped, so these rows are their own slice.
static void enterForcedAct4(GameContext &gc) {
    if (gc.ascension >= 20) ++gc.floorNum;
    gc.obtainKey(Key::EMERALD_KEY);
    gc.obtainKey(Key::RUBY_KEY);
    gc.obtainKey(Key::SAPPHIRE_KEY);
    gc.enterAct3VictoryRoom();
    if (gc.act != 4 || gc.screenState != ScreenState::MAP_SCREEN)
        throw std::runtime_error("combattransitionforcedgen act4_fork: Act-4 transition failed");
}

// Before every fight, ahead of the pre-combat capture.
static void applyForcedCtmSetupPerFight(ForcedCtmSetup setup, GameContext &gc) {
    if (setup == ForcedCtmSetup::RITUAL_WRITHING && gc.act == 3 && gc.curRoom == Room::MONSTER) {
        gc.info.encounter = MonsterEncounter::WRITHING_MASS;
    } else if (setup == ForcedCtmSetup::LIZARD_FAIRY || setup == ForcedCtmSetup::LIZARD_BREW) {
        // Keep the potion next to an unused Tail while a slot is free.
        const Potion potion = setup == ForcedCtmSetup::LIZARD_FAIRY ? Potion::FAIRY_POTION
                                                                    : Potion::ENTROPIC_BREW;
        bool held = false;
        for (int i = 0; i < gc.potionCapacity; ++i) held = held || gc.potions[i] == potion;
        if (!held && gc.hasRelic(RelicId::LIZARD_TAIL)
            && gc.relics.getRelicValue(RelicId::LIZARD_TAIL) != 0)
            gc.obtainPotion(potion);
    }
}

// Off by default: the Path B corpus (§386, #418) used the copied map/reward chain below.
// STS_CTM_GEN_DEPLOYED_OOC=1 plays every non-battle screen with the deployed OOC step
// (§431) instead, so A20 runs reach later acts (§443 Stage 0: 80% of rows were act 1).
static bool ctmGenDeployedOoc() {
    const char *v = std::getenv("STS_CTM_GEN_DEPLOYED_OOC");
    if (!v) return false;
    if (std::string(v) == "0") return false;
    if (std::string(v) == "1") return true;
    throw std::runtime_error("STS_CTM_GEN_DEPLOYED_OOC must be 0 or 1 when set");
}

// #460: STS_CTM_ROW_OPENING_HAND=1 adds the fight's opening hand to every
// combattransitiongen row (ctmOpeningHandJson on the pre-combat context). Unset
// or 0, rows are unchanged.
static bool ctmRowOpeningHandEnabled() {
    const char *v = std::getenv("STS_CTM_ROW_OPENING_HAND");
    if (!v || std::string(v) == "0") return false;
    if (std::string(v) == "1") return true;
    throw std::runtime_error("STS_CTM_ROW_OPENING_HAND must be 0 or 1 when set");
}

// #460 follow-up: STS_CTM_ROW_FIRST_SEARCH=1 adds the simulation endpoints of the
// fight's first Silver search (SilverOutcomeCapture: root = every simulation,
// best = the chosen root edge; HP before post-combat heals) to every row. Unset
// or 0, rows and play are unchanged; set, play is unchanged (capture only counts).
static bool ctmRowFirstSearchEnabled() {
    const char *v = std::getenv("STS_CTM_ROW_FIRST_SEARCH");
    if (!v || std::string(v) == "0") return false;
    if (std::string(v) == "1") return true;
    throw std::runtime_error("STS_CTM_ROW_FIRST_SEARCH must be 0 or 1 when set");
}

static nlohmann::json silverOutcomeLayerJson(const search::SilverOutcomeCapture::Layer &l) {
    return {{"count", l.count}, {"deaths", l.deaths}, {"unresolved", l.unresolved}, {"hpCounts", l.hpCounts}};
}

// Arms the capture for one real fight and keeps the first search's endpoints.
struct FirstSearchCaptureScope {
    search::SilverOutcomeCapture outcomes;
    nlohmann::json first = nullptr;
    std::function<void(const search::NativeSilverRootView &)> previousObserver;
    search::SilverOutcomeCapture *previousCapture = nullptr;
    FirstSearchCaptureScope()
        : previousObserver(search::g_nativeSilverRootObserver),
          previousCapture(search::g_nativeSilverOutcomeCapture) {
        search::g_nativeSilverOutcomeCapture = &outcomes;
        search::g_nativeSilverRootObserver = [this](const search::NativeSilverRootView &view) {
            if (view.decision == 1 && first.is_null()) {
                const auto &edges = view.searcher.rootNode().edges;
                int best = 0;   // SilverSearcher::bestAction: most visits, lowest index on ties
                for (int e = 1; e < static_cast<int>(edges.size()); ++e)
                    if (edges[e].visitCount > edges[best].visitCount) best = e;
                first = {{"simulations", view.simulations}, {"inheritedVisits", view.inheritedVisits},
                         {"skipped", view.skipped}, {"rootEdges", edges.size()}, {"bestEdge", best},
                         {"bestEdgeVisits", edges.empty() ? 0 : edges[best].visitCount},
                         {"root", silverOutcomeLayerJson(outcomes.root)},
                         {"best", static_cast<std::size_t>(best) < outcomes.edges.size()
                             ? silverOutcomeLayerJson(outcomes.edges[best])
                             : silverOutcomeLayerJson(search::SilverOutcomeCapture::Layer{})}};
            }
            outcomes.reset();
        };
    }
    ~FirstSearchCaptureScope() {
        search::g_nativeSilverOutcomeCapture = previousCapture;
        search::g_nativeSilverRootObserver = previousObserver;
    }
};

// Deployed-OOC screens played by heart1 (STS_OOC_HEART1) vs the ordinary deployed step.
static std::atomic<long long> g_ctmGenHeart1Steps{0}, g_ctmGenChainSteps{0};

static std::string runCombatTransitionGenSeed(std::uint64_t seed, int sims, int asc,
                                              const WholeCombatTeacher &teacher,
                                              ForcedCtmSetup setup = ForcedCtmSetup::NONE,
                                              bool deployedOoc = false,
                                              bool *reachedAct4 = nullptr,
                                              const std::optional<one_combat::RitualWrithingSetup> &controlled = std::nullopt,
                                              nlohmann::json *interventions = nullptr,
                                              nlohmann::json *annotations = nullptr,
                                              nlohmann::json *failures = nullptr) {
    trainingRunStart();
    GameContext gc(CharacterClass::IRONCLAD, seed, asc);
    search::ScumSearchAgent2 agent;
    agent.simulationCountBase = sims;
    agent.rng = std::default_random_engine(seed);
    PathHistory path;
    t_curPath = &path;
    std::ostringstream out;
    int fightIdx = 0;
    bool interventionStarted = false;
    // act4_fork writes only the forked Act-4 fights; earlier fights are played, not recorded.
    bool recording = setup != ForcedCtmSetup::ACT4_FORK;
    using RT = search::GameAction::RewardsActionType;
    int currentFight = 0;
    std::string stage = "source_start";
    nlohmann::json currentAttempt = nlohmann::json::object();
    const auto runLoop = [&] {
    while (gc.outcome == GameOutcome::UNDECIDED) {
        currentFight = fightIdx;
        stage = "screen_step";
        currentAttempt = nlohmann::json::object();
        path.update(gc);
        if (gc.screenState == ScreenState::BATTLE) {
            if (!recording && gc.act == 3 && gc.curRoom == Room::BOSS) {
                enterForcedAct4(gc);
                recording = true;
                if (reachedAct4) *reachedAct4 = true;
                continue;
            }
            stage = "battle_setup";
            std::optional<nlohmann::json> intervention;
            if (setup != ForcedCtmSetup::NONE && setup != ForcedCtmSetup::ACT4_FORK) {
                if (fightIdx == 0) applyForcedCtmSetupOnce(setup, gc, seed);
                if (controlled && gc.act == 3 && gc.curRoom == Room::MONSTER) {
                    stage = "normalization";
                    currentAttempt = {{"before", one_combat::combatTransitionStateJson(
                        one_combat::captureCombatTransitionState(gc))},
                        {"originalEncounter", static_cast<int>(gc.info.encounter)}};
                    const auto originalPredictor = one_combat::combatPredictorInputJson(
                        one_combat::captureCombatPredictorInput(gc, gc.info.encounter, potionKeepValue(gc)));
                    currentAttempt["originalPredictorInput"] = originalPredictor;
                    intervention = one_combat::applyRitualWrithingSetup(gc, *controlled);
                    currentAttempt["normalizedAttempt"] = *intervention;
                    (*intervention)["originalPredictorInput"] = originalPredictor;
                    interventionStarted = true;
                    (*intervention)["sourceSeed"] = seed;
                    (*intervention)["fightIdx"] = fightIdx;
                } else applyForcedCtmSetupPerFight(setup, gc);
            }
            stage = "predictor_capture";
            const GameContext pre = gc;
            const int battleAct = gc.act;
            const int battleFloor = gc.floorNum;
            const Room battleRoom = gc.curRoom;
            const int battleEncounter = static_cast<int>(gc.info.encounter);
            const auto predictorInput = one_combat::combatPredictorInputJson(
                one_combat::captureCombatPredictorInput(
                    pre, static_cast<MonsterEncounter>(battleEncounter),
                    potionKeepValue(gc)));
            if (intervention) {
                stage = "normalized_root_assertion";
                (*intervention)["predictorInput"] = predictorInput;
                if (intervention->at("after") != one_combat::combatTransitionStateJson(
                        one_combat::captureCombatTransitionState(pre)))
                    throw std::runtime_error("controlled Ritual ROOT differs from RAW pre");
            }
            std::optional<one_combat::CombatTransitionRecord> record;
            int rawCaptureCount = 0;
            bool decided = false;
            bool runValid = false;
            BattleContext bc;
            std::optional<FirstSearchCaptureScope> firstSearch;
            if (recording && ctmRowFirstSearchEnabled()) firstSearch.emplace();
            {
                one_combat::CombatTransitionRawObserverScope scope(
                    [&](const BattleContext &ended, GameContext &raw) {
                        ++rawCaptureCount;
                        if (rawCaptureCount == 1)
                            record = one_combat::captureCombatTransition(pre, ended, raw);
                    });
                stage = "combat_and_raw_exit";
                agent.playoutBattle(gc, bc);
                decided = bc.outcome != Outcome::UNDECIDED;
                runValid = trainingRunValid(decided);
                // Keep the RAW observer armed through the real exit.  The
                // callback is intentionally before regainControl/afterBattle,
                // including for loss and unresolved outcomes.
                bc.exitBattle(gc);
            }
            stage = "raw_pre_assertion_and_serialization";
            if (recording) {
                nlohmann::json row = combatTransitionRowJson(
                    seed, fightIdx++, battleAct, battleFloor, battleRoom,
                    battleEncounter, teacher.id, runValid, decided, rawCaptureCount, record,
                    predictorInput);
                if (ctmRowOpeningHandEnabled()) row["openingHand"] = ctmOpeningHandJson(pre);
                if (firstSearch) {
                    row["firstSearch"] = firstSearch->first;
                    // The realized fight on the capture's scale: battle end, before post-combat heals.
                    row["battleEnd"] = {{"outcome", static_cast<int>(bc.outcome)}, {"hp", bc.player.curHp},
                                        {"maxHp", bc.player.maxHp}, {"turn", bc.turn}};
                }
                if (controlled) {
                    if (annotations) annotations->push_back({{"sourceSeed", seed}, {"fightIdx", currentFight},
                        {"sourceGroup", seed}, {"commonPrefixCandidate", !interventionStarted},
                        {"targetIntervention", intervention.has_value()}});
                    if (intervention) {
                        if (record && one_combat::combatTransitionStateJson(record->pre) != intervention->at("after"))
                            throw std::runtime_error("controlled Ritual capture used pre-intervention ROOT");
                        (*intervention)["rawPreMatchesNormalizedRoot"] = record.has_value();
                        if (interventions) interventions->push_back(std::move(*intervention));
                    }
                }
                out << row.dump() << '\n';
            }
        } else if (deployedOoc) {
            // As in the run driver: heart1 takes every screen it encodes, the deployed step the
            // rest. The teacher's ooc_policy names heart1 whenever it is set, so it must also play.
            if (one_combat::heart1::enabled() && one_combat::heart1::policyStep(gc)) {
                ++g_ctmGenHeart1Steps;
            } else {
                deployedOocPolicyStep(gc, agent);
                ++g_ctmGenChainSteps;
            }
        } else if (gc.screenState == ScreenState::MAP_SCREEN && gc.curMapNodeY < 14) {
            search::GameAction(one_combat::chooseMapAction(gc)).execute(gc);
        } else if (gc.screenState == ScreenState::REWARDS) {
            auto &r = gc.info.rewardsContainer;
            if (r.goldRewardCount > 0) search::GameAction(RT::GOLD, 0).execute(gc);
            else if (r.relicCount > 0) search::GameAction(RT::RELIC, 0).execute(gc);
            else if (r.potionCount > 0) search::GameAction(RT::POTION, 0).execute(gc);
            else if (g_collectKeys && r.emeraldKey) search::GameAction(RT::KEY, 0).execute(gc);
            else if (g_collectKeys && r.sapphireKey) search::GameAction(RT::KEY, 0).execute(gc);
            else if (r.cardRewardCount == 0) search::GameAction(RT::SKIP).execute(gc);
            else evalCardRewardPolicy(gc);
        } else {
            agent.stepOutOfCombatPolicy(gc);
        }
    }
    };
    if (controlled) {
        if (!failures) throw std::runtime_error("controlled source requires failure receipt storage");
        one_combat::guardRitualWrithingSource(gc, seed, currentFight, stage, currentAttempt, *failures, runLoop);
    } else runLoop();
    t_curPath = nullptr;
    return out.str();
}

// This is deliberately a test-only backend: it constructs deterministic
// BattleContexts directly and exercises the same RAW observer, exitBattle,
// and row serializer as combattransitiongen. It never loads a teacher, runs
// Silver, or supplies a production collection path.
static nlohmann::json combatTransitionFixtureTeacher() {
    return {
        {"teacher_id", "test-only-deterministic-transition-fixture"},
        {"git_sha", trainingExecutableGitSha()},
        {"executable_sha256", fileSha256(g_mainBinaryPath)},
        {"combat_backend", "deterministic_fixture"},
        {"rng_regime", "deterministic_fixture"},
        {"search_configuration", nlohmann::json::object()},
        {"environment", nlohmann::json::object()},
        {"model_artifacts", nlohmann::json::array()}
    };
}

static nlohmann::json combatTransitionFixtureRow(std::uint64_t seed, int fightIdx,
                                                  Outcome outcome, int hp) {
    trainingRunStart();
    GameContext source(CharacterClass::IRONCLAD, seed, 0);
    source.screenState = ScreenState::BATTLE;
    source.curRoom = Room::MONSTER;
    source.info.encounter = MonsterEncounter::CULTIST;
    source.regainControlAction = [](GameContext &g) {
        g.screenState = ScreenState::REWARDS;
    };
    GameContext actual = source;
    const auto predictorInput = one_combat::combatPredictorInputJson(
        one_combat::captureCombatPredictorInput(source, MonsterEncounter::CULTIST, 4.0));
    BattleContext bc;
    bc.init(actual, MonsterEncounter::CULTIST);
    bc.player.curHp = hp;
    bc.outcome = outcome;

    std::optional<one_combat::CombatTransitionRecord> record;
    int rawCaptureCount = 0;
    {
        one_combat::CombatTransitionRawObserverScope scope(
            [&](const BattleContext &ended, GameContext &raw) {
                ++rawCaptureCount;
                if (rawCaptureCount == 1)
                    record = one_combat::captureCombatTransition(source, ended, raw);
            });
        const bool decided = bc.outcome != Outcome::UNDECIDED;
        const bool runValid = trainingRunValid(decided);
        bc.exitBattle(actual);
        return combatTransitionRowJson(
            seed, fightIdx, source.act, source.floorNum, source.curRoom,
            static_cast<int>(source.info.encounter),
            "test-only-deterministic-transition-fixture", runValid, decided,
            rawCaptureCount, record, predictorInput);
    }
}

int combatTransitionFixture(const std::string &outfile,
                                   const std::string &manifestPath) {
    GameContext fixtureSource(CharacterClass::IRONCLAD, 0xC0FFEEu, 0);
    fixtureSource.screenState = ScreenState::BATTLE;
    fixtureSource.curRoom = Room::MONSTER;
    fixtureSource.info.encounter = MonsterEncounter::CULTIST;
    const auto fixtureInput = one_combat::combatPredictorInputJson(
        one_combat::captureCombatPredictorInput(
            fixtureSource, MonsterEncounter::CULTIST, 4.0));
    const std::uint64_t seed = 0xC0FFEEu;
    const auto missing = combatTransitionRowJson(
        seed, 99, 1, 1, Room::MONSTER, static_cast<int>(MonsterEncounter::CULTIST),
        "test-only-deterministic-transition-fixture", false, false, 0, {},
        fixtureInput);
    const auto repeated = combatTransitionRowJson(
        seed, 100, 1, 1, Room::MONSTER, static_cast<int>(MonsterEncounter::CULTIST),
        "test-only-deterministic-transition-fixture", false, true, 2, {},
        fixtureInput);
    if (missing["captureStatus"] != "missing" ||
        missing["quarantineReason"] != "missing_raw_capture" ||
        !missing["transition"].is_null() ||
        repeated["captureStatus"] != "repeated" ||
        repeated["quarantineReason"] != "repeated_raw_capture" ||
        !repeated["transition"].is_null()) {
        throw std::runtime_error("combattransitionselftest: capture quarantine serializer failed");
    }
    const std::vector<nlohmann::json> rows = {
        combatTransitionFixtureRow(seed, 0, Outcome::PLAYER_VICTORY, 23),
        combatTransitionFixtureRow(seed, 1, Outcome::PLAYER_LOSS, 0),
        combatTransitionFixtureRow(seed, 2, Outcome::UNDECIDED, 17),
    };
    std::ofstream output(outfile);
    if (!output) throw std::runtime_error("combattransitionselftest: cannot open output");
    for (const auto &row : rows) output << row.dump() << '\n';
    output.close();

    const auto manifest = nlohmann::json{
        {"schemaVersion", one_combat::CombatTransitionRecord::SCHEMA},
        {"rowSchemaVersion", one_combat::COMBAT_TRANSITION_ROW_SCHEMA},
        {"predictorInputSchemaVersion", one_combat::CombatPredictorInputV1::SCHEMA},
        {"predictorInputFieldSchemaHash", one_combat::combatPredictorInputFieldSchemaHash()},
        {"format", "jsonl"}, {"testFixture", true},
        {"producerGitSha", trainingExecutableGitSha()},
        {"producerExecutableSha256", fileSha256(g_mainBinaryPath)},
        {"combatTeacher", combatTransitionFixtureTeacher()},
        {"seedSpec", {{"start", seed}, {"count", 1}}},
        {"csv", {{"path", std::filesystem::absolute(outfile).string()},
                  {"sha256", fileSha256(outfile)}}},
        {"integrity", {{"requestedSeeds", 1}, {"completedSeeds", 1},
                        {"quarantinedSeeds", 0}, {"rows", rows.size()}}}
    };
    std::ofstream manifestFile(manifestPath);
    if (!manifestFile)
        throw std::runtime_error("combattransitionselftest: cannot open manifest");
    manifestFile << manifest.dump(2) << '\n';
    std::cout << "combattransitionselftest wrote " << rows.size()
              << " native rows -> " << outfile << "\n"
              << "manifest -> " << manifestPath << '\n';
    return 0;
}

void combatTransitionGen(int nSeeds, int sims, int asc,
                                const std::string &outfile, long long seedOffset,
                                const std::string &teacherPath,
                                bool allowStaleProvenance,
                                const std::string &forcedSetup) {
    const ForcedCtmSetup setup = parseForcedCtmSetup(forcedSetup);
    const auto controlled = one_combat::parseRitualWrithingSetup(forcedSetup);
    if (setup != ForcedCtmSetup::NONE && allowStaleProvenance)
        throw std::runtime_error("combattransitionforcedgen: forced setups need a current teacher");
    trainingCampaignStart();
    // Only the Lizard candidate mode passes stale provenance; it keeps the
    // frozen exact-10k teacher.
    const bool lizardCandidateMode = allowStaleProvenance;
    const bool deployedOoc = ctmGenDeployedOoc();
    if (deployedOoc && lizardCandidateMode)
        throw std::runtime_error("STS_CTM_GEN_DEPLOYED_OOC is only for combattransitiongen/forcedgen");
    // Act 4 has rest and shop screens the pathb chain's fixed OOC rules don't cover.
    if (setup == ForcedCtmSetup::ACT4_FORK && !deployedOoc)
        throw std::runtime_error("combattransitionforcedgen act4_fork requires STS_CTM_GEN_DEPLOYED_OOC=1");
    // The deployed step reads the global OOC settings, so its teacher must pin them (ooc_policy).
    const auto teacher = loadWholeCombatTeacher(teacherPath, sims, allowStaleProvenance,
                                                deployedOoc, !lizardCandidateMode);
    std::ofstream f(outfile);
    if (!f) throw std::runtime_error("combattransitiongen: cannot open output");
    long long rows = 0;
    int completed = 0;
    nlohmann::json interventionRows = nlohmann::json::array();
    nlohmann::json rowAnnotations = nlohmann::json::array(), sourceFailures = nlohmann::json::array();
    int noAct4 = 0;  // act4_fork: runs that ended before the Act-3 boss (not a quarantine)
    #pragma omp parallel for schedule(dynamic)
    for (int s = 0; s < nSeeds; ++s) {
        bool reachedAct4 = false;
        nlohmann::json sourceInterventions = nlohmann::json::array();
        nlohmann::json sourceAnnotations = nlohmann::json::array(), failures = nlohmann::json::array();
        const std::string generated = runCombatTransitionGenSeed(seedOffset + s, sims, asc, teacher, setup,
                                                                 deployedOoc, &reachedAct4, controlled, &sourceInterventions, &sourceAnnotations, &failures);
        #pragma omp critical(combat_transition_write)
        {
            f << generated;
            f.flush();
            for (auto &receipt : sourceInterventions) interventionRows.push_back(std::move(receipt));
            for (auto &annotation : sourceAnnotations) rowAnnotations.push_back(std::move(annotation));
            for (const auto &failure : failures) sourceFailures.push_back(failure);
            rows += std::count(generated.begin(), generated.end(), '\n');
            if (!generated.empty() && failures.empty()) ++completed;
            else if (setup == ForcedCtmSetup::ACT4_FORK && !reachedAct4) ++noAct4;
        }
    }
    const int quarantined = nSeeds - completed - noAct4;
    f.close();
    nlohmann::json manifest = {
        {"schemaVersion", one_combat::CombatTransitionRecord::SCHEMA},
        {"rowSchemaVersion", one_combat::COMBAT_TRANSITION_ROW_SCHEMA},
        {"predictorInputSchemaVersion", one_combat::CombatPredictorInputV1::SCHEMA},
        {"predictorInputFieldSchemaHash", one_combat::combatPredictorInputFieldSchemaHash()},
        {"format", "jsonl"}, {"producerGitSha", trainingExecutableGitSha()},
        {"producerExecutableSha256", fileSha256(g_mainBinaryPath)},
        {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()},
        {"forcedSetup", forcedSetup.empty() ? "none" : forcedSetup},
        {"oocPolicy", deployedOoc ? "deployed" : "pathb_chain"},
        {"seedSpec", {{"start", seedOffset}, {"count", nSeeds}}},
        {"csv", {{"path", std::filesystem::absolute(outfile).string()},
                  {"sha256", fileSha256(outfile)}}},
        {"integrity", {{"requestedSeeds", nSeeds}, {"completedSeeds", completed},
                        {"quarantinedSeeds", quarantined}, {"rows", rows}}}
    };
    if (controlled) {
        manifest["ritualWrithingIntervention"] = one_combat::ritualWrithingDescriptor(*controlled);
        manifest["ritualWrithingIntervention"]["targets"] = std::move(interventionRows);
        manifest["ritualWrithingIntervention"]["rowAnnotations"] = std::move(rowAnnotations);
        manifest["ritualWrithingIntervention"]["sourceFailures"] = sourceFailures;
        manifest["ritualWrithingIntervention"]["terminalInvalid"] = !sourceFailures.empty();
        manifest["ritualWrithingIntervention"]["deduplication"] =
            "retain_all_raw; preparation_groups_exact_predictor_plus_transition_including_outcome_across_cells_by_sourceSeed";
    }
    if (setup == ForcedCtmSetup::ACT4_FORK) manifest["integrity"]["noAct4Seeds"] = noAct4;
    if (deployedOoc) {
        manifest["policy"] = effectiveOocPolicySpecification();
        manifest["oocSteps"] = {{"heart1", g_ctmGenHeart1Steps.load()}, {"deployed", g_ctmGenChainSteps.load()}};
    }
    std::ofstream mf(outfile + ".manifest.json");
    if (!mf) throw std::runtime_error("combattransitiongen: cannot write manifest");
    mf << manifest.dump(2) << '\n';
    mf.close();
    std::cout << (allowStaleProvenance
                     ? "combattransitionlizardtargetcandidategen teacher="
                     : setup != ForcedCtmSetup::NONE ? "combattransitionforcedgen teacher="
                     : "combattransitiongen teacher=") << teacher.id << " completed="
              << completed << '/' << nSeeds << " quarantined=" << quarantined
              << (setup == ForcedCtmSetup::ACT4_FORK ? " no_act4=" + std::to_string(noAct4) : std::string())
              << " rows=" << rows
              << (deployedOoc ? " ooc_heart1=" + std::to_string(g_ctmGenHeart1Steps.load())
                                    + " ooc_deployed=" + std::to_string(g_ctmGenChainSteps.load())
                              : std::string())
              << " -> " << outfile << '\n';
    writeTrainingProvenance(outfile, allowStaleProvenance
                                ? "combattransitionlizardtargetcandidategen"
                                : setup != ForcedCtmSetup::NONE ? "combattransitionforcedgen"
                                : "combattransitiongen", nSeeds, completed,
                            quarantined, g_trainingHealthFailures.load(),
                            rows, seedOffset, sims, asc);
    // All partial rows, failure receipts, provenance and manifest are durable
    // before a nonzero terminal error leaves the driver (outside OpenMP).
    if (!sourceFailures.empty())
        throw std::runtime_error("controlled Ritual producer source failed; partial evidence retained");
}
