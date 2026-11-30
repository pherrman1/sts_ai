#pragma once

// Internal to src/sim/search (not under include/): what the translation units of the native Silver backend share.
// NativeSilverBackend.cpp defines every object declared `extern` here, once and in its original order;
// NativeSilverInstall.cpp parses the environment into them and NativeSilverTrace.cpp writes the research traces
// and tree profiles. Split move-only from NativeSilverBackend.cpp.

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

namespace sts::search {

    namespace native_silver_detail {

        constexpr std::size_t kReuseCap = 32 * 1024;   // Silver's production node cap
        // ADR-0060 Act-4 fights (STS_SILVER_ACT4_STRONG): flat budgets and the Heart's tree-reuse cap.
        constexpr std::int64_t kAct4EliteBudget = 10000;
        constexpr std::int64_t kAct4HeartBudget = 40000;
        constexpr std::size_t kAct4HeartReuseCap = 256 * 1024;
        constexpr std::int64_t kAdaptiveInitial = 500;
        constexpr std::int64_t kAdaptiveTotal = 10000;
        constexpr double kDefaultTopGap = 0.2932885906040268;

        struct Options {
            bool installed = false;
            bool adaptive = true;
            bool exactRootBudgets = false;   // flat budget without the boss multiplier
            bool searchSingletonRoots = false;
            bool finalBossBinary = false;
            // ADR-0035: the situational leaf terms are on by default; =0 restores the legacy leaf.
            bool finalFightLeaf = true;      // STS_SILVER_FINAL_FIGHT_LEAF (off when FINAL_BOSS_BINARY=1 and unset)
            bool noLossPotionCredit = true;  // STS_SILVER_NO_LOSS_POTION_CREDIT
            bool relicHealLeaf = true;       // STS_SILVER_RELIC_HEAL_LEAF
            bool a20BossHealFix = true;      // STS_SILVER_A20_BOSS_HEAL_FIX (0 restores the old credit)
            bool stopAfterAct3 = false;      // STS_STOP_AFTER_ACT=3: the act-3 boss ends the run
            double topGap = kDefaultTopGap;
            // ADR-0036: a Smoke Bomb escape forfeits the fight's rewards (§473 values); "0,0" restores escape = win.
            double escapePenalty = kDefaultEscapePenalty;
            double eliteEscapePenalty = kDefaultEliteEscapePenalty;
            // Research-only victory-leaf resource weights (STS_SILVER_GOLD_WEIGHT, STS_SILVER_MAXHP_WEIGHT).
            double goldWeight = SilverEvalWeights{}.goldWeight;
            double maxHpWeight = SilverEvalWeights{}.maxHpWeight;
            // Research-only per-turn victory penalty (STS_SILVER_VICTORY_TURN_PENALTY, #880).
            double victoryTurnPenalty = SilverEvalWeights{}.victoryTurnPenalty;
            // Research-only loss ceiling (STS_SILVER_LOSS_CEILING, SilverEvalWeights::lossCeiling).
            bool lossCeiling = false;
            // Research-only Incense Burner phase term at Shield & Spear (STS_SILVER_INCENSE_HEART_PHASE).
            double incenseHeartPhaseScale = 0;
            // Research-only learned stopping (NativeSilverStopModel.h).
            bool learnedStop = false;
            double learnedStopThreshold = 0;
            bool learnedStopBossFallback = false;   // boss rooms use the #199 rule
            std::int64_t learnedStopBossMax = 0;    // > 10k: hard boss roots continue to this cap
            std::string stopTrace;
            // Research-only root prior bonus (SilverSearcher::rootPrior).
            std::string rootPriorPath;
            // Research (#1053, default off): STS_SILVER_PLAYOUT_POLICY=<combat_policy_mlp> scores prior playouts
            // with this model instead of the root-prior model; root prior, tree prior and rollout root table keep
            // theirs.
            std::string playoutPolicyPath;
            double rootPriorWeight = 0;
            bool rootPriorOverrideOnly = false;
            // Combat plan stage 3 (research, default off): the native combat net as root prior
            // (STS_SILVER_COMBATNET_PRIOR_MODEL, STS_SILVER_COMBATNET_PRIOR, STS_SILVER_COMBATNET_PRIOR_TEMP).
            std::string combatNetPriorPath;
            bool combatNetPrior = false;
            double combatNetPriorTemp = 1.0;
            // Gumbel distillation T2 (research, default off): the net's root prior only at roots with at least this
            // many edges (STS_SILVER_COMBATNET_PRIOR_MIN_ACTIONS; 0 = every root) and per-encounter models
            // (STS_SILVER_COMBATNET_BOSS_MODELS=ENC=path,...).
            int combatNetPriorMinActions = 0;
            std::string combatNetBossModels;
            // Value-net-as-leaf V2 (research, default off): STS_SILVER_LEAF_QNET=boss values new tree leaves of
            // whole-run boss rooms and Act-4 elite rooms with the Q head of STS_SILVER_LEAF_QNET_MODEL (a CombatTokNet
            // file with qh.* tensors) instead of a playout; =all in every room; =0 or unset = off.
            int leafQNetScope = 0;   // 0 off, 1 boss rooms + Act-4 elites, 2 all rooms
            std::string leafQNetPath;
            // Per-root rollout card table model (STS_SILVER_ROLLOUT_ROOT_TABLE; ADR-0046 default on).
            std::string rolloutRootTablePath;
            int treePriorMinVisits = 0;       // STS_SILVER_TREE_PRIOR_MIN_VISITS (research; 0 = off)
            // ADR-0050: real boss and elite fights use prior-argmax playouts (RolloutConfig::prior)
            // when the root prior is on (STS_SILVER_PRIOR_PLAYOUT_BOSS_ELITE; =0 restores greedy).
            bool priorPlayoutBossElite = true;
            // ADR-0056: elite rooms are left out unless STS_SILVER_PRIOR_PLAYOUT_ELITE=1 (ADR-0050's rooms).
            bool priorPlayoutElite = false;
            // STS_SILVER_PRIOR_PLAYOUT_ACTS=<list of 1-4> (research, default all): ADR-0050/0056/0060's prior
            // playouts only in fights of these acts; other acts play greedy playouts. Bit per act; 0 = every act.
            unsigned priorPlayoutActs = 0;
            // STS_SILVER_NODE_REUSE_CAP (research, default kReuseCap): node count above which a reroot compacts or
            // drops the reused tree. Production and data-generator modes refuse any other value.
            std::size_t reuseCap = kReuseCap;
            // ADR-0060: Act-4 fights of whole runs under the learned stop search harder (STS_SILVER_ACT4_STRONG;
            // unset = on, =0 restores the learned stop there): Shield and Spear at flat 10k with prior playouts,
            // the Heart at flat 40k with tree reuse up to kAct4HeartReuseCap nodes.
            bool act4Strong = true;
            // STS_SILVER_ACT4_HEART_BUDGET=N (research, default kAct4HeartBudget = 40,000): the Heart's flat budget
            // under Act 4 strong (whole-run Gumbel fights: the larger of N and the Gumbel budget). Production and
            // data-generator modes refuse any other value.
            std::int64_t act4HeartBudget = kAct4HeartBudget;
            // STS_SILVER_GUMBEL_ROOT=K (research, default off): every whole-run fight searches each root with the
            // Gumbel root (K sampled edges) at a flat budget of the agent's simulation count instead of the learned
            // stop / flat search (Act 4 strong's fights: the larger of that and their own budget).
            // STS_SILVER_GUMBEL_ROOT_MAX_BACKUP=M adds max backup (min M visits) in exactly those fights.
            int gumbelRootK = 0;
            int gumbelRootMaxBackup = 0;
            // STS_SILVER_GUMBEL_ROOT_SIMS=N (research, default 0 = the agent's simulation count): those fights' flat
            // budget (Act 4 strong's fights: the larger of N and their own budget).
            std::int64_t gumbelRootSims = 0;
            // STS_SILVER_GUMBEL_ROOT_SIMS_HALLWAY=N (research, default 0 = as the other fights): the flat budget of
            // those fights in Acts 1-3 outside elite and boss rooms (per-encounter budget work, cheap-combat roadmap).
            std::int64_t gumbelRootSimsHallway = 0;
            // STS_SILVER_PLAN_COMMIT=hard|S (research, default off): in a whole-run Gumbel fight, a root reached from
            // the previous root by the chosen edge without a chance node (no draw or other randomness in between;
            // the tree's child of that edge is this root) plays its inherited plan, the root edge with the most
            // inherited visits (ties: higher mean value, then the first), without a search. `hard` commits whenever
            // the root inherited visits; S in (0, 1] only when that edge holds at least the share S of them.
            bool planCommit = false;
            double planCommitMinShare = 0;
            // STS_SILVER_GUMBEL_STOP_TRACE=<csv> (research only, default off): one row per sequential-halving
            // boundary of every whole-run Gumbel root (SilverSearcher::gumbelBoundaryObserver); play unchanged.
            std::string gumbelStopTrace;
            // STS_SILVER_GUMBEL_LEARNED_STOP=1|T (research only, default off): every whole-run Gumbel root may end at a
            // halving boundary before the last when NativeSilverGumbelStopModel's risk is below T (1 = the model's
            // default threshold). 0 or unset = off (search unchanged).
            bool gumbelLearnedStop = false;
            double gumbelLearnedStopThreshold = 0;
            // STS_SILVER_LEAF_HEAD (default off): whole-run fights value undecided leaves with this value head
            // on the trunk of STS_SILVER_LEAF_HEAD_TRUNK, blended with the playout (SilverSearcher::LeafHead).
            std::string leafHeadPath, leafHeadTrunkPath;
            double leafHeadBlend = 0.5, leafHeadTurnPenalty = 1;
            bool leafHeadWinCap = false;
            // STS_SILVER_PRICE_TABLE_LEAF (research, default off): the spec; the installed builder (one_combat) parses it.
            std::string priceTableLeaf;
            // No-progress loop guard: after this many consecutive free player
            // decisions in one turn that change nothing tracked by
            // NoProgressFingerprint, End Turn is forced (0 = off).
            int loopGuardCap = 50;
            // STS_SILVER_PRIOR_PICK_CACHE: log2 entries of the exact prior-playout pick cache (#1051), 0 = off.
            int priorPickCacheLog2 = 20;
        };

