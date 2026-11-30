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
nlohmann::json effectiveOocPolicySpecification();
#endif

#ifndef STS_LIVE_ADVISOR
namespace one_combat {

const std::vector<std::string> &oocLearnedStopFeatureNames() {
    static const std::vector<std::string> names{"log2_sims", "gap_frac", "top_visit_frac", "second_visit_frac",
        "top_prior", "second_prior", "top_is_prior_argmax", "top_q_minus_best_other_q", "top_q_minus_second_q",
        "best_q_minus_top_q", "n_actions", "act", "floor", "screen"};
    return names;
}

// Matches features() in tools/ooc_learned_stop.py: leaders by visits, then by prior, ties to the lower id;
// Q comparisons over visited actions only. stats needs at least two actions.
std::vector<float> oocLearnedStopFeatures(std::uint64_t simulations,
                                          const std::vector<sts::search::OocRootActionStats> &stats,
                                          int act, int floor, int screen) {
    const auto better = [](const sts::search::OocRootActionStats &a, const sts::search::OocRootActionStats &b) {
        return a.visits != b.visits ? a.visits > b.visits : a.id < b.id;
    };
    const sts::search::OocRootActionStats *top = nullptr, *second = nullptr, *priorTop = nullptr;
    for (const auto &a : stats) {
        if (!top || better(a, *top)) { second = top; top = &a; }
        else if (!second || better(a, *second)) second = &a;
        if (!priorTop || a.prior > priorTop->prior || (a.prior == priorTop->prior && a.id < priorTop->id)) priorTop = &a;
    }
    if (!second) throw std::logic_error("oocLearnedStopFeatures needs two root actions");
    std::optional<double> bestOther, bestVisited;
    for (const auto &a : stats) {
        if (!a.visits) continue;
        bestVisited = std::max(bestVisited.value_or(a.q), a.q);
        if (a.id != top->id) bestOther = std::max(bestOther.value_or(a.q), a.q);
    }
    const double c = double(simulations);
    return {float(std::log2(c)), float((double(top->visits) - double(second->visits)) / c),
            float(double(top->visits) / c), float(double(second->visits) / c), float(top->prior),
            float(second->prior), priorTop->id == top->id ? 1.0f : 0.0f,
            float(top->q - bestOther.value_or(top->q)), float(top->q - second->q),
            float(bestVisited.value_or(top->q) - top->q), float(stats.size()), float(act), float(floor),
            float(screen)};
}

std::shared_ptr<const CompactTreeNet> loadOocLearnedStopNet(const std::string &path) {
    std::unordered_map<std::string, int> index;
    const auto &names = oocLearnedStopFeatureNames();
    for (std::size_t i = 0; i < names.size(); ++i) index[names[i]] = int(i);
    auto net = std::make_shared<CompactTreeNet>();
    if (!net->load(path, index, "ooc-learned-stop") || !net->logistic)
        throw std::runtime_error("STS_OOC_MCTS_LEARNED_STOP: " + path + " is not a logistic CompactTreeNet over the learned-stop features");
    return net;
}

// ooclearnedstoptest FIXTURE.jsonl MODEL: features and predictions match tools/ooc_learned_stop.py export.
int oocLearnedStopTestCommand(int argc, char **argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: one_combat ooclearnedstoptest <fixture.jsonl> <trees.txt>\n"); return 2; }
    const auto net = loadOocLearnedStopNet(argv[3]);
    std::ifstream in(argv[2]);
    if (!in) throw std::runtime_error("ooclearnedstoptest: cannot open fixture");
    std::string line; std::size_t rows = 0, bad = 0; double maxError = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const auto row = nlohmann::json::parse(line);
        std::vector<sts::search::OocRootActionStats> stats;
        for (const auto &a : row.at("actions"))
            stats.push_back({a.at("id").get<sts::search::OocActionId>(), a.at("prior").get<double>(),
                             a.at("visits").get<std::uint64_t>(), a.at("q").get<double>()});
        const double p = net->predict(oocLearnedStopFeatures(row.at("simulations").get<std::uint64_t>(), stats,
            row.at("act").get<int>(), row.at("floor").get<int>(), row.at("screen").get<int>()));
        const double error = std::abs(p - row.at("p_same").get<double>());
        maxError = std::max(maxError, error); bad += error > 1e-5; ++rows;
    }
    std::printf("ooclearnedstoptest rows=%zu mismatched=%zu max_abs_error=%.3g\n", rows, bad, maxError);
    return rows && !bad ? 0 : 1;
}

