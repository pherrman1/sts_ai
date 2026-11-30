#include "sim/search/NativeSilverBackend.h"
#include "sim/search/NativeSilverStopModel.h"
#include "sim/search/NativeSilverGumbelStopModel.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cctype>
#include <iostream>
#include <atomic>
#include <charconv>
#include <cstdlib>
#include <map>
#include <memory>
#include <fstream>
#include <mutex>
#include <cmath>
#include <cstring>
#include <sys/mman.h>
#include <chrono>
#include <ctime>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_set>

#include "combat/BattleContext.h"
#include "game/GameContext.h"
#include "sim/search/CombatKnowledge.h"
#include "sim/search/CombatTokNet.h"
#include "sim/search/CombatValueNet.h"
#include "sim/search/ScumSearchAgent2.h"
#include "sim/search/SearchRng.h"
#include "sim/search/SilverConversion.h"
#include "sim/search/SilverRolloutCardTable.h"
#include "sim/search/SilverSearcher.h"
#include "sim/search/SilverUselessAction.h"
#include "sim/search/SilverValueHead.h"
#include "sim/search/SilverWireJson.h"
#include "sim/search/SilverWireState.h"
#include "NativeSilverBackendDetail.h"

namespace sts::search {

    namespace {

        constexpr const char *kGumbelStopTraceHeader =
            "seed,combat,decision,floor,act,room,turn,k,max_backup,legal_actions,inherited_visits,budget,"
            "boundary,phases,candidates,spent,cpu_seconds,root_cpu_seconds,root_sims,"
            "leader,runner_up,final,leader_edge,runner_up_edge,final_edge,leader_is_final,"
            "leader_score,runner_up_score,score_gap,leader_q,runner_up_q,q_gap,q_valid,"
            "leader_visits,runner_up_visits,candidate_visits,leader_visit_share,leader_prior,runner_up_prior";
        // Written after the stop features.
        constexpr const char *kGumbelStopTraceTail = ",gstop_risk";

    }