        extern Options g_options;
        extern NativeSilverPriceTableBuilder g_priceTableBuilder;
        extern CombatValueNet g_rootPriorNet;
        extern CombatTokNet g_combatNetPrior;
        extern CombatTokNet g_leafQNet;
        extern std::atomic<std::int64_t> g_leafQValues, g_leafQForwards;
        extern std::unique_ptr<std::ofstream> g_leafQShadowOut;
        extern std::uint64_t g_leafQShadowEvery;
        extern int g_leafQCalibrate;
        extern int g_leafQInitVisits;
        extern double g_leafQInitWeight;
        extern std::map<int, std::unique_ptr<CombatTokNet>> g_combatNetBoss;
        extern std::atomic<std::int64_t> g_ctnRootForwards;
        extern SilverValueHead g_leafHead;
        extern CombatValueNet g_leafHeadTrunk;
        extern CombatValueNet g_playoutPolicyNet;
        extern std::mutex g_stopTraceMutex;
        extern std::ofstream g_stopTraceFile;
        extern std::mutex g_gumbelStopTraceMutex;
        extern std::ofstream g_gumbelStopTraceFile;
        extern std::string g_uselessTrace;
        extern std::mutex g_uselessMutex;
        extern std::string g_publicTrace;
        extern std::optional<std::pair<std::uint64_t, int>> g_publicTarget;
        extern std::ofstream g_treeProfile;
        extern std::mutex g_treeProfileMutex;
        extern bool g_treeProfileRealOnly;
        extern std::atomic<std::int64_t> g_decisions;
        extern std::atomic<std::int64_t> g_simulations;
        extern std::atomic<std::int64_t> g_wholeRunGumbelRoots;
        extern std::atomic<std::int64_t> g_wholeRunGumbelSims;
        extern std::atomic<std::int64_t> g_wholeRunGumbelStops;
        extern std::atomic<std::int64_t> g_wholeRunGumbelStopSims;
        extern std::atomic<std::int64_t> g_planCommitEligible;
        extern std::atomic<std::int64_t> g_planCommits;
        extern std::atomic<std::int64_t> g_planCommitUnspent;
        extern std::atomic<std::int64_t> g_reroots;
        extern std::atomic<std::int64_t> g_freshRoots;
        extern std::atomic<std::int64_t> g_inheritedVisits;
        extern std::atomic<std::int64_t> g_capResets;
        extern std::atomic<std::int64_t> g_capLostVisits;

