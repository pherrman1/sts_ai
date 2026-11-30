#include "sim/search/RunGoal.h"
#include "sim/search/OocHiddenFuture.h"
#include <ctime>
#include <map>
#include <sstream>
#include "run_profile.h"
#include "ooc_mcts_adapter.h"
#ifndef STS_LIVE_ADVISOR
#include "screen_leaf_net.h"
#include "screen_leaf_gbm.h"
#include "compact_tree.h"
#include "screen_leaf_s0.h"
#include "ooc_leaf_capture.h"
#include "ooc_selective_silver_audit.h"
#include "ooc_leaf_capture_sink.h"
#include "driver_shared.h"
#include <cerrno>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/wait.h>
#endif
#include "ooc_profile.h"
#include "combat_transition_runtime.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <numeric>
#include <time.h>
#include <unistd.h>
#include "../ooc_strategic_tok_net.h"
#include "run_driver.h"
#include "heart1_policy.h"
#include "screen_leaf_snapshot.h"
#include "heart_leaf.h"
#include "ooc_checkpoint_policy.h"
#include "ooc_native_fallback.h"
#include "ooc_policy.h"
#include "combat/BattleContext.h"
#include "sim/search/NativeSilverBackend.h"
#include "../ooc_test_state.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <limits>
#include "sim/search/PotionRewardPolicy.h"
#include <iomanip>
#include <iostream>
#include <set>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <nlohmann/json.hpp>
#include "ooc_mcts_live_state.h"