    void setNativeSilverPriceTableBuilder(NativeSilverPriceTableBuilder builder) {
        g_priceTableBuilder = std::move(builder);
    }
    void installNativeSilverBackend() {
        g_publicTrace.clear();
        g_publicTarget.reset();
        const char *publicPath = std::getenv("STS_SILVER_PUBLIC_TRACE");
        const char *publicTarget = std::getenv("STS_SILVER_PUBLIC_TARGET");
        const bool hasPublicPath = publicPath && *publicPath;
        const bool hasPublicTarget = publicTarget && *publicTarget;
        if (hasPublicPath != hasPublicTarget)
            throw std::runtime_error("STS_SILVER_PUBLIC_TRACE and STS_SILVER_PUBLIC_TARGET must be set together");
        if (hasPublicTarget) {
            const std::string target(publicTarget);
            const auto split = target.find(':');
            if (split == std::string::npos || split == 0 || split + 1 == target.size()
                || target.find(':', split + 1) != std::string::npos
                || target.find_first_not_of("0123456789:") != std::string::npos)
                throw std::runtime_error("STS_SILVER_PUBLIC_TARGET must be SEED:FLOOR");
            std::uint64_t seed = 0;
            int floor = 0;
            const auto parsedSeed = std::from_chars(target.data(), target.data() + split, seed);
            const auto parsedFloor = std::from_chars(target.data() + split + 1, target.data() + target.size(), floor);
            if (parsedSeed.ec != std::errc{} || parsedFloor.ec != std::errc{} || floor <= 0)
                throw std::runtime_error("STS_SILVER_PUBLIC_TARGET has an invalid seed or floor");
            g_publicTarget = std::make_pair(seed, floor);
            g_publicTrace = publicPath;
            std::ofstream out(g_publicTrace, std::ios::app);
            if (!out) throw std::runtime_error("cannot open STS_SILVER_PUBLIC_TRACE");
        }
        g_uselessTrace.clear();
        if (const char *path = std::getenv("STS_SILVER_USELESS_TRACE"); path && *path) {
            g_uselessTrace = path;
            std::ofstream out(g_uselessTrace, std::ios::app);
            if (!out) throw std::runtime_error("cannot open STS_SILVER_USELESS_TRACE");
        }
        // Installation happens before worker threads start. An empty/unset path
        // leaves diagnostics completely disabled; use a fresh path for each run.
        if (g_treeProfile.is_open()) g_treeProfile.close();
        if (const char *path = std::getenv("STS_SILVER_TREE_PROFILE"); path && *path) {
            g_treeProfile.clear();
            g_treeProfile.open(path, std::ios::app);
            if (!g_treeProfile) throw std::runtime_error("cannot open STS_SILVER_TREE_PROFILE");
        }
        g_treeProfileRealOnly = false;
        if (const char *raw = std::getenv("STS_SILVER_TREE_PROFILE_SCOPE"); raw && *raw) {
            const std::string scope(raw);
            if (scope != "all" && scope != "real")
                throw std::runtime_error("STS_SILVER_TREE_PROFILE_SCOPE must be all or real");
            g_treeProfileRealOnly = scope == "real";
        }
        g_options = Options{};
        g_options.installed = true;
        if (const char *raw = std::getenv("STS_SILVER_LOOP_GUARD"); raw && *raw) {
            char *end = nullptr;
            const long cap = std::strtol(raw, &end, 10);
            if (end == raw || *end != '\0' || cap < 0 || cap > 1000)
                throw std::runtime_error("STS_SILVER_LOOP_GUARD must be an integer in [0, 1000] (0 = off)");
            g_options.loopGuardCap = static_cast<int>(cap);
        }
        if (const char *raw = std::getenv("STS_SILVER_ADAPTIVE")) {
            g_options.adaptive = std::atoi(raw) != 0;
        }
        if (const char *raw = std::getenv("STS_SILVER_ADAPTIVE_TOP_GAP")) {
            g_options.topGap = std::atof(raw);
        }
        if (const char *raw = std::getenv("STS_SILVER_EXACT_ROOT_BUDGETS")) {
            g_options.exactRootBudgets = std::atoi(raw) != 0;
        }
        if (const char *raw = std::getenv("STS_SILVER_SEARCH_SINGLETON_ROOTS")) {
            g_options.searchSingletonRoots = std::atoi(raw) != 0;
        }
        if (const char *raw = std::getenv("STS_SILVER_ESCAPE_PENALTY"); raw && *raw) {
            // "<normal>,<elite>" in Silver score units (HP-equivalent).
            char *end = nullptr;
            g_options.escapePenalty = std::strtod(raw, &end);
            if (end == raw || *end != ',') throw std::runtime_error("STS_SILVER_ESCAPE_PENALTY must be <normal>,<elite>");
            const char *elite = end + 1;
            g_options.eliteEscapePenalty = std::strtod(elite, &end);
            if (end == elite || *end != '\0' || g_options.escapePenalty < 0 || g_options.eliteEscapePenalty < 0)
                throw std::runtime_error("STS_SILVER_ESCAPE_PENALTY must be <normal>,<elite>");
        }
        for (const auto &[name, target] : {std::pair<const char *, double *>{"STS_SILVER_GOLD_WEIGHT", &g_options.goldWeight},
                                            {"STS_SILVER_MAXHP_WEIGHT", &g_options.maxHpWeight},
                                            {"STS_SILVER_VICTORY_TURN_PENALTY", &g_options.victoryTurnPenalty}}) {
            if (const char *raw = std::getenv(name); raw && *raw) {
                char *end = nullptr;
                *target = std::strtod(raw, &end);
                if (end == raw || *end != '\0' || !std::isfinite(*target) || *target < 0 || *target > 100)
                    throw std::runtime_error(std::string(name) + " must be a number in [0, 100]");
            }
        }
        {
            const char *raw = std::getenv("STS_SILVER_PRICE_TABLE_LEAF");
            g_options.priceTableLeaf = raw && std::string(raw) != "0" ? raw : "";
        }
        if (const char *raw = std::getenv("STS_SILVER_INCENSE_HEART_PHASE"); raw && *raw) {
            // "1" = the default price; any other value is the HP per pp of Heart kill (0 = off).
            char *end = nullptr;
            const double v = std::strtod(raw, &end);
            if (end == raw || *end != '\0' || !std::isfinite(v) || v < 0 || v > 10)
                throw std::runtime_error("STS_SILVER_INCENSE_HEART_PHASE must be a number in [0, 10] (1 = default price)");
            g_options.incenseHeartPhaseScale = std::string(raw) == "1" ? kDefaultIncenseHeartPhaseScale : v;
            if (g_options.incenseHeartPhaseScale > 0)
                std::cerr << "[silver] research leaf: incense heart phase scale=" << g_options.incenseHeartPhaseScale
                          << " HP/pp\n";
        }
        if (const char *raw = std::getenv("STS_SILVER_LOSS_CEILING")) {
            const std::string value(raw);
            if (value != "0" && value != "1") throw std::runtime_error("STS_SILVER_LOSS_CEILING must be 0 or 1");
            g_options.lossCeiling = value == "1";
            if (g_options.lossCeiling) std::cerr << "[silver] research leaf: loss ceiling on\n";
        }
        if (const int m = SilverSearcher::envMaxBackupMinVisits(); m > 0)
            std::cerr << "[silver] research search: max backup min visits=" << m << "\n";
        {
            const auto intEnv = [](const char *name, int lo, int hi) {
                const char *raw = std::getenv(name);
                if (!raw || !*raw || std::string(raw) == "0") return 0;
                char *end = nullptr;
                const long v = std::strtol(raw, &end, 10);
                if (end == raw || *end != '\0' || v < lo || v > hi)
                    throw std::runtime_error(std::string(name) + " must be 0 or an integer in [" + std::to_string(lo)
                        + ", " + std::to_string(hi) + "]");
                return static_cast<int>(v);
            };
            g_options.gumbelRootK = intEnv("STS_SILVER_GUMBEL_ROOT", 2, 64);
            g_options.gumbelRootMaxBackup = intEnv("STS_SILVER_GUMBEL_ROOT_MAX_BACKUP", 1, 1000000);
            if (g_options.gumbelRootMaxBackup > 0 && g_options.gumbelRootK == 0)
                throw std::runtime_error("STS_SILVER_GUMBEL_ROOT_MAX_BACKUP requires STS_SILVER_GUMBEL_ROOT");
            if (g_options.gumbelRootK > 0 && g_options.adaptive)
                throw std::runtime_error("STS_SILVER_GUMBEL_ROOT requires STS_SILVER_ADAPTIVE=0 (flat budget)");
            std::string gumbelRoomsText = "all acts";
            if (const char *raw = std::getenv("STS_SILVER_GUMBEL_ROOT_SIMS"); raw && *raw && std::string(raw) != "0") {
                if (g_options.gumbelRootK == 0)
                    throw std::runtime_error("STS_SILVER_GUMBEL_ROOT_SIMS requires STS_SILVER_GUMBEL_ROOT");
                char *end = nullptr;
                const long long v = std::strtoll(raw, &end, 10);
                if (end == raw || *end != '\0' || v < 1 || v > 10000000)
                    throw std::runtime_error("STS_SILVER_GUMBEL_ROOT_SIMS must be 0 or an integer in [1, 10000000]");
                g_options.gumbelRootSims = v;
                gumbelRoomsText += ", sims " + std::to_string(v);
            }
            if (const char *raw = std::getenv("STS_SILVER_GUMBEL_ROOT_SIMS_HALLWAY");
                    raw && *raw && std::string(raw) != "0") {
                if (g_options.gumbelRootK == 0)
                    throw std::runtime_error("STS_SILVER_GUMBEL_ROOT_SIMS_HALLWAY requires STS_SILVER_GUMBEL_ROOT");
                char *end = nullptr;
                const long long v = std::strtoll(raw, &end, 10);
                if (end == raw || *end != '\0' || v < 1 || v > 10000000)
                    throw std::runtime_error(
                        "STS_SILVER_GUMBEL_ROOT_SIMS_HALLWAY must be 0 or an integer in [1, 10000000]");
                g_options.gumbelRootSimsHallway = v;
                gumbelRoomsText += ", hallway sims " + std::to_string(v);
            }
            if (const char *raw = std::getenv("STS_SILVER_PLAN_COMMIT"); raw && *raw && std::string(raw) != "0") {
                if (g_options.gumbelRootK == 0)
                    throw std::runtime_error("STS_SILVER_PLAN_COMMIT requires STS_SILVER_GUMBEL_ROOT");
                double share = 0;
                if (std::string(raw) != "hard") {
                    char *end = nullptr;
                    share = std::strtod(raw, &end);
                    if (end == raw || *end != '\0' || !std::isfinite(share) || share <= 0 || share > 1)
                        throw std::runtime_error("STS_SILVER_PLAN_COMMIT must be 0, hard or a share in (0, 1]");
                }
                g_options.planCommit = true;
                g_options.planCommitMinShare = share;
                std::cerr << "[silver] research search: plan commit " << (share > 0 ? "min share " : "hard")
                          << (share > 0 ? std::string(raw) : std::string()) << "\n";
                std::atexit([] {
                    std::cerr << "[silver] plan commit: eligible=" << g_planCommitEligible.load()
                              << " commits=" << g_planCommits.load() << " unspent_sims=" << g_planCommitUnspent.load()
                              << "\n";
                });
            }
            if (g_options.gumbelRootK > 0)
                std::cerr << "[silver] research search: whole-run Gumbel root k=" << g_options.gumbelRootK
                          << " max backup=" << g_options.gumbelRootMaxBackup << " (" << gumbelRoomsText << ")\n";
            g_options.gumbelLearnedStop = false;
            g_options.gumbelLearnedStopThreshold = 0;
            if (const char *raw = std::getenv("STS_SILVER_GUMBEL_LEARNED_STOP"); raw && *raw && std::string(raw) != "0") {
                const std::string v(raw);
                double t = 0;
                if (v == "1") {
                    t = nativeSilverGumbelStopModelDefaultThreshold();
                } else {
                    char *end = nullptr;
                    t = std::strtod(raw, &end);
                    if (end == raw || *end != '\0' || !(t > 0 && t < 1))
                        throw std::runtime_error("STS_SILVER_GUMBEL_LEARNED_STOP must be 0, 1 or a threshold in (0, 1)");
                }
                g_options.gumbelLearnedStop = true;
                g_options.gumbelLearnedStopThreshold = t;
            }
            if (g_options.gumbelRootK > 0 && g_options.gumbelLearnedStop) {
                std::cerr << "[silver] research search: whole-run Gumbel learned stop model="
                          << nativeSilverGumbelStopModelId() << " threshold=" << g_options.gumbelLearnedStopThreshold
                          << "\n";
                std::atexit([] {
                    std::cerr << "[silver] whole-run Gumbel learned stops=" << g_wholeRunGumbelStops.load()
                              << " unspent_sims=" << g_wholeRunGumbelStopSims.load() << "\n";
                });
            }
            if (g_options.gumbelRootK > 0)
                std::atexit([] {
                    std::cerr << "[silver] whole-run Gumbel roots=" << g_wholeRunGumbelRoots.load()
                              << " sims=" << g_wholeRunGumbelSims.load() << " (all decisions " << g_decisions.load()
                              << ", sims " << g_simulations.load() << ")\n";
                    std::cerr << "[silver] whole-run tree reuse: reroots=" << g_reroots.load()
                              << " inherited=" << g_inheritedVisits.load() << " fresh=" << g_freshRoots.load()
                              << " cap_resets=" << g_capResets.load() << " cap_lost=" << g_capLostVisits.load()
                              << " reuse_cap=" << g_options.reuseCap << "\n";
                });
        }
        if (g_options.goldWeight != SilverEvalWeights{}.goldWeight || g_options.maxHpWeight != SilverEvalWeights{}.maxHpWeight
                || g_options.victoryTurnPenalty != SilverEvalWeights{}.victoryTurnPenalty)
            std::cerr << "[silver] research leaf: gold=" << g_options.goldWeight << " maxhp=" << g_options.maxHpWeight
                      << " victoryTurnPenalty=" << g_options.victoryTurnPenalty << "\n";
        if (const char *raw = std::getenv("STS_SILVER_LEARNED_STOP")) {
            g_options.learnedStop = std::atoi(raw) != 0;
        }
        g_options.learnedStopThreshold = nativeSilverStopModelDefaultThreshold();
        if (const char *raw = std::getenv("STS_SILVER_LEARNED_STOP_THRESHOLD"); raw && *raw) {
            g_options.learnedStopThreshold = std::atof(raw);
        }
        if (const char *raw = std::getenv("STS_SILVER_LEARNED_STOP_BOSS_FALLBACK")) {
            g_options.learnedStopBossFallback = std::atoi(raw) != 0;
            if (g_options.learnedStopBossFallback && !g_options.learnedStop)
                throw std::runtime_error("STS_SILVER_LEARNED_STOP_BOSS_FALLBACK requires STS_SILVER_LEARNED_STOP=1");
        }
        if (const char *raw = std::getenv("STS_SILVER_LEARNED_STOP_BOSS_MAX"); raw && *raw) {
            g_options.learnedStopBossMax = std::atoll(raw);
            const auto base = kNativeSilverStopCheckpoints.back();
            if (g_options.learnedStopBossMax != 0 && g_options.learnedStopBossMax <= base)
                throw std::runtime_error("STS_SILVER_LEARNED_STOP_BOSS_MAX must be 0 or above 10000");
            if (g_options.learnedStopBossMax != 0 && !g_options.learnedStop)
                throw std::runtime_error("STS_SILVER_LEARNED_STOP_BOSS_MAX requires STS_SILVER_LEARNED_STOP=1");
            if (g_options.learnedStopBossMax != 0 && g_options.learnedStopBossFallback)
                throw std::runtime_error("STS_SILVER_LEARNED_STOP_BOSS_MAX and _BOSS_FALLBACK are exclusive");
        }
        if (const char *path = std::getenv("STS_SILVER_ROOT_PRIOR"); path && *path) {
            const char *weight = std::getenv("STS_SILVER_ROOT_PRIOR_WEIGHT");
            if (!weight || !*weight) throw std::runtime_error("STS_SILVER_ROOT_PRIOR requires STS_SILVER_ROOT_PRIOR_WEIGHT");
            char *end = nullptr;
            g_options.rootPriorWeight = std::strtod(weight, &end);
            if (end == weight || *end != '\0' || !(g_options.rootPriorWeight > 0))
                throw std::runtime_error("STS_SILVER_ROOT_PRIOR_WEIGHT must be a positive number");
            g_rootPriorNet = CombatValueNet{};
            if (!g_rootPriorNet.load(path) || !g_rootPriorNet.isPolicy
                    || (g_rootPriorNet.trees.empty() && !g_rootPriorNet.isPolicyMlp))
                throw std::runtime_error(std::string("STS_SILVER_ROOT_PRIOR: cannot load a policy model from ") + path);
            g_options.rootPriorPath = path;
        }
        // STS_SILVER_PLAYOUT_POLICY=<combat_policy_mlp> (research, #1053, default off): prior playouts use this model;
        // root prior, tree prior and rollout root table keep STS_SILVER_ROOT_PRIOR's / STS_SILVER_ROLLOUT_ROOT_TABLE's.
        if (const char *path = std::getenv("STS_SILVER_PLAYOUT_POLICY"); path && *path && std::string(path) != "0") {
            if (g_options.rootPriorPath.empty())
                throw std::runtime_error("STS_SILVER_PLAYOUT_POLICY requires STS_SILVER_ROOT_PRIOR");
            g_playoutPolicyNet = CombatValueNet{};
            if (!g_playoutPolicyNet.load(path) || !g_playoutPolicyNet.isPolicyMlp)
                throw std::runtime_error(std::string("STS_SILVER_PLAYOUT_POLICY: cannot load a combat_policy_mlp from ") + path);
            g_options.playoutPolicyPath = path;
            std::cerr << "[silver] playout policy model (research): " << path << "\n";
        }
        // STS_SILVER_ROOT_PRIOR_SCOPE=override keeps the prior off unless a thread
        // override turns it on (live combats stay plain; research only).
        if (const char *scope = std::getenv("STS_SILVER_ROOT_PRIOR_SCOPE"); scope && *scope) {
            if (std::string(scope) == "override") g_options.rootPriorOverrideOnly = true;
            else if (std::string(scope) != "all")
                throw std::runtime_error("STS_SILVER_ROOT_PRIOR_SCOPE must be all or override");
            if (g_options.rootPriorPath.empty())
                throw std::runtime_error("STS_SILVER_ROOT_PRIOR_SCOPE requires STS_SILVER_ROOT_PRIOR");
        }
        // Combat plan stage 3 (research, default off). STS_SILVER_COMBATNET_PRIOR_MODEL=<.ctn> loads the native
        // combat net (tools/combat_net/export_native.py). STS_SILVER_COMBATNET_PRIOR=1 makes softmax(logits / T)
        // the root prior of every search that has the STS_SILVER_ROOT_PRIOR root prior on, at its weight; the tree
        // prior, the rollout card table and prior playouts keep their g7f_E model. Research arms set it per thread
        // (g_nativeSilverCombatNetPriorOverride). STS_SILVER_COMBATNET_PRIOR_TEMP=T (default 1) is the temperature.
        if (const char *path = std::getenv("STS_SILVER_COMBATNET_PRIOR_MODEL"); path && *path) {
            std::string err;
            if (!g_combatNetPrior.load(path, &err))
                throw std::runtime_error("STS_SILVER_COMBATNET_PRIOR_MODEL: " + err);
            g_options.combatNetPriorPath = path;
            std::cerr << "[silver] combat net prior model " << path << " d=" << g_combatNetPrior.dim()
                      << " layers=" << g_combatNetPrior.layerCount() << "\n";
        }
        if (const char *raw = std::getenv("STS_SILVER_COMBATNET_PRIOR"); raw && *raw) {
            const std::string value = raw;
            if (value != "0" && value != "1") throw std::runtime_error("STS_SILVER_COMBATNET_PRIOR must be 0 or 1");
            g_options.combatNetPrior = value == "1";
            if (g_options.combatNetPrior && g_options.combatNetPriorPath.empty())
                throw std::runtime_error("STS_SILVER_COMBATNET_PRIOR requires STS_SILVER_COMBATNET_PRIOR_MODEL");
            if (g_options.combatNetPrior && g_options.rootPriorPath.empty())
                throw std::runtime_error("STS_SILVER_COMBATNET_PRIOR requires STS_SILVER_ROOT_PRIOR");
        }
        if (const char *raw = std::getenv("STS_SILVER_COMBATNET_PRIOR_TEMP"); raw && *raw) {
            char *end = nullptr;
            g_options.combatNetPriorTemp = std::strtod(raw, &end);
            if (end == raw || *end != '\0' || !(g_options.combatNetPriorTemp > 0)
                    || !std::isfinite(g_options.combatNetPriorTemp))
                throw std::runtime_error("STS_SILVER_COMBATNET_PRIOR_TEMP must be a positive number");
            if (g_options.combatNetPriorPath.empty())
                throw std::runtime_error("STS_SILVER_COMBATNET_PRIOR_TEMP requires STS_SILVER_COMBATNET_PRIOR_MODEL");
        }
        // Gumbel distillation T2 (research, default off).
        const auto nonNegativeInt = [](const char *name) -> int {
            const char *raw = std::getenv(name);
            if (!raw || !*raw) return 0;
            char *end = nullptr;
            const long value = std::strtol(raw, &end, 10);
            if (!std::isdigit(static_cast<unsigned char>(raw[0])) || *end != '\0' || value > (1L << 30))
                throw std::runtime_error(std::string(name) + " must be a non-negative integer");
            return static_cast<int>(value);
        };
        g_options.combatNetPriorMinActions = nonNegativeInt("STS_SILVER_COMBATNET_PRIOR_MIN_ACTIONS");
        if (g_options.combatNetPriorMinActions > 0 && !g_options.combatNetPrior)
            throw std::runtime_error("STS_SILVER_COMBATNET_PRIOR_MIN_ACTIONS requires STS_SILVER_COMBATNET_PRIOR=1");
        // Value-net-as-leaf V2 (research, default off).
        g_options.leafQNetScope = 0;
        g_options.leafQNetPath.clear();
        if (const char *raw = std::getenv("STS_SILVER_LEAF_QNET"); raw && *raw && std::string(raw) != "0") {
            const std::string v = raw;
            if (v != "boss" && v != "all") throw std::runtime_error("STS_SILVER_LEAF_QNET must be 0, boss or all");
            g_options.leafQNetScope = v == "boss" ? 1 : 2;
            const char *path = std::getenv("STS_SILVER_LEAF_QNET_MODEL");
            if (!path || !*path) throw std::runtime_error("STS_SILVER_LEAF_QNET requires STS_SILVER_LEAF_QNET_MODEL");
        }
        g_leafQShadowOut.reset();
        g_leafQCalibrate = 0;
        g_leafQInitVisits = 0;
        g_leafQInitWeight = 0;
        if (const char *raw = std::getenv("STS_SILVER_LEAF_QNET_QINIT"); raw && *raw && std::string(raw) != "0") {
            const std::string v = raw;
            const auto colon = v.find(':');
            if (colon == std::string::npos) throw std::runtime_error("STS_SILVER_LEAF_QNET_QINIT must be K:M");
            g_leafQInitVisits = std::stoi(v.substr(0, colon));
            g_leafQInitWeight = std::stod(v.substr(colon + 1));
            if (g_leafQInitVisits < 1 || g_leafQInitWeight <= 0)
                throw std::runtime_error("STS_SILVER_LEAF_QNET_QINIT needs K >= 1 and M > 0");
            std::cerr << "[silver] value-net Q-init: nodes from " << g_leafQInitVisits << " visits, weight "
                      << g_leafQInitWeight << " virtual visits; leaves keep playouts\n";
        }
        if (const char *raw = std::getenv("STS_SILVER_LEAF_QNET_CALIBRATE"); raw && *raw) {
            g_leafQCalibrate = std::stoi(raw);
            if (g_leafQCalibrate < 0) throw std::runtime_error("STS_SILVER_LEAF_QNET_CALIBRATE must be >= 0");
            if (g_leafQCalibrate > 0)
                std::cerr << "[silver] value-net leaf calibration: first " << g_leafQCalibrate
                          << " net leaves of each search played out, then net + their mean offset\n";
        }
        if (const char *raw = std::getenv("STS_SILVER_LEAF_QNET_SHADOW"); raw && *raw) {
            std::string spec = raw;
            g_leafQShadowEvery = 16;
            if (const auto colon = spec.rfind(':'); colon != std::string::npos) {
                g_leafQShadowEvery = std::stoull(spec.substr(colon + 1));
                spec = spec.substr(0, colon);
                if (g_leafQShadowEvery == 0) throw std::runtime_error("STS_SILVER_LEAF_QNET_SHADOW: N must be >= 1");
            }
            g_leafQShadowOut = std::make_unique<std::ofstream>(spec, std::ios::app);
            if (!*g_leafQShadowOut) throw std::runtime_error("STS_SILVER_LEAF_QNET_SHADOW: cannot open " + spec);
            std::cerr << "[silver] value-net leaf SHADOW: playouts kept, 1 in " << g_leafQShadowEvery
                      << " nodes logged to " << spec << "\n";
        }
        if (const char *path = std::getenv("STS_SILVER_LEAF_QNET_MODEL"); path && *path) {
            // Loaded whenever set, so a research arm (g_nativeSilverLeafQNetOverride) can switch the leaf on.
            g_options.leafQNetPath = path;
            std::string err;
            if (!g_leafQNet.load(path, &err)) throw std::runtime_error("STS_SILVER_LEAF_QNET_MODEL: " + err);
            if (!g_leafQNet.qTrained())
                throw std::runtime_error(std::string("STS_SILVER_LEAF_QNET_MODEL has no Q head: ") + path);
            std::cerr << "[silver] value-net leaf model (scope " << g_options.leafQNetScope << "): Q head of " << path
                      << " (d=" << g_leafQNet.dim() << " layers=" << g_leafQNet.layerCount() << ")\n";
            static bool registered = false;
            if (!registered) {
                registered = true;
                std::atexit([] {
                    std::cerr << "[silver] value-net leaf: values=" << g_leafQValues.load()
                              << " forwards=" << g_leafQForwards.load() << "\n";
                });
            }
        }
        g_combatNetBoss.clear();
        g_options.combatNetBossModels.clear();
        if (const char *raw = std::getenv("STS_SILVER_COMBATNET_BOSS_MODELS"); raw && *raw) {
            if (g_options.combatNetPriorPath.empty())
                throw std::runtime_error("STS_SILVER_COMBATNET_BOSS_MODELS requires STS_SILVER_COMBATNET_PRIOR_MODEL");
            g_options.combatNetBossModels = raw;
            std::stringstream list(raw);
            std::string item;
            while (std::getline(list, item, ',')) {
                const auto eq = item.find('=');
                if (eq == std::string::npos || eq == 0 || eq + 1 == item.size())
                    throw std::runtime_error("STS_SILVER_COMBATNET_BOSS_MODELS: expected ENCOUNTER=path, got '" + item + "'");
                const std::string name = item.substr(0, eq), path = item.substr(eq + 1);
                int code = -1;
                for (int i = 0; i < static_cast<int>(std::size(monsterEncounterEnumNames)); ++i)
                    if (name == monsterEncounterEnumNames[i]) code = i;
                if (code <= 0) throw std::runtime_error("STS_SILVER_COMBATNET_BOSS_MODELS: unknown encounter " + name);
                if (g_combatNetBoss.count(code))
                    throw std::runtime_error("STS_SILVER_COMBATNET_BOSS_MODELS: encounter listed twice: " + name);
                auto net = std::make_unique<CombatTokNet>();
                std::string err;
                if (!net->load(path, &err)) throw std::runtime_error("STS_SILVER_COMBATNET_BOSS_MODELS: " + err);
                std::cerr << "[silver] combat net model for " << name << ": " << path << "\n";
                g_combatNetBoss[code] = std::move(net);
            }
        }
        if (g_options.combatNetPriorMinActions > 0 || !g_combatNetBoss.empty())
        {
            std::cerr << "[silver] combat net T2: root prior from " << g_options.combatNetPriorMinActions
                      << " actions, " << g_combatNetBoss.size() << " encounter models\n";
            static bool registered = false;
            if (!registered) {
                registered = true;
                std::atexit([] {
                    std::cerr << "[silver] combat net T2 forwards: root=" << g_ctnRootForwards.load() << "\n";
                });
            }
        }
        // ADR-0046: the per-root rollout card table is on by default with the bundled gen-7f E
        // prior (ADR-TBD); STS_SILVER_ROLLOUT_ROOT_TABLE=0 restores the fixed ADR-0040 table, a path
        // selects another combat_policy_mlp model. The model loads at the first search
        // (rolloutRootTableNet), so commands without Silver need not find it.
        {
            const char *raw = std::getenv("STS_SILVER_ROLLOUT_ROOT_TABLE");
            const std::string path = raw && *raw ? raw : kDefaultRolloutRootTableModel;
            g_options.rolloutRootTablePath = path == "0" ? "" : path;
        }
        if (const char *raw = std::getenv("STS_SILVER_PRIOR_PICK_CACHE"); raw && *raw) {
            const std::string value = raw;
            int log2 = -1;
            const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), log2);
            if (ec != std::errc{} || end != value.data() + value.size() || (log2 != 0 && (log2 < 4 || log2 > 24)))
                // 16 bytes per slot per thread: 2^24 = 256 MB per search thread is the cap (review N2).
                throw std::runtime_error("STS_SILVER_PRIOR_PICK_CACHE must be 0 (off) or a log2 size in 4..24");
            g_options.priorPickCacheLog2 = log2;
        }
        if (const char *raw = std::getenv("STS_SILVER_PRIOR_PLAYOUT_BOSS_ELITE"); raw && *raw) {
            const std::string value = raw;
            if (value != "0" && value != "1")
                throw std::runtime_error("STS_SILVER_PRIOR_PLAYOUT_BOSS_ELITE must be 0 or 1");
            g_options.priorPlayoutBossElite = value == "1";
        }
        if (const char *raw = std::getenv("STS_SILVER_ACT4_STRONG"); raw && *raw) {
            const std::string value = raw;
            if (value != "0" && value != "1") throw std::runtime_error("STS_SILVER_ACT4_STRONG must be 0 or 1");
            g_options.act4Strong = value == "1";
        }
        if (const char *raw = std::getenv("STS_SILVER_ACT4_HEART_BUDGET"); raw && *raw) {
            char *end = nullptr;
            const long long value = std::strtoll(raw, &end, 10);
            if (!std::isdigit(static_cast<unsigned char>(raw[0])) || *end != '\0' || value < 1000 || value > 10000000)
                throw std::runtime_error("STS_SILVER_ACT4_HEART_BUDGET must be an integer in [1000, 10000000]");
            g_options.act4HeartBudget = value;
            std::cerr << "[silver] research act4 heart budget " << g_options.act4HeartBudget << "\n";
        }
        if (const char *raw = std::getenv("STS_SILVER_NODE_REUSE_CAP"); raw && *raw) {
            char *end = nullptr;
            const long long value = std::strtoll(raw, &end, 10);
            if (!std::isdigit(static_cast<unsigned char>(raw[0])) || *end != '\0' || value < 1024 || value > (1LL << 24))
                throw std::runtime_error("STS_SILVER_NODE_REUSE_CAP must be an integer in [1024, 16777216]");
            g_options.reuseCap = static_cast<std::size_t>(value);
            std::cerr << "[silver] research node reuse cap " << g_options.reuseCap << "\n";
        }
        if (const char *raw = std::getenv("STS_SILVER_PRIOR_PLAYOUT_ELITE"); raw && *raw) {
            const std::string value = raw;
            if (value != "0" && value != "1")
                throw std::runtime_error("STS_SILVER_PRIOR_PLAYOUT_ELITE must be 0 or 1");
            g_options.priorPlayoutElite = value == "1";
        }
        if (const char *raw = std::getenv("STS_SILVER_PRIOR_PLAYOUT_ACTS"); raw && *raw) {
            const std::string value(raw);
            unsigned mask = 0;
            std::size_t pos = 0;
            while (pos <= value.size()) {
                const std::size_t comma = std::min(value.find(',', pos), value.size());
                const std::string token = value.substr(pos, comma - pos);
                if (token.size() != 1 || token[0] < '1' || token[0] > '4' || (mask >> (token[0] - '0') & 1u))
                    throw std::runtime_error("STS_SILVER_PRIOR_PLAYOUT_ACTS must be a comma list of distinct acts 1-4");
                mask |= 1u << (token[0] - '0');
                pos = comma + 1;
            }
            if (!g_options.priorPlayoutBossElite)
                throw std::runtime_error("STS_SILVER_PRIOR_PLAYOUT_ACTS needs STS_SILVER_PRIOR_PLAYOUT_BOSS_ELITE on");
            g_options.priorPlayoutActs = mask == 0b11110u ? 0u : mask;
            std::cerr << "[silver] research search: prior playouts only in acts " << value << "\n";
        }
        // STS_SILVER_LEAF_HEAD (default off; nativeSilverLeafHeadFromEnv).
        if (const auto leaf = nativeSilverLeafHeadFromEnv("STS_SILVER_LEAF_HEAD", g_leafHead, g_leafHeadTrunk)) {
            g_options.leafHeadPath = leaf->path;
            g_options.leafHeadTrunkPath = leaf->trunkPath;
            g_options.leafHeadBlend = leaf->blend;
            g_options.leafHeadTurnPenalty = leaf->turnPenalty;
            g_options.leafHeadWinCap = leaf->winCap;
            std::cerr << "[silver] leaf head: " << leaf->path << " on " << leaf->trunkPath << " blend " << leaf->blend
                      << " turn penalty " << leaf->turnPenalty << " win cap " << (leaf->winCap ? 1 : 0) << "\n";
        }
        if (const char *raw = std::getenv("STS_SILVER_TREE_PRIOR_MIN_VISITS"); raw && *raw) {
            char *end = nullptr;
            const long value = std::strtol(raw, &end, 10);
            if (!std::isdigit(static_cast<unsigned char>(raw[0])) || *end != '\0' || value > (1L << 30))
                throw std::runtime_error("STS_SILVER_TREE_PRIOR_MIN_VISITS must be a non-negative integer");
            g_options.treePriorMinVisits = static_cast<int>(value);
            if (value > 0 && g_options.rootPriorPath.empty())
                throw std::runtime_error("STS_SILVER_TREE_PRIOR_MIN_VISITS requires STS_SILVER_ROOT_PRIOR");
        }
        if (const char *path = std::getenv("STS_SILVER_STOP_TRACE"); path && *path) {
            g_options.stopTrace = path;
        }
        g_options.gumbelStopTrace.clear();
        if (const char *path = std::getenv("STS_SILVER_GUMBEL_STOP_TRACE"); path && *path) {
            g_options.gumbelStopTrace = path;
        }
        if (const char *raw = std::getenv("STS_SILVER_FINAL_BOSS_BINARY")) {
            const std::string value(raw);
            if (value != "0" && value != "1")
                throw std::runtime_error("STS_SILVER_FINAL_BOSS_BINARY must be 0 or 1");
            g_options.finalBossBinary = value == "1";
        }
        // The research A0 binary objective replaces the final-fight leaf unless both are requested.
        g_options.finalFightLeaf = !g_options.finalBossBinary;
        if (const char *raw = std::getenv("STS_SILVER_FINAL_FIGHT_LEAF")) {
            const std::string value(raw);
            if (value != "0" && value != "1")
                throw std::runtime_error("STS_SILVER_FINAL_FIGHT_LEAF must be 0 or 1");
            g_options.finalFightLeaf = value == "1";
        }
        for (const auto &[name, flag] : {std::pair<const char *, bool *>{"STS_SILVER_NO_LOSS_POTION_CREDIT", &g_options.noLossPotionCredit},
                                          {"STS_SILVER_RELIC_HEAL_LEAF", &g_options.relicHealLeaf},
                                          {"STS_SILVER_A20_BOSS_HEAL_FIX", &g_options.a20BossHealFix}}) {
            if (const char *raw = std::getenv(name)) {
                const std::string value(raw);
                if (value != "0" && value != "1")
                    throw std::runtime_error(std::string(name) + " must be 0 or 1");
                *flag = value == "1";
            }
        }
        {
            const char *horizon = std::getenv("STS_STOP_AFTER_ACT");
            g_options.stopAfterAct3 = horizon && std::string(horizon) == "3";
        }
        if (g_options.finalBossBinary && g_options.finalFightLeaf)
            throw std::runtime_error("STS_SILVER_FINAL_BOSS_BINARY and STS_SILVER_FINAL_FIGHT_LEAF are exclusive");
        if (g_options.finalBossBinary) {
            const char *horizon = std::getenv("STS_STOP_AFTER_ACT");
            if (!horizon || std::string(horizon) != "3" || !g_options.exactRootBudgets
                || g_options.adaptive || g_options.learnedStop || !g_options.stopTrace.empty())
                throw std::runtime_error("STS_SILVER_FINAL_BOSS_BINARY requires STS_STOP_AFTER_ACT=3, "
                    "exact root budgets, adaptive and learned stopping off, and no stop trace");
        }
        if (g_stopTraceFile.is_open()) g_stopTraceFile.close();
        if (g_options.learnedStop || !g_options.stopTrace.empty()) {
            // Both replace the budget policy: a 10k maximum with checkpoints.
            if (g_options.learnedStop && !g_options.stopTrace.empty())
                throw std::runtime_error("STS_SILVER_LEARNED_STOP and STS_SILVER_STOP_TRACE are exclusive");
            if (g_options.adaptive)
                throw std::runtime_error("learned stopping and its trace require STS_SILVER_ADAPTIVE=0");
            if (g_options.learnedStop && !nativeSilverStopModelTrained())
                throw std::runtime_error("STS_SILVER_LEARNED_STOP: the compiled stop model is untrained");
        }
        if (!g_options.stopTrace.empty()) {
            g_stopTraceFile.open(g_options.stopTrace, std::ios::app);
            if (!g_stopTraceFile) throw std::runtime_error("cannot open STS_SILVER_STOP_TRACE");
            g_stopTraceFile.precision(17);
            if (g_stopTraceFile.tellp() == 0) {
                g_stopTraceFile << "seed,combat,decision,floor,checkpoint_sims,leader";
                for (const auto *name : kNativeSilverStopFeatureNames) g_stopTraceFile << ',' << name;
                g_stopTraceFile << '\n';
            }
        }
        if (g_options.gumbelLearnedStop && g_options.gumbelRootK == 0)
            throw std::runtime_error("STS_SILVER_GUMBEL_LEARNED_STOP requires STS_SILVER_GUMBEL_ROOT");
        if (g_gumbelStopTraceFile.is_open()) g_gumbelStopTraceFile.close();
        if (!g_options.gumbelStopTrace.empty()) {
            if (g_options.gumbelRootK == 0)
                throw std::runtime_error("STS_SILVER_GUMBEL_STOP_TRACE requires STS_SILVER_GUMBEL_ROOT");
            if (!g_options.stopTrace.empty())
                throw std::runtime_error("STS_SILVER_GUMBEL_STOP_TRACE and STS_SILVER_STOP_TRACE are exclusive");
            g_gumbelStopTraceFile.open(g_options.gumbelStopTrace, std::ios::app);
            if (!g_gumbelStopTraceFile) throw std::runtime_error("cannot open STS_SILVER_GUMBEL_STOP_TRACE");
            if (g_gumbelStopTraceFile.tellp() == 0) {
                g_gumbelStopTraceFile << kGumbelStopTraceHeader;
                for (const auto *name : kNativeSilverStopFeatureNames) g_gumbelStopTraceFile << ",stop_" << name;
                g_gumbelStopTraceFile << kGumbelStopTraceTail << '\n';
            }
        }
        g_externalCombatBackend = runNativeSilverCombat;
    }
    std::optional<NativeSilverLeafHeadEnv> nativeSilverLeafHeadFromEnv(const std::string &prefix, SilverValueHead &head,
                                                                      CombatValueNet &trunk) {
        const auto get = [&](const char *suffix) {
            const char *raw = std::getenv((prefix + suffix).c_str());
            return std::string(raw ? raw : "");
        };
        const std::string path = get("");
        if (path.empty() || path == "0") {
            for (const char *suffix : {"_TRUNK", "_BLEND", "_TURN_PENALTY", "_WIN_CAP"})
                if (!get(suffix).empty()) throw std::runtime_error(prefix + suffix + " requires " + prefix);
            return std::nullopt;
        }
        NativeSilverLeafHeadEnv out{path, get("_TRUNK")};
        if (out.trunkPath.empty()) out.trunkPath = "models/combat_policy_mlp_g7f_E.txt";
        trunk = CombatValueNet{};
        if (!trunk.load(out.trunkPath) || !trunk.isPolicyMlp)
            throw std::runtime_error(prefix + "_TRUNK: cannot load a combat_policy_mlp model from " + out.trunkPath);
        head = SilverValueHead::load(path);
        if (head.in != trunk.pmH1) throw std::runtime_error(prefix + ": the head's input width is not the trunk's");
        for (const auto &[suffix, target, lo, hi] : {std::tuple<const char *, double *, double, double>{
                    "_BLEND", &out.blend, 0, 1}, {"_TURN_PENALTY", &out.turnPenalty, 0, 100}}) {
            const std::string raw = get(suffix);
            if (raw.empty()) continue;
            char *end = nullptr;
            *target = std::strtod(raw.c_str(), &end);
            if (end == raw.c_str() || *end != '\0' || !std::isfinite(*target) || *target < lo || *target > hi
                    || (target == &out.blend && *target == 0))
                throw std::runtime_error(prefix + suffix + " must be a number in "
                                         + (target == &out.blend ? "(0, 1]" : "[0, 100]"));
        }
        if (const std::string raw = get("_WIN_CAP"); !raw.empty()) {
            if (raw != "0" && raw != "1") throw std::runtime_error(prefix + "_WIN_CAP must be 0 or 1");
            out.winCap = raw == "1";
        }
        return out;
    }
}