namespace ooc_live_detail {
bool liveEnabled = false;
std::optional<bool> liveRealLearnedStop;   // STS_OOC_MCTS_REAL_LEARNED_STOP; unset: on at A20 (ADR-0054)
std::uint64_t liveSimulations = 512;
// Playout-cap randomization (STS_OOC_MCTS_FULL_BUDGET_FRACTION); 0 is off.
double liveFullBudgetFraction = 0;
// KataGo-style fast-root cap (STS_OOC_MCTS_FAST_ROOT_CAP): with playout-cap randomization on, a
// root that is not a full-budget root searches at most this many simulations (its early stops
// still apply below it). Unset: 1024 (Philipp 2026-10-21); 0 restores the uncapped fast roots.
std::uint64_t liveFastRootCap = 0;
// STS_OOC_MCTS_FULL_ROOT_SIMS=N: a full-budget root of a playout-cap-randomized run searches exactly N simulations
// instead of STS_OOC_MCTS_SIMS (offline scoring keeps the whole budget). Unset: at ascension 20 under ADR-0061's
// map-only default, every searched map root stops at 1,024 (kA20MapRootSims, ADR-0065, SPRT §741); =0 restores the
// whole STS_OOC_MCTS_SIMS budget there.
std::uint64_t liveFullRootSims = 0;
bool liveFullRootSimsExplicit = false;
// STS_OOC_MCTS_PRIOR_SHARE_STOP=H (H in (0.5, 1], 0 = off): a full-budget map root stops after 128, 256 or 512
// completed simulations (those below its budget) once the most-visited action is the prior argmax and holds at least
// H of the root visits (OocMctsConfig::priorShareStopFraction). Offline rule S_prior of
// docs/experiments/evidence/map_root_maxq_count_20261101/budget_stop.py. Needs STS_OOC_MCTS_FULL_BUDGET_FRACTION.
// Unset: at ascension 20 under ADR-0061's map-only default, H = 0.9 (kA20PriorShareStop, ADR-0066, NI §753); =0
// restores the full map-root budget there.
double livePriorShareStop = 0;
bool livePriorShareStopExplicit = false;
constexpr double kA20PriorShareStop = 0.9;
// Self-play exploration for AZ data runs (both opt-in, off by default):
// STS_OOC_MCTS_ROOT_NOISE=FRACTION[:ALPHA] mixes Dirichlet noise into the root PUCT prior;
// STS_OOC_MCTS_PLAY_SAMPLE=FLOOR[:TEMPERATURE] plays a root action sampled in proportion to
// visits^(1/T) at decisions on floors <= FLOOR instead of the most-visited one.
double liveRootNoiseFraction = 0, liveRootNoiseAlpha = 0.3;
// STS_OOC_MCTS_GUMBEL_ROOT=M[:SCALE] (opt-in, off by default): full-budget roots of a
// playout-cap-randomized run search with a Gumbel sequential-halving root over M sampled actions
// (OocMctsConfig::gumbelRootActions) instead of PUCT; fast roots stay PUCT.
std::uint32_t liveGumbelRootActions = 0;
double liveGumbelRootScale = 1;
// STS_OOC_MCTS_GUMBEL_QCAP=CAP (opt-in, needs STS_OOC_MCTS_GUMBEL_ROOT): the Gumbel root's Q term is
// the standard-error z-score clipped to +-CAP logits (OocMctsConfig::gumbelQCap) instead of mctx's
// (50 + max N) * min-max-normalised Q, so Q cannot outvote a strong prior. Unset keeps the old term.
double liveGumbelQCap = 0;
// STS_OOC_MCTS_ROOT_COMPARE=PATH (research): at each full-budget root, after the real search, run an
// 8192-simulation reference split evenly over every root action and Gumbel roots (M = 4 and 16) at
// 512/1024/2048 on the same model with their own seeds, and append one JSONL row per root. The played
// action and the run are unchanged.
std::string liveRootComparePath;
// STS_OOC_CAMPFIRE_PRICE=PATH, STS_OOC_CAMPFIRE_PRICE_N=N (research, default off, 1..256, default 16): see
// observeOocCampfirePrice.
std::string liveCampfirePricePath;
unsigned liveCampfirePriceN = 16;
// STS_OOC_CAMPFIRE_PRICE_SCREENS=all|LIST (research, default rest; LIST as STS_OOC_MCTS_SCREENS) and
// STS_OOC_CAMPFIRE_PRICE_TOP=K (1..64, default all): the same price at other real OOC roots (sibling-value noise and
// bias, #881), for the K highest-prior root actions only.
std::uint32_t liveCampfirePriceScreens = 1u << int(sts::ScreenState::REST_ROOM);
unsigned liveCampfirePriceTop = 0;
// STS_OOC_CAMPFIRE_PRICE_RECORDS=1 (research, default off): each act-end rollout also writes the public records of its
// start and act-end states (act-by-act value labels). STS_OOC_CAMPFIRE_PRICE_ACT_END_ONLY=1 (research, default off):
// skip the leaf rollouts.
bool liveCampfirePriceRecords = false, liveCampfirePriceActEndOnly = false;
// STS_OOC_ROOT_PROBE=PATH, STS_OOC_ROOT_PROBE_INDICES=I,J,..., STS_OOC_ROOT_PROBE_DEEP=N (research, #882, default off):
// see observeOocRootProbe.
std::string liveRootProbePath;
std::set<std::uint64_t> liveRootProbeIndices;
std::uint64_t liveRootProbeDeep = 32768;
std::vector<RootProbeGridEntry> liveRootProbeGrid;
unsigned liveRootProbeGridSeeds = 4;
std::uint64_t liveRootProbeGridSims = 16384;
std::shared_ptr<const one_combat::heart1::Net> liveRootProbeGridNet;
std::string liveRootProbeGridNetPath, liveRootProbeGridNetSha256;
bool liveRootProbeExit = false;
// Map-only search screen (#854): STS_OOC_MCTS_SCREENS=all|none|LIST, LIST a comma list of
// map,event,rewards,boss_relic,card_select,treasure,rest,shop. Real roots on an unlisted screen skip the search after
// the rule chain and student_sel decides them (liveOocMctsScreenExcluded); imagined decisions are unchanged.
// ADR-TBD (§683): unset, with the heart1 prior and outside the live advisor, real roots at ascension 20 search only
// map screens, each at the full budget (liveSearchScreensA20Default); STS_OOC_MCTS_SCREENS=all restores every screen.
std::uint32_t liveSearchScreens = ~0u;
bool liveSearchScreensSet = false;
bool liveSearchScreensA20Default = false;
bool liveMapOnlyA20(const GameContext &gc) {
    return liveEnabled && liveSearchScreensA20Default && gc.ascension >= 20;
}
// The A20 prior-share default (ADR-0066) is in force for this run: map-only default, playout caps on, flag unset.
bool livePriorShareA20Default() {
    return liveSearchScreensA20Default && !livePriorShareStopExplicit && liveFullBudgetFraction > 0;
}
// Prior-share stop fraction for a root at gc (0 = off): the explicit flag, else the A20 default.
double livePriorShareFor(const GameContext &gc) {
    if (livePriorShareStopExplicit) return livePriorShareStop;
    return livePriorShareA20Default() && liveMapOnlyA20(gc) ? kA20PriorShareStop : 0;
}
int livePlaySampleFloor = -1;
double livePlaySampleTemperature = 1;
// Learned stop (STS_OOC_MCTS_LEARNED_STOP=PATH:TAU, research, opt-in): a logistic CompactTreeNet of
// P(the root visit leader is the full search's choice), checked at 128..2048 simulations; stop at >= TAU.
std::shared_ptr<const CompactTreeNet> liveLearnedStopNet;
double liveLearnedStopTau = 0;
sts::search::OocMctsConfig liveConfig;
OocAdapterOptions liveOptions{true};
std::shared_ptr<const CombatTransitionSampler> liveSampler;
// STS_OOC_MCTS_A20_CTM (§470; on by default with the automatic stack, ADR-0033): the bundled A20 stack, used for
// ascension-20 decisions.
std::shared_ptr<const CombatTransitionSampler> liveSamplerA20;
// STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS: liveSampler / liveSamplerA20 wrapped by the Silver fallback.
std::shared_ptr<const CombatTransitionSampler> liveFallbackSampler, liveFallbackSamplerA20;
std::shared_ptr<const CombatTransitionSampler> liveSamplerFor(const GameContext &gc) {
    if (!liveSamplerA20 || gc.ascension < 20) return liveFallbackSampler ? liveFallbackSampler : liveSampler;
    static std::atomic<bool> announced{false};
    if (!announced.exchange(true)) std::cout << "[ctm-a20] ascension-20 decisions use pathb-a20\n";
    return liveFallbackSamplerA20 ? liveFallbackSamplerA20 : liveSamplerA20;
}
std::unique_ptr<OocLeafCaptureSink> liveLeafCapture;
std::optional<LiveSiblingCapture> liveSibling;
std::string pendingLeafCapturePath;
nlohmann::json pendingLeafCaptureProvenance;
std::string liveTrace, liveRootLockTrace, liveCheckpointTrace, liveRootTrace;
// Plays one imagined combat with native Silver at a flat budget, root prior on
// or off. The hidden combat future is redrawn from the planner RNG: gc.seed,
// from which BattleContext::init re-derives four streams (seed + floor), and
// the six carried streams (counters kept), as redrawNativeFuture does for the
// selective audit. Live OOC MCTS already redraws gc.seed in
// sampleNoncombatFuture before every combat (sampleNoncombat is always on), so
// the seed redraw here is a safeguard for callers without it; it does change
// the resolver's RNG draws, so reproducing §411 needs its binary. The Silver
// planner seed comes from the same RNG. A Silver stall or failure returns
// UNSUPPORTED.
CombatRuntimeSample playImaginedCombatWithSilver(const GameContext &source, std::mt19937_64 &rng,
                                                 int simulations, bool rootPrior) {
    GameContext gc = detachedCopy(source);
    gc.seed = rng();
    for (auto stream : {&gc.aiRng, &gc.cardRandomRng, &gc.miscRng, &gc.monsterHpRng,
                        &gc.potionRng, &gc.shuffleRng}) {
        const auto counter = stream->counter;
        *stream = sts::Random(rng());
        stream->counter = counter;
    }
    const std::uint64_t plannerSeed = rng(), agentSeed = rng();
    namespace S = sts::search;
    struct Scope {
        bool disallow = S::g_disallowImaginedCombat;
        std::optional<std::uint64_t> planner = S::g_nativeSilverPlannerSeedOverride;
        std::optional<bool> prior = S::g_nativeSilverRootPriorOverride;
        std::optional<S::NativeSilverBudgetOverride> budget = S::g_nativeSilverBudgetOverride;
        std::optional<S::SilverSearcher::RolloutConfig> rollout = S::g_nativeSilverRolloutOverride;
        std::function<void(const sts::BattleContext &, GameContext &)> raw = std::move(sts::g_onBattleExitRaw);
        std::function<void(const sts::BattleContext &)> decision = std::move(S::g_onCombatDecision);
        ~Scope() {
            S::g_disallowImaginedCombat = disallow; S::g_nativeSilverPlannerSeedOverride = planner;
            S::g_nativeSilverRootPriorOverride = prior; S::g_nativeSilverBudgetOverride = budget;
            S::g_nativeSilverRolloutOverride = rollout;
            sts::g_onBattleExitRaw = std::move(raw); S::g_onCombatDecision = std::move(decision);
        }
    } scope;
    S::g_disallowImaginedCombat = false;
    S::g_nativeSilverPlannerSeedOverride = plannerSeed;
    S::g_nativeSilverRootPriorOverride = rootPrior;
    S::g_nativeSilverBudgetOverride = S::NativeSilverBudgetOverride{};
    // Imagined fights keep greedy playouts: STS_SILVER_ROLLOUT_PRIOR is for real fights only.
    S::SilverSearcher::RolloutConfig rollout = S::g_nativeSilverRolloutOverride
        ? *S::g_nativeSilverRolloutOverride : S::SilverSearcher::envRolloutConfig();
    rollout.prior = false;
    S::g_nativeSilverRolloutOverride = rollout;
    std::optional<CombatTransitionPersistentState> rawPost;
    sts::g_onBattleExitRaw = [&](const sts::BattleContext &, GameContext &g) {
        if (!rawPost) rawPost = captureCombatTransitionState(g);
    };
    S::ScumSearchAgent2 agent;
    agent.simulationCountBase = simulations;
    agent.rng.seed(static_cast<unsigned>(agentSeed));
    sts::BattleContext bc;
    try {
        agent.playoutBattle(gc, bc);
    } catch (const S::OocSearchUnsupported &) {
        throw;
    } catch (const std::exception &) {
        return {};
    }
    if (bc.outcome == sts::Outcome::PLAYER_LOSS) return {CombatRuntimeSample::Outcome::DEATH, {}};
    if (bc.outcome != sts::Outcome::PLAYER_VICTORY) return {};
    bc.exitBattle(gc);
    if (!rawPost) return {};
    return {rawPost->smokeBombUsed ? CombatRuntimeSample::Outcome::ESCAPE
                                   : CombatRuntimeSample::Outcome::VICTORY, *rawPost};
}
// Research only (STS_OOC_MCTS_COMBAT_RESOLVER=silver): resolves each imagined
// combat with playImaginedCombatWithSilver, root prior on. Every combat is
// supported; a Silver failure aborts that search as a CTM support miss does.
class SilverCombatTransitionSampler final : public CombatTransitionSampler {
    int simulations_;
public:
    explicit SilverCombatTransitionSampler(int simulations) : simulations_(simulations) {}
    CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override {
        return {true, {}};
    }
    bool modelsSmokeBombEscape() const override { return true; }
    CombatRuntimeSample sample(const GameContext &source, const CombatPredictorInputV1 &,
                               std::mt19937_64 &rng) const override {
        return playImaginedCombatWithSilver(source, rng, simulations_, true);
    }
};
int liveSilverResolverSims = 0;
// Combat transition model files the live search loaded (liveOocMctsCtmArtifacts).
nlohmann::json liveCtmArtifacts = nlohmann::json::array();
int liveUnsupportedSilverSims = 0;
int liveAct4SilverSims = 0;

std::uint64_t splitMix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
// Parsing is strict: no whitespace, trailing text, nonfinite or out-of-range knobs.
void applyLiveControl(const std::string &key, const std::string &value,
                      sts::search::OocMctsConfig &config, OocAdapterOptions &opts) {
    const auto invalid = [&] { throw std::runtime_error(key + " invalid value: " + value); };
    const auto choice = [&](const char *a, const char *b) {
        if (value == a) return false;
        if (value == b) return true;
        invalid(); return false;
    };
    const auto number = [&] {
        if (value.empty() || value.find_first_not_of("0123456789.+-eE") != std::string::npos) invalid();
        std::size_t end = 0; double x = 0;
        try { x = std::stod(value, &end); } catch (...) { invalid(); }
        if (end != value.size() || !std::isfinite(x)) invalid();
        return x;
    };
    const auto integer = [&] {
        if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos) invalid();
        unsigned long long x = 0;
        try { x = std::stoull(value); } catch (...) { invalid(); }
        return x;
    };
    if (key == "STS_OOC_MCTS_PRIOR") {
        if (value != "policy" && value != "uniform" && value != "heart1" && value != "heart1full") invalid();
        opts.uniformPrior = value == "uniform";
        opts.heart1Prior = value == "heart1" || value == "heart1full";
        opts.heart1Coverage = value == "heart1full";
    }
    else if (key == "STS_OOC_MCTS_LEAF_VALUE") {
        opts.constantLeaf = opts.bossLeaf = opts.bossRollout = opts.directLeaf = opts.screenLeaf = opts.screenGbm = false;
        if (value == "native") {}
        else if (value == "bossrollout") opts.bossRollout = true;
        else if (value == "constant") opts.constantLeaf = true;
        else if (value == "boss") opts.bossLeaf = true;
        else if (value == "direct") opts.directLeaf = true;
        else if (value == "screen") opts.screenLeaf = true;
        else if (value == "screengbm") opts.screenLeaf = opts.screenGbm = true;
        else invalid();
    }
    else if (key == "STS_OOC_MCTS_LEAF_POLICY") {
        if (value != "v4" && value != "uniform" && value != "prior" && value != "heart1") invalid();
        opts.uniformLeafPolicy = value == "uniform"; opts.priorLeafPolicy = value == "prior";
        opts.heart1LeafPolicy = value == "heart1";
    }
    else if (key == "STS_OOC_MCTS_TARGET_PRIOR") opts.targetPrior = choice("0", "1");
    else if (key == "STS_OOC_MCTS_POTION_KEEP_PRIOR") opts.potionKeepPrior = choice("0", "1");
    else if (key == "STS_OOC_MCTS_LEAF_SELECTS") opts.heart1LeafSelects = choice("chain", "heart1");
    else if (key == "STS_OOC_MCTS_CPU_SECONDS") {
        const double x = number(); if (x < 0 || x > 10) invalid(); opts.cpuBudgetSeconds = x;
    }
    else if (key == "STS_OOC_MCTS_ROLLOUT_SHOP") opts.greedyRolloutShop = choice("planner", "greedy");
    else if (key == "STS_OOC_MCTS_TREE_RULES") opts.treeRules = choice("0", "1");
    else if (key == "STS_OOC_MCTS_EARLY_STOP") config.allowUnqualifiedRootStop = choice("0", "1");
    else if (key == "STS_OOC_MCTS_GAP_STOP_20") config.stopAt512VisitGap20 = choice("0", "1");
    else if (key == "STS_OOC_MCTS_GAP_STOP") {
        // "0" (off) or "C1,C2,...:G": checkpoints in simulations and the gap fraction G in (0, 1].
        config.gapStopSimulations.clear(); config.gapStopFraction = 0;
        if (value != "0") {
            const auto colon = value.find(':');
            if (colon == std::string::npos || colon == 0 || colon + 1 == value.size()) invalid();
            std::size_t pos = 0;
            const std::string list = value.substr(0, colon), gap = value.substr(colon + 1);
            while (pos <= list.size()) {
                const auto comma = std::min(list.find(',', pos), list.size());
                const std::string item = list.substr(pos, comma - pos);
                if (item.empty() || item.find_first_not_of("0123456789") != std::string::npos || item.size() > 9) invalid();
                const std::uint64_t c = std::stoull(item);
                if (!c || (!config.gapStopSimulations.empty() && c <= config.gapStopSimulations.back())) invalid();
                config.gapStopSimulations.push_back(c);
                pos = comma + 1;
            }
            std::size_t end = 0;
            double g = 0;
            try { g = std::stod(gap, &end); } catch (...) { invalid(); }
            if (end != gap.size() || !std::isfinite(g) || g <= 0 || g > 1) invalid();
            config.gapStopFraction = g;
        }
    }
    else if (key == "STS_OOC_MCTS_MERGE_OUTCOMES") config.mergeEquivalentOutcomes = choice("0", "1");
    else if (key == "STS_OOC_MCTS_PRUNE_UNSUPPORTED") config.pruneUnsupported = choice("0", "1");
    else if (key == "STS_OOC_MCTS_ROOT_SELECTION") config.selectByMeanQ = choice("visits", "q");
    else if (key == "STS_OOC_MCTS_TEMPERATURE") { const double x = number(); if (x <= 0) invalid(); opts.priorTemperature = x; }
    else if (key == "STS_OOC_MCTS_CPUCT") { const double x = number(); if (x < 0) invalid(); config.cPuct = x; }
    else if (key == "STS_OOC_MCTS_WIDEN_K") { const double x = number(); if (x <= 0) invalid(); config.wideningK = x; }
    else if (key == "STS_OOC_MCTS_WIDEN_ALPHA") { const double x = number(); if (x <= 0 || x >= 1) invalid(); config.wideningAlpha = x; }
    else if (key == "STS_OOC_MCTS_MAX_DEPTH") { const auto x = integer(); if (!x || x > 512) invalid(); config.maxDepth = x; }
    else if (key == "STS_OOC_MCTS_LEAF_COMBATS") { const auto x = integer(); if (x != 0 && x != 1 && x != 3 && x != 5) invalid(); opts.leafCombats = x; }
    else invalid();
}
// "a1,a2,a3,a4:b" with finite values and b > 0 (STS_OOC_MCTS_LEAF_CALIBRATION and the compare arms).
std::optional<std::vector<double>> parseLeafCalibration(const std::string &value) {
    const auto colon = value.find(':');
    std::vector<double> numbers;
    bool ok = colon != std::string::npos;
    const std::string list = ok ? value.substr(0, colon) + "," + value.substr(colon + 1) : std::string{};
    for (std::size_t pos = 0; ok && pos <= list.size();) {
        const auto comma = std::min(list.find(',', pos), list.size());
        const std::string item = list.substr(pos, comma - pos);
        char *end = nullptr;
        const double x = item.empty() ? 0 : std::strtod(item.c_str(), &end);
        ok = !item.empty() && end == item.c_str() + item.size() && std::isfinite(x);
        numbers.push_back(x);
        pos = comma + 1;
    }
    if (!ok || numbers.size() != 5 || !(numbers[4] > 0)) return std::nullopt;
    return numbers;
}
std::string leafCalibrationText(const std::vector<double> &values, const char *slopeSeparator) {
    std::ostringstream out;
    out << std::setprecision(17);
    for (std::size_t i = 0; i < values.size(); ++i) out << (!i ? "" : i + 1 == values.size() ? slopeSeparator : ",") << values[i];
    return out.str();
}
std::string gapStopText(const sts::search::OocMctsConfig &config) {
    std::ostringstream out;
    for (std::size_t i = 0; i < config.gapStopSimulations.size(); ++i) out << (i ? "," : "") << config.gapStopSimulations[i];
    out << ':' << config.gapStopFraction;
    return out.str();
}
const char *const liveControlKeys[] = {
    "STS_OOC_MCTS_EARLY_STOP", "STS_OOC_MCTS_GAP_STOP_20", "STS_OOC_MCTS_GAP_STOP", "STS_OOC_MCTS_PRIOR", "STS_OOC_MCTS_TEMPERATURE", "STS_OOC_MCTS_CPUCT",
    "STS_OOC_MCTS_WIDEN_K", "STS_OOC_MCTS_WIDEN_ALPHA", "STS_OOC_MCTS_MAX_DEPTH",
    "STS_OOC_MCTS_ROOT_SELECTION", "STS_OOC_MCTS_LEAF_VALUE",
    "STS_OOC_MCTS_LEAF_COMBATS", "STS_OOC_MCTS_LEAF_POLICY", "STS_OOC_MCTS_MERGE_OUTCOMES",
    "STS_OOC_MCTS_ROLLOUT_SHOP", "STS_OOC_MCTS_TREE_RULES", "STS_OOC_MCTS_CPU_SECONDS",
    "STS_OOC_MCTS_TARGET_PRIOR", "STS_OOC_MCTS_LEAF_SELECTS", "STS_OOC_MCTS_POTION_KEEP_PRIOR",
    "STS_OOC_MCTS_PRUNE_UNSUPPORTED"
};
void recordSearchAbort(const sts::search::OocMctsResult &result, OocContinuationMetrics &continuation) {
    if (!result.aborted) return;
    if (result.abortReason.rfind("continuation_step_limit_",0) == 0
            || result.abortReason.rfind("ooc_depth_safety_cap_",0) == 0) {
        ++continuation.continuationLimitAborts;
        ++continuation.continuationReasons[result.abortReason];
    } else if (result.abortReason.rfind("semantic_execution:",0) == 0) {
        ++continuation.supportReasons[result.abortReason];
    } else if (!continuation.unsupportedCombats) {
        // A continuation policy attempted a forbidden native combat before resolveCombat.
        ++continuation.imaginedCombats; ++continuation.unsupportedCombats;
        ++continuation.supportReasons[result.abortReason];
    }
}
double threadCpuSeconds() {
    timespec t{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) != 0)
        throw std::runtime_error("OOC MCTS thread CPU clock unavailable");
    return double(t.tv_sec) + double(t.tv_nsec) * 1e-9;
}
// Reroot-opportunity measurement (issue #339): observation only. Identity is
// the state as the sampled live search treats it. Hidden stream seeds, pool
// order, unrevealed encounter suffixes and hidden chest/Dead Adventurer
// contents are re-determinized at every transition, so they are excluded.
// Public identity keeps the copied native room/potion/rarity counters; the
// RNG identity additionally keeps stream draw counters, which the search's
// own encounter re-determinization advances.
std::string liveReuseTrace;
}
bool liveOocMctsEnabled() { return liveEnabled; }
bool liveOocMctsRealLearnedStop(int ascension) {
    return liveEnabled && liveRealLearnedStop.value_or(ascension >= 20);
}
bool liveOocMctsTreeRules() { return liveEnabled && liveOptions.treeRules; }
bool liveOocMctsScreenExcluded(const GameContext &gc) {
    if (liveMapOnlyA20(gc)) return gc.screenState != sts::ScreenState::MAP_SCREEN;
    return liveEnabled && liveSearchScreensSet && !(liveSearchScreens & (1u << int(gc.screenState)));
}
bool liveOocMctsHeart1Fallback(const GameContext &gc) {
    return liveEnabled && liveOptions.heart1Coverage && heart1FullScreen(gc);
}
bool liveOocMctsUsesHeart1() { return liveEnabled && liveOptions.heart1Prior; }
bool liveOocSiblingCaptureEnabled() { return liveEnabled && liveSibling.has_value(); }
nlohmann::json liveOocMctsCtmArtifacts() {
    return liveEnabled ? liveCtmArtifacts : nlohmann::json::array();
}
nlohmann::json liveOocMctsSpecification() {
    if (!liveEnabled) return nullptr;
    // Every control the search reads, as set: STS_OOC_MCTS*, the combat
    // transition model (STS_CTM_*, incl. the research candidate manifest) and
    // the Silver root prior. Output-only trace/graph paths are left out.
    nlohmann::json environment = nlohmann::json::object();
    for (char **entry = environ; entry && *entry; ++entry) {
        const std::string pair(*entry);
        const auto eq = pair.find('=');
        const std::string key = pair.substr(0, eq);
        if (key.rfind("STS_OOC_MCTS", 0) != 0 && key.rfind("STS_CTM_", 0) != 0
                && key.rfind("STS_SILVER_ROOT_PRIOR", 0) != 0)
            continue;
        if (key.size() >= 6 && key.compare(key.size() - 6, 6, "_TRACE") == 0) continue;
        if (key.find("_GRAPH_") != std::string::npos) continue;
        if (key == "STS_OOC_MCTS_LEAF_CAPTURE") continue;
        environment[key] = eq == std::string::npos ? std::string{} : pair.substr(eq + 1);
    }
    const char *leaf = std::getenv("STS_OOC_MCTS_LEAF_VALUE");
    return {{"simulations", liveSimulations},
            {"leaf_value", leaf ? std::string(leaf) : std::string("screengbm")},
            {"environment", std::move(environment)}};
}
// Counterfactual label generation: the same hidden-future redraw OOC MCTS
// applies to its leaves, on a detached branch state.
void resampleCounterfactualFuture(GameContext &gc, std::mt19937_64 &rng) {
    sampleNoncombatFuture(gc, rng);
}
std::uint64_t oocMctsSearchSeed(std::uint64_t seed, std::uint64_t index) {
    return splitMix64(seed ^ splitMix64(index));
}
// A salted hash of the search seed: deterministic per (run seed, decision) and
// drawn from no game or search RNG stream.
bool oocMctsFullBudgetRoot(std::uint64_t seed, std::uint64_t index, double fraction) {
    const auto bits = splitMix64(oocMctsSearchSeed(seed, index) ^ 0x46554c4c42554447ULL) >> 11;
    return double(bits) * 0x1p-53 < fraction;
}
void configureLiveOocMcts() {
    // Closed research arms removed 2026-11-30 (§680, §727, §712, §515/§522, §504, §663, §709): fail closed instead of
    // running without them while liveOocMctsSpecification still records the setting.
    for (const char *removed : {"STS_OOC_MCTS_SEARCH_MODE", "STS_OOC_MCTS_PARTICLES", "STS_OOC_MCTS_BEAM",
            "STS_OOC_MCTS_SEARCH_TRACE", "STS_OOC_MCTS_SEARCH_COMPARE", "STS_OOC_VALUE_CHOOSER",
            "STS_OOC_VALUE_CHOOSER_SCREENS", "STS_OOC_VALUE_CHOOSER_ACTS", "STS_OOC_VALUE_CHOOSER_TOP",
            "STS_OOC_VALUE_CHOOSER_LOG", "STS_OOC_MCTS_CARD_RULE", "STS_OOC_MCTS_CARD_RULE_HEART1_VALUE",
            "STS_OOC_MCTS_CARD_RULE_SIMS", "STS_OOC_MCTS_CARD_RULE_BOSS_EDGE", "STS_OOC_MCTS_LEAF_HEART_MODEL",
            "STS_OOC_MCTS_LEAF_STUDENT", "STS_OOC_MCTS_LEAF_COMPARE", "STS_OOC_MCTS_LEAF_COMPARE_ARMS",
            "STS_OOC_MCTS_LEAF_COMPARE_REFEREE", "STS_OOC_CTM_AUDIT", "STS_OOC_CTM_AUDIT_N", "STS_OOC_CTM_AUDIT_EVERY",
            "STS_OOC_CTM_AUDIT_TOP", "STS_OOC_CTM_AUDIT_SILVER_SIMS"})
        if (std::getenv(removed))
            throw std::runtime_error(std::string(removed) + " was removed 2026-11-30 (closed research arm); unset it");
    liveSamplerA20.reset();
    liveFallbackSampler.reset();
    liveFallbackSamplerA20.reset();
    liveUnsupportedSilverSims = 0;
    liveAct4SilverSims = 0;
    liveCtmArtifacts = nlohmann::json::array();
    const char *enabled = std::getenv("STS_OOC_MCTS");
    if (enabled && std::string(enabled) != "0" && std::string(enabled) != "1")
        throw std::runtime_error("STS_OOC_MCTS must be 0 or 1");
    liveEnabled = enabled && std::string(enabled) == "1";
    const char *a20Ctm = std::getenv("STS_OOC_MCTS_A20_CTM");
    if (a20Ctm && std::string(a20Ctm) != "0" && std::string(a20Ctm) != "1")
        throw std::runtime_error("STS_OOC_MCTS_A20_CTM must be 0 or 1 when set");
    if (const char *trace = std::getenv("STS_OOC_MCTS_TRACE")) liveTrace = trace;
    if (!liveTrace.empty()) {
        std::ofstream out(liveTrace, std::ios::app);
        if (!out) throw std::runtime_error("STS_OOC_MCTS_TRACE cannot open output");
    }
    liveRootLockTrace.clear();
    liveRootTrace.clear();
    liveCheckpointTrace.clear();
    liveReuseTrace.clear();
    liveSimulations = 512; liveConfig = {}; liveOptions = {true};
    liveFullBudgetFraction = 0; liveFastRootCap = 0; liveFullRootSims = 0; liveFullRootSimsExplicit = false;
    liveLearnedStopNet.reset(); liveLearnedStopTau = 0;
    liveGraphPath.clear(); liveGraphDecisionIndex = 1;
    liveLeafCapture.reset();
    pendingLeafCapturePath.clear();
    pendingLeafCaptureProvenance = nullptr;
    if (std::getenv("STS_OOC_MCTS_LEAF_CAPTURE") && !liveEnabled)
        throw std::runtime_error("STS_OOC_MCTS_LEAF_CAPTURE requires STS_OOC_MCTS=1");
    if (std::getenv("STS_OOC_MCTS_FULL_BUDGET_FRACTION") && !liveEnabled)
        throw std::runtime_error("STS_OOC_MCTS_FULL_BUDGET_FRACTION requires STS_OOC_MCTS=1");
    if (std::getenv("STS_OOC_MCTS_FAST_ROOT_CAP") && !liveEnabled)
        throw std::runtime_error("STS_OOC_MCTS_FAST_ROOT_CAP requires STS_OOC_MCTS=1");
    for (const char *key : {"STS_OOC_MCTS_ROOT_NOISE", "STS_OOC_MCTS_PLAY_SAMPLE"})
        if (std::getenv(key) && !liveEnabled) throw std::runtime_error(std::string(key) + " requires STS_OOC_MCTS=1");
    liveSibling.reset();
    if (const char *path = std::getenv("STS_OOC_SIBLING_CAPTURE")) {
        if (!liveEnabled || !*path) throw std::runtime_error("STS_OOC_SIBLING_CAPTURE requires STS_OOC_MCTS=1 and a path");
        if (std::getenv("STS_OOC_MCTS_LEAF_CAPTURE"))
            throw std::runtime_error("STS_OOC_SIBLING_CAPTURE excludes STS_OOC_MCTS_LEAF_CAPTURE");
        const auto knob = [](const char *key, std::uint64_t fallback, std::uint64_t low, std::uint64_t high) {
            const char *raw = std::getenv(key);
            if (!raw) return fallback;
            const std::string value(raw);
            if (value.empty() || value.size() > 9 || value.find_first_not_of("0123456789") != std::string::npos
                    || std::stoull(value) < low || std::stoull(value) > high)
                throw std::runtime_error(std::string(key) + " out of range");
            return std::uint64_t(std::stoull(value));
        };
        LiveSiblingCapture sibling;
        sibling.every = knob("STS_OOC_SIBLING_EVERY", 4, 1, 1000);
        sibling.repeats = unsigned(knob("STS_OOC_SIBLING_REPEATS", 1, 0, 256));
        sibling.longRepeats = unsigned(knob("STS_OOC_SIBLING_LONG", 0, 0, 16));
        sibling.refereeRepeats = unsigned(knob("STS_OOC_SIBLING_REFEREE", 0, 0, 256));
        sibling.maxDepth = unsigned(knob("STS_OOC_SIBLING_MAX_DEPTH", 2, 1, 64));
        sibling.maxLeaves = knob("STS_OOC_SIBLING_MAX_LEAVES", 256, 1, 100000);
        sibling.commonSeeds = knob("STS_OOC_SIBLING_COMMON_SEEDS", 0, 0, 1) == 1;
        if (const char *estimator = std::getenv("STS_OOC_SIBLING_ROLLOUT"); estimator && *estimator) {
            const std::string name(estimator);
            if (name != "base" && name != "swkeyed")
                throw std::runtime_error("STS_OOC_SIBLING_ROLLOUT must be base or swkeyed");
            sibling.swkeyedRepeats = name == "swkeyed";
            // §703 measured swkeyed with common seeds only; per-leaf streams would undo the keyed coupling.
            if (sibling.swkeyedRepeats && !sibling.commonSeeds)
                throw std::runtime_error("STS_OOC_SIBLING_ROLLOUT=swkeyed requires STS_OOC_SIBLING_COMMON_SEEDS=1");
        }
        sibling.mono = knob("STS_OOC_SIBLING_MONO", 0, 0, 1) == 1;
        sibling.monoRepeats = unsigned(knob("STS_OOC_SIBLING_MONO_REPEATS", 16, 0, 256));
        if (const char *arms = std::getenv("STS_OOC_SIBLING_VR_ARMS"); arms && *arms) {
            const std::string list(arms);
            for (std::size_t pos = 0; pos <= list.size();) {
                const auto comma = std::min(list.find(',', pos), list.size());
                const std::string arm = list.substr(pos, comma - pos);
                if (arm != "base" && arm != "indep" && arm != "sw" && arm != "keyed" && arm != "swkeyed")
                    throw std::runtime_error("STS_OOC_SIBLING_VR_ARMS: unknown arm '" + arm + "'");
                sibling.vrArms.push_back(arm);
                pos = comma + 1;
            }
            sibling.vrRepeats = unsigned(knob("STS_OOC_SIBLING_VR_REPEATS", 32, 1, 1024));
        } else if (std::getenv("STS_OOC_SIBLING_VR_REPEATS"))
            throw std::runtime_error("STS_OOC_SIBLING_VR_REPEATS requires STS_OOC_SIBLING_VR_ARMS");
        sibling.out = std::make_shared<std::ofstream>(path, std::ios::app);
        if (!*sibling.out) throw std::runtime_error("STS_OOC_SIBLING_CAPTURE cannot open output");
        // Load heart1 in the parent: forked children must not each reload it.
        if (one_combat::heart1::enabled()) (void)one_combat::heart1::net();
        liveSibling = std::move(sibling);
    }
    // =0 means off, as if unset.
    const auto silverSimsEnv = [](const char *name) -> const char * {
        const char *raw = std::getenv(name);
        return raw && std::string(raw) == "0" ? nullptr : raw;
    };
    const char *unsupportedSilver = silverSimsEnv("STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS");
    if (unsupportedSilver && !liveEnabled)
        throw std::runtime_error("STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS requires STS_OOC_MCTS=1");
    const char *act4Silver = silverSimsEnv("STS_OOC_MCTS_ACT4_SILVER_SIMS");
    if (act4Silver && !liveEnabled)
        throw std::runtime_error("STS_OOC_MCTS_ACT4_SILVER_SIMS requires STS_OOC_MCTS=1");
    liveRealLearnedStop.reset();
    if (const char *raw = std::getenv("STS_OOC_MCTS_REAL_LEARNED_STOP")) {
        const std::string value(raw);
        if (value != "0" && value != "1")
            throw std::runtime_error("STS_OOC_MCTS_REAL_LEARNED_STOP must be 0 or 1");
        if (value == "1" && !liveEnabled)
            throw std::runtime_error("STS_OOC_MCTS_REAL_LEARNED_STOP requires STS_OOC_MCTS=1");
        liveRealLearnedStop = value == "1";
    }
    if (!liveEnabled) return;
    decisionLogPath.clear();
    if (const char *path = std::getenv("STS_OOC_MCTS_DECISION_LOG"); path && *path) decisionLogPath = path;
    if (const char *path = std::getenv("STS_OOC_MCTS_GRAPH_FILE")) liveGraphPath = path;
    if (const char *index = std::getenv("STS_OOC_MCTS_GRAPH_DECISION_INDEX")) {
        const std::string value(index);
        if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
            throw std::runtime_error("STS_OOC_MCTS_GRAPH_DECISION_INDEX must be a nonnegative integer");
        liveGraphDecisionIndex = std::stoull(value);
    }
    if (sts::search::nativeSilverReuseCap() != 32768)
        throw std::runtime_error("live OOC MCTS requires frozen Silver reuse cap 32768");
    if (!g_oocStrategicTokNet.ok) throw std::runtime_error("STS_OOC_MCTS requires native V4 policy");
    const char *leafValue = std::getenv("STS_OOC_MCTS_LEAF_VALUE");
    const bool bossLeafRequested = leafValue && std::string(leafValue) == "boss";
    if (!bossLeafRequested && !winNetOk()) throw std::runtime_error("STS_OOC_MCTS requires native v_win");
    // Legacy win loading may retry the default. An explicit failed request must
    // remain a startup failure even if that retry succeeded.
    if (const char *requested = std::getenv("STS_WIN_NET")) {
        CompactTreeNet explicitWin;
        const std::string path = std::string(requested) == "1" ? "models/v_win_trees.txt" : requested;
        if (!explicitWin.load(path, richIdxMap()))
            throw std::runtime_error("STS_OOC_MCTS explicit STS_WIN_NET failed to load");
    }
    if (const char *sims = std::getenv("STS_OOC_MCTS_SIMS")) {
        const std::string value(sims);
        if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
            throw std::runtime_error("STS_OOC_MCTS_SIMS must be a positive integer");
        liveSimulations = std::stoull(value);
        if (!liveSimulations) throw std::runtime_error("STS_OOC_MCTS_SIMS must be positive");
    }
    // Playout-cap randomization (az-loop plan F6): this fraction of real searched
    // roots runs the whole budget without early stops; policy rows flag them.
    if (const char *fraction = std::getenv("STS_OOC_MCTS_FULL_BUDGET_FRACTION")) {
        const std::string value(fraction);
        char *end = nullptr;
        const double x = value.empty() ? 0 : std::strtod(value.c_str(), &end);
        if (value.empty() || end != value.c_str() + value.size() || !(x > 0 && x <= 1))
            throw std::runtime_error("STS_OOC_MCTS_FULL_BUDGET_FRACTION must be in (0, 1]");
        liveFullBudgetFraction = x;
    }
    if (const char *cap = std::getenv("STS_OOC_MCTS_FAST_ROOT_CAP")) {
        const std::string value(cap);
        if (value.empty() || value.size() > 12 || value.find_first_not_of("0123456789") != std::string::npos)
            throw std::runtime_error("STS_OOC_MCTS_FAST_ROOT_CAP must be a non-negative integer (0 = off)");
        liveFastRootCap = std::stoull(value);
    } else if (liveFullBudgetFraction > 0) {
        liveFastRootCap = 1024;
    }
    if (liveFastRootCap > 0 && liveFullBudgetFraction <= 0)
        throw std::runtime_error("STS_OOC_MCTS_FAST_ROOT_CAP requires STS_OOC_MCTS_FULL_BUDGET_FRACTION");
    if (const char *full = std::getenv("STS_OOC_MCTS_FULL_ROOT_SIMS"); full && *full) {
        const std::string value(full);
        if (value.empty() || value.size() > 12 || value.find_first_not_of("0123456789") != std::string::npos)
            throw std::runtime_error("STS_OOC_MCTS_FULL_ROOT_SIMS must be a non-negative integer (0 = whole budget)");
        liveFullRootSims = std::stoull(value);
        liveFullRootSimsExplicit = true;
        if (liveFullRootSims > 0 && liveFullBudgetFraction <= 0)
            throw std::runtime_error("STS_OOC_MCTS_FULL_ROOT_SIMS requires STS_OOC_MCTS_FULL_BUDGET_FRACTION");
    }
    livePriorShareStop = 0;
    livePriorShareStopExplicit = false;
    if (const char *raw = std::getenv("STS_OOC_MCTS_PRIOR_SHARE_STOP"); raw && *raw) livePriorShareStopExplicit = true;
    if (const char *raw = std::getenv("STS_OOC_MCTS_PRIOR_SHARE_STOP"); raw && *raw && std::string(raw) != "0") {
        const std::string value(raw);
        std::size_t used = 0;
        double h = 0;
        try { h = std::stod(value, &used); } catch (const std::exception &) { used = 0; }
        if (used != value.size() || !(h > 0.5) || !(h <= 1))
            throw std::runtime_error("STS_OOC_MCTS_PRIOR_SHARE_STOP must be 0 or a share in (0.5, 1]");
        if (liveFullBudgetFraction <= 0)
            throw std::runtime_error("STS_OOC_MCTS_PRIOR_SHARE_STOP requires STS_OOC_MCTS_FULL_BUDGET_FRACTION");
        livePriorShareStop = h;
    }
    liveRootNoiseFraction = 0; liveRootNoiseAlpha = 0.3;
    livePlaySampleFloor = -1; livePlaySampleTemperature = 1;
    liveGumbelRootActions = 0; liveGumbelRootScale = 1; liveGumbelQCap = 0; liveRootComparePath.clear();
    liveCampfirePricePath.clear(); liveCampfirePriceN = 16;
    liveCampfirePriceScreens = 1u << int(sts::ScreenState::REST_ROOM); liveCampfirePriceTop = 0;
    liveRootProbePath.clear(); liveRootProbeIndices.clear(); liveRootProbeDeep = 32768;
    liveRootProbeGrid.clear(); liveRootProbeGridSeeds = 4; liveRootProbeGridSims = 16384; liveRootProbeGridNet.reset();
    liveRootProbeGridNetPath.clear(); liveRootProbeGridNetSha256.clear(); liveRootProbeExit = false;
    // "A[:B]" with A and B finite; returns false on malformed text.
    const auto parsePair = [](const std::string &text, double &a, double &b) {
        const auto colon = text.find(':');
        const auto number = [](const std::string &t, double &x) {
            char *end = nullptr;
            x = t.empty() ? 0 : std::strtod(t.c_str(), &end);
            return !t.empty() && end == t.c_str() + t.size() && std::isfinite(x);
        };
        if (!number(text.substr(0, colon), a)) return false;
        return colon == std::string::npos || number(text.substr(colon + 1), b);
    };
    if (const char *noise = std::getenv("STS_OOC_MCTS_ROOT_NOISE")) {
        if (!parsePair(noise, liveRootNoiseFraction, liveRootNoiseAlpha)
                || !(liveRootNoiseFraction > 0 && liveRootNoiseFraction <= 1) || !(liveRootNoiseAlpha > 0))
            throw std::runtime_error("STS_OOC_MCTS_ROOT_NOISE must be FRACTION[:ALPHA] with FRACTION in (0, 1], ALPHA > 0");
    }
    if (const char *gumbel = std::getenv("STS_OOC_MCTS_GUMBEL_ROOT"); gumbel && *gumbel) {
        double m = 0;
        if (!parsePair(gumbel, m, liveGumbelRootScale) || m < 2 || m > 64 || m != std::floor(m) || !(liveGumbelRootScale >= 0))
            throw std::runtime_error("STS_OOC_MCTS_GUMBEL_ROOT must be M[:SCALE] with integer M in [2, 64], SCALE >= 0");
        if (liveFullBudgetFraction <= 0)
            throw std::runtime_error("STS_OOC_MCTS_GUMBEL_ROOT requires STS_OOC_MCTS_FULL_BUDGET_FRACTION");
        liveGumbelRootActions = std::uint32_t(m);
    }
    if (const char *cap = std::getenv("STS_OOC_MCTS_GUMBEL_QCAP"); cap && *cap) {
        char *end = nullptr;
        liveGumbelQCap = std::strtod(cap, &end);
        if (end == cap || *end || !std::isfinite(liveGumbelQCap) || !(liveGumbelQCap > 0))
            throw std::runtime_error("STS_OOC_MCTS_GUMBEL_QCAP must be a finite number > 0");
    }
    if (const char *compare = std::getenv("STS_OOC_MCTS_ROOT_COMPARE"); compare && *compare) {
        if (liveFullBudgetFraction <= 0)
            throw std::runtime_error("STS_OOC_MCTS_ROOT_COMPARE requires STS_OOC_MCTS_FULL_BUDGET_FRACTION");
        liveRootComparePath = compare;
        std::ofstream out(liveRootComparePath, std::ios::app);
        if (!out) throw std::runtime_error("STS_OOC_MCTS_ROOT_COMPARE cannot open output");
    }
    if (const char *price = std::getenv("STS_OOC_CAMPFIRE_PRICE"); price && *price) {
        liveCampfirePricePath = price;
        if (!std::ofstream(liveCampfirePricePath, std::ios::app))
            throw std::runtime_error("STS_OOC_CAMPFIRE_PRICE cannot open output");
        if (const char *raw = std::getenv("STS_OOC_CAMPFIRE_PRICE_N")) {
            const std::string value(raw);
            if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos
                    || std::stoul(value) < 1 || std::stoul(value) > 256)
                throw std::runtime_error("STS_OOC_CAMPFIRE_PRICE_N must be 1..256");
            liveCampfirePriceN = unsigned(std::stoul(value));
        }
        if (const char *raw = std::getenv("STS_OOC_CAMPFIRE_PRICE_SCREENS"); raw && std::string(raw) != "rest") {
            static const std::map<std::string, sts::ScreenState> names = {
                {"map", sts::ScreenState::MAP_SCREEN}, {"event", sts::ScreenState::EVENT_SCREEN},
                {"rewards", sts::ScreenState::REWARDS}, {"boss_relic", sts::ScreenState::BOSS_RELIC_REWARDS},
                {"card_select", sts::ScreenState::CARD_SELECT}, {"treasure", sts::ScreenState::TREASURE_ROOM},
                {"rest", sts::ScreenState::REST_ROOM}, {"shop", sts::ScreenState::SHOP_ROOM}};
            liveCampfirePriceScreens = 0;
            std::stringstream list(raw);
            for (std::string name; std::getline(list, name, ',');) {
                if (std::string(raw) == "all") {
                    for (const auto &entry : names) liveCampfirePriceScreens |= 1u << int(entry.second);
                    break;
                }
                const auto it = names.find(name);
                if (it == names.end())
                    throw std::runtime_error("STS_OOC_CAMPFIRE_PRICE_SCREENS must be all or a comma list of map, event, "
                        "rewards, boss_relic, card_select, treasure, rest, shop");
                liveCampfirePriceScreens |= 1u << int(it->second);
            }
            if (!liveCampfirePriceScreens) throw std::runtime_error("STS_OOC_CAMPFIRE_PRICE_SCREENS is empty");
        }
        if (const char *raw = std::getenv("STS_OOC_CAMPFIRE_PRICE_TOP")) {
            const std::string value(raw);
            if (value.empty() || value.size() > 2 || value.find_first_not_of("0123456789") != std::string::npos
                    || std::stoul(value) < 1 || std::stoul(value) > 64)
                throw std::runtime_error("STS_OOC_CAMPFIRE_PRICE_TOP must be 1..64");
            liveCampfirePriceTop = unsigned(std::stoul(value));
        }
        for (const auto &[name, flag] : {std::pair<const char *, bool *>{"STS_OOC_CAMPFIRE_PRICE_RECORDS", &liveCampfirePriceRecords},
                                         {"STS_OOC_CAMPFIRE_PRICE_ACT_END_ONLY", &liveCampfirePriceActEndOnly}})
            if (const char *raw = std::getenv(name)) {
                if (std::string(raw) != "0" && std::string(raw) != "1")
                    throw std::runtime_error(std::string(name) + " must be 0 or 1");
                *flag = std::string(raw) == "1";
            }
    } else if (std::getenv("STS_OOC_CAMPFIRE_PRICE_N") || std::getenv("STS_OOC_CAMPFIRE_PRICE_SCREENS")
               || std::getenv("STS_OOC_CAMPFIRE_PRICE_TOP") || std::getenv("STS_OOC_CAMPFIRE_PRICE_RECORDS")
               || std::getenv("STS_OOC_CAMPFIRE_PRICE_ACT_END_ONLY"))
        throw std::runtime_error("STS_OOC_CAMPFIRE_PRICE_N, _SCREENS, _TOP, _RECORDS and _ACT_END_ONLY require "
                                 "STS_OOC_CAMPFIRE_PRICE");
    if (const char *probe = std::getenv("STS_OOC_ROOT_PROBE"); probe && *probe) {
        liveRootProbePath = probe;
        if (!std::ofstream(liveRootProbePath, std::ios::app))
            throw std::runtime_error("STS_OOC_ROOT_PROBE cannot open output");
        const char *raw = std::getenv("STS_OOC_ROOT_PROBE_INDICES");
        const std::string list = raw ? raw : "";
        std::size_t at = 0;
        while (at < list.size()) {
            const auto comma = std::min(list.find(',', at), list.size());
            const auto item = list.substr(at, comma - at);
            if (item.empty() || item.size() > 6 || item.find_first_not_of("0123456789") != std::string::npos)
                throw std::runtime_error("STS_OOC_ROOT_PROBE_INDICES must be a comma list of decision indices");
            liveRootProbeIndices.insert(std::stoull(item));
            at = comma + 1;
        }
        if (liveRootProbeIndices.empty())
            throw std::runtime_error("STS_OOC_ROOT_PROBE requires STS_OOC_ROOT_PROBE_INDICES");
        if (const char *deep = std::getenv("STS_OOC_ROOT_PROBE_DEEP")) {
            const std::string value(deep);
            if (value.empty() || value.size() > 7 || value.find_first_not_of("0123456789") != std::string::npos
                    || std::stoull(value) < 1024 || std::stoull(value) > 262144)
                throw std::runtime_error("STS_OOC_ROOT_PROBE_DEEP must be 1024..262144");
            liveRootProbeDeep = std::stoull(value);
        }
        const auto number = [](const char *key, std::uint64_t lo, std::uint64_t hi) {
            const std::string value(std::getenv(key));
            if (value.empty() || value.size() > 7 || value.find_first_not_of("0123456789") != std::string::npos
                    || std::stoull(value) < lo || std::stoull(value) > hi)
                throw std::runtime_error(std::string(key) + " must be " + std::to_string(lo) + ".." + std::to_string(hi));
            return std::stoull(value);
        };
        if (const char *grid = std::getenv("STS_OOC_ROOT_PROBE_GRID"); grid && *grid) {
            const std::string list(grid);
            std::size_t at = 0;
            while (at <= list.size()) {
                const auto comma = std::min(list.find(',', at), list.size());
                const auto item = list.substr(at, comma - at);
                const auto colon = item.find(':');
                const auto leaf = item.substr(0, colon);
                const auto h = colon == std::string::npos ? std::string() : item.substr(colon + 1);
                if ((leaf != "x2b" && leaf != "sr") || (h != "0" && h != "1" && h != "3" && h != "5"))
                    throw std::runtime_error("STS_OOC_ROOT_PROBE_GRID must be a comma list of x2b|sr:0|1|3|5");
                liveRootProbeGrid.push_back({leaf == "sr", unsigned(std::stoul(h))});
                at = comma + 1;
            }
            if (std::getenv("STS_OOC_ROOT_PROBE_GRID_SEEDS"))
                liveRootProbeGridSeeds = unsigned(number("STS_OOC_ROOT_PROBE_GRID_SEEDS", 1, 16));
            if (std::getenv("STS_OOC_ROOT_PROBE_GRID_SIMS"))
                liveRootProbeGridSims = number("STS_OOC_ROOT_PROBE_GRID_SIMS", 256, 262144);
            const bool needsSr = std::any_of(liveRootProbeGrid.begin(), liveRootProbeGrid.end(),
                [](const RootProbeGridEntry &e) { return e.sr; });
            const char *weights = std::getenv("STS_OOC_ROOT_PROBE_GRID_SR");
            if (needsSr != (weights && *weights))
                throw std::runtime_error("STS_OOC_ROOT_PROBE_GRID_SR is required exactly when the grid has an sr leaf");
            if (needsSr) {
                auto net = std::make_shared<one_combat::heart1::Net>();
                std::string error;
                if (!net->load(weights, &error)) throw std::runtime_error("STS_OOC_ROOT_PROBE_GRID_SR: " + error);
                liveRootProbeGridNet = std::move(net);
                liveRootProbeGridNetPath = weights;
                liveRootProbeGridNetSha256 = fileSha256Hex(weights);
            }
        } else if (std::getenv("STS_OOC_ROOT_PROBE_GRID_SEEDS") || std::getenv("STS_OOC_ROOT_PROBE_GRID_SIMS")
                   || std::getenv("STS_OOC_ROOT_PROBE_GRID_SR"))
            throw std::runtime_error("STS_OOC_ROOT_PROBE_GRID_SEEDS, _SIMS and _SR require STS_OOC_ROOT_PROBE_GRID");
        if (const char *exitAfter = std::getenv("STS_OOC_ROOT_PROBE_EXIT"); exitAfter && *exitAfter) {
            if (std::string(exitAfter) != "1") throw std::runtime_error("STS_OOC_ROOT_PROBE_EXIT must be 1");
            liveRootProbeExit = true;
        }
    } else if (std::getenv("STS_OOC_ROOT_PROBE_INDICES") || std::getenv("STS_OOC_ROOT_PROBE_DEEP")
               || std::getenv("STS_OOC_ROOT_PROBE_GRID") || std::getenv("STS_OOC_ROOT_PROBE_GRID_SEEDS")
               || std::getenv("STS_OOC_ROOT_PROBE_GRID_SIMS") || std::getenv("STS_OOC_ROOT_PROBE_GRID_SR")
               || std::getenv("STS_OOC_ROOT_PROBE_EXIT"))
        throw std::runtime_error("STS_OOC_ROOT_PROBE_INDICES, _DEEP, _GRID* and _EXIT require STS_OOC_ROOT_PROBE");
    if (liveGumbelQCap > 0 && !liveGumbelRootActions && liveRootComparePath.empty())
        throw std::runtime_error("STS_OOC_MCTS_GUMBEL_QCAP requires STS_OOC_MCTS_GUMBEL_ROOT or STS_OOC_MCTS_ROOT_COMPARE");
    if (const char *sample = std::getenv("STS_OOC_MCTS_PLAY_SAMPLE")) {
        double floor = -1;
        if (!parsePair(sample, floor, livePlaySampleTemperature) || floor < 0 || floor != std::floor(floor) || floor > 100
                || !(livePlaySampleTemperature > 0))
            throw std::runtime_error("STS_OOC_MCTS_PLAY_SAMPLE must be FLOOR[:TEMPERATURE] with integer FLOOR >= 0, TEMPERATURE > 0");
        livePlaySampleFloor = int(floor);
    }
    liveConfig = {}; liveOptions = {true};
    liveOptions.sampleNoncombat = true;
    liveOptions.collectKeys = g_collectKeys;
    if (const char *trace = std::getenv("STS_OOC_MCTS_PRIOR_TRACE"); trace && *trace) {
        liveOptions.priorTracePath = trace;
        std::ofstream out(liveOptions.priorTracePath, std::ios::app);
        if (!out) throw std::runtime_error("STS_OOC_MCTS_PRIOR_TRACE cannot open output");
    }
    liveConfig.allowUnqualifiedRootStop = true; // May skip later aborts; provider guarantee remains false.
    // ADR-0031 (§464): live tree rules and outcome merging are the defaults;
    // STS_OOC_MCTS_TREE_RULES=0 / STS_OOC_MCTS_MERGE_OUTCOMES=0 restore the old tree.
    liveConfig.mergeEquivalentOutcomes = true;
    liveOptions.treeRules = true;
    // ADR-0052, issue #633 (Philipp 2026-10-18): an unsupported imagined combat or leaf
    // prunes its edge instead of aborting the whole root search.
    // STS_OOC_MCTS_PRUNE_UNSUPPORTED=0 restores the whole-root abort.
    liveConfig.pruneUnsupported = true;
    // ADR-0032 (§459): greedy rollout shops are the default; STS_OOC_MCTS_ROLLOUT_SHOP=planner restores the bundle planner.
    liveOptions.greedyRolloutShop = true;
    for (const char *key : liveControlKeys)
        if (const char *value = std::getenv(key)) applyLiveControl(key, value, liveConfig, liveOptions);
    // ADR-0053 (§564 A/B, Philipp 2026-10-19): the 1024:0.7 gap ladder is the default wherever it applies (visit
    // selection, more than 1024 simulations, no CPU_SECONDS). A learned stop keeps its tested arm without it.
    // STS_OOC_MCTS_GAP_STOP=0 restores the exact visit lock only.
    if (const char *learned = std::getenv("STS_OOC_MCTS_LEARNED_STOP");
        !std::getenv("STS_OOC_MCTS_GAP_STOP") && (!learned || std::string(learned) == "0")
        && !liveConfig.selectByMeanQ && liveSimulations > 1024 && liveOptions.cpuBudgetSeconds == 0)
        applyLiveControl("STS_OOC_MCTS_GAP_STOP", "1024:0.7", liveConfig, liveOptions);
    if (liveOptions.cpuBudgetSeconds > 0 && (liveConfig.allowUnqualifiedRootStop
            || liveConfig.stopAt512VisitGap20 || liveConfig.gapStopFraction > 0 || liveConfig.observeRootLock
            || std::getenv("STS_OOC_MCTS_LEAF_CAPTURE") || std::getenv("STS_OOC_SIBLING_CAPTURE")
            || std::getenv("STS_OOC_MCTS_ROOT_LOCK_TRACE") || std::getenv("STS_OOC_MCTS_CHECKPOINT_TRACE")
            || std::getenv("STS_OOC_MCTS_REUSE_TRACE") || std::getenv("STS_OOC_MCTS_GRAPH_FILE")
            || std::getenv("STS_OOC_MCTS_DECISION_LOG")
            || std::getenv("STS_OOC_MCTS_PRIOR_TRACE")))
        throw std::runtime_error("STS_OOC_MCTS_CPU_SECONDS requires EARLY_STOP=0, no gap/lock or leaf/prior capture");
    if (liveOptions.cpuBudgetSeconds > 0 && liveFullBudgetFraction > 0)
        throw std::runtime_error("STS_OOC_MCTS_FULL_BUDGET_FRACTION excludes STS_OOC_MCTS_CPU_SECONDS");
    if (liveOptions.heart1LeafPolicy && !heart1::enabled())
        throw std::runtime_error("STS_OOC_MCTS_LEAF_POLICY=heart1 requires STS_OOC_HEART1");
    // Philipp 2026-10-17: with heart1 weights loaded, heart1full is the default tree prior.
    // STS_OOC_MCTS_PRIOR=heart1 restores the V4-gated heart1 prior, =policy the V4 prior.
    if (!std::getenv("STS_OOC_MCTS_PRIOR") && heart1::enabled())
        applyLiveControl("STS_OOC_MCTS_PRIOR", "heart1full", liveConfig, liveOptions);
    // ADR-0047 (Philipp 2026-10-17): weights with the select-distill inputs (x_act, e.g. student_sel.bin) default
    // to TARGET_PRIOR=1 and, under heart1full + LEAF_POLICY=heart1, LEAF_SELECTS=heart1. Student C (no x_act)
    // is unchanged; STS_OOC_MCTS_TARGET_PRIOR=0 / STS_OOC_MCTS_LEAF_SELECTS=chain restore the old behaviour.
    if (heart1::enabled() && heart1::net().extraInputs()) {
        if (!std::getenv("STS_OOC_MCTS_TARGET_PRIOR") && liveOptions.heart1Prior)
            applyLiveControl("STS_OOC_MCTS_TARGET_PRIOR", "1", liveConfig, liveOptions);
        if (!std::getenv("STS_OOC_MCTS_LEAF_SELECTS") && liveOptions.heart1LeafPolicy && liveOptions.heart1Coverage)
            applyLiveControl("STS_OOC_MCTS_LEAF_SELECTS", "heart1", liveConfig, liveOptions);
    }
    // Default leaf (ADR-0027): GBM screen leaf on a pinned X2-B anchor. STS_OOC_MCTS_LEAF_VALUE=native rolls back.
    if (!std::getenv("STS_OOC_MCTS_LEAF_VALUE")) applyLiveControl("STS_OOC_MCTS_LEAF_VALUE", "screengbm", liveConfig, liveOptions);
    if (liveOptions.screenLeaf) {
        const char *model = std::getenv("STS_OOC_MCTS_SCREEN_LEAF_MODEL");
        if (liveOptions.screenGbm && (!model || !*model)) model = kDefaultScreenGbmModel;
        if (!model || !*model) throw std::runtime_error("STS_OOC_MCTS_LEAF_VALUE=screen requires STS_OOC_MCTS_SCREEN_LEAF_MODEL");
        if (liveOptions.screenGbm)
            liveOptions.screenLeafGbm = std::make_shared<const ScreenLeafGbm>(model, richIdxMap(),
                int(richIdxMap().size()), kScreenGbmAnchor);
        else liveOptions.screenLeafNet = std::make_shared<const ScreenLeafNet>(model);
    }
    if (const char *model = std::getenv("STS_OOC_MCTS_LEAF_WIN_MODEL"); model && *model) {
        // The screen leaves are residuals on the pinned X2-B anchor, and the
        // boss/constant leaves use no win model, so only native/direct qualify.
        if (liveOptions.screenLeaf || liveOptions.bossLeaf || liveOptions.bossRollout || liveOptions.constantLeaf)
            throw std::runtime_error("STS_OOC_MCTS_LEAF_WIN_MODEL requires STS_OOC_MCTS_LEAF_VALUE=native or direct");
        auto net = std::make_shared<CompactTreeNet>();
        if (!net->load(model, richIdxMap(), "STS_OOC_MCTS_LEAF_WIN_MODEL") || !net->logistic)
            throw std::runtime_error("STS_OOC_MCTS_LEAF_WIN_MODEL failed to load a logistic win model");
        liveOptions.leafWinNet = std::move(net);
        liveOptions.leafWinPath = model;
    }
    if (const char *weights = std::getenv("STS_OOC_MCTS_LEAF_HEART1_VALUE"); weights && *weights) {
        // Replaces only the native X2-B anchor; the screen leaves use it as a residual base and
        // sibling/leaf capture records it as "x2b".
        const char *leafMode = std::getenv("STS_OOC_MCTS_LEAF_VALUE");
        if (!liveEnabled || !leafMode || std::string(leafMode) != "native" || liveOptions.leafWinNet)
            throw std::runtime_error("STS_OOC_MCTS_LEAF_HEART1_VALUE requires STS_OOC_MCTS=1, STS_OOC_MCTS_LEAF_VALUE=native "
                                     "and no other leaf model");
        if (std::getenv("STS_OOC_SIBLING_CAPTURE") || std::getenv("STS_OOC_MCTS_LEAF_CAPTURE"))
            throw std::runtime_error("STS_OOC_MCTS_LEAF_HEART1_VALUE excludes leaf and sibling capture");
        auto net = std::make_shared<one_combat::heart1::Net>();
        std::string error;
        if (!net->load(weights, &error))
            throw std::runtime_error("STS_OOC_MCTS_LEAF_HEART1_VALUE: " + error);
        liveOptions.heart1ValueNet = std::move(net);
        liveOptions.heart1ValuePath = weights;
        liveOptions.heart1ValueSha256 = fileSha256Hex(weights);
    }
    if (const char *weight = std::getenv("STS_OOC_MCTS_LEAF_HEART1_VALUE_WEIGHT")) {
        const std::string value(weight);
        char *end = nullptr;
        const double w = value.empty() ? 0 : std::strtod(value.c_str(), &end);
        if (value.empty() || end != value.c_str() + value.size() || !(w > 0 && w <= 1))
            throw std::runtime_error("STS_OOC_MCTS_LEAF_HEART1_VALUE_WEIGHT must be in (0, 1]");
        if (!liveOptions.heart1ValueNet)
            throw std::runtime_error("STS_OOC_MCTS_LEAF_HEART1_VALUE_WEIGHT requires STS_OOC_MCTS_LEAF_HEART1_VALUE");
        liveOptions.heart1ValueWeight = w;
    }
    // "0" keeps the raw anchor; unset selects the ADR-0057 default below.
    const char *leafCalibrationEnv = std::getenv("STS_OOC_MCTS_LEAF_CALIBRATION");
    if (const char *raw = leafCalibrationEnv; raw && *raw && std::string(raw) != "0") {
        // "a1,a2,a3,a4:b" (value-head plan M0). Captures record the raw anchor as "x2b", so they stay off.
        const char *leafMode = std::getenv("STS_OOC_MCTS_LEAF_VALUE");
        if (!liveEnabled || !leafMode || std::string(leafMode) != "native" || liveOptions.leafWinNet)
            throw std::runtime_error("STS_OOC_MCTS_LEAF_CALIBRATION requires STS_OOC_MCTS=1, STS_OOC_MCTS_LEAF_VALUE=native "
                                     "and no leaf model other than STS_OOC_MCTS_LEAF_HEART1_VALUE");
        if (std::getenv("STS_OOC_SIBLING_CAPTURE") || std::getenv("STS_OOC_MCTS_LEAF_CAPTURE"))
            throw std::runtime_error("STS_OOC_MCTS_LEAF_CALIBRATION excludes leaf and sibling capture");
        auto numbers = parseLeafCalibration(raw);
        if (!numbers)
            throw std::runtime_error("STS_OOC_MCTS_LEAF_CALIBRATION must be a1,a2,a3,a4:b with finite values and b > 0");
        liveOptions.leafCalibration = std::move(*numbers);
    }
    // Referee rollouts must end only in a death or a Heart kill: plain checkpoint rollouts, no early leaf.
    if (liveSibling && liveSibling->refereeRepeats
            && (!liveOptions.checkpointLeaves || liveOptions.directLeaf || liveOptions.screenLeaf || liveOptions.bossLeaf
                || liveOptions.bossRollout || liveOptions.constantLeaf || liveOptions.stopAtMapCheckpoint))
        throw std::runtime_error("STS_OOC_SIBLING_REFEREE requires checkpoint rollouts without a direct, screen, boss "
                                 "or constant leaf");
    if (const char *raw = std::getenv("STS_OOC_REFEREE_ACT_END")) {
        // The act-end value reads the native X2-B (the leaf-value dependency) whatever the run's own leaf.
        if (!(liveSibling && liveSibling->refereeRepeats) && liveCampfirePricePath.empty())
            throw std::runtime_error("STS_OOC_REFEREE_ACT_END requires STS_OOC_SIBLING_REFEREE above 0 or "
                                     "STS_OOC_CAMPFIRE_PRICE");
        const auto numbers = parseLeafCalibration(raw);
        if (!numbers) throw std::runtime_error("STS_OOC_REFEREE_ACT_END must be a1,a2,a3,a4:b with b > 0");
        liveOptions.refereeActEndCalibration = *numbers;
    }
    liveSearchScreens = ~0u; liveSearchScreensSet = false; liveSearchScreensA20Default = false;
    const char *screensEnv = std::getenv("STS_OOC_MCTS_SCREENS");
