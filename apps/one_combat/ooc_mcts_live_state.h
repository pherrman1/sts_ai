#pragma once
// Internal to the ooc_mcts_* translation units (ooc_mcts_adapter.cpp, ooc_mcts_live_config.cpp,
// ooc_mcts_leaf_probe.cpp, ooc_mcts_policy_step.cpp, ooc_mcts_adapter_selftest.cpp); not a public interface.
// These files were one translation unit until the move-only split of ooc_mcts_adapter.cpp: the state and
// helpers they share live in namespace one_combat::ooc_live_detail (formerly anonymous namespaces), with
// exactly one definition each, in the .cpp named at each block below. Include after the .cpp's own includes.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "ooc_mcts_adapter.h"

namespace one_combat {
// Defined in ooc_mcts_adapter.cpp (compiled in every build, the live advisor included).
namespace ooc_live_detail {
// Diagnostic decision log (STS_OOC_MCTS_DECISION_LOG): what one live search
// treated as a decision inside its tree, at its leaves and in its rollouts.
// Observation only; nothing here feeds back into search or play.
struct OocDecisionLog {
    std::map<std::string, std::map<std::string, std::uint64_t>> counts;
    nlohmann::json sampleRollouts = nlohmann::json::array();
    nlohmann::json *rollout = nullptr;   // sampled rollout being recorded
    bool inRollout = false;
    std::size_t sampleLimit = 3;
    void add(const std::string &section, const std::string &key) { ++counts[section][key]; }
};
template<class Checkpoint, class Step>
double boundedContinuation(int maxSteps, Checkpoint checkpoint, Step advance) {
    for (int step=0; step<maxSteps; ++step) {
        if (const auto value=checkpoint()) return *value;
        advance();
    }
    if (const auto value=checkpoint()) return *value;
    throw sts::search::OocSearchUnsupported("continuation_step_limit_" + std::to_string(maxSteps));
}
}
using namespace ooc_live_detail;
}

