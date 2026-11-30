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
std::uint64_t reusePublicFingerprint(const GameContext &g, const PathHistory &path, bool rngCounters) {
    sts::test::ooc_state_detail::Writer w;
    w.values(g.noteForYourselfCard, g.skipBattles);
    if (rngCounters)
        for (auto stream : {&g.aiRng, &g.cardRandomRng, &g.cardRng, &g.eventRng,
                &g.mathUtilRng, &g.merchantRng, &g.miscRng, &g.monsterHpRng,
                &g.monsterRng, &g.neowRng, &g.potionRng, &g.relicRng,
                &g.shuffleRng, &g.treasureRng}) w.value(stream->counter);
    w.values(g.monsterChance, g.shopChance, g.treasureChance,
             g.potionChance, g.cardRarityFactor);
    const auto members = [&](auto pool) {
        std::sort(pool.begin(), pool.end());
        w.sequence(pool);
    };
    members(g.eventList); members(g.shrineList); members(g.specialOneTimeEventList);
    members(g.commonRelicPool); members(g.uncommonRelicPool); members(g.rareRelicPool);
    members(g.shopRelicPool); members(g.bossRelicPool); members(g.colorlessCardPool);
    w.value(g.monsterListOffset);
    for (int i = 0; i < std::min<int>(g.monsterListOffset, g.monsterList.size()); ++i) w.value(g.monsterList[i]);
    w.value(g.eliteMonsterListOffset);
    for (int i = 0; i < std::min<int>(g.eliteMonsterListOffset, g.eliteMonsterList.size()); ++i)
        w.value(g.eliteMonsterList[i]);
    if (!(g.act == 3 && g.ascension >= 20)) w.value(g.secondBoss);
    auto info = g.info;
    if (g.screenState == sts::ScreenState::TREASURE_ROOM) {
        info.haveGold = false;
        info.tier = sts::RelicTier::COMMON;
    }
    if (g.screenState == sts::ScreenState::EVENT_SCREEN && g.curEvent == sts::Event::DEAD_ADVENTURER
            && info.phase >= 0 && info.phase <= int(info.rewards.size()))
        std::sort(info.rewards.begin() + info.phase, info.rewards.end());
    w.values(g.outcome, g.screenState, info, g.lastRoom, g.curEvent, g.curRoom, g.boss,
             g.shopRemoveCount, g.speedrunPace, g.curMapNodeX, g.curMapNodeY, static_cast<bool>(g.map));
    if (g.map) {
        w.values(g.map->burningEliteX, g.map->burningEliteY, g.map->burningEliteBuff);
        for (const auto &row : g.map->nodes) w.sequence(row);
    }
    w.values(g.act, g.ascension, g.floorNum, g.cc, g.curHp, g.maxHp, g.gold,
             g.potionCount, g.potionCapacity, g.wingBootsCharges);
    w.sequence(g.potions);
    w.sequence(g.relics.relics);
    w.values(g.relics.relicBits0, g.relics.relicBits1, g.relics.relicBits2);
    w.sequence(g.deck.cards);
    w.sequence(g.deck.cardTypeCounts);
    w.sequence(g.deck.bottleIdxs);
    w.values(g.deck.upgradeableCount, g.deck.transformableCount,
             g.blueKey, g.greenKey, g.redKey,
             static_cast<bool>(g.regainControlAction), g.smokeBombUsed);
    w.sequence(path.roomVisits);
    w.value(path.lastNodeKey);
    return std::hash<std::string>{}(w.finish());
}
struct ReuseCandidate {
    std::uint64_t visits = 0, subtreeDecisionNodes = 0;
    std::uint32_t depth = 0;
    sts::search::OocActionId rootAction = 0;
    bool combat = false, publicStochastic = false;
};
// Stored decision nodes of the most recent completed non-singleton search.
struct ReuseIndex {
    bool valid = false, truncated = false;
    std::uint64_t seed = 0, decision = 0, simulations = 0, storedDecisionNodes = 0;
    int floor = -1, screen = -1;
    sts::search::OocActionId selected = 0;
    std::unordered_multimap<std::uint64_t, ReuseCandidate> rng, publicState;
};
thread_local ReuseIndex t_reuseIndex;
ReuseIndex buildReuseIndex(const OocGameContextModel &model, const sts::search::OocTreeSnapshot &tree) {
    ReuseIndex index;
    index.truncated = tree.truncated;
    const auto n = tree.nodes.size();
    std::vector<std::optional<std::uint64_t>> parent(n);
    std::vector<std::vector<std::uint64_t>> children(n);
    for (const auto &edge : tree.edges)
        if (edge.childId) { parent[*edge.childId] = edge.parentId; children[edge.parentId].push_back(*edge.childId); }
    std::vector<std::uint64_t> rngKey(n), publicKey(n), subtree(n);
    std::vector<ReuseCandidate> info(n);
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto &node = tree.nodes[i];
        if (!node.chance) {
            rngKey[i] = reusePublicFingerprint(model.state(node.state), model.pathHistory(node.state), true);
            publicKey[i] = reusePublicFingerprint(model.state(node.state), model.pathHistory(node.state), false);
        }
    }
    // Snapshot nodes are breadth-first: every parent precedes its children.
    for (std::uint64_t i = 0; i < n; ++i) {
        const auto &node = tree.nodes[i];
        if (!parent[i]) continue;
        auto &current = info[i];
        current = info[*parent[i]];
        if (node.chance) {
            if (node.depth == 0) current.rootAction = node.action;
            std::set<std::uint64_t> outcomes;
            for (auto child : children[i]) outcomes.insert(publicKey[child]);
            current.publicStochastic = current.publicStochastic || outcomes.size() > 1;
        } else {
            current.depth = node.depth;
            current.visits = node.visits;
            current.combat = current.combat || model.prediction(node.state).used;
        }
    }
    for (std::uint64_t i = n; i-- > 0;) {
        subtree[i] += tree.nodes[i].chance ? 0 : 1;
        if (parent[i]) subtree[*parent[i]] += subtree[i];
    }
    for (std::uint64_t i = 1; i < n; ++i) {
        if (tree.nodes[i].chance) continue;
        info[i].subtreeDecisionNodes = subtree[i];
        index.rng.emplace(rngKey[i], info[i]);
        index.publicState.emplace(publicKey[i], info[i]);
        ++index.storedDecisionNodes;
    }
    return index;
}
nlohmann::json reuseMatchJson(const ReuseIndex &index, const std::unordered_multimap<std::uint64_t, ReuseCandidate> &stored,
                              std::uint64_t key) {
    const auto [first, last] = stored.equal_range(key);
    std::uint64_t matches = 0, selectedMatches = 0, selectedVisits = 0;
    const ReuseCandidate *best = nullptr;
    for (auto it = first; it != last; ++it) {
        const auto &candidate = it->second;
        const bool selected = candidate.rootAction == index.selected;
        ++matches; selectedMatches += selected;
        if (selected) selectedVisits += candidate.visits;
        const bool bestSelected = best && best->rootAction == index.selected;
        if (!best || (selected && !bestSelected) || (selected == bestSelected && candidate.visits > best->visits))
            best = &candidate;
    }
    // Summed visits over publicly identical particles bound what merging them
    // could retain; direct rerooting retains only the best single particle.
    nlohmann::json row = {{"matches", matches}, {"selectedBranchMatches", selectedMatches},
        {"selectedBranchVisitsSum", selectedVisits}};
    if (best) row["best"] = {{"depth", best->depth}, {"visits", best->visits},
        {"subtreeDecisionNodes", best->subtreeDecisionNodes}, {"underSelectedAction", best->rootAction == index.selected},
        {"combatOnPath", best->combat}, {"publicStochasticOnPath", best->publicStochastic}};
    return row;
}
}
namespace {
// Policy-target capture (heartoutcomegen policy): the real driver arms one root;
// oocMctsPolicyStep hands that root's summary slot to selectOocMctsAction.
thread_local bool t_policyTargetArmed = false;
thread_local nlohmann::json *t_policyTargetRoot = nullptr;
thread_local nlohmann::json t_policyTargetRow;
}
void armOocPolicyTarget() { t_policyTargetArmed = true; t_policyTargetRow = nullptr; }
nlohmann::json takeOocPolicyTarget() {
    t_policyTargetArmed = false;
    return std::exchange(t_policyTargetRow, nullptr);
}
sts::search::OocMctsResult selectOocMctsAction(const GameContext &gc, const PathHistory &path,
    std::uint64_t seed, std::uint64_t index, std::uint64_t simulations,
    std::shared_ptr<const CombatTransitionSampler> sampler, std::uint64_t &samples,
    OocContinuationMetrics *continuation, std::optional<OocGameContextModel::Candidate> *selected,
    nlohmann::json *rootActions, bool fullBudget, bool explore) {
    nlohmann::json *const policyRoot = std::exchange(t_policyTargetRoot, nullptr);
    const double cpuStart = liveOptions.cpuBudgetSeconds > 0 ? threadCpuSeconds() : 0;
    ImaginedScope scope;
    struct ReplayRootScope {
        bool active = false;
        ~ReplayRootScope() { if (active) leafReplayMode->rootActive = false; }
    } replayRoot;
    struct StabilityRootScope {
        bool active = false;
        ~StabilityRootScope() { if (active) leafStabilityMode->rootActive = false; }
    } stabilityRoot;
    if (leafStabilityMode) {
        if (leafStabilityMode->rootActive) failStability("nested_stability_root");
        if (seed != leafStabilityMode->seed || index != leafStabilityMode->roots.size()
                || index > leafStabilityMode->schedule.back().decisionIndex)
            failStability("scheduled_root_not_reached");
        leafStabilityMode->decisionIndex = index;
        leafStabilityMode->rootActive = true;
        stabilityRoot.active = true;
    }
    if (leafReplayMode) {
        if (index != 0 || seed != leafReplayMode->seed)
            throw LeafReplayComplete{replayReport("NOT_REACHED", "first_decision_root_not_searched")};
        if (leafReplayMode->rootActive)
            throw LeafReplayComplete{replayReport("INVALID", "nested_replay_root")};
        leafReplayMode->rootActive = true;
        replayRoot.active = true;
    }
    auto config = liveConfig;
    if (liveOptions.cpuBudgetSeconds > 0) {
        const double deadline = cpuStart + liveOptions.cpuBudgetSeconds;
        config.budgetExhausted = [deadline] { return threadCpuSeconds() >= deadline; };
    }
    config.seed = oocMctsSearchSeed(seed, index);
    if (explore && liveRootNoiseFraction > 0) {
        config.rootNoiseFraction = liveRootNoiseFraction;
        config.rootNoiseAlpha = liveRootNoiseAlpha;
        config.rootNoiseSeed = splitMix64(config.seed ^ 0x524f4f544e4f4953ULL);   // "ROOTNOIS"
    }
    auto options = liveOptions;
    auto capture = liveLeafCapture ? liveLeafCapture->begin(seed, index, config.seed,
        simulations, options.leafCombats) : nullptr;
    if (capture) {
        options.leafCaptureStride = capture->row.at("stride").get<std::uint64_t>();
        options.leafCaptureLimit = OocLeafCaptureSink::leavesPerRoot;
        options.leafObserver = [capture](const OocLeafObservation &observation) { capture->observe(observation); };
    }
    if (liveSibling && index % liveSibling->every == 0) {
        auto sibling = std::make_shared<OocSiblingLeafCapture>();
        const auto out = liveSibling->out;
        sibling->write = [out](const nlohmann::json &row) {
            *out << row.dump() << '\n';
            out->flush();
            if (!*out) throw std::runtime_error("STS_OOC_SIBLING_CAPTURE write failed");
        };
        if (one_combat::heart1::enabled())
            sibling->annotate = [](const GameContext &leaf) { return one_combat::heart1::leafAnnotation(leaf); };
        sibling->runSeed = seed; sibling->decisionIndex = index; sibling->searchSeed = config.seed;
        sibling->repeats = liveSibling->repeats; sibling->longRepeats = liveSibling->longRepeats;
        sibling->refereeRepeats = liveSibling->refereeRepeats;
        sibling->maxDepth = liveSibling->maxDepth; sibling->maxLeaves = liveSibling->maxLeaves;
        sibling->commonSeeds = liveSibling->commonSeeds; sibling->swkeyedRepeats = liveSibling->swkeyedRepeats;
        sibling->mono = liveSibling->mono; sibling->monoRepeats = liveSibling->monoRepeats;
        sibling->vrArms = liveSibling->vrArms; sibling->vrRepeats = liveSibling->vrRepeats;
        options.siblingCapture = std::move(sibling);
    }
    if (!options.priorTracePath.empty()) {
        options.priorTraceRunSeed = seed;
        options.priorTraceDecisionIndex = index;
        options.priorTraceSearchSeed = config.seed;
    }
    OocGameContextModel model(gc, path, std::move(sampler), std::move(options));
    samples = 0;
    if (selected) selected->reset();
    if (model.terminalValue(0) || model.isLeafBoundary(0)) {
        if (leafStabilityMode) failStability("scheduled_root_is_terminal_or_boundary");
        if (leafReplayMode)
            throw LeafReplayComplete{replayReport("NOT_REACHED", "decision0_not_searchable")};
        if (capture) liveLeafCapture->finish(*capture, {}, model);
        return {};
    }
    const bool graphCapture = !liveGraphPath.empty() && index == liveGraphDecisionIndex;
    const bool reuseObserved = !liveReuseTrace.empty();
    config.captureTree = graphCapture || reuseObserved;
    if (reuseObserved) config.treeNodeCap = 100000;
    if (!simulations) throw std::invalid_argument("OOC MCTS requires simulations > 0");
    const auto sole = model.soleLegalAction(0);
    // A full-budget root drops the early stops, as the root-lock observer does,
    // but keeps the singleton shortcut: a sole action has no policy target.
    fullBudget = fullBudget && !sole;
    // Fast roots of a playout-cap-randomized run (the real policy step) stop at the cap at the latest;
    // offline decision scoring keeps the whole budget.
    const bool fastCapped = explore && liveFastRootCap > 0 && !fullBudget && !sole && simulations > liveFastRootCap;
    if (fastCapped) simulations = liveFastRootCap;
    if (explore && fullBudget && liveFullRootSims > 0) simulations = liveFullRootSims;
    // A20 map-only default (ADR-0065): a searched map root stops at 1,024 unless STS_OOC_MCTS_FULL_ROOT_SIMS is set.
    if (explore && fullBudget && !liveFullRootSimsExplicit && liveMapOnlyA20(gc) && simulations > kA20MapRootSims)
        simulations = kA20MapRootSims;
    if (fullBudget) { config.allowUnqualifiedRootStop = false; config.stopAt512VisitGap20 = false; config.gapStopFraction = 0; }
    const double priorShareH = livePriorShareFor(gc);
    const bool priorShareStop = explore && fullBudget && priorShareH > 0
        && gc.screenState == sts::ScreenState::MAP_SCREEN;
    if (priorShareStop) {
        config.priorShareStopFraction = priorShareH;
        for (const std::uint64_t checkpoint : {128, 256, 512})
            if (checkpoint < simulations) config.priorShareStopSimulations.push_back(checkpoint);
    }
    // Gumbel root and Dirichlet noise are two exploration schemes: the Gumbel draw replaces the noise.
    const auto gumbelConfig = [](sts::search::OocMctsConfig &c, std::uint32_t m, double scale) {
        c.gumbelRootActions = m;
        c.gumbelScale = scale;
        c.gumbelSeed = splitMix64(c.seed ^ 0x47554d42454c5254ULL);   // "GUMBELRT"
        c.rootNoiseFraction = 0;
    };
    if (explore && fullBudget && liveGumbelRootActions) {
        gumbelConfig(config, liveGumbelRootActions, liveGumbelRootScale);
        config.gumbelQCap = liveGumbelQCap;
    }
    const bool rootCompare = explore && fullBudget && !liveRootComparePath.empty();
    if (rootCompare && (capture || options.siblingCapture))
        throw std::runtime_error("STS_OOC_MCTS_ROOT_COMPARE cannot run with leaf or sibling capture");
    if (liveLearnedStopNet && !fullBudget && !sole) {
        config.learnedStopSimulations = {128, 256, 512, 1024, 2048};
        config.learnedStop = [net = liveLearnedStopNet, tau = liveLearnedStopTau, act = gc.act, floor = gc.floorNum,
                              screen = int(gc.screenState)](std::uint64_t simulations,
                                                            const std::vector<sts::search::OocRootActionStats> &stats) {
            return net->predict(oocLearnedStopFeatures(simulations, stats, act, floor, screen)) >= tau;
        };
    }
    if (!runProfilePath().empty()) {
        config.profileSearch = true;
        // Preserve the singleton shortcut and every existing stopping rule.
        if (!sole) {
            for (const std::uint64_t checkpoint : {128, 256, 512, 1024, 2048, 4096})
                if (checkpoint <= simulations) config.rootCheckpointSimulations.push_back(checkpoint);
        }
    }
    // Checkpoints only read root statistics; the singleton shortcut stays.
    if ((policyRoot || rootCompare) && !sole && config.rootCheckpointSimulations.empty())
        for (const std::uint64_t checkpoint : {128, 256, 512, 1024, 2048, 4096})
            if (checkpoint <= simulations) config.rootCheckpointSimulations.push_back(checkpoint);
    nlohmann::json reuseRow;
    if (reuseObserved) {
        if (t_reuseIndex.seed != seed || t_reuseIndex.decision >= index) t_reuseIndex = {};
        const auto &prior = t_reuseIndex;
        reuseRow = {{"schemaVersion", 1}, {"seed", seed}, {"decisionIndex", index},
            {"floor", gc.floorNum}, {"act", gc.act}, {"screen", int(gc.screenState)}, {"singleton", sole.has_value()},
            {"previousSearch", prior.valid}};
        if (prior.valid) {
            reuseRow["previous"] = {{"decisionIndex", prior.decision}, {"decisionGap", index - prior.decision},
                {"floor", prior.floor}, {"screen", prior.screen}, {"simulations", prior.simulations},
                {"storedDecisionNodes", prior.storedDecisionNodes}, {"truncated", prior.truncated}};
            reuseRow["rng"] = reuseMatchJson(prior, prior.rng, reusePublicFingerprint(gc, path, true));
            reuseRow["public"] = reuseMatchJson(prior, prior.publicState, reusePublicFingerprint(gc, path, false));
        }
    }
    std::optional<OocDecisionLog> decisionLog;
    if (!decisionLogPath.empty()) decisionLog.emplace();
    struct DecisionLogScope {
        explicit DecisionLogScope(OocDecisionLog *log) { t_decisionLog = log; }
        ~DecisionLogScope() { t_decisionLog = nullptr; }
    };
    auto result = [&] {
        DecisionLogScope logScope(decisionLog ? &*decisionLog : nullptr);
        return searchWithSoleRootShortcut(model, config, sole, simulations);
    }();
    if (rootCompare && !result.aborted && !result.rootActions.empty()) {
        // Research only: extra searches on the same model after the real one, with their own seeds.
        const auto stats = [](const sts::search::OocMctsResult &r) {
            nlohmann::json actions = nlohmann::json::array();
            for (const auto &a : r.rootActions)
                actions.push_back({a.id, a.visits, a.q, a.pruned});
            return nlohmann::json{{"simulations", r.metrics.simulations}, {"aborted", r.aborted},
                {"selectedId", r.selectedAction ? nlohmann::json(*r.selectedAction) : nlohmann::json(nullptr)},
                {"actions", actions}};
        };
        const auto rerun = [&](std::uint64_t salt, std::uint32_t gumbel, std::uint64_t sims, bool uniform = false) {
            auto c = liveConfig;
            c.allowUnqualifiedRootStop = false; c.stopAt512VisitGap20 = false; c.gapStopFraction = 0;
            c.seed = splitMix64(config.seed ^ salt);
            if (gumbel) gumbelConfig(c, gumbel, uniform ? 0.0 : liveGumbelRootScale > 0 ? liveGumbelRootScale : 1);
            c.gumbelUniform = uniform;
            const double t0 = threadCpuSeconds();
            auto row = stats(sts::search::OocMctsPlanner(c).search(model, 0, sims));
            row["cpuSeconds"] = threadCpuSeconds() - t0;
            return row;
        };
        nlohmann::json candidates = nlohmann::json::array();
        for (const auto &a : result.rootActions)
            candidates.push_back({{"id", a.id}, {"prior", a.prior}, {"label", candidateLabel(gc, model.candidate(0, a.id))}});
        nlohmann::json checkpoints = nlohmann::json::array();
        for (const auto &cp : result.rootCheckpoints) {
            nlohmann::json actions = nlohmann::json::array();
            for (const auto &a : cp.actions) actions.push_back({a.id, a.visits, a.q, a.pruned});
            checkpoints.push_back({{"simulations", cp.simulations}, {"actions", actions}});
        }
        nlohmann::json gumbelRows = nlohmann::json::object();
        for (const std::uint32_t m : {4u, 16u})
            for (const std::uint64_t sims : {512u, 1024u, 2048u})
                gumbelRows[std::to_string(m) + "@" + std::to_string(sims)] = rerun(0x534830ULL + m * 7919 + sims, m, sims);
        if (liveGumbelQCap > 0) {
            // STS_OOC_MCTS_GUMBEL_QCAP: the capped M = 16 @ 2048 root on the uncapped row's seed, so the two
            // differ only in the Q term.
            const auto salt = 0x534830ULL + 16 * 7919 + 2048;
            auto c = liveConfig;
            c.allowUnqualifiedRootStop = false; c.stopAt512VisitGap20 = false; c.gapStopFraction = 0;
            c.seed = splitMix64(config.seed ^ salt);
            gumbelConfig(c, 16, liveGumbelRootScale > 0 ? liveGumbelRootScale : 1);
            c.gumbelQCap = liveGumbelQCap;
            const double t0 = threadCpuSeconds();
            auto row = stats(sts::search::OocMctsPlanner(c).search(model, 0, 2048));
            row["cpuSeconds"] = threadCpuSeconds() - t0;
            row["qcap"] = liveGumbelQCap;
            gumbelRows["16@2048cap"] = std::move(row);
        }
        const nlohmann::json row = {{"schema", 1}, {"seed", seed}, {"decisionIndex", index}, {"act", gc.act},
            {"floor", gc.floorNum}, {"screen", int(gc.screenState)}, {"searchSeed", config.seed},
            {"candidates", candidates}, {"main", stats(result)}, {"mainGumbel", config.gumbelRootActions},
            {"checkpoints", checkpoints},
            // Method-neutral reference: 8192 simulations split evenly over every root action (PUCT below).
            {"reference", rerun(0x5245464552454e43ULL, 64, 8192, true)},   // "REFERENC"
            {"gumbel", gumbelRows}};
        std::lock_guard<std::mutex> lock(liveTraceMutex);
        std::ofstream out(liveRootComparePath, std::ios::app);
        if (!out || !(out << row.dump() << '\n'))
            throw std::runtime_error("STS_OOC_MCTS_ROOT_COMPARE write failed");
    }
    // STS_OOC_MCTS_PLAY_SAMPLE: replace the most-visited action by a visit-proportional draw from a salted
    // hash of the search seed (no game or search RNG stream). Pruned and unvisited actions never play.
    const auto searchSelected = result.selectedAction;
    if (explore && livePlaySampleFloor >= 0 && gc.floorNum <= livePlaySampleFloor && !sole && !result.aborted
            && result.selectedAction) {
        std::vector<double> weights;
        double total = 0;
        for (const auto &a : result.rootActions) {
            const double w = a.pruned || !a.visits ? 0.0
                : std::pow(double(a.visits) / double(result.metrics.simulations ? result.metrics.simulations : 1),
                           1.0 / livePlaySampleTemperature);
            weights.push_back(w);
            total += w;
        }
        if (total > 0 && std::isfinite(total)) {
            const double u = double(splitMix64(config.seed ^ 0x504c415953414d50ULL) >> 11) * 0x1p-53 * total;   // "PLAYSAMP"
            double acc = 0;
            for (std::size_t i = 0; i < weights.size(); ++i) {
                if (!weights[i]) continue;
                acc += weights[i];
                result.selectedAction = result.rootActions[i].id;
                if (u < acc) break;
            }
        }
    }
    if (leafReplayMode) {
        auto report = result.aborted ? replayReport("INVALID", "decision0_search_aborted")
            : replayReport("NOT_REACHED", "decision0_search_finished_before_scheduled_leaf");
        report["leafCalls"] = model.leafCalls();
        report["completedSimulations"] = result.metrics.simulations;
        report["rootAborted"] = result.aborted;
        report["abortReason"] = result.abortReason;
        throw LeafReplayComplete{std::move(report)};
    }
    if (capture) liveLeafCapture->finish(*capture, result, model);
    if (decisionLog) {
        nlohmann::json candidates = nlohmann::json::array();
        for (const auto &action : result.rootActions) {
            const auto &c = model.candidate(0, action.id);
            candidates.push_back({{"label", candidateLabel(gc, c)}, {"prior", action.prior},
                {"visits", action.visits}, {"q", action.q},
                {"selected", result.selectedAction && *result.selectedAction == action.id}});
        }
        if (sole) {   // the singleton bypass runs no search and reports no visits
            candidates = nlohmann::json::array({{{"label", candidateLabel(gc, model.candidate(0, *sole))},
                {"prior", 1.0}, {"visits", 0}, {"selected", true}}});
        }
        const auto &m = result.metrics;
        nlohmann::json counts = nlohmann::json::object();
        for (const auto &[section, keys] : decisionLog->counts) counts[section] = keys;
        const nlohmann::json row = {{"schema", 1}, {"seed", seed}, {"decisionIndex", index},
            {"act", gc.act}, {"floor", gc.floorNum}, {"screen", logScreen(gc)},
            {"hp", gc.curHp}, {"maxHp", gc.maxHp}, {"gold", gc.gold},
            {"singletonBypass", sole.has_value()}, {"aborted", result.aborted}, {"abortReason", result.abortReason},
            {"requestedSimulations", simulations}, {"completedSimulations", m.simulations},
            {"earlyStopLock", m.earlyStopLockedRoot}, {"maxTreeDepth", m.maxDepthReached}, {"depthSum", m.depthSum},
            {"decisionNodes", m.decisionNodes}, {"transitionSamples", m.transitionSamples},
            {"leafEvaluations", m.leafEvaluations},
            {"selected", result.selectedAction ? candidateLabel(gc, model.candidate(0, *result.selectedAction)) : ""},
            {"rootCandidates", candidates}, {"counts", counts}, {"sampleRollouts", decisionLog->sampleRollouts}};
        std::lock_guard<std::mutex> lock(liveTraceMutex);
        std::ofstream out(decisionLogPath, std::ios::app);
        if (!out || !(out << row.dump() << '\n'))
            throw std::runtime_error("STS_OOC_MCTS_DECISION_LOG write failed");
    }
    if (reuseObserved) {
        reuseRow["searched"] = !result.metrics.trivialRootBypasses;
        reuseRow["aborted"] = result.aborted;
        reuseRow["simulations"] = result.metrics.simulations;
        std::lock_guard<std::mutex> lock(liveTraceMutex);
        std::ofstream out(liveReuseTrace, std::ios::app);
        if (!out || !(out << reuseRow.dump() << '\n'))
            throw std::runtime_error("STS_OOC_MCTS_REUSE_TRACE write failed");
    }
    // A singleton bypass executes without a tree; retain the earlier index so
    // forced chains are measured against the last real search.
    if (reuseObserved && !result.metrics.trivialRootBypasses) {
        if (result.tree && result.selectedAction) {
            t_reuseIndex = buildReuseIndex(model, *result.tree);
            t_reuseIndex.valid = true;
            t_reuseIndex.selected = *result.selectedAction;
            t_reuseIndex.simulations = result.metrics.simulations;
            t_reuseIndex.floor = gc.floorNum;
            t_reuseIndex.screen = int(gc.screenState);
        } else t_reuseIndex = {};
        t_reuseIndex.seed = seed;
        t_reuseIndex.decision = index;
    }
    if (graphCapture) {
        if (result.tree) {
            annotateOocTree(model, *result.tree);
            for (auto &node : result.tree->nodes)
                node.selected = node.chance && node.depth == 0
                    && result.selectedAction && node.action == *result.selectedAction;
        }
        nlohmann::json captured = {{"accepted", result.tree.has_value()}, {"rootId", 0},
            {"truncated", result.tree && result.tree->truncated},
            {"nodes", nlohmann::json::array()}, {"edges", nlohmann::json::array()}};
        if (result.tree) {
            for (const auto &node : result.tree->nodes) {
                captured["nodes"].push_back({{"id", node.id}, {"kind", node.chance ? "chance" : "state"},
                    {"stateId", std::to_string(node.state)}, {"actionId", node.action},
                    {"label", node.label}, {"key", node.key}, {"outcome", node.outcome},
                    {"screen", node.screen}, {"room", node.room}, {"floor", node.floor},
                    {"mapX", node.mapX}, {"mapY", node.mapY}, {"hp", node.hp},
                    {"maxHp", node.maxHp}, {"gold", node.gold}, {"selected", node.selected}, {"depth", node.depth},
                    {"visits", node.visits}, {"prior", node.chance ? nlohmann::json(node.prior) : nlohmann::json(nullptr)},
                    {"q", node.chance && node.visits ? nlohmann::json(node.q) : nlohmann::json(nullptr)}});
            }
            for (const auto &edge : result.tree->edges)
                captured["edges"].push_back({{"parentId", edge.parentId},
                    {"childId", edge.childId ? nlohmann::json(*edge.childId) : nlohmann::json(nullptr)},
                    {"visits", edge.visits}, {"kind", edge.particle ? "particle" : "action"},
                    {"combatModelUsed", edge.combatModelUsed},
                    {"combatEncounter", edge.combatEncounter}, {"combatOutcome", edge.combatOutcome}});
        }
        nlohmann::json actions = nlohmann::json::array();
        for (const auto &action : result.rootActions)
            actions.push_back({{"semanticKey", model.candidate(0, action.id).key},
                {"visits", action.visits}, {"q", action.q}, {"prior", action.prior}});
        const nlohmann::json capture = {{"source", "native_sts_lightspeed_search"},
            {"seed", seed}, {"decisionIndex", index}, {"searchSeed", config.seed},
            {"floor", gc.floorNum}, {"screen", int(gc.screenState)},
            {"hp", gc.curHp}, {"maxHp", gc.maxHp},
            {"requestedSimulations", simulations}, {"completedSimulations", result.metrics.simulations},
            {"aborted", result.aborted}, {"abortReason", result.abortReason},
            {"selectedSemanticKey", result.selectedAction ? model.candidate(0, *result.selectedAction).key : ""},
            {"candidateSummaries", actions}, {"tree", captured}};
        std::ofstream out(liveGraphPath, std::ios::trunc);
        if (!out || !(out << capture.dump(2) << '\n'))
            throw std::runtime_error("STS_OOC_MCTS_GRAPH_FILE write failed");
    }
    if (!result.selectedAction && !result.aborted) throw std::runtime_error("live OOC MCTS missing selected root action");
    if (selected && result.selectedAction) *selected = model.candidate(0, *result.selectedAction);
    if (policyRoot) {
        using nlohmann::json;
        const auto actionsJson = [&](const std::vector<sts::search::OocRootActionStats> &actions) {
            auto output = json::array();
            for (const auto &a : actions) {
                const auto &c = model.candidate(0, a.id);
                output.push_back({{"id", a.id}, {"key", c.key}, {"bits", c.primitive.bits},
                    {"semantic", c.semantic.has_value()},
                    {"compound", c.compoundSelector != sts::CardSelectScreenType::INVALID},
                    {"prior", a.prior}, {"visits", a.visits}, {"q", a.q}});
                if (a.pruned) output.back()["pruned"] = true;   // #633: excluded from selection
            }
            return output;
        };
        auto checkpoints = json::array();   // keys and priors are on the candidates
        for (const auto &c : result.rootCheckpoints) {
            auto actions = json::array();
            for (const auto &a : c.actions) actions.push_back({{"id", a.id}, {"visits", a.visits}, {"q", a.q}});
            checkpoints.push_back({{"simulations", c.simulations}, {"actions", actions}});
        }
        // Root value estimate for completing unvisited actions offline (rollout3 has no value net).
        double visitedQ = 0;
        std::uint64_t rootVisits = 0, maxVisits = 0;
        for (const auto &a : result.rootActions) {
            visitedQ += double(a.visits) * a.q;
            rootVisits += a.visits;
            maxVisits = std::max<std::uint64_t>(maxVisits, a.visits);
        }
        const auto &m = result.metrics;
        *policyRoot = {{"searchSeed", config.seed}, {"requestedSimulations", simulations},
            {"rootVisits", rootVisits}, {"maxVisits", maxVisits},
            {"rootMeanQ", rootVisits ? json(visitedQ / double(rootVisits)) : json(nullptr)},
            {"completedSimulations", m.simulations}, {"attempts", m.simulationAttempts},
            {"singleton", sole.has_value()}, {"aborted", result.aborted}, {"abortReason", result.abortReason},
            {"earlyStopLock", m.earlyStopLockedRoot}, {"earlyStopGap20", m.earlyStopVisitGap20},
            {"earlyStopBudget", m.earlyStopBudget}, {"savedSimulations", m.savedSimulations},
            {"selectionRule", config.gumbelRootActions ? "gumbel_sh" : config.selectByMeanQ ? "q_visits_id" : "visits_q_id"},
            {"selectedId", result.selectedAction ? json(*result.selectedAction) : json(nullptr)},
            {"candidates", actionsJson(result.rootActions)}, {"checkpoints", checkpoints}};
        // Only with the option on, so rows without it keep their exact bytes.
        if (liveFullBudgetFraction > 0) (*policyRoot)["fullBudget"] = fullBudget;
        if (liveFastRootCap > 0) (*policyRoot)["fastRootCap"] = liveFastRootCap;
        if (liveFullRootSims > 0) (*policyRoot)["fullRootSims"] = liveFullRootSims;
        if (const double h = livePriorShareFor(gc); h > 0) {
            (*policyRoot)["priorShareStop"] = h;
            (*policyRoot)["earlyStopPriorShare"] = m.earlyStopPriorShare;
        }
        if (explore && liveRootNoiseFraction > 0 && !config.gumbelRootActions)
            (*policyRoot)["rootNoise"] = {liveRootNoiseFraction, liveRootNoiseAlpha};
        if (config.gumbelRootActions) (*policyRoot)["gumbelRoot"] = {config.gumbelRootActions, config.gumbelScale};
        if (config.gumbelQCap > 0) (*policyRoot)["gumbelQCap"] = config.gumbelQCap;
        if (explore && livePlaySampleFloor >= 0) {
            (*policyRoot)["searchSelectedId"] = searchSelected ? json(*searchSelected) : json(nullptr);
            (*policyRoot)["playSampled"] = searchSelected != result.selectedAction;
        }
        if (m.prunedActions) policyRoot->update({{"unsupportedSimulations", m.unsupportedSimulations},
            {"prunedActions", m.prunedActions}, {"prunedReasons", m.prunedReasons}});
    }
    if (rootActions) {
        *rootActions = nlohmann::json::array();
        for (const auto &action : result.rootActions)
        {
            rootActions->push_back({{"id", action.id}, {"key", model.candidate(0, action.id).key},
                {"prior", action.prior}, {"visits", action.visits}, {"q", action.q}});
            if (action.pruned) rootActions->back()["pruned"] = true;
        }
    }
    if (config.observeRootLock) {
        const auto &m = result.metrics;
        const bool completed = !result.aborted && m.simulations == simulations;
        if (completed && result.hypotheticalLockedAction
            && result.hypotheticalLockedAction != searchSelected)
            throw std::runtime_error("OOC hypothetical lock disagrees with full-budget winner");
        const nlohmann::json row = {
            {"seed",seed},{"decisionIndex",index},{"floor",gc.floorNum},{"screen",int(gc.screenState)},
            {"requestedSimulations",simulations},{"completedSimulations",m.simulations},
            {"simulationAttempts",m.simulationAttempts},{"fullBudgetCompleted",completed},
            {"aborted",result.aborted},{"abortReason",result.abortReason},
            {"hypotheticalLockSimulation",m.hypotheticalLockSimulation},
            {"hypotheticalRemainingSimulations",m.hypotheticalRemainingSimulations},
            {"hypotheticalTailWallSeconds",m.hypotheticalTailWallSeconds},
            {"hypotheticalLockedAction",result.hypotheticalLockedAction
                ? nlohmann::json(*result.hypotheticalLockedAction) : nlohmann::json(nullptr)},
            {"selectedKey",result.selectedAction ? model.candidate(0,*result.selectedAction).key : ""},
            {"selectedAction",result.selectedAction ? nlohmann::json(*result.selectedAction) : nlohmann::json(nullptr)},
            {"searchGuaranteedNonAborting",model.searchGuaranteedNonAborting()},
            {"earlyStopLockedRoot",m.earlyStopLockedRoot},{"savedSimulations",m.savedSimulations}};
        std::lock_guard<std::mutex> lock(liveTraceMutex);
        std::ofstream out(liveRootLockTrace,std::ios::app);
        if (!out || !(out << row.dump() << '\n'))
            throw std::runtime_error("STS_OOC_MCTS_ROOT_LOCK_TRACE write failed");
    }
    samples = model.combatSamples();
    if (continuation) {
        *continuation = model.continuationMetrics();
        recordSearchAbort(result,*continuation);
    }
    if (leafStabilityMode) validateStabilityRoot(result, model);
    return result;
}
#ifndef STS_LIVE_ADVISOR
nlohmann::json liveRootLeafTails(const GameContext &gc, const PathHistory &path, const OocPolicyThreadState &policy,
    std::uint64_t salt, unsigned repeats) {
    if (!liveEnabled) throw std::runtime_error("liveRootLeafTails requires STS_OOC_MCTS=1");
    // The end-state hook sits on the native leaf dependency; every other leaf skips it.
    if (liveOptions.screenLeaf || liveOptions.bossLeaf || liveOptions.bossRollout || liveOptions.constantLeaf
            || liveOptions.directLeaf || liveOptions.leafWinNet
            || liveOptions.heart1ValueNet || !liveOptions.leafCombats)
        throw std::runtime_error("liveRootLeafTails requires the native rollout leaf (STS_OOC_MCTS_LEAF_VALUE=native)");
    static const CompactTreeNet anchor = [] {
        CompactTreeNet net;
        if (fileSha256Hex(kHeartLeafAnchorPath) != kHeartLeafAnchorSha256
                || !net.load(kHeartLeafAnchorPath, richIdxMap(), "HeartLeaf tail anchor") || !net.logistic)
            throw std::runtime_error("liveRootLeafTails cannot load the pinned public X2-B");
        return net;
    }();
    ImaginedScope scope;
    restoreOocPolicyThreadState(policy);
    auto deps = defaultOocMctsDependencies();
    const auto nativeLeaf = deps.leafValue;
    std::optional<nlohmann::json> end;
    deps.leafValue = [&](const GameContext &state, const PathHistory &at) {
        const double value = nativeLeaf(state, at);
        auto raw = richFeatureVec(state, at);
        const double margin = anchor.margin(raw);
        appendHeartLeafExtras(raw, state, margin);
        nlohmann::json idx = nlohmann::json::array(), val = nlohmann::json::array();
        for (std::size_t i = 0; i < raw.size(); ++i) if (raw[i] != 0) { idx.push_back(i); val.push_back(raw[i]); }
        end = nlohmann::json{{"x2b", value}, {"floor", state.floorNum}, {"act", state.act},
            {"screen", int(state.screenState)}, {"i", std::move(idx)}, {"v", std::move(val)}};
        return value;
    };
    auto options = liveOptions;
    options.siblingCapture.reset();
    options.leafObserver = {};
    options.priorTracePath.clear();
    OocGameContextModel model(gc, path, liveSamplerFor(gc), std::move(options), std::move(deps));
    if (model.terminalValue(0)) throw std::runtime_error("liveRootLeafTails root is terminal");
    nlohmann::json rows = nlohmann::json::array();
    for (unsigned r = 0; r < repeats; ++r) {
        restoreOocPolicyThreadState(policy);
        end.reset();
        std::seed_seq seq{salt, std::uint64_t(r)};
        std::mt19937_64 stream(seq);
        try {
            const auto e = model.evaluateLeafWithOutcome(0, stream);
            nlohmann::json row = {{"value", e.value}, {"terminal", e.terminal}, {"endFloor", e.endpoint ? e.endpoint->floor : -1}};
            if (!e.terminal) {
                if (!end) throw std::runtime_error("non-terminal rollout end bypassed the native leaf");
                if (std::abs(end->at("x2b").get<double>() - e.value) > 1e-12)
                    throw std::runtime_error("rollout end value is not the native leaf value");
                row["end"] = std::move(*end);
            }
            rows.push_back(std::move(row));
        } catch (const sts::search::OocSearchUnsupported &u) {
            rows.push_back({{"error", u.what()}});
        }
    }
    restoreOocPolicyThreadState(policy);
    return rows;
}
#endif
nlohmann::json scoreLiveOocMctsDecision(const GameContext &gc, const PathHistory &path,
    std::uint64_t runSeed, std::uint64_t decisionIndex) {
    if (!liveEnabled) throw std::runtime_error("scoreLiveOocMctsDecision requires STS_OOC_MCTS=1");
    const auto wallStart = std::chrono::steady_clock::now();
    std::uint64_t samples = 0;
    OocContinuationMetrics continuation;
    std::optional<OocGameContextModel::Candidate> selected;
    const auto result = selectOocMctsAction(gc, path, runSeed, decisionIndex, liveSimulations, liveSamplerFor(gc),
                                            samples, &continuation, &selected);
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();
    nlohmann::json actions = nlohmann::json::array();
    if (!result.rootActions.empty()) {
        // Candidate identities are deterministic per state; a fresh model only enumerates them.
        ImaginedScope scope;
        OocGameContextModel names(gc, path, liveSamplerFor(gc), liveOptions);
        for (const auto &a : result.rootActions) {
            const auto &c = names.candidate(0, a.id);
            actions.push_back({{"id", a.id}, {"key", c.key}, {"bits", c.primitive.bits},
                {"prior", a.prior}, {"visits", a.visits}, {"q", a.q}});
        }
    }
    return {{"searchSeed", oocMctsSearchSeed(runSeed, decisionIndex)}, {"aborted", result.aborted},
        {"abortReason", result.abortReason}, {"selected", selected.has_value()},
        {"selectedKey", selected ? selected->key : ""},
        {"selectedBits", selected ? nlohmann::json(selected->primitive.bits) : nlohmann::json(nullptr)},
        {"simulations", result.metrics.simulations}, {"singletonBypass", result.metrics.trivialRootBypasses},
        {"earlyStopLock", result.metrics.earlyStopLockedRoot}, {"ctmSamples", samples},
        {"wallSeconds", wall}, {"rootActions", actions}};
}
bool oocHypotheticalCardTaken(const GameContext &gc, const PathHistory &path, const sts::Card &card,
    const std::function<void(GameContext &)> &step) {
    ImaginedScope scope;
    auto offer = detachedCopy(gc);
    sts::CardReward reward;
    reward.push_back(card);
    offer.info.rewardsContainer = sts::Rewards();
    offer.info.rewardsContainer.addCardReward(reward);
    offer.screenState = sts::ScreenState::REWARDS;
    offer.regainControlAction = [](GameContext &g) {
        g.screenState = sts::ScreenState::MAP_SCREEN;
        g.regainControlAction = nullptr;
    };
    const auto before = offer.deck.size();
    PathHistory offerPath = path;
    t_curPath = &offerPath;
    // The offer is a detached copy valued by the caller's real policy step, so
    // a combat-playing oracle (act-fight probe, boss draft) may fight on it.
    // Inside an imagined continuation the outer prohibition still holds.
    sts::search::g_disallowImaginedCombat = scope.disallowed;
    step(offer);
    return offer.deck.size() > before;
}
void observeOocCampfirePrice(const GameContext &gc, const PathHistory &path, std::uint64_t seed, std::uint64_t index) {
    if (liveCampfirePricePath.empty() || !liveEnabled || !(liveCampfirePriceScreens & (1u << int(gc.screenState)))
            || gc.outcome != sts::GameOutcome::UNDECIDED)
        return;
    nlohmann::json record;
    const bool hasRecord = heart1::buildPublicLeafRecord(gc, record);
    // One row per rest site: the chain may pass the same rest room more than once. Other screens: one row per
    // distinct public root (same floor, screen and record), else per decision.
    static thread_local std::tuple<std::uint64_t, int, int, std::size_t> last{0, -1, -1, 0};
    const bool rest = gc.screenState == sts::ScreenState::REST_ROOM;
    const std::tuple<std::uint64_t, int, int, std::size_t> key{seed, gc.floorNum, int(gc.screenState),
        rest ? 0 : hasRecord ? std::hash<std::string>{}(record.dump()) : std::size_t(index) + 1};
    if (last == key) return;
    last = key;
    nlohmann::json row = {{"schema", "campfire-price-v1"}, {"seed", seed}, {"decisionIndex", index},
        {"ascension", gc.ascension}, {"act", gc.act}, {"floor", gc.floorNum}, {"hp", gc.curHp}, {"maxHp", gc.maxHp},
        {"gold", gc.gold}, {"n", liveCampfirePriceN}, {"screen", int(gc.screenState)}};
    if (hasRecord) row["record"] = std::move(record);
    const unsigned n = liveCampfirePriceN;
    const auto wallStart = std::chrono::steady_clock::now();
    // Ten options of 2n rollouts each, a few seconds per act-end rollout at most.
    const unsigned seconds = 120 + 40 * n;
    try {
        row["price"] = forkLeafReplay([&] {
            try {
                ImaginedScope scope;
                auto options = liveOptions;
                if (options.refereeActEndCalibration.empty()) options.refereeActEndCalibration = a20LeafCalibration();
                options.refereeActEndRecords = liveCampfirePriceRecords;
                OocGameContextModel model(gc, path, liveSamplerFor(gc), std::move(options));
                return model.priceRootActions(n, splitMix64(oocMctsSearchSeed(seed, index) ^ 0x43414d5046495245ULL),  // "CAMPFIRE"
                                              liveCampfirePriceTop, liveCampfirePriceActEndOnly);
            } catch (const std::exception &e) { return nlohmann::json{{"error", e.what()}}; }
        }, int(seconds) * 1000, int(seconds), std::size_t(1) << 24);
    } catch (const std::exception &e) { row["priceError"] = e.what(); }
    row["wallSeconds"] = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();
    std::lock_guard<std::mutex> lock(liveTraceMutex);
    std::ofstream out(liveCampfirePricePath, std::ios::app);
    if (!out || !(out << row.dump() << '\n')) throw std::runtime_error("STS_OOC_CAMPFIRE_PRICE write failed");
}
bool rootProbeIndex(std::uint64_t index) {
    return !liveRootProbePath.empty() && liveRootProbeIndices.count(index) > 0;
}
#ifndef STS_LIVE_ADVISOR
namespace {
// Public effect of a root step: what a candidate and the production decider can be matched on.
std::string publicEffectFingerprint(const GameContext &g) {
    std::ostringstream out;
    out << int(g.screenState) << '|' << g.act << '|' << g.floorNum << '|' << g.curHp << '|' << g.maxHp << '|'
        << g.gold << '|' << g.curMapNodeX << '|' << g.curMapNodeY << "|p";
    for (const auto &p : g.potions) out << int(p) << ',';
    out << "|r";
    for (const auto &r : g.relics.relics) out << int(r.id) << ':' << r.data << ',';
    out << "|d";
    for (const auto &c : g.deck.cards) out << int(c.id) << ':' << int(c.upgraded) << ':' << c.misc << ',';
    return out.str();
}
}
#endif
void observeOocRootProbe(const GameContext &gc, const PathHistory &path, std::uint64_t seed, std::uint64_t index,
    const std::function<void(GameContext &)> &productionStep) {
    if (!rootProbeIndex(index) || !liveEnabled || gc.outcome != sts::GameOutcome::UNDECIDED) return;
    const auto searchSeed = oocMctsSearchSeed(seed, index);
    nlohmann::json row = {{"schema", "ooc-root-probe-v1"}, {"seed", seed}, {"decisionIndex", index},
        {"searchSeed", searchSeed}, {"ascension", gc.ascension}, {"act", gc.act}, {"floor", gc.floorNum},
        {"screen", int(gc.screenState)}, {"selector", int(gc.info.selectScreenType)}, {"hp", gc.curHp},
        {"maxHp", gc.maxHp}, {"gold", gc.gold}, {"deep", liveRootProbeDeep}};
    try { row["snapshot"] = screen_leaf::snapshotJson(gc, path); }
    catch (const std::exception &error) { row["snapshot"] = nullptr; row["snapshotError"] = error.what(); }
    nlohmann::json record;
    if (heart1::buildPublicLeafRecord(gc, record)) row["record"] = std::move(record);
    const auto wallStart = std::chrono::steady_clock::now();
    const auto plainOptions = [] {
        auto options = liveOptions;
        options.siblingCapture.reset();
        options.leafObserver = {};
        options.priorTracePath.clear();
        return options;
    };
    // Every search runs in its own forked child on a fresh model, so none of them can change the run.
    const auto search = [&](std::uint64_t sims, bool uniform, std::uint64_t salt = 0x5245464552454e43ULL) -> nlohmann::json {
        const unsigned seconds = unsigned(120 + sims / 8);
        try {
            return forkLeafReplay([&] {
                try {
                    ImaginedScope scope;
                    OocGameContextModel model(gc, path, liveSamplerFor(gc), plainOptions());
                    if (model.terminalValue(0) || model.isLeafBoundary(0)) return nlohmann::json{{"error", "root_not_searchable"}};
                    auto c = liveConfig;
                    c.allowUnqualifiedRootStop = false; c.stopAt512VisitGap20 = false; c.gapStopFraction = 0;
                    c.seed = searchSeed;
                    if (uniform) {
                        // As STS_OOC_MCTS_ROOT_COMPARE's reference: simulations split evenly over every root action.
                        c.seed = splitMix64(searchSeed ^ salt);   // default "REFERENC", as ROOT_COMPARE
                        c.gumbelRootActions = 64; c.gumbelScale = 0; c.gumbelUniform = true;
                        c.gumbelSeed = splitMix64(c.seed ^ 0x47554d42454c5254ULL);   // "GUMBELRT"
                        c.rootNoiseFraction = 0;
                    } else {
                        // The production full-budget root (map roots at A20): same seed, noise and selection.
                        if (liveRootNoiseFraction > 0) {
                            c.rootNoiseFraction = liveRootNoiseFraction;
                            c.rootNoiseAlpha = liveRootNoiseAlpha;
                            c.rootNoiseSeed = splitMix64(c.seed ^ 0x524f4f544e4f4953ULL);   // "ROOTNOIS"
                        }
                        for (std::uint64_t cp = 128; cp < sims; cp *= 2) c.rootCheckpointSimulations.push_back(cp);
                    }
                    const double t0 = threadCpuSeconds();
                    const auto r = sts::search::OocMctsPlanner(c).search(model, 0, sims);
                    nlohmann::json actions = nlohmann::json::array();
                    for (const auto &a : r.rootActions) actions.push_back({a.id, a.visits, a.q, a.pruned});
                    nlohmann::json checkpoints = nlohmann::json::array();
                    for (const auto &cp : r.rootCheckpoints) {
                        nlohmann::json xs = nlohmann::json::array();
                        for (const auto &a : cp.actions) xs.push_back({a.id, a.visits, a.q, a.pruned});
                        checkpoints.push_back({{"simulations", cp.simulations}, {"actions", xs}});
                    }
                    return nlohmann::json{{"simulations", r.metrics.simulations}, {"aborted", r.aborted},
                        {"abortReason", r.abortReason},
                        {"selectedId", r.selectedAction ? nlohmann::json(*r.selectedAction) : nlohmann::json(nullptr)},
                        {"actions", actions}, {"checkpoints", checkpoints}, {"maxDepth", r.metrics.maxDepthReached},
                        {"cpuSeconds", threadCpuSeconds() - t0}};
                } catch (const std::exception &e) { return nlohmann::json{{"error", e.what()}}; }
            }, int(seconds) * 1000, int(seconds), std::size_t(1) << 24);
        } catch (const std::exception &e) { return nlohmann::json{{"error", e.what()}}; }
    };
    try {
        // Candidates and the public effect of each, then the production decider's effect (up to four chain steps,
        // so a two-step smith matches its compound candidate).
        row["candidates"] = forkLeafReplay([&] {
            nlohmann::json out = nlohmann::json::array();
            try {
                std::vector<OocGameContextModel::Candidate> candidates;
                {
                    ImaginedScope scope;
                    OocGameContextModel model(gc, path, liveSamplerFor(gc), plainOptions());
                    if (model.terminalValue(0) || model.isLeafBoundary(0)) return nlohmann::json{{"list", out}};
                    for (const auto &a : model.legalActions(0)) {
                        candidates.push_back(model.candidate(0, a.id));
                        out.push_back({{"id", a.id}, {"key", candidates.back().key},
                            {"label", candidateLabel(gc, candidates.back())}, {"prior", a.prior}});
                    }
                }
                for (std::size_t i = 0; i < candidates.size(); ++i) {
                    auto copy = detachedCopy(gc);
                    std::string error;
                    if (executeOocMctsRoot(copy, candidates[i], error)) {
                        out[i]["effect"] = publicEffectFingerprint(copy);
                        out[i]["exact"] = sts::test::oocStateFingerprint(copy);
                    } else out[i]["effectError"] = error;
                }
            } catch (const std::exception &e) { return nlohmann::json{{"error", e.what()}}; }
            return nlohmann::json{{"list", out}};
        }, 600000, 600, std::size_t(1) << 24);
        if (row["candidates"].contains("error")) throw std::runtime_error(row["candidates"]["error"].get<std::string>());
        row["candidates"] = nlohmann::json(row["candidates"]["list"]);
        row["production"] = forkLeafReplay([&] {
            nlohmann::json out = nlohmann::json::object();
            try {
                std::set<std::string> effects, exacts;
                for (const auto &c : row["candidates"]) {
                    if (c.contains("effect")) effects.insert(c["effect"].get<std::string>());
                    if (c.contains("exact")) exacts.insert(c["exact"].get<std::string>());
                }
                auto copy = detachedCopy(gc);
                for (int step = 1; step <= 4; ++step) {
                    productionStep(copy);
                    const auto effect = publicEffectFingerprint(copy);
                    out["steps"] = step;
                    if (effects.count(effect)) {
                        for (const auto &c : row["candidates"])
                            if (c.value("effect", std::string()) == effect) out["keys"].push_back(c["key"]);
                        out["exact"] = exacts.count(sts::test::oocStateFingerprint(copy)) > 0;
                        break;
                    }
                    if (copy.outcome != sts::GameOutcome::UNDECIDED || copy.screenState == sts::ScreenState::BATTLE
                            || copy.screenState == sts::ScreenState::MAP_SCREEN || copy.floorNum != gc.floorNum)
                        break;
                }
                out["effect"] = publicEffectFingerprint(copy);
            } catch (const std::exception &e) { out["error"] = e.what(); }
            return out;
        }, 900000, 900, std::size_t(1) << 24);
    } catch (const std::exception &e) { row["candidateError"] = e.what(); }
    row["puct"] = search(liveSimulations, false);
    if (liveRootProbeGrid.empty()) {
        row["deep"] = search(liveRootProbeDeep, false);
        row["uniform"] = search(8192, true);
        // A second reference on its own seed: the two give each sibling Q's run-to-run noise.
        row["uniform2"] = search(8192, true, 0x5245464552454e44ULL);
    } else {
        // Root-quality grid (STS_OOC_ROOT_PROBE_GRID): per (leaf, horizon) and seed r, a uniform root of
        // _GRID_SIMS simulations (split evenly over the root actions, no stops, boss edge as §712's card rule)
        // with doubling checkpoints from 256, and each root child's backed-up value moments and endpoint floors.
        const auto gridSearch = [&](const RootProbeGridEntry &entry, unsigned r) -> nlohmann::json {
            const unsigned seconds = unsigned(240 + liveRootProbeGridSims / 4);
            try {
                return forkLeafReplay([&] {
                    try {
                        ImaginedScope scope;
                        auto options = plainOptions();
                        options.leafCombats = entry.horizon;
                        options.bossEdge = true;
                        if (entry.sr) {   // as §712 arm D: the SR head alone is the leaf anchor, no M0
                            options.heart1ValueNet = liveRootProbeGridNet;
                            options.heart1ValuePath = liveRootProbeGridNetPath;
                            options.heart1ValueSha256 = liveRootProbeGridNetSha256;
                            options.heart1ValueWeight = 1;
                            options.leafCalibration.clear();
                        }
                        OocGameContextModel model(gc, path, liveSamplerFor(gc), options);
                        if (model.terminalValue(0) || model.isLeafBoundary(0)) return nlohmann::json{{"error", "root_not_searchable"}};
                        auto c = liveConfig;
                        c.allowUnqualifiedRootStop = false; c.stopAt512VisitGap20 = false; c.gapStopFraction = 0;
                        c.learnedStop = {}; c.learnedStopSimulations.clear();
                        c.seed = splitMix64(searchSeed ^ splitMix64(0x47524944ULL + 64 * r + 8 * entry.horizon
                            + (entry.sr ? 4 : 0)));   // "GRID"
                        c.gumbelRootActions = 64; c.gumbelScale = 0; c.gumbelUniform = true;
                        c.gumbelSeed = splitMix64(c.seed ^ 0x47554d42454c5254ULL);   // "GUMBELRT"
                        c.rootNoiseFraction = 0;
                        c.captureValueDistribution = true;
                        for (std::uint64_t cp = 256; cp < liveRootProbeGridSims; cp *= 2)
                            c.rootCheckpointSimulations.push_back(cp);
                        const double t0 = threadCpuSeconds();
                        const auto res = sts::search::OocMctsPlanner(c).search(model, 0, liveRootProbeGridSims);
                        nlohmann::json actions = nlohmann::json::array();
                        for (const auto &a : res.rootActions) {
                            nlohmann::json x = {{"id", a.id}, {"visits", a.visits}, {"q", a.q}, {"pruned", a.pruned}};
                            if (const auto v = res.actionValues.find(a.id); v != res.actionValues.end())
                                x["values"] = {{"count", v->second.count}, {"sum", v->second.sum},
                                    {"sumSquares", v->second.sumSquares}, {"deaths", v->second.bins[0]},
                                    {"wins", v->second.bins[21]}};
                            if (const auto hp = res.actionHp.find(a.id); hp != res.actionHp.end()) {
                                nlohmann::json floors = nlohmann::json::object();
                                for (const auto &[floor, n] : hp->second.floors) floors[std::to_string(floor)] = n;
                                x["endpointFloors"] = std::move(floors);
                                x["endpointUnresolved"] = hp->second.unresolved;
                            }
                            actions.push_back(std::move(x));
                        }
                        nlohmann::json checkpoints = nlohmann::json::array();
                        for (const auto &cp : res.rootCheckpoints) {
                            nlohmann::json xs = nlohmann::json::array();
                            for (const auto &a : cp.actions) xs.push_back({a.id, a.visits, a.q, a.pruned});
                            checkpoints.push_back({{"simulations", cp.simulations}, {"actions", xs}});
                        }
                        return nlohmann::json{{"leaf", entry.sr ? "sr" : "x2b"}, {"horizon", entry.horizon},
                            {"repeat", r}, {"seed", c.seed}, {"simulations", res.metrics.simulations},
                            {"aborted", res.aborted}, {"abortReason", res.abortReason},
                            {"actions", actions}, {"checkpoints", checkpoints},
                            {"maxDepth", res.metrics.maxDepthReached}, {"depthSum", res.metrics.depthSum},
                            {"cpuSeconds", threadCpuSeconds() - t0}};
                    } catch (const std::exception &e) { return nlohmann::json{{"error", e.what()}}; }
                }, int(seconds) * 1000, int(seconds), std::size_t(1) << 24);
            } catch (const std::exception &e) { return nlohmann::json{{"error", e.what()}}; }
        };
        nlohmann::json grid = nlohmann::json::array();
        for (const auto &entry : liveRootProbeGrid)
            for (unsigned r = 0; r < liveRootProbeGridSeeds; ++r) grid.push_back(gridSearch(entry, r));
        row["grid"] = std::move(grid);
        row["gridSims"] = liveRootProbeGridSims;
        if (liveRootProbeGridNet) row["gridSrSha256"] = liveRootProbeGridNetSha256;
    }
    row["wallSeconds"] = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();
    std::lock_guard<std::mutex> lock(liveTraceMutex);
    {
        std::ofstream out(liveRootProbePath, std::ios::app);
        if (!out || !(out << row.dump() << '\n')) throw std::runtime_error("STS_OOC_ROOT_PROBE write failed");
    }
    if (liveRootProbeExit && index == *liveRootProbeIndices.rbegin()) {
        // STS_OOC_ROOT_PROBE_EXIT=1: the probe row is all this run is for; skip the rest of the game.
        std::cout << "[ooc-root-probe] exit after decision " << index << std::endl;
        std::fflush(nullptr);
        std::_Exit(0);
    }
}
bool executeOocRootKey(GameContext &gc, const PathHistory &path, const std::string &key, std::string &error) {
    if (!liveEnabled) { error = "forced_key_requires_live_ooc_mcts"; return false; }
    std::optional<OocGameContextModel::Candidate> found;
    {
        // Building the model scores priors; the thread's policy state must look as if it never happened.
        const auto policy = captureOocPolicyThreadState();
        ImaginedScope scope;
        auto options = liveOptions;
        options.siblingCapture.reset();
        options.leafObserver = {};
        options.priorTracePath.clear();
        OocGameContextModel model(gc, path, liveSamplerFor(gc), std::move(options));
        if (!model.terminalValue(0) && !model.isLeafBoundary(0))
            for (const auto &a : model.legalActions(0))
                if (model.candidate(0, a.id).key == key) { found = model.candidate(0, a.id); break; }
        restoreOocPolicyThreadState(policy);
    }
    if (!found) { error = "forced_key_not_a_root_candidate"; return false; }
    return executeOocMctsRoot(gc, *found, error);
}
bool oocMctsPolicyStep(GameContext &gc, const PathHistory &path, std::uint64_t seed,
    std::uint64_t index, LiveOocMctsMetrics &metrics) {
    if (leafStabilityMode && (index != leafStabilityMode->roots.size()
            || index > leafStabilityMode->schedule.back().decisionIndex))
        failStability("scheduled_root_bypassed_mcts");
    if (leafReplayMode && index != 0)
        throw LeafReplayComplete{replayReport("NOT_REACHED", "decision0_bypassed_mcts")};
    const bool policyTarget = std::exchange(t_policyTargetArmed, false);
    ++metrics.decisions;
    if (!liveEnabled) {
        if (leafStabilityMode) failStability("mcts_disabled_during_stability_probe");
        if (leafReplayMode) throw LeafReplayComplete{replayReport("INVALID", "mcts_disabled_during_probe")};
        return false;
    }
    const auto wallStart = std::chrono::steady_clock::now();
    const double cpuStart = threadCpuSeconds();
    std::uint64_t samples = 0;
    OocContinuationMetrics continuation;
    OocProfileScope profile(OocProfileBucket::Mcts);
    if (sts::search::g_onGameActionExecute && gc.screenState != sts::ScreenState::MAP_SCREEN) {
        if (leafStabilityMode) failStability("semantic_observer_blocks_scheduled_root");
        if (leafReplayMode)
            throw LeafReplayComplete{replayReport("NOT_REACHED", "semantic_observer_blocks_decision0")};
        ++metrics.fallback; ++metrics.continuation.supportReasons["semantic_observer_active"]; return false;
    }
    collectForcedRewardGold(gc);
    // Policy targets record the state the search sees (after forced gold).
    nlohmann::json policyRoot, policyRow;
    std::optional<heart1::Choice> policyChoice;
    struct PolicyRootScope { ~PolicyRootScope() { t_policyTargetRoot = nullptr; } } policyRootScope;
    if (policyTarget) {
        heart1::Choice choice;
        std::string reason;
        const bool encoded = heart1::buildChoice(gc, choice, &reason) && choice.record.choiceCount() > 0;
        policyRow = {{"type", "decision"}, {"decisionIndex", index}, {"act", gc.act}, {"floor", gc.floorNum},
            {"screen", int(gc.screenState)}, {"searchSeed", oocMctsSearchSeed(seed, index)},
            {"heart1Record", encoded ? heart1::recordToJson(choice.record) : nlohmann::json(nullptr)}};
        if (encoded) {
            policyRow["heart1Tokens"] = choice.actions.size();
            policyChoice = std::move(choice);
        } else {
            policyRow["heart1Reason"] = reason.empty() ? "no_choice" : reason;
        }
        t_policyTargetRoot = &policyRoot;
    }
    std::optional<OocGameContextModel::Candidate> selected;
    nlohmann::json rootRow;
    if (!liveRootTrace.empty()) {
        // Taken before search and execution: the exact root state. Failures are
        // recorded, never thrown, so the observer cannot change the run.
        rootRow = {{"schema", "ooc-root-trace-v1"}, {"seed", seed}, {"decisionIndex", index},
            {"searchSeed", oocMctsSearchSeed(seed, index)}, {"act", gc.act}, {"floor", gc.floorNum},
            {"screen", int(gc.screenState)}, {"selector", int(gc.info.selectScreenType)}};
        try { rootRow["snapshot"] = screen_leaf::snapshotJson(gc, path); }
        catch (const std::exception &error) { rootRow["snapshot"] = nullptr; rootRow["snapshotError"] = error.what(); }
        nlohmann::json record;
        std::string reason;
        if (heart1::buildPublicLeafRecord(gc, record, &reason)) {
            rootRow["record"] = std::move(record);
            rootRow["wingBootsCounter"] = heart1::wingBootsCounter() ? 1 : 0;
        }
        else rootRow["recordError"] = reason.empty() ? "unencoded_screen" : reason;
    }
    nlohmann::json rootActions = nlohmann::json::array();
    const auto result = [&] {
        try {
            return selectOocMctsAction(gc, path, seed, index, liveSimulations, liveSamplerFor(gc),
                samples, &continuation, &selected, rootRow.is_null() ? nullptr : &rootActions,
                liveFullBudgetFraction > 0
                    && (liveMapOnlyA20(gc) || oocMctsFullBudgetRoot(seed, index, liveFullBudgetFraction)), true);
        } catch (const std::exception &error) {
            if (leafStabilityMode) failStability(error.what());
            if (leafReplayMode) throw LeafReplayComplete{replayReport("INVALID", error.what())};
            throw;
        }
    }();
    if (leafReplayMode)
        throw LeafReplayComplete{replayReport("NOT_REACHED", "decision0_returned_without_replay")};
    if (policyTarget) {
        if (!policyRoot.is_null() && policyChoice) {
            std::vector<GameAction> primitives;
            for (const auto &c : policyRoot["candidates"]) primitives.emplace_back(c["bits"].get<std::uint32_t>());
            const auto tokens = heart1::mapChoiceTokens(*policyChoice, gc.hasRelic(RelicId::SINGING_BOWL), primitives);
            for (std::size_t i = 0; i < tokens.size(); ++i) {
                policyRoot["candidates"][i]["heart1Tokens"] = tokens[i].tokens;
                policyRoot["candidates"][i]["heart1Map"] = tokens[i].kind;
            }
        }
        policyRow["searched"] = !policyRoot.is_null();
        policyRow["root"] = std::move(policyRoot);
        policyRow["selectedKey"] = selected ? selected->key : "";
        policyRow["selectedBits"] = selected ? nlohmann::json(selected->primitive.bits) : nlohmann::json(nullptr);
    }
    profile.stop();
    const double wallElapsed = std::chrono::duration<double>(std::chrono::steady_clock::now()-wallStart).count();
    const double cpuElapsed = threadCpuSeconds()-cpuStart;
    metrics.wallSeconds += wallElapsed;
    metrics.cpuSeconds += cpuElapsed;
    nlohmann::json decisionProfile;
    if (!runProfilePath().empty()) {
        using nlohmann::json;
        const auto actionsJson = [](const std::vector<sts::search::OocRootActionStats> &actions) {
            auto output = json::array();
            for (const auto &a : actions) {
                output.push_back({{"id", a.id}, {"prior", a.prior}, {"visits", a.visits}, {"q", a.q}});
                if (a.pruned) output.back()["pruned"] = true;
            }
            return output;
        };
        auto checkpoints = json::array();
        for (const auto &c : result.rootCheckpoints)
            checkpoints.push_back({{"simulations", c.simulations}, {"actions", actionsJson(c.actions)}});
        const auto &m = result.metrics;
        decisionProfile = {{"schema", 1}, {"kind", "ooc_decision"}, {"seed", std::to_string(seed)},
            {"decision", index}, {"act", gc.act}, {"floor", gc.floorNum},
            {"screen", int(gc.screenState)}, {"room", sts::roomStrings[int(gc.curRoom)]},
            {"wall_seconds", wallElapsed}, {"thread_cpu_seconds", cpuElapsed},
            {"configured_simulations", liveSimulations}, {"completed_simulations", m.simulations},
            {"attempts", m.simulationAttempts}, {"singleton_bypass", m.trivialRootBypasses},
            {"aborted", result.aborted}, {"abort_reason", result.abortReason},
            {"selected_action", result.selectedAction ? json(*result.selectedAction) : json(nullptr)},
            {"selected_key", selected ? selected->key : ""},
            {"selection_rule", liveConfig.selectByMeanQ ? "q_visits_id" : "visits_q_id"},
            {"actions", actionsJson(result.rootActions)}, {"checkpoints", checkpoints},
            {"expanded_action_histogram", runProfileHistogram(m.expandedActionHistogram)},
            {"expanded_nodes", m.expandedNodes0Actions + m.expandedNodes1Action
                + m.expandedNodes2Actions + m.expandedNodes3PlusActions},
            {"outcome_particles", m.outcomeParticles}, {"transition_samples", m.transitionSamples},
            {"ctm_samples", samples}, {"leaf_evaluations", m.leafEvaluations},
            {"max_depth", m.maxDepthReached}, {"depth_sum", m.depthSum},
            {"early_stop_lock", m.earlyStopLockedRoot}, {"early_stop_gap", m.earlyStopVisitGap20},
            {"early_stop_gap_ladder", m.earlyStopGapLadder}, {"early_stop_learned", m.earlyStopLearned},
            {"unsupported_simulations", m.unsupportedSimulations}, {"pruned_actions", m.prunedActions},
            {"cpu_budget_seconds", liveOptions.cpuBudgetSeconds}, {"early_stop_budget", m.earlyStopBudget}};
        if (livePriorShareFor(gc) > 0) decisionProfile["early_stop_prior_share"] = m.earlyStopPriorShare;
    }
    if (!liveCheckpointTrace.empty()) {
        ImaginedScope scope;
        auto shadowOptions = liveOptions;
        shadowOptions.priorTracePath.clear();
        OocGameContextModel shadow(gc, path, liveSamplerFor(gc), std::move(shadowOptions));
        if (!shadow.terminalValue(0) && !shadow.isLeafBoundary(0)) {
            auto config=liveConfig;
            config.seed=oocMctsSearchSeed(seed,index);
            config.observeRootLock=true;
            config.stopAt512VisitGap20=false;
            config.rootCheckpointSimulations={128,256,512,1024,2048};
            const auto observed=sts::search::OocMctsPlanner(config).search(shadow,0,liveSimulations);
            nlohmann::json checkpoints=nlohmann::json::array();
            for (const auto &checkpoint : observed.rootCheckpoints) {
                nlohmann::json actions=nlohmann::json::array();
                for (const auto &action : checkpoint.actions)
                    actions.push_back({{"id",action.id},{"key",shadow.candidate(0,action.id).key},{"prior",action.prior},
                        {"visits",action.visits},{"q",action.q}});
                checkpoints.push_back({{"simulations",checkpoint.simulations},{"actions",actions}});
            }
            const nlohmann::json row={
                {"schemaVersion",1},{"seed",seed},{"decisionIndex",index},
                {"floor",gc.floorNum},{"screen",int(gc.screenState)},
                {"requestedSimulations",liveSimulations},
                {"liveSimulations",result.metrics.simulations},
                {"liveAborted",result.aborted},{"liveAbortReason",result.abortReason},
                {"liveKey",selected ? selected->key : ""},
                {"liveAction",result.selectedAction ? nlohmann::json(*result.selectedAction) : nlohmann::json(nullptr)},
                {"liveGapStop20",result.metrics.earlyStopVisitGap20},
                {"liveSavedSimulations",result.metrics.savedSimulations},
                {"shadowSimulations",observed.metrics.simulations},
                {"shadowAttempts",observed.metrics.simulationAttempts},
                {"shadowAborted",observed.aborted},{"shadowAbortReason",observed.abortReason},
                {"finalAction",observed.selectedAction ? nlohmann::json(*observed.selectedAction) : nlohmann::json(nullptr)},
                {"checkpoints",checkpoints}};
            std::lock_guard<std::mutex> lock(liveTraceMutex);
            std::ofstream out(liveCheckpointTrace,std::ios::app);
            if (!out || !(out << row.dump() << '\n'))
                throw std::runtime_error("STS_OOC_MCTS_CHECKPOINT_TRACE write failed");
        }
    }
    metrics.combatSamples += samples;
    auto &c=metrics.continuation;
    c.imaginedCombats+=continuation.imaginedCombats; c.unsupportedCombats+=continuation.unsupportedCombats;
    c.pendingLeaves+=continuation.pendingLeaves; c.battleLeaves+=continuation.battleLeaves;
    c.mapLeaves+=continuation.mapLeaves; c.projectionSteps+=continuation.projectionSteps;
    c.continuationLimitAborts+=continuation.continuationLimitAborts;
    c.metadataBuilds+=continuation.metadataBuilds; c.priorBuilds+=continuation.priorBuilds;
    c.preparedCombats+=continuation.preparedCombats; c.combatEdgeSamples+=continuation.combatEdgeSamples;
    c.singletonPolicyLogitCalls+=continuation.singletonPolicyLogitCalls;
    c.singletonPolicyInferenceCalls+=continuation.singletonPolicyInferenceCalls;
    c.screenLeafEvaluations+=continuation.screenLeafEvaluations; c.screenLeafFallbacks+=continuation.screenLeafFallbacks;
    c.heart1PriorNodes+=continuation.heart1PriorNodes; c.heart1PriorFallbacks+=continuation.heart1PriorFallbacks;
    c.priorLeafSteps+=continuation.priorLeafSteps;
    c.heart1LeafSteps+=continuation.heart1LeafSteps; c.heart1LeafFallbacks+=continuation.heart1LeafFallbacks;
    c.studentLeafEvaluations+=continuation.studentLeafEvaluations; c.studentLeafFallbacks+=continuation.studentLeafFallbacks;
    c.heart1ValueLeafEvaluations+=continuation.heart1ValueLeafEvaluations;
    c.heart1ValueLeafFallbacks+=continuation.heart1ValueLeafFallbacks;
    for (auto &[reason,count] : continuation.heart1LeafReasons) c.heart1LeafReasons[reason]+=count;
    for (auto &[reason,count] : continuation.heart1PriorReasons) c.heart1PriorReasons[reason]+=count;
    for (auto &[reason,count] : continuation.continuationReasons) c.continuationReasons[reason]+=count;
    for (auto &[reason,count] : continuation.supportReasons) c.supportReasons[reason]+=count;
    auto &m = metrics.search;
    m.outcomeParticles+=result.metrics.outcomeParticles; m.decisionNodes+=result.metrics.decisionNodes;
    m.chanceNodes+=result.metrics.chanceNodes; m.particleRevisits+=result.metrics.particleRevisits;
    for (const auto &[actions, count] : result.metrics.expandedActionHistogram)
        m.expandedActionHistogram[actions] += count;
    m.expandedNodes0Actions+=result.metrics.expandedNodes0Actions;
    m.expandedNodes1Action+=result.metrics.expandedNodes1Action;
    m.expandedNodes2Actions+=result.metrics.expandedNodes2Actions;
    m.expandedNodes3PlusActions+=result.metrics.expandedNodes3PlusActions;
    m.deterministicRevisits+=result.metrics.deterministicRevisits; m.depthSum+=result.metrics.depthSum;
    m.trivialRootBypasses += result.metrics.trivialRootBypasses;
    m.earlyStopLockedRoot += result.metrics.earlyStopLockedRoot;
    m.earlyStopVisitGap20 += result.metrics.earlyStopVisitGap20;
    m.earlyStopGapLadder += result.metrics.earlyStopGapLadder;
    m.earlyStopLearned += result.metrics.earlyStopLearned;
    m.earlyStopPriorShare += result.metrics.earlyStopPriorShare;
    m.earlyStopBudget += result.metrics.earlyStopBudget;
    m.savedSimulations += result.metrics.savedSimulations;
    m.simulations += result.metrics.simulations;
    m.simulationAttempts += result.metrics.simulationAttempts;
    m.transitionSamples += result.metrics.transitionSamples;
    m.leafEvaluations += result.metrics.leafEvaluations;
    m.maxDepthReached = std::max(m.maxDepthReached, result.metrics.maxDepthReached);
    m.unsupportedSimulations += result.metrics.unsupportedSimulations;
    m.prunedActions += result.metrics.prunedActions;
    for (const auto &[reason, count] : result.metrics.prunedReasons) m.prunedReasons[reason] += count;
    if (result.aborted) {
        ++metrics.supportAborts; metrics.discardedSimulations+=result.metrics.simulations;
    }
    const auto rootScreen = gc.screenState;
    const auto rootSelector = gc.info.selectScreenType;
    const auto traceDecision = [&](bool executed, const std::string &reason) {
        if (policyTarget) {
            policyRow["executed"] = executed;
            policyRow["executionReason"] = reason;
            t_policyTargetRow = std::move(policyRow);
        }
        if (!decisionProfile.is_null()) {
            decisionProfile["executed"] = executed;
            decisionProfile["execution_reason"] = reason;
            writeRunProfile(decisionProfile);
        }
        if (!rootRow.is_null()) {
            std::uint64_t visits = 0;
            for (const auto &a : rootActions) visits += a.at("visits").get<std::uint64_t>();
            for (auto &a : rootActions)
                a["visitShare"] = visits ? double(a.at("visits").get<std::uint64_t>()) / double(visits) : 0.0;
            rootRow.update({{"aborted", result.aborted}, {"abortReason", result.abortReason},
                {"requestedSimulations", liveSimulations}, {"completedSimulations", result.metrics.simulations},
                {"singletonBypass", result.metrics.trivialRootBypasses > 0},
                {"selectedId", result.selectedAction ? nlohmann::json(*result.selectedAction) : nlohmann::json(nullptr)},
                {"selectedKey", selected ? selected->key : ""}, {"rootActions", std::move(rootActions)},
                {"executed", executed}, {"reason", reason}});
            std::lock_guard<std::mutex> lock(liveTraceMutex);
            std::ofstream out(liveRootTrace, std::ios::app);
            if (!out || !(out << rootRow.dump() << '\n'))
                throw std::runtime_error("STS_OOC_MCTS_ROOT_TRACE write failed");
        }
        if (liveTrace.empty()) return;
        std::lock_guard<std::mutex> lock(liveTraceMutex);
        std::ofstream out(liveTrace + ".actions.jsonl", std::ios::app);
        out << nlohmann::json{{"seed",seed},{"decisionIndex",index},
            {"screen",int(rootScreen)},{"selector",int(rootSelector)},
            {"selectedId",result.selectedAction ? nlohmann::json(*result.selectedAction) : nlohmann::json(nullptr)},
            {"selectedKey",selected ? selected->key : ""},
            {"semantic",selected && selected->semantic.has_value()},
            {"compound",selected && selected->compoundSelector != sts::CardSelectScreenType::INVALID},
            {"executed",executed},{"reason",reason}}.dump() << '\n';
        if (!out) throw std::runtime_error("OOC MCTS action trace write failed");
    };
    if (!result.selectedAction) {
        if (leafStabilityMode) failStability("scheduled_root_has_no_selected_action");
        ++metrics.fallback;
        traceDecision(false, result.aborted ? result.abortReason : "root_boundary");
        return false;
    }
    std::string error;
    if (!selected || !executeOocMctsRoot(gc, *selected, error)) {
        if (leafStabilityMode) failStability("scheduled_root_action_failed:" + error);
        ++metrics.fallback;
        ++metrics.continuation.supportReasons[error.empty() ? "missing_root_identity" : error];
        traceDecision(false,error);
        return false;
    }
    ++metrics.owned;
    traceDecision(true, "");
    return true;
}
bool executeOocMctsRoot(GameContext &gc, const OocGameContextModel::Candidate &selected, std::string &error) {
    if (selected.semantic) {
        const auto fresh = sts::search::enumerateOocSemanticActions(gc);
        if (!fresh.supported || !fresh.complete) { error = "semantic_root_incomplete"; return false; }
        const sts::search::OocSemanticAction *match = nullptr;
        for (const auto &action : fresh.actions) {
            if (sts::search::canonicalOocSemanticActionKey(action) != selected.key) continue;
            if (match) { error = "semantic_root_ambiguous"; return false; }
            match = &action;
        }
        if (!match) { error = "semantic_root_stale"; return false; }
        const auto execution = sts::search::executeOocSemanticAction(gc, *match);
        if (!execution.ok) { error = "semantic_live_execution:" + execution.error; return false; }
        return true;
    }
    if (gc.screenState != sts::ScreenState::MAP_SCREEN) { error = "map_root_stale"; return false; }
    const auto candidates = v4CandidateActions(gc);
    const auto action = std::find_if(candidates.begin(), candidates.end(),
        [&](auto a) { return a.bits == selected.primitive.bits; });
    if (action == candidates.end()) { error = "map_root_stale"; return false; }
    action->execute(gc);
    return true;
}