#ifndef STS_LIVE_ADVISOR
    liveSearchScreensA20Default = (!screensEnv || !*screensEnv) && liveEnabled && liveOptions.heart1Prior;
#endif
    if (const char *raw = screensEnv; raw && *raw && std::string(raw) != "all") {
        static const std::map<std::string, sts::ScreenState> names = {
            {"map", sts::ScreenState::MAP_SCREEN}, {"event", sts::ScreenState::EVENT_SCREEN},
            {"rewards", sts::ScreenState::REWARDS}, {"boss_relic", sts::ScreenState::BOSS_RELIC_REWARDS},
            {"card_select", sts::ScreenState::CARD_SELECT}, {"treasure", sts::ScreenState::TREASURE_ROOM},
            {"rest", sts::ScreenState::REST_ROOM}, {"shop", sts::ScreenState::SHOP_ROOM}};
        liveSearchScreens = 0; liveSearchScreensSet = true;
        const std::string value(raw);
        if (value != "none") {
            std::stringstream list(value);
            for (std::string name; std::getline(list, name, ',');) {
                const auto it = names.find(name);
                if (it == names.end())
                    throw std::runtime_error("STS_OOC_MCTS_SCREENS must be all, none or a comma list of map, event, "
                        "rewards, boss_relic, card_select, treasure, rest, shop");
                liveSearchScreens |= 1u << int(it->second);
            }
        }
        if (!liveEnabled || !liveOptions.heart1Prior)
            throw std::runtime_error("STS_OOC_MCTS_SCREENS needs STS_OOC_MCTS=1 with a heart1 prior (student_sel "
                "decides the unlisted screens)");
    }
    // ADR-0057 (Philipp 2026-10-23, value-level A/B M0 +2.15 pp): unset, the plain rollout3 X2-B leaf is calibrated
    // with M0 on states at ascension 20, when the process win model is the pinned public X2-B M0 was fit on. Other
    // win models, leaves and leaf counts and captures keep the raw anchor, as does
    // STS_OOC_MCTS_LEAF_CALIBRATION=0. The #886 mono capture keeps the default (its rows carry both values), so its
    // games replay the uncaptured ones.
    if (!leafCalibrationEnv || !*leafCalibrationEnv) {
        const char *leafMode = std::getenv("STS_OOC_MCTS_LEAF_VALUE");
        if (liveEnabled && leafMode && std::string(leafMode) == "native" && liveOptions.leafCombats == 3
                && liveOptions.checkpointLeaves && !liveOptions.stopAtMapCheckpoint && !liveOptions.directLeaf
                && !liveOptions.screenLeaf && !liveOptions.bossLeaf && !liveOptions.bossRollout && !liveOptions.constantLeaf
                && !liveOptions.leafWinNet
                && !liveOptions.heart1ValueNet && (!liveSibling || liveSibling->mono)
                && !std::getenv("STS_OOC_MCTS_LEAF_CAPTURE")
                && fileSha256Hex(g_winNet.path) == kHeartLeafAnchorSha256) {
            liveOptions.leafCalibration = a20LeafCalibration();
            liveOptions.leafCalibrationMinAscension = 20;
        }
    }
    if (liveConfig.stopAt512VisitGap20
        && (liveSimulations != 2048 || liveConfig.selectByMeanQ))
        throw std::runtime_error("STS_OOC_MCTS_GAP_STOP_20 requires 2048 visit-selected simulations");
    if (liveConfig.gapStopFraction > 0
        && (liveConfig.selectByMeanQ || liveConfig.gapStopSimulations.back() >= liveSimulations))
        throw std::runtime_error("STS_OOC_MCTS_GAP_STOP requires visit selection and checkpoints below the simulations");
    if (const char *raw = std::getenv("STS_OOC_MCTS_LEARNED_STOP"); raw && std::string(raw) != "0") {
        const std::string value(raw);
        const auto colon = value.rfind(':');
        char *end = nullptr;
        const std::string tauText = colon == std::string::npos ? std::string{} : value.substr(colon + 1);
        const double tau = tauText.empty() ? 0 : std::strtod(tauText.c_str(), &end);
        if (colon == std::string::npos || colon == 0 || tauText.empty() || end != tauText.c_str() + tauText.size()
            || !(tau > 0 && tau < 1))
            throw std::runtime_error("STS_OOC_MCTS_LEARNED_STOP must be 0 or PATH:TAU with TAU in (0, 1)");
        if (liveConfig.selectByMeanQ || liveOptions.cpuBudgetSeconds > 0 || liveSimulations <= 2048)
            throw std::runtime_error("STS_OOC_MCTS_LEARNED_STOP requires visit selection, no CPU budget and more than 2048 simulations");
        // The model saw root priors and visit shares at temperature 1 only (Philipp 2026-10-18 22:09Z: rethink the
        // learned stop when the root temperature changes), so other temperatures need a retrained model.
        if (liveOptions.priorTemperature != 1)
            throw std::runtime_error("STS_OOC_MCTS_LEARNED_STOP was trained at STS_OOC_MCTS_TEMPERATURE=1; retrain it for another temperature");
        liveLearnedStopNet = loadOocLearnedStopNet(value.substr(0, colon));
        liveLearnedStopTau = tau;
    }
    if (const char *trace = std::getenv("STS_OOC_MCTS_ROOT_LOCK_TRACE")) liveRootLockTrace = trace;
    liveConfig.observeRootLock = !liveRootLockTrace.empty();
    // Observation only (heart outcome round 2): one row per live root with
    // candidate keys, normalized visits, public record and native snapshot.
    if (const char *trace = std::getenv("STS_OOC_MCTS_ROOT_TRACE"); trace && *trace) {
        liveRootTrace = trace;
        std::ofstream out(liveRootTrace, std::ios::app);
        if (!out) throw std::runtime_error("STS_OOC_MCTS_ROOT_TRACE cannot open output");
    }
    if (const char *trace = std::getenv("STS_OOC_MCTS_REUSE_TRACE")) liveReuseTrace = trace;
    if (!liveReuseTrace.empty()) {
        if (!liveGraphPath.empty())
            throw std::runtime_error("STS_OOC_MCTS_REUSE_TRACE cannot be combined with STS_OOC_MCTS_GRAPH_FILE");
        std::ofstream out(liveReuseTrace, std::ios::app);
        if (!out) throw std::runtime_error("STS_OOC_MCTS_REUSE_TRACE cannot open output");
        std::cout << "[ooc-reuse-observer ON live_policy_unchanged=1 tree_node_cap=100000]\n";
    }
    if (const char *trace = std::getenv("STS_OOC_MCTS_CHECKPOINT_TRACE")) liveCheckpointTrace = trace;
    if (!liveCheckpointTrace.empty()) {
        if (liveSimulations != 2048 || liveConfig.selectByMeanQ || liveConfig.observeRootLock)
            throw std::runtime_error("checkpoint shadow requires 2048 visit selection and no root-lock observer");
        std::ofstream out(liveCheckpointTrace, std::ios::app);
        if (!out) throw std::runtime_error("STS_OOC_MCTS_CHECKPOINT_TRACE cannot open output");
        std::cout << "[ooc-checkpoint-shadow ON live_policy_unchanged=1 checkpoints=128,256,512,1024,2048]\n";
    }
    if (liveConfig.observeRootLock) {
        std::ofstream out(liveRootLockTrace, std::ios::app);
        if (!out) throw std::runtime_error("STS_OOC_MCTS_ROOT_LOCK_TRACE cannot open output");
        std::cout << "[ooc-root-lock-observer ON full_budget=1 hypothetical_only=1]\n";
    }
    // Research only: STS_OOC_MCTS_COMBAT_RESOLVER=silver replaces the CTM with
    // native Silver at STS_OOC_MCTS_SILVER_SIMS per root, root prior on. Live
    // combats stay plain: STS_SILVER_ROOT_PRIOR_SCOPE=override is required.
    const char *resolver = std::getenv("STS_OOC_MCTS_COMBAT_RESOLVER");
    const bool silverResolver = resolver != nullptr;
    liveSilverResolverSims = 0;
    if (silverResolver) {
        if (std::string(resolver) != "silver")
            throw std::runtime_error("STS_OOC_MCTS_COMBAT_RESOLVER must be silver when set");
        for (const char *key : {"STS_OOC_MCTS_COMBAT_MODEL", "STS_OOC_MCTS_BREW_FALLBACK_MODEL",
                                "STS_OOC_MCTS_ACTIVE_LIZARD", "STS_CTM_RESEARCH_CANDIDATE_MANIFEST"})
            if (std::getenv(key))
                throw std::runtime_error(std::string("STS_OOC_MCTS_COMBAT_RESOLVER=silver excludes ") + key);
        const char *sims = std::getenv("STS_OOC_MCTS_SILVER_SIMS");
        const std::string value = sims ? sims : "";
        if (value.empty() || value.size() > 6 || value.find_first_not_of("0123456789") != std::string::npos
                || std::stoi(value) < 1)
            throw std::runtime_error("STS_OOC_MCTS_COMBAT_RESOLVER=silver requires STS_OOC_MCTS_SILVER_SIMS in 1..999999");
        // The Silver backend parses its options after this point; check the environment.
        const auto env = [](const char *key) { const char *v = std::getenv(key); return std::string(v ? v : ""); };
        if (env("STS_SILVER_ROOT_PRIOR").empty() || env("STS_SILVER_ROOT_PRIOR_WEIGHT").empty()
                || env("STS_SILVER_ROOT_PRIOR_SCOPE") != "override")
            throw std::runtime_error("STS_OOC_MCTS_COMBAT_RESOLVER=silver requires STS_SILVER_ROOT_PRIOR and STS_SILVER_ROOT_PRIOR_SCOPE=override");
        if (env("STS_SILVER_EXACT_ROOT_BUDGETS") != "1")
            throw std::runtime_error("STS_OOC_MCTS_COMBAT_RESOLVER=silver requires STS_SILVER_EXACT_ROOT_BUDGETS=1");
        liveSilverResolverSims = std::stoi(value);
    }
    const char *artifactOverride = std::getenv("STS_OOC_MCTS_COMBAT_MODEL");
    if (artifactOverride && !*artifactOverride)
        throw std::runtime_error("STS_OOC_MCTS_COMBAT_MODEL cannot be empty when set");
    const bool automaticDefaultStack=artifactOverride==nullptr && !silverResolver;
    const std::string artifact=silverResolver?"native_silver_root_prior":automaticDefaultStack?
        "selfplay/models/combat_transition_deepsets_pathb_r2_lizard_ritual_refit.native":artifactOverride;
    const char *brewFallbackOverride = std::getenv("STS_OOC_MCTS_BREW_FALLBACK_MODEL");
    if (brewFallbackOverride && !*brewFallbackOverride)
        throw std::runtime_error("STS_OOC_MCTS_BREW_FALLBACK_MODEL cannot be empty when set");
    const std::string brewFallbackArtifact=brewFallbackOverride?brewFallbackOverride:
        (automaticDefaultStack?"selfplay/models/combat_transition_near_full_escape_pathb_r2_ritual_refit.native":"");
    const char *activeLizardOverride=std::getenv("STS_OOC_MCTS_ACTIVE_LIZARD");
    bool activeLizardEnabled=automaticDefaultStack;
    if(activeLizardOverride) {
        if(std::string(activeLizardOverride)=="0")activeLizardEnabled=false;
        else if(std::string(activeLizardOverride)=="1")activeLizardEnabled=true;
        else throw std::runtime_error("STS_OOC_MCTS_ACTIVE_LIZARD must be 0 or 1 when set");
    }
    if(activeLizardEnabled && brewFallbackArtifact.empty())
        throw std::runtime_error("STS_OOC_MCTS_ACTIVE_LIZARD=1 requires STS_OOC_MCTS_BREW_FALLBACK_MODEL");
    std::string researchCandidate;
    if(silverResolver) {
        liveSampler = std::make_shared<SilverCombatTransitionSampler>(liveSilverResolverSims);
        std::cout << "[ooc-mcts-silver-resolver] silver_sims=" << liveSilverResolverSims
            << " root_prior=" << std::getenv("STS_SILVER_ROOT_PRIOR")
            << " root_prior_weight=" << std::getenv("STS_SILVER_ROOT_PRIOR_WEIGHT")
            << " redraw=seed_and_six_combat_streams live_root_prior=off\n";
    } else if(!brewFallbackArtifact.empty()) {
        auto hybrid = std::make_shared<EntropicBrewFallbackCombatTransitionSampler>(
            artifact,brewFallbackArtifact,activeLizardEnabled);
        if(hybrid->fastRuntime().researchCandidate())
            researchCandidate=hybrid->fastRuntime().identity().at("candidateId").get<std::string>();
        liveSampler = hybrid;
    } else {
        auto native = std::make_shared<NativeCombatTransitionSampler>(artifact);
        if(native->runtime().researchCandidate())
            researchCandidate=native->runtime().identity().at("candidateId").get<std::string>();
        liveSampler = native;
    }
    // Research candidates are named in the log; production output is unchanged.
    if(!researchCandidate.empty())
        std::cout << "[ctm-research-candidate] candidate_id=" << researchCandidate << "\n";
    // §470: the bundled A20 Lizard CTM with its boss calibration, for ascension-20 decisions only; below A20 the
    // stack above stays in use. Only beside the automatic default stack, so no override can mix into it. Unset, it
    // follows that stack (ADR-0033): on with it, off with any CTM override; 0 turns it off, 1 requires the stack.
    const bool a20Compatible = automaticDefaultStack && !brewFallbackOverride && activeLizardEnabled
        && !std::getenv("STS_CTM_RESEARCH_CANDIDATE_MANIFEST") && !std::getenv("STS_OOC_MCTS_LEAF_CAPTURE");
    const bool a20Requested = a20Ctm ? std::string(a20Ctm) == "1" : a20Compatible;
    if (a20Requested) {
        if (!a20Compatible)
            throw std::runtime_error("STS_OOC_MCTS_A20_CTM=1 requires the default CTM stack: no STS_OOC_MCTS_COMBAT_MODEL, "
                "STS_OOC_MCTS_BREW_FALLBACK_MODEL, STS_OOC_MCTS_ACTIVE_LIZARD=0, STS_OOC_MCTS_COMBAT_RESOLVER, "
                "STS_CTM_RESEARCH_CANDIDATE_MANIFEST or STS_OOC_MCTS_LEAF_CAPTURE");
        // ADR-0059: the fast artifact is the HP-head fine-tune unless STS_CTM_A20_HP_FINETUNE=0.
        auto a20 = std::make_shared<EntropicBrewFallbackCombatTransitionSampler>(
            a20FastCtmArtifact(), kA20StandardCtmArtifact, true);
        const auto &identity = a20->fastRuntime().identity();
        if (identity.at("candidateId") != "pathb-a20" || !identity.contains("bossSurvivalLogitShift"))
            throw std::runtime_error("STS_OOC_MCTS_A20_CTM=1 did not load the calibrated pathb-a20 stack");
        liveSamplerA20 = a20;
        std::cout << std::setprecision(17) << "[ctm-a20-stack] candidate_id=pathb-a20 scope=ascension20"
            << " boss_survival_logit_shift=" << identity.at("bossSurvivalLogitShift").get<double>()
            << " active_lizard_correction=1 hp_finetune=" << int(a20HpFinetune()) << "\n" << std::setprecision(6);
    }
    const auto addCtmArtifact = [](const char *role, const std::string &path) {
        liveCtmArtifacts.push_back({{"role", role}, {"path", path}, {"sha256", fileSha256(path)}});
    };
    if (!silverResolver) {
        addCtmArtifact("ctm", artifact);
        if (!brewFallbackArtifact.empty()) addCtmArtifact("ctm_brew_fallback", brewFallbackArtifact);
    }
    if (liveSamplerA20) {
        addCtmArtifact("ctm_a20", a20FastCtmArtifact());
        addCtmArtifact("ctm_a20_brew_fallback", kA20StandardCtmArtifact);
    }
    const auto silverSims = [&](const char *raw, const char *name) {
        const std::string value = raw;
        if (value.empty() || value.size() > 6 || value.find_first_not_of("0123456789") != std::string::npos
                || std::stoi(value) < 1)
            throw std::runtime_error(std::string(name) + " must be in 1..999999");
        if (silverResolver)
            throw std::runtime_error(std::string(name) + " excludes STS_OOC_MCTS_COMBAT_RESOLVER");
        if (std::getenv("STS_OOC_MCTS_LEAF_CAPTURE"))
            throw std::runtime_error(std::string(name) + " excludes STS_OOC_MCTS_LEAF_CAPTURE");
        return std::stoi(value);
    };
    if (unsupportedSilver) liveUnsupportedSilverSims = silverSims(unsupportedSilver, "STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS");
    if (act4Silver) liveAct4SilverSims = silverSims(act4Silver, "STS_OOC_MCTS_ACT4_SILVER_SIMS");
    if (unsupportedSilver || act4Silver) {
        liveFallbackSampler = std::make_shared<SilverFallbackCombatTransitionSampler>(
            liveSampler, liveUnsupportedSilverSims, liveAct4SilverSims);
        if (liveSamplerA20)
            liveFallbackSamplerA20 = std::make_shared<SilverFallbackCombatTransitionSampler>(
                liveSamplerA20, liveUnsupportedSilverSims, liveAct4SilverSims);
        std::cout << "[ooc-mcts-silver-fallback] unsupported_silver_sims=" << liveUnsupportedSilverSims
            << " act4_silver_sims=" << liveAct4SilverSims
            << " root_prior=off redraw=seed_and_six_combat_streams\n";
    }
    if (const char *capturePath = std::getenv("STS_OOC_MCTS_LEAF_CAPTURE")) {
        if (silverResolver || liveOptions.screenLeaf || liveOptions.bossLeaf
                || liveOptions.bossRollout || liveOptions.directLeaf || liveOptions.constantLeaf)
            throw std::runtime_error("leaf capture currently requires the native CTM rollout leaf");
        nlohmann::json identity;
        if (const auto hybrid = std::dynamic_pointer_cast<const EntropicBrewFallbackCombatTransitionSampler>(liveSampler))
            identity = hybrid->fastRuntime().identity();
        else if (const auto native = std::dynamic_pointer_cast<const NativeCombatTransitionSampler>(liveSampler))
            identity = native->runtime().identity();
        std::vector<std::pair<std::string, std::string>> files = {
            {"ctm", artifact}, {"brewFallbackCtm", brewFallbackArtifact},
            {"leafWinOverride", liveOptions.leafWinPath}};
        if (const char *manifest = std::getenv("STS_CTM_RESEARCH_CANDIDATE_MANIFEST"))
            files.emplace_back("ctmManifest", manifest);
        auto provenance = oocLeafCaptureProvenance(identity, files);
        provenance["effectiveLeaf"] = {{"combats", liveOptions.leafCombats},
            {"uniformPolicy", liveOptions.uniformLeafPolicy}, {"priorPolicy", liveOptions.priorLeafPolicy},
            {"heart1Policy", liveOptions.heart1LeafPolicy},
            {"sampleNoncombat", liveOptions.sampleNoncombat},
            {"stopAtMapCheckpoint", liveOptions.stopAtMapCheckpoint}, {"collectKeys", liveOptions.collectKeys}};
        pendingLeafCapturePath = capturePath;
        if (pendingLeafCapturePath.empty())
            throw std::runtime_error("STS_OOC_MCTS_LEAF_CAPTURE cannot be empty");
        pendingLeafCaptureProvenance = std::move(provenance);
    }
    const auto precision = std::cout.precision();
    std::cout << std::setprecision(17) << "[live OOC MCTS ON sims=" << liveSimulations
        << " combat_model=" << artifact
        << (!brewFallbackArtifact.empty() ? std::string(" brew_fallback_model=")+brewFallbackArtifact+
            " dispatch=precombat_entropic_brew" : std::string{})
        << " active_lizard_correction=" << (activeLizardEnabled?"1":"0")
        << " prior=" << (liveOptions.uniformPrior ? "uniform" : liveOptions.heart1Coverage ? "heart1full" : liveOptions.heart1Prior ? "heart1" : "policy")
        << " cpu_seconds=" << liveOptions.cpuBudgetSeconds
        << " temperature=" << liveOptions.priorTemperature << " cpuct=" << liveConfig.cPuct
        << " widen_k=" << liveConfig.wideningK << " widen_alpha=" << liveConfig.wideningAlpha
        << " max_depth=" << liveConfig.maxDepth << " root_selection=" << (liveConfig.selectByMeanQ ? "q" : "visits")
        << " early_stop=" << liveConfig.allowUnqualifiedRootStop
        << " gap_stop_20=" << liveConfig.stopAt512VisitGap20
        << (liveConfig.gapStopFraction > 0 ? " gap_stop=" + gapStopText(liveConfig) : std::string{})
        << (liveLearnedStopNet ? " learned_stop=" + liveLearnedStopNet->path + ":" + std::to_string(liveLearnedStopTau) : std::string{})
        << (livePriorShareStop > 0 ? " prior_share_stop=" + std::to_string(livePriorShareStop) : std::string{})
        << " merge_outcomes=" << liveConfig.mergeEquivalentOutcomes
        << " prune_unsupported=" << liveConfig.pruneUnsupported
        << " leaf_value=" << (liveOptions.bossLeaf ? "boss" : liveOptions.bossRollout ? "bossrollout" : liveOptions.constantLeaf ? "constant" : liveOptions.directLeaf ? "direct" : liveOptions.screenLeaf ? (liveOptions.screenLeafGbm ? "screengbm" : "screen") : "native")
        << " leaf_combats=" << liveOptions.leafCombats << " leaf_policy=" << (liveOptions.heart1LeafPolicy ? "heart1" : liveOptions.uniformLeafPolicy ? "uniform" : liveOptions.priorLeafPolicy ? "prior" : "v4")
        << (liveOptions.greedyRolloutShop ? " rollout_shop=greedy" : "")
        << (liveOptions.targetPrior ? " target_prior=1" : "") << (liveOptions.heart1LeafSelects ? " leaf_selects=heart1" : "")
        << (liveOptions.leafWinNet ? " leaf_win_model=" + liveOptions.leafWinPath : std::string{})
        << (liveOptions.heart1ValueNet ? " leaf_heart1_value=" + liveOptions.heart1ValuePath : std::string{})
        << (liveOptions.heart1ValueWeight < 1 ? " leaf_heart1_value_weight=" + std::to_string(liveOptions.heart1ValueWeight) : std::string{})
        << (!liveOptions.leafCalibration.empty() ? " leaf_calibration=" + leafCalibrationText(liveOptions.leafCalibration, ":") : std::string{})
        << (liveOptions.leafCalibrationMinAscension > 0
            ? " leaf_calibration_min_ascension=" + std::to_string(liveOptions.leafCalibrationMinAscension) : std::string{})
        << (liveFullBudgetFraction > 0 ? " full_budget_fraction=" + std::to_string(liveFullBudgetFraction) : std::string{})
        << (liveFastRootCap > 0 ? " fast_root_cap=" + std::to_string(liveFastRootCap) : std::string{})
        << (liveFullRootSims > 0 ? " full_root_sims=" + std::to_string(liveFullRootSims) : std::string{})
        << (liveRootNoiseFraction > 0 ? " root_noise=" + std::to_string(liveRootNoiseFraction) + ":"
            + std::to_string(liveRootNoiseAlpha) : std::string{})
        << (liveGumbelRootActions ? " gumbel_root=" + std::to_string(liveGumbelRootActions) + ":"
            + std::to_string(liveGumbelRootScale) : std::string{})
        << (liveGumbelQCap > 0 ? " gumbel_qcap=" + std::to_string(liveGumbelQCap) : std::string{})
        << (!liveRootComparePath.empty() ? " root_compare=1" : "")
        << (!liveOptions.refereeActEndCalibration.empty() ? " referee_act_end="
            + leafCalibrationText(liveOptions.refereeActEndCalibration, ":") : std::string{})
        << (livePlaySampleFloor >= 0 ? " play_sample=" + std::to_string(livePlaySampleFloor) + ":"
            + std::to_string(livePlaySampleTemperature) : std::string{})
        << (liveSearchScreensSet ? " screens=" + std::string(std::getenv("STS_OOC_MCTS_SCREENS")) : std::string{})
        << (liveSearchScreensA20Default ? " screens_a20_default=map_full_budget" : std::string{})
        << (liveSearchScreensA20Default && !liveFullRootSimsExplicit && liveFullBudgetFraction > 0
            ? " map_root_sims_a20_default=" + std::to_string(kA20MapRootSims) : std::string{})
        << (livePriorShareA20Default() ? " prior_share_stop_a20_default=" + std::to_string(kA20PriorShareStop) : std::string{})
        << (liveRootProbeGrid.empty() ? std::string{} : " root_probe_grid=" + std::string(std::getenv("STS_OOC_ROOT_PROBE_GRID"))
            + " seeds=" + std::to_string(liveRootProbeGridSeeds) + " sims=" + std::to_string(liveRootProbeGridSims)
            + (liveRootProbeGridNet ? " sr=" + liveRootProbeGridNetPath + " sha256=" + liveRootProbeGridNetSha256 : ""))
        << (liveRootProbeExit ? " root_probe_exit=1" : "")
        << "]\n";
    std::cout << "[ooc-mcts-config] {\"noncombatOutcomes\":\""
        << (liveOptions.sampleNoncombat ? "sampled" : "exact")
        << "\",\"prior\":\"" << (liveOptions.uniformPrior ? "uniform" : liveOptions.heart1Coverage ? "heart1full" : liveOptions.heart1Prior ? "heart1" : "policy")
        << "\",\"cpuSeconds\":" << liveOptions.cpuBudgetSeconds
        << ",\"temperature\":" << liveOptions.priorTemperature << ",\"cPuct\":" << liveConfig.cPuct
        << ",\"wideningK\":" << liveConfig.wideningK << ",\"wideningAlpha\":" << liveConfig.wideningAlpha
        << ",\"maxDepth\":" << liveConfig.maxDepth << ",\"rootSelection\":\"" << (liveConfig.selectByMeanQ ? "q" : "visits")
        << "\",\"earlyStop\":" << (liveConfig.allowUnqualifiedRootStop ? "true" : "false")
        << ",\"gapStop20\":" << (liveConfig.stopAt512VisitGap20 ? "true" : "false")
        << (liveConfig.gapStopFraction > 0 ? ",\"gapStop\":\"" + gapStopText(liveConfig) + "\"" : std::string{})
        << (liveLearnedStopNet ? ",\"learnedStop\":\"" + liveLearnedStopNet->path + ":" + std::to_string(liveLearnedStopTau) + "\"" : std::string{})
        << (livePriorShareStop > 0 ? ",\"priorShareStop\":" + std::to_string(livePriorShareStop) : std::string{})
        << ",\"mergeOutcomes\":" << (liveConfig.mergeEquivalentOutcomes ? "true" : "false")
        << ",\"pruneUnsupported\":" << (liveConfig.pruneUnsupported ? "true" : "false")
        << ",\"leafValue\":\"" << (liveOptions.bossLeaf ? "boss" : liveOptions.bossRollout ? "bossrollout" : liveOptions.constantLeaf ? "constant" : liveOptions.directLeaf ? "direct" : liveOptions.screenLeaf ? (liveOptions.screenLeafGbm ? "screengbm" : "screen") : "native")
        << "\",\"leafWinModel\":" << (liveOptions.leafWinNet ? "\"" + liveOptions.leafWinPath + "\"" : std::string("null"))
        << ",\"leafCombats\":" << liveOptions.leafCombats << ",\"leafPolicy\":\"" << (liveOptions.heart1LeafPolicy ? "heart1" : liveOptions.uniformLeafPolicy ? "uniform" : liveOptions.priorLeafPolicy ? "prior" : "v4")
        << "\",\"simulations\":" << liveSimulations
        << ",\"combatModel\":\"" << artifact << "\",\"brewFallbackModel\":"
        << (!brewFallbackArtifact.empty() ? std::string("\"")+brewFallbackArtifact+"\"" : "null")
        << ",\"dispatchRule\":\""
        << (!brewFallbackArtifact.empty() ? "precombat_entropic_brew_to_standard" : "single_artifact")
        << "\",\"activeLizardCorrection\":" << (activeLizardEnabled?"true":"false")
        << ",\"priorTrace\":\"" << liveOptions.priorTracePath << "\""
        << (liveOptions.heart1ValueNet ? ",\"leafHeart1Value\":\"" + liveOptions.heart1ValuePath + "\",\"leafHeart1ValueSha256\":\""
            + liveOptions.heart1ValueSha256 + "\"" : std::string{})
        << (liveOptions.heart1ValueWeight < 1 ? ",\"leafHeart1ValueWeight\":" + std::to_string(liveOptions.heart1ValueWeight) : std::string{})
        << (!liveOptions.leafCalibration.empty() ? ",\"leafCalibration\":[" + leafCalibrationText(liveOptions.leafCalibration, ",") + "]" : std::string{})
        << (liveOptions.leafCalibrationMinAscension > 0
            ? ",\"leafCalibrationMinAscension\":" + std::to_string(liveOptions.leafCalibrationMinAscension) : std::string{})
        << (liveSearchScreensA20Default ? ",\"searchScreensA20Default\":\"map_full_budget\"" : std::string{})
        << (liveSearchScreensA20Default && !liveFullRootSimsExplicit && liveFullBudgetFraction > 0
            ? ",\"mapRootSimsA20Default\":" + std::to_string(kA20MapRootSims) : std::string{})
        << (livePriorShareA20Default() ? ",\"priorShareStopA20Default\":" + std::to_string(kA20PriorShareStop) : std::string{})
        << (!liveOptions.refereeActEndCalibration.empty() ? ",\"refereeActEnd\":["
            + leafCalibrationText(liveOptions.refereeActEndCalibration, ",") + "]" : std::string{})
        << "}\n";
    std::cout.precision(precision);
}
void finalizeLiveOocMctsCapture() {
    if (pendingLeafCapturePath.empty()) return;
    pendingLeafCaptureProvenance["oocPolicy"] = effectiveOocPolicySpecification();
    liveLeafCapture = std::make_unique<OocLeafCaptureSink>(pendingLeafCapturePath, pendingLeafCaptureProvenance);
    pendingLeafCapturePath.clear();
    pendingLeafCaptureProvenance = nullptr;
    std::cout << "[ooc-leaf-capture ON roots=64 leaves_per_root=8 research_only=1]\n";
}
}
#endif