#ifndef STS_LIVE_ADVISOR
namespace one_combat {
namespace {
std::vector<StabilityLeaf> parseStabilityPlan(const ReplayJson &plan, std::uint64_t seed, int ascension) {
    const auto keys = [](const ReplayJson &value, std::initializer_list<const char *> expected) {
        if (!value.is_object() || value.size() != expected.size()) return false;
        for (const char *key : expected) if (!value.contains(key)) return false;
        return true;
    };
    const auto uint = [](const ReplayJson &value) {
        // JSON parser stores nonnegative integral literals as unsigned; reject
        // strings, booleans, fractional/exponent numbers and negative values.
        if (!value.is_number_unsigned()) throw std::runtime_error("stability_plan_requires_uint64");
        return value.get<std::uint64_t>();
    };
    if (!keys(plan, {"schema", "runSeed", "ascension", "leaves"})
            || plan.at("schema") != "ooc-leaf-stability-v1")
        throw std::runtime_error("stability_plan_schema");
    if (uint(plan.at("runSeed")) != seed || seed != 87000000
            || uint(plan.at("ascension")) != 20 || ascension != 20)
        throw std::runtime_error("stability_plan_run_identity");
    if (!plan.at("leaves").is_array() || plan.at("leaves").size() != 4)
        throw std::runtime_error("stability_plan_requires_four_leaves");
    constexpr std::array<std::pair<std::uint64_t, std::uint64_t>, 4> schedule{{{0, 1025}, {0, 2049}, {1, 1}, {1, 513}}};
    std::set<std::uint64_t> allSeeds;
    std::vector<StabilityLeaf> output;
    std::set<std::string> inputs;
    for (std::size_t i = 0; i < schedule.size(); ++i) {
        const auto &leaf = plan.at("leaves").at(i);
        if (!keys(leaf, {"decisionIndex", "ordinal", "expectedInput", "repeatSeeds"}))
            throw std::runtime_error("stability_plan_leaf_schema");
        const auto decision = uint(leaf.at("decisionIndex")), ordinal = uint(leaf.at("ordinal"));
        if (std::make_pair(decision, ordinal) != schedule[i])
            throw std::runtime_error("stability_plan_fixed_schedule");
        if (!leaf.at("expectedInput").is_object() || leaf.at("expectedInput").empty()
                || !inputs.insert(leaf.at("expectedInput").dump()).second)
            throw std::runtime_error("stability_plan_distinct_expected_inputs");
        const auto &seeds = leaf.at("repeatSeeds");
        if (!seeds.is_array() || seeds.size() != 16)
            throw std::runtime_error("stability_plan_requires_sixteen_seeds");
        StabilityLeaf selected{decision, ordinal, ordinal, leaf.at("expectedInput"), {}};
        for (std::size_t repeat = 0; repeat < seeds.size(); ++repeat) {
            selected.repeatSeeds[repeat] = uint(seeds.at(repeat));
            if (!allSeeds.insert(selected.repeatSeeds[repeat]).second)
                throw std::runtime_error("stability_plan_duplicate_repeat_seed");
        }
        output.push_back(std::move(selected));
    }
    return output;
}
void requireLeafProbeTeacher(int ascension) {
    if (!liveLeafCapture || !pendingLeafCapturePath.empty())
        throw std::runtime_error("replay_requires_finalized_capture_sink");
    if (ascension != 20 || !liveEnabled || liveSimulations != 4096
            || liveOptions.leafCombats != 3 || !liveOptions.checkpointLeaves
            || !liveOptions.sampleNoncombat || liveOptions.stopAtMapCheckpoint
            || liveOptions.uniformLeafPolicy || liveOptions.priorLeafPolicy || liveOptions.uniformPrior
            || liveOptions.heart1Prior || liveOptions.heart1LeafPolicy || liveOptions.cpuBudgetSeconds > 0
            || liveOptions.constantLeaf || liveOptions.directLeaf || liveOptions.screenLeaf
            || liveOptions.bossLeaf || liveOptions.bossRollout)
        throw std::runtime_error("replay_requires_a20_native_4096_rollout3_v4_teacher");
    if (!std::dynamic_pointer_cast<const NativeCombatTransitionSampler>(liveSampler)
            && !std::dynamic_pointer_cast<const EntropicBrewFallbackCombatTransitionSampler>(liveSampler))
        throw std::runtime_error("replay_requires_native_ctm_sampler");
    if (!g_nativeOoc || !nativeFloorPolicyAvailable() || !nativeWinPolicyAvailable()
            || !g_oocStrategicTokNet.ok)
        throw std::runtime_error("replay_requires_loaded_native_floor_win_and_v4");
    // The diagnostic permits the frozen native fallback/V4 teacher only.
    // Server policy branches and experimental nested planners must not open
    // new sockets/files after inherited descriptors have been closed.
    const auto policy = effectiveOocPolicySpecification();
    for (const char *key : {"ooc_action_nn", "act_fight_probe_all_ooc", "act_fight_probe_draft",
            "act_fight_probe_predict", "ooc_map_route", "ooc_shop_beam", "boss_draft",
            "card_nn", "card_action", "boss_v", "shop_win", "path_v", "event_v",
            "boss_relic_v", "neow_v"}) {
        const auto &flag = policy.at("flags").at(key);
        if (flag.is_boolean() ? flag.get<bool>() : flag.get<int>() != 0)
            throw std::runtime_error(std::string("replay_excludes_policy_") + key);
    }
    for (const char *key : {"STS_PATH_GRAPH", "STS_PATH_ACTION", "STS_OOC_GBM_RANKER"})
        if (const char *value = std::getenv(key); value && *value && std::string(value) != "0")
            throw std::runtime_error(std::string("replay_excludes_") + key);
    if (const char *value = std::getenv("STS_OOC_MCTS_DECISION_LOG"); value && *value)
        throw std::runtime_error("replay_excludes_output_or_probe_STS_OOC_MCTS_DECISION_LOG");
    for (char **entry = environ; entry && *entry; ++entry) {
        const std::string item(*entry);
        const auto equals = item.find('=');
        const auto key = item.substr(0, equals);
        const auto value = equals == std::string::npos ? "" : item.substr(equals + 1);
        if (key.rfind("STS_", 0) == 0 && !value.empty()
                && (key.find("TRACE") != std::string::npos || key.find("PROFILE") != std::string::npos
                    || key.find("PROBE") != std::string::npos || key == "STS_OOC_MCTS_GRAPH_FILE"))
            throw std::runtime_error("replay_excludes_output_or_probe_" + key);
    }
    if (sts::search::g_onGameActionExecute || sts::search::g_onCombatDecision
            || sts::g_onBattleExitPersistent || t_bossEntryHook)
        throw std::runtime_error("replay_excludes_external_observers");
    requireReplaySingleThread();
}
}
int oocSelectiveSilverAccountingSelfTest() {
    return selectiveSilverAccountingSelfTest([](const std::function<nlohmann::json()> &fn, int wall, int cpu) {
        return forkLeafReplay(fn, wall, cpu, 2 * 1024 * 1024);
    });
}
int oocSelectiveSilverAuditGen(std::uint64_t seed, const std::string &plan, const std::string &out) {
    requireReplaySingleThread();
    if (!liveEnabled || !liveSamplerA20 || liveLeafCapture || leafReplayMode || leafStabilityMode
            || !liveTrace.empty() || !liveRootLockTrace.empty() || !liveCheckpointTrace.empty())
        throw std::runtime_error("selective audit requires automatic calibrated A20 CTM and no observers");
    if (sts::search::g_onGameActionExecute || sts::g_onBattleExitRaw || sts::g_onBattleExitPersistent
            || sts::search::g_onCombatDecision || t_bossEntryHook || t_realRunContextObserver)
        throw std::runtime_error("selective audit excludes external callbacks");
    struct EnabledScope { bool saved = liveEnabled; ~EnabledScope() { liveEnabled = saved; } } scope;
    liveEnabled = false; // V4 source trajectory; only explicit diagnostic searches use MCTS.
    return runSelectiveSilverAudit(seed, plan, out, liveSamplerA20, liveOptions, liveConfig,
        [](const std::function<nlohmann::json()> &fn, int wall, int cpu) {
            return forkLeafReplay(fn, wall, cpu, 2 * 1024 * 1024);
        });
}
int oocLeafStabilityProbe(std::uint64_t seed, int ascension, const std::string &planPath) {
    auto report = stabilityReport("INVALID", "startup_not_validated");
    LeafStabilityMode mode;
    mode.seed = seed;
    try {
        if (leafReplayMode || leafStabilityMode)
            throw std::runtime_error("stability_probe_already_active");
        // Validate the immutable plan before any game initialization. Limit its
        // entire input, including unexpected fields, before JSON allocation.
        std::ifstream input(planPath, std::ios::binary | std::ios::ate);
        if (!input || input.tellg() <= 0 || input.tellg() > 1024 * 1024)
            throw std::runtime_error("stability_plan_unreadable_or_oversize");
        input.seekg(0);
        mode.planSha256 = fileSha256(planPath);
        if (mode.planSha256.size() != 64) throw std::runtime_error("stability_plan_hash_failed");
        std::vector<std::set<std::string>> objectKeys;
        const auto plan = ReplayJson::parse(input, [&](int, ReplayJson::parse_event_t event, ReplayJson &value) {
            if (event == ReplayJson::parse_event_t::object_start) objectKeys.emplace_back();
            else if (event == ReplayJson::parse_event_t::key) {
                if (!objectKeys.back().insert(value.get<std::string>()).second)
                    throw std::runtime_error("stability_plan_duplicate_key");
            } else if (event == ReplayJson::parse_event_t::object_end) objectKeys.pop_back();
            return true;
        });
        mode.schedule = parseStabilityPlan(plan, seed, ascension);
        if (fileSha256(planPath) != mode.planSha256)
            throw std::runtime_error("stability_plan_changed_while_reading");
        requireLeafProbeTeacher(ascension);
        mode.childCpuStart = waitedChildCpuSeconds();
        mode.progress = [](ReplayJson row) { liveLeafCapture->stabilityProgress(std::move(row)); };
        const auto previousPolicy = captureOocPolicyThreadState();
        const auto *previousPath = t_curPath;
        struct Restore {
            OocPolicyThreadState policy; const PathHistory *path;
            ~Restore() { leafStabilityMode = nullptr; restoreOocPolicyThreadState(policy); t_curPath = path; }
        } restore{previousPolicy, previousPath};
        leafStabilityMode = &mode;
        try {
            (void)runFullRunOOC(seed, 10000, ascension, false, true);
            report = stabilityReport("INVALID", "run_ended_before_scheduled_roots");
        } catch (const LeafStabilityComplete &completed) { report = completed.report; }
        catch (const std::exception &error) { report = stabilityReport("INVALID", error.what()); }
        catch (...) { report = stabilityReport("INVALID", "unexpected_nonstandard_stability_failure"); }
    } catch (const std::exception &error) {
        report["status"] = "INVALID"; report["reason"] = error.what();
    } catch (...) {
        report["status"] = "INVALID"; report["reason"] = "unexpected_nonstandard_stability_failure";
    }
    report["runSeed"] = seed;
    report["ascension"] = ascension;
    report["planSha256"] = mode.planSha256;
    try { if (liveLeafCapture) liveLeafCapture->stabilityProbe(report); }
    catch (const std::exception &error) {
        std::cerr << "ooc_leaf_stability INVALID capture_write_failed: " << error.what() << '\n';
        return 2;
    }
    std::cout << "ooc_leaf_stability " << report.at("status").get<std::string>()
        << " reason=" << report.at("reason").get<std::string>() << '\n';
    return report.at("status") == "STABILITY_MEASURED" ? 0 : 2;
}
int oocLeafReplayProbe(std::uint64_t seed, int ascension) {
    auto report = replayReport("INVALID", "startup_not_validated");
    report["runSeed"] = seed;
    report["ascension"] = ascension;
    try {
        if (leafReplayMode || leafStabilityMode) throw std::runtime_error("replay_probe_already_active");
        requireLeafProbeTeacher(ascension);
        const auto previousPolicy = captureOocPolicyThreadState();
        const auto *previousPath = t_curPath;
        LeafReplayMode mode{seed};
        struct Restore {
            OocPolicyThreadState policy; const PathHistory *path;
            ~Restore() { leafReplayMode = nullptr; restoreOocPolicyThreadState(policy); t_curPath = path; }
        } restore{previousPolicy, previousPath};
        leafReplayMode = &mode;
        try {
            // Direct call: no bestbench/OpenMP team, no root action after probe.
            (void)runFullRunOOC(seed, 10000, ascension, false, true);
            report = replayReport("NOT_REACHED", "run_ended_before_scheduled_root_leaf");
        } catch (const LeafReplayComplete &completed) { report = completed.report; }
    } catch (const std::exception &error) {
        report["status"] = "INVALID"; report["reason"] = error.what();
    } catch (...) {
        report["status"] = "INVALID"; report["reason"] = "unexpected_nonstandard_probe_failure";
    }
    report["runSeed"] = seed;
    report["ascension"] = ascension;
    try { if (liveLeafCapture) liveLeafCapture->replayProbe(report); }
    catch (const std::exception &error) {
        std::cerr << "ooc_leaf_replay INVALID capture_write_failed: " << error.what() << '\n';
        return 2;
    }
    std::cout << "ooc_leaf_replay " << report.at("status").get<std::string>()
        << " reason=" << report.at("reason").get<std::string>() << '\n';
    return report.at("status") == "PASS" ? 0 : report.at("status") == "FAIL" ? 1 : 2;
}
int oocLeafStabilitySelfTest() {
    try {
    using namespace sts::search;
    const auto require = [](bool ok, const char *why) {
        if (!ok) throw std::runtime_error(std::string("leaf stability selftest: ") + why);
    };
    const auto savedPolicy = captureOocPolicyThreadState();
    const auto *savedPath = t_curPath;
    struct Restore {
        OocPolicyThreadState policy; const PathHistory *path;
        ~Restore() { leafStabilityMode = nullptr; restoreOocPolicyThreadState(policy); t_curPath = path; }
    } restore{savedPolicy, savedPath};
    require(!leafReplayMode && !leafStabilityMode, "diagnostic modes initially off");
    struct Sampler final : CombatTransitionSampler {
        mutable unsigned calls = 0;
        bool unsupported = false;
        CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override {
            return {!unsupported, unsupported ? "unsupported_stability_fixture" : "supported"};
        }
        CombatRuntimeSample sample(const GameContext &gc, const CombatPredictorInputV1 &,
                std::mt19937_64 &rng) const override {
            ++calls;
            auto post = captureCombatTransitionState(gc);
            post.curHp -= 1 + rng() % 4;
            return {CombatRuntimeSample::Outcome::VICTORY, std::move(post)};
        }
    };
    GameContext gc{};
    gc.cc = sts::CharacterClass::IRONCLAD; gc.ascension = 20;
    gc.act = 1; gc.curHp = 70; gc.maxHp = 80;
    gc.screenState = sts::ScreenState::MAP_SCREEN;
    gc.curRoom = sts::Room::MONSTER; gc.info.encounter = sts::MonsterEncounter::CULTIST;
    gc.curMapNodeX = 0; gc.curMapNodeY = -1;
    gc.map = std::make_shared<sts::Map>();
    for (int y = 0; y < 15; ++y) for (int x = 0; x < 7; ++x) {
        auto &node = gc.map->nodes[y][x];
        node.x = x; node.y = y; node.room = sts::Room::MONSTER;
        node.edgeCount = y < 14 ? 1 : 0; node.edges[0] = x;
    }
    unsigned callbacks = 0, observations = 0;
    gc.regainControlAction = [&](GameContext &state) {
        ++callbacks; ++state.floorNum; state.screenState = sts::ScreenState::MAP_SCREEN;
    };
    OocMctsDependencies dependencies;
    dependencies.policyAvailable = [] { return true; };
    dependencies.policyLogits = [](const GameContext &, const PathHistory &, const std::vector<GameAction> &actions) {
        return std::vector<double>(actions.size(), 0);
    };
    dependencies.leafValue = [](const GameContext &state, const PathHistory &) { return state.curHp / 100.0; };
    dependencies.continuationStep = [](GameContext &state, PathHistory &, std::mt19937_64 &) {
        auto policy = captureOocPolicyThreadState(); ++policy.pathActionUses;
        restoreOocPolicyThreadState(policy);
        state.screenState = sts::ScreenState::BATTLE;
    };
    OocAdapterOptions options;
    options.checkpointLeaves = true; options.leafCombats = 3;
    options.leafCaptureStride = 1; options.leafCaptureLimit = 8;
    options.leafObserver = [&](const OocLeafObservation &) { ++observations; };
    // Tiny deterministic outer tree; every leaf uses the real adapter wrapper
    // and RNG-consuming three-combat continuation on a manually made MAP.
    struct Search final : OocGenerativeModel {
        OocGameContextModel adapter;
        std::vector<std::mt19937_64> streams;
        Search(const GameContext &gc, std::shared_ptr<Sampler> sampler, OocAdapterOptions options,
                OocMctsDependencies deps) : adapter(gc, {}, sampler, options, deps) {}
        std::optional<double> terminalValue(OocStateId) const override { return {}; }
        bool isLeafBoundary(OocStateId id) const override { return id != 0; }
        std::vector<OocPlannerAction> legalActions(OocStateId) const override { return {{1, .01}, {2, .99}}; }
        OocStateId sampleSuccessor(OocStateId, OocActionId action, std::mt19937_64 &rng) override {
            (void)rng(); streams.push_back(rng); return action;
        }
        double leafValue(OocStateId) const override { return adapter.leafValue(0); }
        double evaluateLeaf(OocStateId, std::mt19937_64 &rng) override {
            return evaluateLeafWithOutcome(0, rng).value;
        }
        OocLeafEvaluation evaluateLeafWithOutcome(OocStateId, std::mt19937_64 &rng) override {
            const auto value = adapter.evaluateLeafWithOutcome(0, rng);
            streams.push_back(rng); return value;
        }
    };
    LeafStabilityMode mode;
    // The planner visits both actions before PUCT. Four simulations cannot
    // reach a strict visit lock with two actions; six can stop at five.
    constexpr std::uint64_t syntheticBudget = 6;
    mode.seed = 19; mode.expectedSimulations = syntheticBudget;
    mode.childCpuStart = waitedChildCpuSeconds();
    for (std::uint64_t root = 0; root < 2; ++root) {
        StabilityLeaf selected{root, 1, 0, oocLeafCandidateInput(gc, {}), {}};
        for (std::size_t repeat = 0; repeat < 16; ++repeat) selected.repeatSeeds[repeat] = 100 + root * 16 + repeat;
        mode.schedule.push_back(std::move(selected));
    }
    std::vector<ReplayJson> progress;
    mode.progress = [&](ReplayJson row) { progress.push_back(std::move(row)); };
    ReplayJson completed;
    for (unsigned root = 0; root < 2; ++root) {
        OocMctsConfig config; config.seed = 1000 + root; config.allowUnqualifiedRootStop = true;
        const auto policyBefore = captureOocPolicyThreadState();
        const auto callbacksBefore = callbacks, observationsBefore = observations;
        auto plainSampler = std::make_shared<Sampler>();
        Search plain(gc, plainSampler, options, dependencies);
        const auto expected = OocMctsPlanner(config).search(plain, 0, syntheticBudget);
        const auto expectedPolicy = captureOocPolicyThreadState();
        const auto expectedCallbacks = callbacks, expectedObservations = observations;
        restoreOocPolicyThreadState(policyBefore);
        callbacks = callbacksBefore; observations = observationsBefore;
        auto measuredSampler = std::make_shared<Sampler>();
        Search measured(gc, measuredSampler, options, dependencies);
        mode.decisionIndex = root; mode.rootActive = true; leafStabilityMode = &mode;
        const auto actual = OocMctsPlanner(config).search(measured, 0, syntheticBudget);
        ReplayJson differences = ReplayJson::object();
        const auto compare = [&](const char *field, ReplayJson before, ReplayJson after) {
            if (before != after) differences[field] = {{"expected", std::move(before)}, {"actual", std::move(after)}};
        };
        compare("plainAborted", false, expected.aborted);
        compare("measuredAborted", false, actual.aborted);
        compare("selectedAction", expected.selectedAction ? ReplayJson(*expected.selectedAction) : ReplayJson(nullptr),
            actual.selectedAction ? ReplayJson(*actual.selectedAction) : ReplayJson(nullptr));
        compare("simulations", expected.metrics.simulations, actual.metrics.simulations);
        compare("transitionSamples", expected.metrics.transitionSamples, actual.metrics.transitionSamples);
        compare("leafEvaluations", expected.metrics.leafEvaluations, actual.metrics.leafEvaluations);
        compare("nonemptyEqualRngStreams", true, !plain.streams.empty() && plain.streams == measured.streams);
        compare("samplerCalls", plainSampler->calls, measuredSampler->calls);
        compare("combatSamples", plain.adapter.combatSamples(), measured.adapter.combatSamples());
        compare("projectionSteps", plain.adapter.continuationMetrics().projectionSteps,
            measured.adapter.continuationMetrics().projectionSteps);
        compare("callbacks", expectedCallbacks, callbacks);
        compare("observations", expectedObservations, observations);
        compare("pathActionUses", expectedPolicy.pathActionUses, captureOocPolicyThreadState().pathActionUses);
        if (!differences.empty()) throw std::runtime_error("leaf stability selftest root "
            + std::to_string(root) + " parent parity differences: " + differences.dump());
        if (!actual.metrics.earlyStopLockedRoot || actual.metrics.simulations == 0
                || actual.metrics.simulations >= syntheticBudget)
            throw std::runtime_error("leaf stability selftest expected strict visit lock: "
                + ReplayJson{{"completed", actual.metrics.simulations}, {"requested", syntheticBudget},
                    {"earlyStopLockedRoot", actual.metrics.earlyStopLockedRoot}}.dump());
        require(expected.rootActions.size() == actual.rootActions.size(), "same root action count");
        for (std::size_t i = 0; i < expected.rootActions.size(); ++i) {
            const auto &a = expected.rootActions[i], &b = actual.rootActions[i];
            require(a.id == b.id && a.prior == b.prior && a.visits == b.visits && a.q == b.q,
                "same action priors, visits and Q");
        }
        try { validateStabilityRoot(actual, measured.adapter); }
        catch (const LeafStabilityComplete &done) { completed = done.report; }
        require((root == 0 && completed.is_null()) || (root == 1 && completed.at("status") == "STABILITY_MEASURED"),
            "prefix continues between roots and stops after the final completed root");
        mode.rootActive = false; leafStabilityMode = nullptr;
    }
    require(progress.size() == 34 && mode.leaves.size() == 2 && mode.roots.size() == 2,
        "one control and sixteen repetitions at each selected leaf");
    std::set<std::string> streams;
    std::set<double> values;
    for (const auto &leaf : mode.leaves) {
        require(leaf.at("rootValidated") == true && leaf.at("controlComparison").at("status") == "PASS",
            "parent same-RNG control and final root validation");
        for (const auto &sample : leaf.at("repetitions")) {
            require(streams.insert(sample.at("initialRng").get<std::string>()).second, "distinct repeat streams");
            values.insert(sample.at("evaluation").at("value").get<double>());
        }
    }
    require(values.size() > 1, "independent samples exercise a nonconstant target");
    const auto rejects = [&](const std::function<void(LeafStabilityMode &)> &call, const char *reason) {
        LeafStabilityMode invalid;
        invalid.seed = 19; invalid.expectedSimulations = 4;
        invalid.childCpuStart = waitedChildCpuSeconds(); invalid.rootActive = true;
        invalid.schedule = {mode.schedule.front()};
        leafStabilityMode = &invalid;
        ReplayJson failure;
        try { call(invalid); }
        catch (const LeafStabilityComplete &done) { failure = done.report; }
        leafStabilityMode = nullptr;
        require(!failure.is_null() && failure.at("status") == "INVALID" && failure.at("reason") == reason,
            "scheduled failure is invalid without substitution or fallback");
    };
    rejects([&](LeafStabilityMode &) {
        auto wrong = gc; wrong.outcome = sts::GameOutcome::PLAYER_LOSS;
        OocGameContextModel model(wrong, {}, std::make_shared<Sampler>(), options, dependencies);
        std::mt19937_64 rng(1); model.evaluateLeafWithOutcome(0, rng);
    }, "scheduled_leaf_is_not_nonterminal_map");
    rejects([&](LeafStabilityMode &) {
        auto sampler = std::make_shared<Sampler>(); sampler->unsupported = true;
        OocGameContextModel model(gc, {}, sampler, options, dependencies);
        std::mt19937_64 rng(1); model.evaluateLeafWithOutcome(0, rng);
    }, "child_unsupported_or_invalid_evaluation");
    rejects([&](LeafStabilityMode &invalid) {
        invalid.childCpuStart -= 21;
        OocGameContextModel model(gc, {}, std::make_shared<Sampler>(), options, dependencies);
        std::mt19937_64 rng(1); model.evaluateLeafWithOutcome(0, rng);
    }, "cumulative_child_cpu_budget_exhausted");
    for (bool aborted : {false, true}) rejects([&](LeafStabilityMode &) {
        OocGameContextModel model(gc, {}, std::make_shared<Sampler>(), options, dependencies);
        OocMctsResult result; result.aborted = aborted; result.selectedAction = 1; result.metrics.simulations = 4;
        validateStabilityRoot(result, model);
    }, aborted ? "selected_root_search_aborted" : "scheduled_leaf_not_reached");
    std::cout << "ooc_leaf_stability_selftest PASS independent forks, parent search parity, root completion and failures\n";
    return 0;
    } catch (const LeafStabilityComplete &failure) {
        throw std::runtime_error("leaf stability selftest unexpected diagnostic stop: " + failure.report.dump());
    }
}
int oocLeafReplaySelfTest() {
    const auto require = [](bool ok, const char *why) {
        if (!ok) throw std::runtime_error(std::string("leaf replay selftest: ") + why);
    };
    const auto rejects = [&](const std::function<void()> &call, const char *why) {
        bool rejected = false;
        try { call(); } catch (const std::exception &) { rejected = true; }
        require(rejected, why);
    };
    const auto savedPolicy = captureOocPolicyThreadState();
    const auto *savedPath = t_curPath;
    struct Restore {
        OocPolicyThreadState policy; const PathHistory *path; LeafReplayMode *mode;
        ~Restore() { leafReplayMode = mode; restoreOocPolicyThreadState(policy); t_curPath = path; }
    } restore{savedPolicy, savedPath, leafReplayMode};
    require(!leafReplayMode, "diagnostic mode initially off");
    std::mt19937_64 stream(11);
    const auto expected = replayEvaluation(.625, "", false, {50, 80, 4}, 3, 6, stream, true);
    int childWrites = 0;
    const auto copied = forkLeafReplay([&] { ++childWrites; return expected; });
    require(childWrites == 0 && copied == expected, "fork isolates mutations and transports exact result");
    require(compareReplay(expected, copied).at("status") == "PASS", "exact comparator pass");
    for (const char *key : {"value", "terminal", "endpoint", "actualCombats", "projectionSteps", "finalRng"}) {
        auto altered = expected;
        if (std::string(key) == "value") altered[key] = .626;
        else if (std::string(key) == "terminal") altered[key] = true;
        else if (std::string(key) == "endpoint") altered[key]["hp"] = 49;
        else if (std::string(key) == "finalRng") altered[key] = "different";
        else altered[key] = 99;
        require(compareReplay(expected, altered).at("status") == "FAIL", "comparator catches changed field");
    }
    auto unsupported = expected; unsupported["value"] = nullptr; unsupported["error"] = "unsupported_fixture";
    require(compareReplay(expected, unsupported).at("status") == "INVALID", "unsupported is not an ordinary fallback");
    auto mutated = expected; mutated["sourceUnchanged"] = false;
    require(compareReplay(mutated, mutated).at("status") == "INVALID", "source mutation invalidates replay custody");
    rejects([&] { forkLeafReplay([] { return ReplayJson{{"large", std::string(leafReplayByteLimit + 1, 'x')}}; }); },
        "oversize child output rejected");
    rejects([&] { forkLeafReplay([]() -> ReplayJson { _exit(0); }); }, "empty child output rejected");
    rejects([&] { forkLeafReplay([]() -> ReplayJson { for (;;) pause(); }, 20); }, "child wall timeout enforced");
    const int nullFd = open("/dev/null", O_WRONLY);
    require(nullFd >= 0, "open descriptor fixture");
    const int inherited = fcntl(nullFd, F_DUPFD, 100);
    close(nullFd);
    require(inherited >= 100, "reserve inherited descriptor fixture");
    const auto fdResult = forkLeafReplay([&] {
        errno = 0;
        const bool closed = write(inherited, "x", 1) == -1 && errno == EBADF;
        return ReplayJson{{"closed", closed}};
    });
    close(inherited);
    require(fdResult.at("closed") == true, "child closes inherited output descriptors");

    // A directly constructed MAP family with genuine adapter continuation,
    // RNG-consuming combat samples, callback writes and a nonconstant target.
    // There is no generated game/run or model qualification in this fixture.
    struct ReplaySampler final : CombatTransitionSampler {
        mutable unsigned calls = 0;
        CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override {
            return {true, "supported"};
        }
        CombatRuntimeSample sample(const GameContext &gc, const CombatPredictorInputV1 &,
                std::mt19937_64 &rng) const override {
            ++calls;
            auto post = captureCombatTransitionState(gc);
            post.curHp -= 1 + rng() % 4;
            return {CombatRuntimeSample::Outcome::VICTORY, std::move(post)};
        }
    };
    GameContext gc{};
    gc.seed = 0; gc.cc = sts::CharacterClass::IRONCLAD;
    gc.ascension = 20; gc.curHp = 70; gc.maxHp = 80;
    gc.screenState = sts::ScreenState::MAP_SCREEN;
    gc.curRoom = sts::Room::MONSTER;
    gc.info.encounter = sts::MonsterEncounter::CULTIST;
    gc.keysEnabled = false; gc.restRoomResolved = true;
    unsigned callbacks = 0;
    gc.regainControlAction = [&](GameContext &state) {
        ++callbacks; ++state.floorNum; state.screenState = sts::ScreenState::MAP_SCREEN;
    };
    OocMctsDependencies deps;
    deps.policyAvailable = [] { return true; };
    deps.policyLogits = [](const GameContext &, const PathHistory &, const std::vector<GameAction> &actions) {
        return std::vector<double>(actions.size(), 0);
    };
    deps.leafValue = [](const GameContext &state, const PathHistory &) { return state.curHp / 100.0; };
    deps.continuationStep = [](GameContext &state, PathHistory &, std::mt19937_64 &) {
        auto policy = captureOocPolicyThreadState(); ++policy.pathActionUses;
        restoreOocPolicyThreadState(policy);
        state.screenState = sts::ScreenState::BATTLE;
    };
    OocAdapterOptions options;
    options.checkpointLeaves = true; options.leafCombats = 3;
    options.leafCaptureStride = 512; options.leafCaptureLimit = 8;
    unsigned observations = 0;
    options.leafObserver = [&](const OocLeafObservation &) { ++observations; };
    auto sampler = std::make_shared<ReplaySampler>();
    OocGameContextModel model(gc, PathHistory{}, sampler, options, deps);
    for (unsigned i = 0; i < 1024; ++i) model.evaluateLeafWithOutcome(0, stream);
    const auto parentCalls = sampler->calls;
    const auto parentCallbacks = callbacks;
    const auto parentPolicy = captureOocPolicyThreadState();
    LeafReplayMode mode{0, true}; leafReplayMode = &mode;
    ReplayJson report;
    try { model.evaluateLeafWithOutcome(0, stream); }
    catch (const LeafReplayComplete &complete) { report = complete.report; }
    leafReplayMode = nullptr;
    require(report.value("status", "") == "PASS" && report.at("ordinal") == 1025
            && report.at("stateId") == 0 && report.at("parent").at("value") != .5
            && report.at("parent").at("actualCombats") == 3
            && report.at("parent").at("projectionSteps") == 6
            && report.at("parent").at("finalRng") == replayRngString(stream),
        "actual wrapper replays selected MAP nonconstant target and final RNG");
    require(sampler->calls == parentCalls + 3 && callbacks == parentCallbacks + 3
            && captureOocPolicyThreadState().pathActionUses == parentPolicy.pathActionUses + 3
            && model.leafCalls() == 1025 && model.leafObservationCount() == 3 && observations == 2
            && report.at("keysEnabled") == false && report.at("restRoomResolved") == true,
        "child changes do not enter parent sampler, callback, policy or observation counters");
    std::cout << "ooc_leaf_replay_selftest PASS transport bounds, isolation, exact comparator, MAP target\n";
    return 0;
}
}
#endif