void writeLiveOocMctsTrace(std::uint64_t seed, const LiveOocMctsMetrics &m, int realCombats) {
    if (liveFallbackSampler) {
        std::map<std::string, std::uint64_t> reasons;
        for (const auto &sampler : {liveFallbackSampler, liveFallbackSamplerA20})
            if (const auto fallback = std::dynamic_pointer_cast<const SilverFallbackCombatTransitionSampler>(sampler))
                for (const auto &[reason, n] : fallback->takeReasons()) reasons[reason] += n;
        std::uint64_t total = 0;
        for (const auto &entry : reasons) total += entry.second;
        std::cerr << "[ooc-silver-fallback] " << nlohmann::json{{"seed", seed},
            {"silverSims", liveUnsupportedSilverSims}, {"act4SilverSims", liveAct4SilverSims},
            {"resolvedByReason", reasons},
            {"resolved", total}}.dump() << '\n';
    }
    EntropicBrewFallbackCombatTransitionSampler::Metrics brewMetrics;
    const auto hybridSampler=std::dynamic_pointer_cast<const EntropicBrewFallbackCombatTransitionSampler>(liveSampler);
    if (hybridSampler) brewMetrics=hybridSampler->takeMetrics();
    // With STS_OOC_MCTS_A20_CTM=1 a run uses one stack (its ascension decides); report the one that prepared.
    if (const auto a20=std::dynamic_pointer_cast<const EntropicBrewFallbackCombatTransitionSampler>(liveSamplerA20)) {
        const auto a20Metrics=a20->takeMetrics();
        if (a20Metrics.preparations) brewMetrics=a20Metrics;
    }
    if (oocProfileEnabled()) {
        static const char *names[] = {"mcts", "real_combat", "metadata", "policy_logits",
            "policy_prepare", "policy_predict", "successor", "combat_prepare", "combat_resolve",
            "evaluate_leaf", "leaf_value", "leaf_features", "leaf_predict", "v4_state_network", "v4_encode_deck",
            "v4_encode_rel", "v4_encode_pot", "v4_state_fusion", "v4_action_value",
            "prior_build", "singleton_prior"};
        nlohmann::json counters = nlohmann::json::object();
        for (std::size_t index = 0; index < oocProfileCounters.size(); ++index) {
            const auto &counter = oocProfileCounters[index];
            counters[names[index]] = {{"calls", counter.calls}, {"inclusiveCpuSec", counter.inclusive},
                {"exclusiveCpuSec", counter.exclusive}};
        }
        nlohmann::json hybrid={{"preparations",brewMetrics.preparations},
            {"fastPreparations",brewMetrics.fastPreparations},
            {"standardBrewFallbackPreparations",brewMetrics.fallbackPreparations},
            {"fastSamples",brewMetrics.fastSamples},{"fallbackSamples",brewMetrics.fallbackSamples},
            {"fallbackRate",brewMetrics.fallbackRate},
            {"uniqueBrewPredictorStates",brewMetrics.uniqueBrewPredictorStates},
            {"fastSupportFailures",brewMetrics.fastSupportFailures},
            {"fallbackSupportFailures",brewMetrics.fallbackSupportFailures},
            {"activeLizardEnabled",hybridSampler && hybridSampler->activeLizardEnabled()},
            {"lizardPreparations",brewMetrics.lizardPreparations},
            {"lizardSamples",brewMetrics.lizardSamples},
            {"lizardOrdinaryWins",brewMetrics.lizardOrdinaryWins},
            {"lizardConsumedWins",brewMetrics.lizardConsumedWins},
            {"lizardConsumedLosses",brewMetrics.lizardConsumedLosses},
            {"lizardBoundaryExclusions",brewMetrics.lizardBoundaryExclusions},
            {"lizardSupportFailures",brewMetrics.lizardSupportFailures}};
        std::cerr << "[ooc-cpu-profile] " << nlohmann::json{{"seed",seed},
            {"processCpuAtReportSec",oocProfileCpu(CLOCK_PROCESS_CPUTIME_ID)},
            {"mctsCpuSec",m.cpuSeconds},{"realCombats",realCombats},{"counters",counters},
            {"expandedNodesByActionCount",{
                {"0",m.search.expandedNodes0Actions},{"1",m.search.expandedNodes1Action},
                {"2",m.search.expandedNodes2Actions},{"3+",m.search.expandedNodes3PlusActions}}},
            {"singletonPolicyLogitCalls",m.continuation.singletonPolicyLogitCalls},
            {"singletonPolicyInferenceCalls",m.continuation.singletonPolicyInferenceCalls},
            {"combatTransitionHybrid",hybrid}}.dump() << '\n';
        oocProfileCounters = {};
    }
    if(hybridSampler)
        std::cerr << "[ooc-combat-transition] " << nlohmann::json{{"seed",seed},
            {"activeLizardEnabled",hybridSampler->activeLizardEnabled()},
            {"lizardPreparations",brewMetrics.lizardPreparations},
            {"lizardSamples",brewMetrics.lizardSamples},
            {"lizardOrdinaryWins",brewMetrics.lizardOrdinaryWins},
            {"lizardConsumedWins",brewMetrics.lizardConsumedWins},
            {"lizardConsumedLosses",brewMetrics.lizardConsumedLosses},
            {"lizardBoundaryExclusions",brewMetrics.lizardBoundaryExclusions},
            {"lizardSupportFailures",brewMetrics.lizardSupportFailures},
            {"fastSupportFailures",brewMetrics.fastSupportFailures},
            {"fallbackSupportFailures",brewMetrics.fallbackSupportFailures},
            {"standardBrewFallbackPreparations",brewMetrics.fallbackPreparations}}.dump() << '\n';
    if (liveTrace.empty()) return;
    std::lock_guard<std::mutex> lock(liveTraceMutex);
    const std::string header = "seed,oocDecisions,mctsOwned,mctsFallback,simulations,transitionSamples,combatSurrogateSamples,leafEvaluations,maxDepth,mctsWallSec,mctsCpuSec,realCombats,imaginedCombats,unsupportedCombats,mctsSupportAborts,discardedSimulations,simulationAttempts,pendingLeaves,battleLeaves,mapLeaves,projectionSteps,outcomeParticles,particleRevisits,deterministicRevisits,depthSum,continuationLimitAborts,trivialRootBypasses,earlyStopLockedRoot,earlyStopVisitGap20,savedSimulations,metadataBuilds,priorBuilds,preparedCombats,combatEdgeSamples,hybridPreparations,hybridFastPreparations,hybridFallbackPreparations,hybridFastSamples,hybridFallbackSamples,hybridFallbackRate,hybridUniqueBrewStates,hybridFastSupportFailures,hybridFallbackSupportFailures\n";
    std::ifstream existing(liveTrace);
    std::string firstLine;
    if (std::getline(existing,firstLine) && firstLine+'\n' != header)
        throw std::runtime_error("STS_OOC_MCTS_TRACE incompatible header; use a fresh trace path");
    std::ofstream out(liveTrace, std::ios::app);
    if (!out) throw std::runtime_error("STS_OOC_MCTS_TRACE cannot write output");
    if (out.tellp() == 0) out << header;
    out << std::setprecision(12) << seed << ',' << m.decisions << ',' << m.owned << ',' << m.fallback
        << ',' << m.search.simulations << ',' << m.search.transitionSamples << ',' << m.combatSamples
        << ',' << m.search.leafEvaluations << ',' << m.search.maxDepthReached
        << ',' << m.wallSeconds << ',' << m.cpuSeconds << ',' << realCombats
        << ',' << m.continuation.imaginedCombats << ',' << m.continuation.unsupportedCombats
        << ',' << m.supportAborts << ',' << m.discardedSimulations << ',' << m.search.simulationAttempts
        << ',' << m.continuation.pendingLeaves << ',' << m.continuation.battleLeaves
        << ',' << m.continuation.mapLeaves << ',' << m.continuation.projectionSteps
        << ',' << m.search.outcomeParticles << ',' << m.search.particleRevisits
        << ',' << m.search.deterministicRevisits << ',' << m.search.depthSum
        << ',' << m.continuation.continuationLimitAborts
        << ',' << m.search.trivialRootBypasses << ',' << m.search.earlyStopLockedRoot
        << ',' << m.search.earlyStopVisitGap20
        << ',' << m.search.savedSimulations << ',' << m.continuation.metadataBuilds
        << ',' << m.continuation.priorBuilds << ',' << m.continuation.preparedCombats
        << ',' << m.continuation.combatEdgeSamples << ',' << brewMetrics.preparations
        << ',' << brewMetrics.fastPreparations << ',' << brewMetrics.fallbackPreparations
        << ',' << brewMetrics.fastSamples << ',' << brewMetrics.fallbackSamples
        << ',' << brewMetrics.fallbackRate << ',' << brewMetrics.uniqueBrewPredictorStates
        << ',' << brewMetrics.fastSupportFailures << ',' << brewMetrics.fallbackSupportFailures << '\n';
    std::ofstream reasons(liveTrace+".support.jsonl",std::ios::app);
    reasons << nlohmann::json{{"seed",seed},{"reasons",m.continuation.supportReasons},
        {"unsupported_simulations",m.search.unsupportedSimulations},{"pruned_actions",m.search.prunedActions},
        {"pruned_reasons",m.search.prunedReasons},
        {"continuation_reasons",m.continuation.continuationReasons},
        {"continuation_limit_aborts",m.continuation.continuationLimitAborts},
        {"screen_leaf_evaluations",m.continuation.screenLeafEvaluations},
        {"screen_leaf_fallbacks",m.continuation.screenLeafFallbacks},
        {"heart1_prior_nodes",m.continuation.heart1PriorNodes},
        {"heart1_prior_fallbacks",m.continuation.heart1PriorFallbacks},
        {"heart1_prior_reasons",m.continuation.heart1PriorReasons},
        {"prior_leaf_steps",m.continuation.priorLeafSteps},
        {"cpu_budget_stops",m.search.earlyStopBudget},
        {"heart1_leaf_steps",m.continuation.heart1LeafSteps},
        {"heart1_leaf_fallbacks",m.continuation.heart1LeafFallbacks},
        {"heart1_leaf_reasons",m.continuation.heart1LeafReasons},
        {"student_leaf_evaluations",m.continuation.studentLeafEvaluations},
        {"student_leaf_fallbacks",m.continuation.studentLeafFallbacks},
        {"heart1_value_leaf_evaluations",m.continuation.heart1ValueLeafEvaluations},
        {"heart1_value_leaf_fallbacks",m.continuation.heart1ValueLeafFallbacks}}.dump() << '\n';
    reasons.flush();
    if (!reasons) throw std::runtime_error("OOC MCTS support trace write failed");
    out.flush();
    if (!out) throw std::runtime_error("STS_OOC_MCTS_TRACE write failed");
}

}
#endif