#ifndef STS_LIVE_ADVISOR
namespace one_combat {
// Defined in ooc_mcts_adapter.cpp (file-static before the split).
bool heart1FullScreen(const GameContext &gc);
// Defined in ooc_mcts_adapter.cpp.
namespace ooc_live_detail {
using ReplayJson = nlohmann::json;
constexpr std::size_t leafReplayByteLimit = 64 * 1024;
struct LeafReplayMode { std::uint64_t seed; bool rootActive = false; };
// Intentionally not std::exception: the driver must not publish an ordinary
// failed-run/profile result for this deliberate, pre-action diagnostic stop.
struct LeafReplayComplete { ReplayJson report; };
struct StabilityLeaf {
    std::uint64_t decisionIndex, ordinal, expectedStateId;
    ReplayJson expectedInput;
    std::array<std::uint64_t, 16> repeatSeeds;
};
struct LeafStabilityMode {
    std::uint64_t seed = 0, decisionIndex = 0, expectedSimulations = 4096;
    bool rootActive = false;
    double childCpuStart = 0;
    std::string planSha256;
    std::vector<StabilityLeaf> schedule;
    ReplayJson leaves = ReplayJson::array(), roots = ReplayJson::array();
    std::function<void(ReplayJson)> progress;
};
struct LeafStabilityComplete { ReplayJson report; };
// Preserve observers and run-local policy bookkeeping across detached work.
struct ImaginedScope {
    const PathHistory *path = t_curPath;
    std::string rows = std::move(t_oocStrategicTraceRows);
    int decision = t_oocStrategicTraceDecision;
    bool shop = t_shopV, tok = t_tokCheckPending;
    int probeDecision = t_actFightProbeDecisionIdx, probeAction = t_actFightProbeActionIdx,
        probeFuture = t_actFightProbeFutureIdx;
    decltype(sts::search::g_onGameActionExecute) observer = std::move(sts::search::g_onGameActionExecute);
    decltype(sts::search::g_onCombatDecision) combatObserver=std::move(sts::search::g_onCombatDecision);
    decltype(sts::g_onBattleExitPersistent) exitObserver=std::move(sts::g_onBattleExitPersistent);
    sts::search::NativeSilverCombatStats silver = sts::search::g_nativeSilverCombatStats;
    bool disallowed = sts::search::g_disallowImaginedCombat;
    ImaginedScope() {
        sts::search::g_disallowImaginedCombat=true;
        t_tokCheckPending=false; sts::search::g_onGameActionExecute={};
        sts::search::g_onCombatDecision={};
        sts::g_onBattleExitPersistent={};
    }
    ~ImaginedScope() {
        t_curPath=path; t_oocStrategicTraceRows=std::move(rows); t_oocStrategicTraceDecision=decision;
        t_shopV=shop; t_tokCheckPending=tok;
        t_actFightProbeDecisionIdx=probeDecision; t_actFightProbeActionIdx=probeAction; t_actFightProbeFutureIdx=probeFuture;
        sts::search::g_onGameActionExecute=std::move(observer);
        sts::search::g_onCombatDecision=std::move(combatObserver);
        sts::g_onBattleExitPersistent=std::move(exitObserver);
        sts::search::g_nativeSilverCombatStats=silver;
        sts::search::g_disallowImaginedCombat=disallowed;
    }
};
extern std::string liveGraphPath;
extern std::uint64_t liveGraphDecisionIndex;
extern std::mutex liveTraceMutex;
extern LeafReplayMode *leafReplayMode;
extern LeafStabilityMode *leafStabilityMode;
double waitedChildCpuSeconds();
ReplayJson stabilityReport(const std::string &status, const std::string &reason);
[[noreturn]] void failStability(const std::string &reason);
void validateStabilityRoot(const sts::search::OocMctsResult &result, const OocGameContextModel &model);
ReplayJson replayReport(const std::string &status, const std::string &reason);
void requireReplaySingleThread();
std::string replayRngString(const std::mt19937_64 &rng);
ReplayJson replayEvaluation(std::optional<double> value, const std::string &error, bool terminal,
    const sts::search::OocEndpoint &endpoint, std::uint64_t combats, std::uint64_t steps,
    const std::mt19937_64 &rng, bool unchanged);
ReplayJson compareReplay(const ReplayJson &parent, const ReplayJson &child);
ReplayJson forkLeafReplay(const std::function<ReplayJson()> &evaluate, int timeoutMs = 10000, int cpuSeconds = 10,
    std::size_t byteLimit = leafReplayByteLimit);
GameContext detachedCopy(const GameContext &parent);
void sampleNoncombatFuture(GameContext &gc, std::mt19937_64 &rng);
std::uint64_t outcomeEquivalenceKeyOf(const GameContext &g, const PathHistory &path);
void require(bool ok, const char *why);
int bossesCleared(const GameContext &gc);
double bossLeafUtility(const CombatTransitionExpectation &estimate);
std::shared_ptr<const CombatTransitionSampler> maskInitialSmokeBomb(
    std::shared_ptr<const CombatTransitionSampler> sampler);
void applySampledCombatExit(GameContext &gc, const CombatRuntimeSample &sample);
std::string candidateLabel(const GameContext &source, const OocGameContextModel::Candidate &action);
extern thread_local OocDecisionLog *t_decisionLog;
extern std::string decisionLogPath;
std::string logScreen(const GameContext &gc);
std::string mctsChoiceKey(sts::search::OocSemanticAction action, const GameContext &gc, bool treeRules);
}

// Defined in ooc_mcts_live_config.cpp.
namespace ooc_live_detail {
constexpr std::uint64_t kA20MapRootSims = 1024;
// STS_OOC_ROOT_PROBE_GRID=LEAF:H,... (research, root quality, default off): instead of the deep and uniform searches, the
// probe runs uniform-root searches per (leaf, horizon) with _GRID_SEEDS seeds of _GRID_SIMS simulations; see
// observeOocRootProbe. _GRID_SR is the heart1 value head of leaf `sr`; _EXIT=1 ends the process after the last row.
struct RootProbeGridEntry { bool sr; unsigned horizon; };
// STS_OOC_SIBLING_CAPTURE (research, default off): OocSiblingLeafCapture rows
// for every STS_OOC_SIBLING_EVERY-th searched decision.
struct LiveSiblingCapture {
    std::shared_ptr<std::ofstream> out;
    std::uint64_t every = 4, maxLeaves = 256;
    unsigned repeats = 1, longRepeats = 0, refereeRepeats = 0, maxDepth = 2;
    bool commonSeeds = false, swkeyedRepeats = false;
    bool mono = false;
    unsigned monoRepeats = 16;
    std::vector<std::string> vrArms;
    unsigned vrRepeats = 0;
};
CombatRuntimeSample playImaginedCombatWithSilver(const GameContext &source, std::mt19937_64 &rng,
    int simulations, bool rootPrior);
// Opt-in (STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS=N): keeps the CTM for every
// combat it supports and plays only the combats it refuses with plain Silver at
// N simulations, instead of aborting the whole search to the V4 fallback.
// Opt-in (STS_OOC_MCTS_ACT4_SILVER_SIMS=M): also plays Shield and Spear and the
// Heart with plain Silver at M simulations, because no CTM was trained on them.
// Either count may be 0 (that route off). Counts per reason are reported per run
// as [ooc-silver-fallback]; Act-4 combats count as "act4_silver".
class SilverFallbackCombatTransitionSampler final : public CombatTransitionSampler {
    std::shared_ptr<const CombatTransitionSampler> inner_;
    int simulations_;
    int act4Simulations_;
    bool act4(const CombatPredictorInputV1 &input) const {
        return act4Simulations_ > 0
            && (input.globals.encounter == static_cast<int>(sts::MonsterEncounter::SHIELD_AND_SPEAR)
                || input.globals.encounter == static_cast<int>(sts::MonsterEncounter::THE_HEART));
    }
    mutable std::mutex mutex_;
    mutable std::map<std::string, std::uint64_t> reasons_;
    void count(const std::string &reason) const {
        std::lock_guard<std::mutex> lock(mutex_);
        ++reasons_[reason.empty() ? "unspecified" : reason];
    }
public:
    SilverFallbackCombatTransitionSampler(std::shared_ptr<const CombatTransitionSampler> inner, int simulations,
                                          int act4Simulations = 0)
        : inner_(std::move(inner)), simulations_(simulations), act4Simulations_(act4Simulations) {}
    std::map<std::string, std::uint64_t> takeReasons() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::exchange(reasons_, {});
    }
    std::unique_ptr<PreparedCombatTransition> prepare(const GameContext &gc,
            const CombatPredictorInputV1 &input) const override {
        const bool act4Route = act4(input);
        std::unique_ptr<PreparedCombatTransition> prepared;
        if (!act4Route) {
            prepared = inner_->prepare(gc, input);
            if (prepared->support().supported || simulations_ == 0) return prepared;
        }
        count(act4Route ? "act4_silver" : prepared->support().reason);
        class SilverPrepared final : public PreparedCombatTransition {
            GameContext gc_;
            int simulations_;
            CombatRuntimeSupport support_{true, {}};
        public:
            SilverPrepared(const GameContext &gc, int simulations) : gc_(detachedCopy(gc)), simulations_(simulations) {}
            const CombatRuntimeSupport &support() const override { return support_; }
            CombatRuntimeSample sample(std::mt19937_64 &rng) const override {
                return playImaginedCombatWithSilver(gc_, rng, simulations_, false);
            }
        };
        return std::make_unique<SilverPrepared>(gc, act4Route ? act4Simulations_ : simulations_);
    }
    CombatRuntimeSupport support(const GameContext &gc, const CombatPredictorInputV1 &input) const override {
        if (simulations_ > 0 || act4(input)) return {true, {}};
        return inner_->support(gc, input);
    }
    CombatRuntimeSupport forecastSupport(const CombatPredictorInputV1 &input) const override {
        return inner_->forecastSupport(input);
    }
    CombatTransitionExpectation forecastExpectation(const CombatPredictorInputV1 &input) const override {
        return inner_->forecastExpectation(input);
    }
    CombatTransitionExpectation expectation(const GameContext &gc, const CombatPredictorInputV1 &input) const override {
        return inner_->expectation(gc, input);
    }
    bool modelsSmokeBombEscape() const override { return inner_->modelsSmokeBombEscape(); }
    CombatRuntimeSample sample(const GameContext &gc, const CombatPredictorInputV1 &input,
                               std::mt19937_64 &rng) const override {
        if (act4(input)) {
            count("act4_silver");
            return playImaginedCombatWithSilver(gc, rng, act4Simulations_, false);
        }
        const auto support = inner_->support(gc, input);
        if (support.supported) return inner_->sample(gc, input, rng);
        if (simulations_ == 0) return {};
        count(support.reason);
        return playImaginedCombatWithSilver(gc, rng, simulations_, false);
    }
};
extern bool liveEnabled;
extern std::uint64_t liveSimulations;
extern double liveFullBudgetFraction;
extern std::uint64_t liveFastRootCap;
extern std::uint64_t liveFullRootSims;
extern bool liveFullRootSimsExplicit;
extern double liveRootNoiseFraction, liveRootNoiseAlpha;
extern std::uint32_t liveGumbelRootActions;
extern double liveGumbelRootScale;
extern double liveGumbelQCap;
extern std::string liveRootComparePath;
extern std::string liveCampfirePricePath;
extern unsigned liveCampfirePriceN;
extern std::uint32_t liveCampfirePriceScreens;
extern unsigned liveCampfirePriceTop;
extern bool liveCampfirePriceRecords, liveCampfirePriceActEndOnly;
extern std::string liveRootProbePath;
extern std::set<std::uint64_t> liveRootProbeIndices;
extern std::uint64_t liveRootProbeDeep;
extern std::vector<RootProbeGridEntry> liveRootProbeGrid;
extern unsigned liveRootProbeGridSeeds;
extern std::uint64_t liveRootProbeGridSims;
extern std::shared_ptr<const one_combat::heart1::Net> liveRootProbeGridNet;
extern std::string liveRootProbeGridNetPath, liveRootProbeGridNetSha256;
extern bool liveRootProbeExit;
bool liveMapOnlyA20(const GameContext &gc);
double livePriorShareFor(const GameContext &gc);
extern int livePlaySampleFloor;
extern double livePlaySampleTemperature;
extern std::shared_ptr<const CompactTreeNet> liveLearnedStopNet;
extern double liveLearnedStopTau;
extern sts::search::OocMctsConfig liveConfig;
extern OocAdapterOptions liveOptions;
extern std::shared_ptr<const CombatTransitionSampler> liveSampler;
extern std::shared_ptr<const CombatTransitionSampler> liveSamplerA20;
extern std::shared_ptr<const CombatTransitionSampler> liveFallbackSampler, liveFallbackSamplerA20;
std::shared_ptr<const CombatTransitionSampler> liveSamplerFor(const GameContext &gc);
extern std::unique_ptr<OocLeafCaptureSink> liveLeafCapture;
extern std::optional<LiveSiblingCapture> liveSibling;
extern std::string pendingLeafCapturePath;
extern std::string liveTrace, liveRootLockTrace, liveCheckpointTrace, liveRootTrace;
extern int liveUnsupportedSilverSims;
extern int liveAct4SilverSims;
std::uint64_t splitMix64(std::uint64_t x);
void applyLiveControl(const std::string &key, const std::string &value, sts::search::OocMctsConfig &config,
    OocAdapterOptions &opts);
void recordSearchAbort(const sts::search::OocMctsResult &result, OocContinuationMetrics &continuation);
double threadCpuSeconds();
extern std::string liveReuseTrace;
}
}
#endif