        // STS_SILVER_GUMBEL_STOP_TRACE: one buffered row per sequential-halving boundary of a root.
        struct GumbelStopRow {
            int boundary = 0, phases = 0, candidates = 0;
            std::int64_t spent = 0;
            double cpuSeconds = 0;   // thread CPU since the root's search started
            int leader = -1, runnerUp = -1;
            double leaderScore = 0, runnerUpScore = 0, leaderQ = 0, runnerUpQ = 0;
            bool qValid = false;
            std::int64_t leaderVisits = 0, runnerUpVisits = 0, candidateVisits = 0;
            double leaderPrior = -1, runnerUpPrior = -1;
            bool leaderSame = false;
            int leaderStreak = 1;
            double stopRisk = -1;   // STS_SILVER_GUMBEL_LEARNED_STOP's risk at this boundary (-1 = not asked)
            NativeSilverStopFeatures x{};
        };

        // NativeSilverBackend.cpp
        int stopRoomCode(Room room);
        void runNativeSilverCombat(ScumSearchAgent2 &agent, GameContext &gc, BattleContext &bc);

        // NativeSilverTrace.cpp
        void tracePublicAction(const GameContext &gc, const BattleContext &bc,
                               const CombatKnowledgeState &knowledge, int decision,
                               const SilverSearcher &searcher, const Action &chosen,
                               std::int64_t inherited, std::int64_t configured,
                               std::int64_t completed);
        void traceUselessAction(const GameContext &gc, const BattleContext &bc, int decision,
                               const SilverSearcher &searcher, const Action &chosen,
                               std::int64_t configured, std::int64_t completed);
        nlohmann::json treeShape(const SilverSearcher &searcher, const SilverTreeProfile &profile);
        void traceStopCheckpoint(const GameContext &gc, std::int64_t combatId, int decision,
                                 const NativeSilverStopFeatures &x, const Action &leader);
        void traceGumbelStopRoot(const GameContext &gc, const BattleContext &bc, std::int64_t combatId, int decision,
                                 const SilverSearcher &searcher, int k, int maxBackup, std::int64_t inheritedVisits,
                                 std::int64_t budget, std::int64_t rootSims, double rootCpu,
                                 const std::vector<GumbelStopRow> &rows);

    }

    using namespace native_silver_detail;

}
