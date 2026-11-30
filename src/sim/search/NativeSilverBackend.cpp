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

extern bool g_collectKeys;   // ScumSearchAgent2.cpp; STS_COLLECT_KEYS

namespace sts::search {

    namespace native_silver_detail {

        Options g_options;
        NativeSilverPriceTableBuilder g_priceTableBuilder;
        CombatValueNet g_rootPriorNet;
        CombatTokNet g_combatNetPrior;
        CombatTokNet g_leafQNet;   // STS_SILVER_LEAF_QNET_MODEL
        std::atomic<std::int64_t> g_leafQValues{0}, g_leafQForwards{0};   // whole process (exit line)
        // STS_SILVER_LEAF_QNET_SHADOW=PATH[:N] (research diagnostic): net-scope leaves keep their playout, and every
        // such leaf of one in N decision nodes (default 16) is logged with the net's values as a JSON line to PATH.
        std::mutex g_leafQShadowMutex;
        std::unique_ptr<std::ofstream> g_leafQShadowOut;
        std::uint64_t g_leafQShadowEvery = 0;
        std::atomic<std::int64_t> g_leafQShadowSearches{0};
        int g_leafQCalibrate = 0;   // STS_SILVER_LEAF_QNET_CALIBRATE (research)
        int g_leafQInitVisits = 0;  // STS_SILVER_LEAF_QNET_QINIT=K:M (research)
        double g_leafQInitWeight = 0;
        std::map<int, std::unique_ptr<CombatTokNet>> g_combatNetBoss;   // encounter -> STS_SILVER_COMBATNET_BOSS_MODELS
        std::atomic<std::int64_t> g_ctnRootForwards{0};   // whole process (T2 exit line)
        SilverValueHead g_leafHead;
        CombatValueNet g_leafHeadTrunk;
        CombatValueNet g_rolloutRootTableNet;
        std::mutex g_rolloutRootTableMutex;
        std::string g_rolloutRootTableLoadedPath;
        CombatValueNet g_playoutPolicyNet;   // STS_SILVER_PLAYOUT_POLICY (research, default off)

    }

    namespace {

        // The rollout root table model, loaded at first use (and again if a later install names
        // another path). A model that does not load is fatal.
        const CombatValueNet &rolloutRootTableNet() {
            std::lock_guard lock(g_rolloutRootTableMutex);
            const auto &path = g_options.rolloutRootTablePath;
            if (g_rolloutRootTableLoadedPath != path) {
                g_rolloutRootTableNet = CombatValueNet{};
                if (!g_rolloutRootTableNet.load(path) || !g_rolloutRootTableNet.isPolicyMlp)
                    throw std::runtime_error("STS_SILVER_ROLLOUT_ROOT_TABLE: cannot load a combat_policy_mlp model "
                                             "from " + path + " (=0 restores the ADR-0040 table)");
                g_rolloutRootTableLoadedPath = path;
                std::cerr << "[silver] rollout root table model loaded: " << path << "\n";
            }
            return g_rolloutRootTableNet;
        }

    }

    namespace native_silver_detail {

        std::mutex g_stopTraceMutex;
        std::ofstream g_stopTraceFile;
        std::mutex g_gumbelStopTraceMutex;
        std::ofstream g_gumbelStopTraceFile;
        std::string g_uselessTrace;
        std::mutex g_uselessMutex;
        std::string g_publicTrace;
        std::optional<std::pair<std::uint64_t, int>> g_publicTarget;

        std::ofstream g_treeProfile;
        std::mutex g_treeProfileMutex;
        bool g_treeProfileRealOnly = false;   // STS_SILVER_TREE_PROFILE_SCOPE=real

    }

    namespace {

        double threadCpuSeconds() {
            timespec t {};
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
            return static_cast<double>(t.tv_sec) + 1e-9 * static_cast<double>(t.tv_nsec);
        }

        struct ProfileScope {
            SilverSearcher &searcher;
            SilverTreeProfile data;
            ProfileScope(SilverSearcher &s, bool enabled) : searcher(s) {
                if (enabled && g_treeProfile.is_open()) searcher.profile = &data;
            }
            ~ProfileScope() { searcher.profile = nullptr; }
        };

    }

    namespace native_silver_detail {

        std::atomic<std::int64_t> g_combats {0};
        std::atomic<std::int64_t> g_decisions {0};
        std::atomic<std::int64_t> g_simulations {0};
        std::atomic<std::int64_t> g_wholeRunGumbelRoots {0};   // STS_SILVER_GUMBEL_ROOT searches
        std::atomic<std::int64_t> g_wholeRunGumbelSims {0};
        std::atomic<std::int64_t> g_wholeRunGumbelStops {0};   // STS_SILVER_GUMBEL_LEARNED_STOP stops
        std::atomic<std::int64_t> g_wholeRunGumbelStopSims {0};   // budget left unspent by those stops
        std::atomic<std::int64_t> g_planCommitEligible {0};   // STS_SILVER_PLAN_COMMIT: chance-free continuation roots
        std::atomic<std::int64_t> g_planCommits {0};          // of those, roots that played the inherited plan
        std::atomic<std::int64_t> g_planCommitUnspent {0};    // budget those commits did not search
        std::atomic<std::int64_t> g_reroots {0};
        std::atomic<std::int64_t> g_freshRoots {0};
        std::atomic<std::int64_t> g_inheritedVisits {0};   // over g_reroots
        std::atomic<std::int64_t> g_capResets {0};   // reroots the reuse cap turned into fresh roots
        std::atomic<std::int64_t> g_capLostVisits {0};   // the visits those roots had
        std::atomic<std::int64_t> g_singletonSkips {0};
        std::atomic<std::int64_t> g_equivalentCopyReroots {0};
        std::atomic<std::int64_t> g_learnedStops {0};
        std::atomic<std::int64_t> g_loopGuardEndTurns {0};

    }

    namespace {

        // What a free decision must change to count as progress: the player's
        // HP and strength, an energy drop, and every monster's HP, block,
        // liveness, strength, Vulnerable, Weak, Artifact and status flags.
        // Piles, hand, exhaust pile and player block (capped at 999) are left
        // out, so a free loop such as Medical Kit + Dazed + Dark Embrace +
        // Chosen's Hex counts as no progress.
        struct NoProgressFingerprint {
            static constexpr int kPerMonster = 8;
            int turn = -1, playerHp = 0, playerStrength = 0, energy = 0;
            std::array<std::int64_t, kPerMonster * 5> monsters{};
            static NoProgressFingerprint of(const BattleContext &bc) {
                NoProgressFingerprint f;
                f.turn = bc.turn;
                f.playerHp = bc.player.curHp;
                f.playerStrength = bc.player.strength;
                f.energy = bc.player.energy;
                for (int i = 0; i < bc.monsters.monsterCount; ++i) {
                    const Monster &m = bc.monsters.arr[i];
                    auto *x = &f.monsters[kPerMonster * i];
                    x[0] = m.curHp; x[1] = m.block; x[2] = m.isAlive() ? 1 + m.halfDead : 0;
                    x[3] = m.strength; x[4] = m.vulnerable; x[5] = m.weak; x[6] = m.artifact;
                    x[7] = static_cast<std::int64_t>(m.statusBits);
                }
                return f;
            }
            // Same turn and nothing tracked changed; energy may rise but not fall.
            bool noProgressSince(const NoProgressFingerprint &before) const {
                return turn == before.turn && playerHp == before.playerHp
                    && playerStrength == before.playerStrength && energy >= before.energy
                    && monsters == before.monsters;
            }
        };

    }

    namespace native_silver_detail {

        int stopRoomCode(Room room) {
            switch (room) {
                case Room::MONSTER: return 0;
                case Room::ELITE: return 1;
                case Room::BOSS: return 2;
                default: return 3;
            }
        }

    }

    namespace native_silver_detail {

        // NativeSilverTrace.cpp. Declared here rather than in NativeSilverBackendDetail.h because its definition
        // there carries the default arguments; the callers below pass `error` and use only `search`'s default.
        void writeTreeProfile(const GameContext &gc, const BattleContext &bc, int decision,
                              std::int64_t combatId, const SilverSearcher &searcher, const SilverTreeProfile &profile,
                              std::int64_t inherited, std::int64_t configured, bool skipped,
                              const nlohmann::json &action, const std::string &error,
                              const nlohmann::json &search = nullptr);

    }

    namespace {

        // Leader and previous features across the checkpoints of one root.
        struct StopTrack {
            int leaderEdge = -1;
            int streak = 0;
            bool hasPrevious = false;
            NativeSilverStopFeatures previous{};
        };

        // Root statistics after `checkpoint` new simulations of a search with
        // maximum `budget`.
        NativeSilverStopFeatures stopFeatures(const SilverSearcher &searcher, std::int64_t inheritedVisits,
                                              std::int64_t checkpoint, std::int64_t budget, int turn, int act,
                                              int room, StopTrack &track) {
            int &leaderEdge = track.leaderEdge;
            int &streak = track.streak;
            const auto &edges = searcher.rootNode().edges;
            std::int64_t total = 0, n1 = 0, n2 = 0;
            int first = -1, second = -1;
            for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
                const std::int64_t v = edges[i].visitCount;
                total += v;
                if (first < 0 || v > n1) {
                    second = first; n2 = n1;
                    first = i; n1 = v;
                } else if (second < 0 || v > n2) {
                    second = i; n2 = v;
                }
            }
            double entropy = 0;
            for (const auto &e : edges) {
                if (total > 0 && e.visitCount > 0) {
                    const double p = static_cast<double>(e.visitCount) / static_cast<double>(total);
                    entropy -= p * std::log(p);
                }
            }
            auto q = [&](int i, double &out) {
                if (i < 0 || !edges[i].node || edges[i].node->simulationCount <= 0) return false;
                out = edges[i].node->evaluationSum / static_cast<double>(edges[i].node->simulationCount);
                return true;
            };
            double q1 = 0, q2 = 0;
            const bool qValid = q(first, q1) && q(second, q2);
            const bool same = first == leaderEdge;
            streak = same ? streak + 1 : 1;
            leaderEdge = first;
            const std::int64_t remaining = budget - checkpoint;
            NativeSilverStopFeatures x{};
            x[kStopCheckpoint] = static_cast<double>(checkpoint);
            x[kStopInheritedVisits] = static_cast<double>(inheritedVisits);
            x[kStopFreshRoot] = inheritedVisits == 0 ? 1 : 0;
            x[kStopLegalActions] = static_cast<double>(edges.size());
            x[kStopTopShare] = total > 0 ? static_cast<double>(n1) / static_cast<double>(total) : 0;
            x[kStopSecondShare] = total > 0 ? static_cast<double>(n2) / static_cast<double>(total) : 0;
            x[kStopGapShare] = total > 0 ? static_cast<double>(n1 - n2) / static_cast<double>(total) : 0;
            x[kStopEntropy] = entropy;
            x[kStopQGap] = qValid ? q1 - q2 : 0;
            x[kStopQGapValid] = qValid ? 1 : 0;
            x[kStopRootVisits] = static_cast<double>(searcher.rootNode().simulationCount);
            x[kStopTurn] = turn;
            x[kStopAct] = act;
            x[kStopRoom] = room;
            x[kStopLeaderSame] = same ? 1 : 0;
            x[kStopLeaderStreak] = streak;
            x[kStopRho] = static_cast<double>(n1 - n2) / static_cast<double>(std::max<std::int64_t>(remaining, 1));
            x[kStopLock] = n1 - n2 > remaining ? 1 : 0;
            const auto &p = track.hasPrevious ? track.previous : x;
            x[kStopGapShareDelta] = x[kStopGapShare] - p[kStopGapShare];
            x[kStopTopShareDelta] = x[kStopTopShare] - p[kStopTopShare];
            x[kStopQGapDelta] = x[kStopQGap] - p[kStopQGap];
            x[kStopEntropyDelta] = x[kStopEntropy] - p[kStopEntropy];
            track.previous = x;
            track.hasPrevious = true;
            return x;
        }

        // NativeSilverGumbelStopModel.h's features of a boundary row (tools/gumbel_learned_stop.py: features()).
        NativeSilverGumbelStopFeatures gumbelStopFeatures(const GumbelStopRow &r, std::int64_t budget, int legalActions,
                                                         std::int64_t inheritedVisits, int act, int room, int turn) {
            NativeSilverGumbelStopFeatures f{};
            const double scoreGap = r.leaderScore - r.runnerUpScore;
            f[kGStopBoundary] = r.boundary;
            f[kGStopPhases] = r.phases;
            f[kGStopPhasesLeft] = r.phases - r.boundary;
            f[kGStopCandidates] = r.candidates;
            f[kGStopSpentFrac] = static_cast<double>(r.spent) / std::max(static_cast<double>(budget), 1.0);
            f[kGStopLegalActions] = legalActions;
            f[kGStopInheritedVisits] = static_cast<double>(inheritedVisits);
            f[kGStopAct] = act;
            f[kGStopRoom] = room;
            f[kGStopTurn] = turn;
            f[kGStopScoreGap] = scoreGap;
            f[kGStopScoreGapNorm] = scoreGap / (50.0 + static_cast<double>(r.leaderVisits));
            f[kGStopQGap] = r.qValid ? r.leaderQ - r.runnerUpQ : 0.0;
            f[kGStopQValid] = r.qValid ? 1 : 0;
            f[kGStopLeaderVisitShare] = static_cast<double>(r.leaderVisits)
                / static_cast<double>(std::max<std::int64_t>(r.candidateVisits, 1));
            f[kGStopLeaderPrior] = r.leaderPrior;
            f[kGStopRunnerUpPrior] = r.runnerUpPrior;
            f[kGStopPriorGap] = r.leaderPrior >= 0 && r.runnerUpPrior >= 0 ? r.leaderPrior - r.runnerUpPrior : 0.0;
            f[kGStopLeaderSame] = r.leaderSame ? 1 : 0;
            f[kGStopLeaderStreak] = r.leaderStreak;
            f[kGStopEntropy] = r.x[kStopEntropy];
            f[kGStopVisitQGap] = r.x[kStopQGap];
            f[kGStopRootVisits] = r.x[kStopRootVisits];
            return f;
        }

        class KnowledgeObserverScope {
        public:
            explicit KnowledgeObserverScope(CombatKnowledgeState &state)
                : previous_(g_combatKnowledgeObserver) {
                g_combatKnowledgeObserver = &state;
            }
            ~KnowledgeObserverScope() { g_combatKnowledgeObserver = previous_; }
            KnowledgeObserverScope(const KnowledgeObserverScope &) = delete;
            KnowledgeObserverScope &operator=(const KnowledgeObserverScope &) = delete;
        private:
            CombatKnowledgeObserver *previous_;
        };

        // Detaches the knowledge observer for the lifetime of a search.
        class KnowledgeObserverSuspension {
        public:
            KnowledgeObserverSuspension() : previous_(g_combatKnowledgeObserver) {
                g_combatKnowledgeObserver = nullptr;
            }
            ~KnowledgeObserverSuspension() { resume(); }
            void resume() {
                if (active_) {
                    g_combatKnowledgeObserver = previous_;
                    active_ = false;
                }
            }
            KnowledgeObserverSuspension(const KnowledgeObserverSuspension &) = delete;
            KnowledgeObserverSuspension &operator=(const KnowledgeObserverSuspension &) = delete;
        private:
            CombatKnowledgeObserver *previous_;
            bool active_ = true;
        };

        std::string failMessage(const GameContext &gc, const BattleContext &bc, const std::string &what) {
            return "native Silver backend: " + what
                + " seed=" + std::to_string(gc.seed) + " floor=" + std::to_string(bc.floorNum)
                + " encounter=" + std::to_string(static_cast<int>(bc.encounter));
        }

        // Configuration error: not a property of the fight, so never recorded as a combat loss.
        [[noreturn]] void fail(const GameContext &gc, const BattleContext &bc, const std::string &what) {
            throw std::runtime_error(failMessage(gc, bc, what));
        }

        // The live fight cannot continue (see CombatStateFailure).
        [[noreturn]] void failState(const GameContext &gc, const BattleContext &bc, const std::string &what) {
            throw CombatStateFailure(failMessage(gc, bc, what));
        }

    }

    namespace native_silver_detail {

        void runNativeSilverCombat(ScumSearchAgent2 &agent, GameContext &gc, BattleContext &bc) {
            CombatKnowledgeState knowledge;
            knowledge.configureHiddenMonsterIntents(gc.relics.has(RelicId::RUNIC_DOME));
            knowledge.initializeFromLiveBattle(bc);
            knowledge.beginCombatInitialization();
            KnowledgeObserverScope observer(knowledge);
            bc.init(gc);
            knowledge.synchronizeAfterCombatInitialization(bc);
            const auto combatId = ++g_combats;
            g_nativeSilverCombatStats = {};

            SilverSearchContext context;
            context.act = gc.act;
            context.actBossRoom = gc.curRoom == Room::BOSS;
            context.omamoriCharged = gc.relics.has(RelicId::OMAMORI)
                && gc.relics.getRelicValue(RelicId::OMAMORI) > 0;
            context.eliteRewards = gc.isEliteTriggerCombat();
            context.finalBossBinary = g_options.finalBossBinary && gc.ascension == 0
                && gc.act == 3 && gc.curRoom == Room::BOSS;
            {
                // A victory ends the run: the Heart, or the last act-3 boss
                // (the second at A20) when no Act 4 follows.
                const bool lastAct3Boss = gc.act == 3 && gc.curRoom == Room::BOSS
                    && (gc.ascension < 20 || bc.encounter == gc.secondBoss);
                const bool act4Follows = !g_options.stopAfterAct3 && gc.hasKey(Key::RUBY_KEY)
                    && gc.hasKey(Key::EMERALD_KEY) && gc.hasKey(Key::SAPPHIRE_KEY);
                const bool runEnding = (lastAct3Boss && !act4Follows)
                    || (gc.act == 4 && bc.encounter == MonsterEncounter::THE_HEART);
                const bool leafOn = g_nativeSilverFinalFightLeafOverride.value_or(g_options.finalFightLeaf);
                context.finalFightLeaf = leafOn && runEnding;
                // The first A20 act-3 boss goes straight into the second: no act heal.
                context.actHealFollows = !(g_options.a20BossHealFix && gc.act == 3 && gc.ascension >= 20
                    && gc.curRoom == Room::BOSS && bc.encounter != gc.secondBoss);
                // Escaping the act-3 burning elite without the Emerald Key ends any Heart attempt.
                context.escapeForfeitsRun = g_collectKeys && !g_options.stopAfterAct3 && gc.act == 3
                    && gc.curRoom == Room::ELITE && !gc.hasKey(Key::EMERALD_KEY) && gc.map
                    && gc.map->burningEliteX == gc.curMapNodeX && gc.map->burningEliteY == gc.curMapNodeY;
                context.noLossPotionCredit = g_options.noLossPotionCredit;
                context.relicHealLeaf = g_options.relicHealLeaf;
            }

            // Budget policy: the process options, or this thread's override.
            const auto &budgetOverride = g_nativeSilverBudgetOverride;
            using BudgetPolicy = NativeSilverBudgetOverride::Policy;
            if (context.finalBossBinary && budgetOverride && budgetOverride->policy != BudgetPolicy::Flat)
                fail(gc, bc, "binary final-boss objective requires a flat budget override");
            // ADR-0060: Act 4's elite (Shield and Spear) and boss (the Heart) in a whole run under the learned
            // stop, with the root prior on for every fight, replace the stop with a flat budget. Research arms,
            // source runs and imagined OOC fights (any override) and the stop trace keep their own settings.
            const bool act4Strong = g_options.act4Strong && g_options.learnedStop && !budgetOverride
                && g_options.stopTrace.empty() && !g_nativeSilverRolloutOverride && !g_nativeSilverRootPriorOverride
                && !g_nativeSilverPriorNetOverride && !g_options.rootPriorPath.empty()
                && !g_options.rootPriorOverrideOnly && gc.act == 4
                && (gc.curRoom == Room::ELITE || gc.curRoom == Room::BOSS);
            const bool act4Heart = act4Strong && gc.curRoom == Room::BOSS;
            // STS_SILVER_GUMBEL_ROOT: every whole-run fight, Act 4 included (there at the larger of the agent's
            // simulation count and Act 4 strong's budget, with Act 4 strong's prior playouts and reuse cap); any
            // research override and the stop trace keep their own settings.
            const bool wholeRunGumbel = g_options.gumbelRootK > 0 && !budgetOverride
                && g_options.stopTrace.empty() && !g_nativeSilverGumbelRootOverride && !g_nativeSilverRolloutOverride
                && !g_nativeSilverRootPriorOverride && !g_nativeSilverPriorNetOverride;
            const std::int64_t gumbelSims = g_options.gumbelRootSims > 0 ? g_options.gumbelRootSims
                                                                         : agent.simulationCountBase;
            std::optional<SilverSearcher::GumbelRoot> gumbelRoot = g_nativeSilverGumbelRootOverride;
            if (wholeRunGumbel) {
                SilverSearcher::GumbelRoot g;
                g.k = g_options.gumbelRootK;
                gumbelRoot = g;
            }
            // Learned stopping with the boss fallback runs boss rooms under #199.
            const bool bossFallback = !budgetOverride && g_options.learnedStop && !act4Strong && !wholeRunGumbel
                && g_options.learnedStopBossFallback && gc.curRoom == Room::BOSS;
            const bool adaptive = budgetOverride ? budgetOverride->policy == BudgetPolicy::Adaptive
                                                 : (g_options.adaptive && !act4Strong && !wholeRunGumbel) || bossFallback;
            const bool learnedStop = budgetOverride ? budgetOverride->policy == BudgetPolicy::LearnedStop
                                                    : g_options.learnedStop && !bossFallback && !act4Strong
                                                        && !wholeRunGumbel;
            const bool lockOnly = budgetOverride && budgetOverride->policy == BudgetPolicy::LockOnly;
            const bool stopTrace = !budgetOverride && !g_options.stopTrace.empty();
            const bool skipSingletons = budgetOverride ? budgetOverride->skipSingletonRoots
                : !g_options.exactRootBudgets && !g_options.searchSingletonRoots;
            if (learnedStop && !nativeSilverStopModelTrained())
                fail(gc, bc, "learned stopping requires a trained stop model");
            const std::int64_t flatBudget = act4Strong
                ? std::max<std::int64_t>(act4Heart ? g_options.act4HeartBudget : kAct4EliteBudget,
                                         wholeRunGumbel ? gumbelSims : 0)
                : wholeRunGumbel && g_options.gumbelRootSimsHallway > 0 && gc.act <= 3
                        && gc.curRoom != Room::ELITE && gc.curRoom != Room::BOSS ? g_options.gumbelRootSimsHallway
                : wholeRunGumbel && g_options.gumbelRootSims > 0 ? g_options.gumbelRootSims
                : isBossEncounter(bc.encounter) && !g_options.exactRootBudgets
                ? static_cast<std::int64_t>(agent.bossSimulationMultiplier * agent.simulationCountBase)
                : agent.simulationCountBase;
            const std::size_t reuseCap = g_nativeSilverReuseCapOverride.value_or(
                act4Heart ? std::max(g_options.reuseCap, kAct4HeartReuseCap) : g_options.reuseCap);

            if (gumbelRoot && (adaptive || learnedStop || lockOnly || stopTrace))
                fail(gc, bc, "the Gumbel root requires a flat budget");

            // STS_SILVER_PRICE_TABLE_LEAF: this fight's price table, built once from the fight-start state, for
            // whole-run fights as the leaf head; a research override (rollout, root prior, prior net) keeps the
            // default leaf.
            std::shared_ptr<const SilverPriceTable> priceTable;
            if (!g_options.priceTableLeaf.empty() && !g_nativeSilverRolloutOverride
                    && !g_nativeSilverRootPriorOverride && !g_nativeSilverPriorNetOverride) {
                if (!g_priceTableBuilder)
                    fail(gc, bc, "STS_SILVER_PRICE_TABLE_LEAF needs a binary that installs the price-table builder");
                priceTable = g_priceTableBuilder(gc, bc);
            }

            std::unique_ptr<SilverSearcher> searcher;
            // Reroots `s` at `root` when its retained graph has the root, else starts it fresh there;
            // returns the simulations the root inherits. `count` updates the reroot counters.
            const auto prepareSearcher = [&](std::unique_ptr<SilverSearcher> &s, const BattleContext &root,
                                             bool count) {
                std::int64_t inheritedVisits = 0;
                SilverSearcher::Node *node = s ? s->findNode(root) : nullptr;
                if (s && (node == nullptr || node->isRandomNode)) {
                    // A different physical copy of an equivalent card was played.
                    node = s->findNodeUpToEquivalentCopy(root);
                    if (node != nullptr && count) ++g_equivalentCopyReroots;
                }
                if (node != nullptr && !node->isRandomNode) {
                    inheritedVisits = node->simulationCount;
                    const bool overCap = s->nodeCount() >= reuseCap;
                    s->rerootAt(node, overCap);
                    if (s->nodeCount() >= reuseCap) {
                        s->setRoot(root);   // compaction could not get below the cap
                        if (count) {
                            ++g_capResets;
                            g_capLostVisits += inheritedVisits;
                            ++g_nativeSilverCombatStats.capResets;
                            g_nativeSilverCombatStats.capLostVisits += inheritedVisits;
                        }
                        inheritedVisits = 0;
                    }
                } else if (s) {
                    s->setRoot(root);
                    if (count) ++g_nativeSilverCombatStats.freshRoots;
                } else {
                    s = std::make_unique<SilverSearcher>(root, context);
                    s->evalWeights.escapePenalty = g_options.escapePenalty;
                    s->evalWeights.eliteEscapePenalty = g_options.eliteEscapePenalty;
                    s->evalWeights.goldWeight = g_options.goldWeight;
                    s->evalWeights.maxHpWeight = g_options.maxHpWeight;
                    s->evalWeights.victoryTurnPenalty = g_options.victoryTurnPenalty;
                    s->evalWeights.lossCeiling = g_options.lossCeiling;
                    s->evalWeights.incenseHeartPhaseScale = g_options.incenseHeartPhaseScale;
                    s->priceTable = priceTable;
                    if (g_nativeSilverPotionWeightOverride)
                        s->evalWeights.potionWeight = *g_nativeSilverPotionWeightOverride;
                    if (const auto &params = g_nativeSilverSearchParamOverride) {
                        s->explorationParameter = params->exploration;
                        s->explorationParameterChance = params->explorationChance;
                        s->chanceWideningC = params->chanceWideningC;
                        s->chanceWideningAlpha = params->chanceWideningAlpha;
                        s->endTurnWideningC = params->endTurnWideningC;
                        s->endTurnWideningAlpha = params->endTurnWideningAlpha;
                    }
                }
                if (count) {
                    if (inheritedVisits > 0) ++g_reroots; else ++g_freshRoots;
                    if (inheritedVisits > 0) g_inheritedVisits += inheritedVisits;
                    if (inheritedVisits > 0) {
                        ++g_nativeSilverCombatStats.reroots;
                        g_nativeSilverCombatStats.inheritedVisits += inheritedVisits;
                    }
                }
                return inheritedVisits;
            };
            // The settings of this fight's searches at the current root.
            const auto configureSearcher = [&](SilverSearcher &s) {
                s.leafSamples = g_nativeSilverLeafSamples;
                s.outcomes = g_nativeSilverOutcomeCapture;
                s.rootPrior = nativeSilverRootPrior(s);
                if (!s.rootPrior.empty() && nativeSilverCombatNetPriorOn()
                        && static_cast<int>(s.rootPrior.size()) >= g_options.combatNetPriorMinActions)
                    s.rootPrior = nativeSilverCombatNetRootPrior(s);
                s.rootPriorWeight = s.rootPrior.empty() ? 0
                    : g_nativeSilverPriorWeightOverride.value_or(g_options.rootPriorWeight);
                s.rootPriorBonus = !g_nativeSilverRootPriorBonusOff;
                s.nodePrior = nullptr;
                if (!s.rootPrior.empty() && g_nativeSilverTreePriorOverride) {
                    s.nodePrior = nativeSilverPolicyPrior;
                    s.treePriorMinVisits = *g_nativeSilverTreePriorOverride;
                } else if (!s.rootPrior.empty() && g_options.treePriorMinVisits > 0
                        && !g_nativeSilverRootPriorOverride) {
                    // Whole-run §452 tree prior; research thread overrides keep their own setting.
                    s.nodePrior = nativeSilverPolicyPrior;
                    s.treePriorMinVisits = g_options.treePriorMinVisits;
                }
                // Value-net-as-leaf V2 (STS_SILVER_LEAF_QNET, research): the Q head values new leaves.
                s.leafQNet = nullptr;
                const int leafQScope = g_nativeSilverLeafQNetOverride.value_or(g_options.leafQNetScope);
                if (leafQScope > 0 && !g_leafQNet.loaded())
                    throw std::runtime_error("the value-net leaf requires STS_SILVER_LEAF_QNET_MODEL");
                if (leafQScope > 0
                        && (leafQScope == 2 || gc.curRoom == Room::BOSS
                            || (gc.act == 4 && gc.curRoom == Room::ELITE))) {
                    SilverSearcher *self = &s;
                    s.leafQNet = [self](const BattleContext &state, const std::vector<SilverSearcher::Edge> &edges) {
                        thread_local CombatTokInputs in;
                        thread_local CombatTokOutputs out;
                        combatTokEncodeRoot(state, self->searchContext(), edges, in);
                        g_leafQNet.forward(in, out);
                        return std::vector<double>(out.q.begin(), out.q.end());
                    };
                }
                s.leafQCalibrate = s.leafQNet ? g_leafQCalibrate : 0;
                s.leafQInitVisits = s.leafQNet ? g_leafQInitVisits : 0;
                s.leafQInitWeight = s.leafQNet ? g_leafQInitWeight : 0;
                s.resetLeafQCalibration();
                s.leafQShadow = nullptr;
                if (s.leafQNet && g_leafQShadowOut) {
                    const std::int64_t searchId = ++g_leafQShadowSearches;
                    s.leafQShadow = [searchId](const BattleContext &parent, const std::vector<SilverSearcher::Edge> &edges,
                                               const std::vector<double> &q, int e, double playout) {
                        const auto id = reinterpret_cast<std::uintptr_t>(&parent);
                        if (((id >> 4) * 0x9E3779B97F4A7C15ull + static_cast<std::uint64_t>(searchId)) % g_leafQShadowEvery
                                != 0)
                            return;
                        double mean = 0;
                        for (double v : q) mean += v;
                        mean /= std::max<std::size_t>(1, q.size());
                        int monsterHp = 0;
                        for (int i = 0; i < parent.monsters.monsterCount; ++i)
                            if (parent.monsters.arr[i].isAlive()) monsterHp += parent.monsters.arr[i].curHp;
                        const nlohmann::json row = {
                            {"s", searchId}, {"p", static_cast<std::uint64_t>(id)}, {"e", e}, {"n", edges.size()},
                            {"q", q[e]}, {"qm", mean}, {"qmax", *std::max_element(q.begin(), q.end())}, {"v", playout},
                            {"t", static_cast<int>(edges[e].action.getActionType())}, {"turn", parent.turn},
                            {"hp", parent.player.curHp}, {"mhp", monsterHp},
                            {"enc", monsterEncounterEnumNames[static_cast<int>(parent.encounter)]}};
                        std::lock_guard<std::mutex> lock(g_leafQShadowMutex);
                        *g_leafQShadowOut << row.dump() << '\n';
                    };
                }
                s.rolloutConfig = g_nativeSilverRolloutOverride
                    ? *g_nativeSilverRolloutOverride : SilverSearcher::envRolloutConfig();
                if (g_nativeSilverRolloutsPerLeafOverride)
                    s.rolloutConfig.perLeaf = *g_nativeSilverRolloutsPerLeafOverride;
                s.maxBackupMinVisits = g_nativeSilverMaxBackupOverride.value_or(
                    wholeRunGumbel && g_options.gumbelRootMaxBackup > 0 ? g_options.gumbelRootMaxBackup
                                                                         : SilverSearcher::envMaxBackupMinVisits());
                // ADR-0050: boss rooms (and elite rooms with STS_SILVER_PRIOR_PLAYOUT_ELITE=1, ADR-0056)
                // of whole-run fights play prior playouts. A rollout, root-prior or prior-net override
                // (research arms, source runs, imagined OOC fights) keeps its own setting, as the
                // whole-run tree prior above does.
                if (!g_nativeSilverRolloutOverride && !g_nativeSilverRootPriorOverride
                        && !g_nativeSilverPriorNetOverride && g_options.priorPlayoutBossElite
                        && !g_options.rootPriorPath.empty() && !g_options.rootPriorOverrideOnly
                        && (g_options.priorPlayoutActs == 0 || (g_options.priorPlayoutActs >> gc.act & 1u) != 0)
                        && (gc.curRoom == Room::BOSS || (gc.curRoom == Room::ELITE
                            && g_nativeSilverPriorPlayoutEliteOverride.value_or(g_options.priorPlayoutElite))))
                    s.rolloutConfig.prior = true;
                // ADR-0060: Act 4's elite (Shield and Spear) plays prior playouts too, unless
                // STS_SILVER_PRIOR_PLAYOUT_BOSS_ELITE=0 turns them off everywhere.
                if (act4Strong && gc.curRoom == Room::ELITE && g_options.priorPlayoutBossElite
                        && (g_options.priorPlayoutActs == 0 || (g_options.priorPlayoutActs >> 4 & 1u) != 0))
                    s.rolloutConfig.prior = true;
                // STS_SILVER_LEAF_HEAD: whole-run fights, as the prior playouts above; a research
                // override (leafhead armset) sets its own.
                s.leafHead = {};
                if (g_nativeSilverLeafHeadOverride) {
                    s.leafHead = *g_nativeSilverLeafHeadOverride;
                } else if (!g_options.leafHeadPath.empty() && !g_nativeSilverRolloutOverride
                        && !g_nativeSilverRootPriorOverride && !g_nativeSilverPriorNetOverride) {
                    s.leafHead = {&g_leafHead, &g_leafHeadTrunk, g_options.leafHeadBlend,
                                  g_options.leafHeadTurnPenalty, g_options.leafHeadWinCap};
                }
                s.rolloutPrior = nullptr;
                s.rolloutPriorArgmax = nullptr;
                s.rolloutPriorArgmaxOf = nullptr;
                if (s.rolloutConfig.prior) {
                    // Research: prior playouts score with the root-prior model (or the arm's override).
                    if (g_options.rootPriorPath.empty() && !g_nativeSilverPriorNetOverride)
                        throw std::runtime_error("STS_SILVER_ROLLOUT_PRIOR requires STS_SILVER_ROOT_PRIOR");
                    s.rolloutPrior = nativeSilverPolicyPrior;
                    s.rolloutPriorArgmax = nativeSilverPolicyArgmax;
                    s.rolloutPriorArgmaxOf = nativeSilverPolicyPrior;
                    if (!g_options.playoutPolicyPath.empty()) {
                        // STS_SILVER_PLAYOUT_POLICY: the playout model's argmax every playout step (no pick cache).
                        s.rolloutPrior = [](const BattleContext &state, const std::vector<SilverSearcher::Edge> &edges) {
                            return nativeSilverPolicyPriorWith(g_playoutPolicyNet, state, edges);
                        };
                        s.rolloutPriorArgmax = nullptr;
                        s.rolloutPriorArgmaxOf = nullptr;
                    }
                }
                if (const CombatValueNet *tableNet = g_nativeSilverRolloutRootTableOverride
                        ? g_nativeSilverRolloutRootTableOverride
                        : g_options.rolloutRootTablePath.empty() ? nullptr : &rolloutRootTableNet()) {
                    nativeSilverRolloutRootTable(s.rootSearchState(), *tableNet, s.rootCardTable);
                    s.rolloutConfig.cardTable = s.rootCardTable.data();
                }
            };
            int decision = 0;
            NoProgressFingerprint previous;
            int noProgressRun = 0;
            // STS_SILVER_PLAN_COMMIT: the tree's child of the edge chosen at the previous root, when that child is a
            // decision node (no chance node after the action); null otherwise.
            SilverSearcher::Node *planNext = nullptr;
            while (bc.outcome == Outcome::UNDECIDED) {
                if (++decision > 1000) failState(gc, bc, "stall: exceeded 1000 decisions");
                if (g_onCombatDecision) g_onCombatDecision(bc);
                knowledge.reconcilePublicDrawPileCardinality(bc);
                if (knowledge.consistencyFailureCount != 0) {
                    failState(gc, bc, "knowledge tracker lost consistency");
                }

                // No-progress loop guard. Observes only the live state, so a
                // combat that never reaches the cap is unchanged.
                const auto current = NoProgressFingerprint::of(bc);
                noProgressRun = decision > 1 && current.noProgressSince(previous) ? noProgressRun + 1 : 0;
                previous = current;
                const Action endTurn(ActionType::END_TURN);
                if (g_options.loopGuardCap > 0 && noProgressRun >= g_options.loopGuardCap
                    && bc.inputState == InputState::PLAYER_NORMAL && endTurn.isValidAction(bc)) {
                    ++g_loopGuardEndTurns;
                    std::cerr << "native Silver loop guard: forced End Turn after " << noProgressRun
                              << " free no-progress decisions seed=" << gc.seed << " floor=" << bc.floorNum
                              << " turn=" << bc.turn << " decision=" << decision << '\n';
                    noProgressRun = 0;
                    agent.takeAction(bc, endTurn);
                    continue;
                }

                BattleContext root;
                if (const auto error = nativeSilverSearchRoot(bc, knowledge, root); !error.empty()) {
                    failState(gc, bc, "conversion: " + error);
                }
                const bool planContinuation = planNext != nullptr && searcher && searcher->findNode(root) == planNext;
                planNext = nullptr;
                std::int64_t inheritedVisits = prepareSearcher(searcher, root, true);
                configureSearcher(*searcher);
                // STS_SILVER_TREE_PROFILE_SCOPE=real leaves out fights under a budget override
                // (imagined OOC fights, research arms).
                ProfileScope profiling(*searcher, !(g_treeProfileRealOnly && budgetOverride));
                const auto configured = learnedStop || lockOnly || stopTrace
                    ? kNativeSilverStopCheckpoints.back() : adaptive ? kAdaptiveTotal : flatBudget;

                // Simulated actions must not reach the live knowledge tracker.
                KnowledgeObserverSuspension searching;
                std::int64_t simulations = 0;
                // A root with one legal action needs no search: commit it and keep
                // the retained graph for the next reroot. Exact-root-budget
                // contracts search every root.
                const bool skipSearch = skipSingletons && searcher->prepareRootActions() == 1;
                // Research observer only: the inherited root edges before the search (plan-commitment study).
                std::vector<NativeSilverRootView::PreEdge> preEdges;
                if (g_nativeSilverRootObserver) {
                    for (const auto &e : searcher->rootNode().edges) {
                        const bool hasQ = e.node && e.node->simulationCount > 0;
                        preEdges.push_back({e.action.bits, static_cast<std::int64_t>(e.visitCount),
                                            hasQ ? e.node->evaluationSum / e.node->simulationCount : 0.0});
                    }
                }
                const auto stepsBefore = searcher->stats.steps;
                // g_nativeSilverBudgetLadder: the played search's CPU (research only; reads the clock, nothing else).
                const bool ladderOn = !g_nativeSilverBudgetLadder.empty()
                    && wholeRunGumbel && gumbelRoot && g_nativeSilverRootObserver;
                const double ladderCpu0 = ladderOn ? threadCpuSeconds() : 0;
                // Tree profile only (#888): cost, starting graph and checkpoint reads of this search.
                const bool shape = searcher->profile != nullptr;
                nlohmann::json shapeRow = nullptr;
                double cpuBefore = 0;
                std::chrono::steady_clock::time_point wallBefore;
                nlohmann::json shapeCheckpoints = nlohmann::json::array();
                if (shape) {
                    shapeRow = {{"allocated_nodes_before", searcher->allocatedNodeCount()},
                                {"root_visits_before", searcher->rootNode().simulationCount},
                                {"room_code", stopRoomCode(gc.curRoom)}, {"act4_strong", act4Strong},
                                {"learned_stop", learnedStop}, {"reuse_cap", reuseCap}};
                    cpuBefore = threadCpuSeconds();
                    wallBefore = std::chrono::steady_clock::now();
                }
                const auto playoutsBefore = searcher->stats.rolloutPlayouts;
                const auto rolloutActionsBefore = searcher->stats.rolloutActions;
                const auto leafQValuesBefore = searcher->stats.leafQValues;
                const auto leafQForwardsBefore = searcher->stats.leafQForwards;
                // g_nativeSilverExtraLabels: a reservoir of this search's playout states (research; reads only).
                const auto &extraCfg = g_nativeSilverExtraLabels;
                const bool extrasOn = (extraCfg.nodes > 0 || extraCfg.playouts > 0) && extraCfg.sims > 0
                    && wholeRunGumbel && gumbelRoot && g_nativeSilverRootObserver && !skipSearch;
                SilverPlayoutSamples playoutReservoir;
                struct ReservoirScope {
                    SilverSearcher *s = nullptr;
                    ~ReservoirScope() { if (s) s->playoutSamples = nullptr; }
                } reservoirScope;
                const std::uint64_t extraSeed = nativeSilverBattleSeed(bc)
                    ^ (0xd1b54a32d192ed03ULL * static_cast<std::uint64_t>(decision + 1));
                if (extrasOn && extraCfg.playouts > 0) {
                    playoutReservoir.rng = extraSeed ^ 0x2545f4914f6cdd1dULL;
                    playoutReservoir.max = static_cast<std::size_t>(extraCfg.playouts);
                    searcher->playoutSamples = &playoutReservoir;
                    reservoirScope.s = searcher.get();
                }
                // STS_SILVER_PLAN_COMMIT: the inherited plan at a chance-free continuation root.
                int planEdge = -1;
                if (g_options.planCommit && wholeRunGumbel && planContinuation && !skipSearch && inheritedVisits > 0) {
                    ++g_planCommitEligible;
                    const auto &edges = searcher->rootNode().edges;
                    std::int64_t total = 0;
                    double bestQ = 0;
                    for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
                        const auto &e = edges[i];
                        total += e.visitCount;
                        if (e.visitCount <= 0) continue;
                        const double q = e.node && e.node->simulationCount > 0
                            ? e.node->evaluationSum / e.node->simulationCount : -1e300;
                        if (planEdge < 0 || e.visitCount > edges[planEdge].visitCount
                                || (e.visitCount == edges[planEdge].visitCount && q > bestQ)) {
                            planEdge = i;
                            bestQ = q;
                        }
                    }
                    if (planEdge >= 0 && static_cast<double>(edges[planEdge].visitCount)
                            < g_options.planCommitMinShare * static_cast<double>(total))
                        planEdge = -1;
                }
                try {
                    if (skipSearch) {
                        ++g_singletonSkips;
                    } else if (planEdge >= 0) {
                        searcher->commitRootEdge(planEdge);
                        ++g_planCommits;
                        g_planCommitUnspent += flatBudget;
                    } else if (learnedStop || lockOnly || stopTrace) {
                        // Checkpointed search. The trace runs every checkpoint
                        // (the full-budget leader is the label); the learned
                        // policy stops at the first strict lock or low risk,
                        // the lock-only policy at the first strict lock.
                        // One-action roots are searched only under exact-root
                        // budgets and never stop early.
                        const bool eligible = searcher->prepareRootActions() > 1;
                        const auto budget = kNativeSilverStopCheckpoints.back();
                        const int room = stopRoomCode(gc.curRoom);
                        StopTrack track;
                        for (const auto checkpoint : kNativeSilverStopCheckpoints) {
                            searcher->search(checkpoint - simulations);
                            simulations = checkpoint;
                            if (shape) {
                                const auto snap = searcher->treeSnapshot();
                                nlohmann::json pvEnd = nullptr;
                                for (const auto &t : snap.firstEndTurns)
                                    if (t.onPv) pvEnd = {t.visits, t.children, t.observable, t.draws};
                                shapeCheckpoints.push_back({{"simulations", checkpoint},
                                    {"allocated_nodes", snap.allocatedNodes},
                                    {"reachable_nodes", snap.reachableDecisionNodes + snap.reachableChanceNodes},
                                    {"first_end_turn_nodes", snap.firstEndTurns.size()},
                                    {"pv_end_turn", pvEnd}});
                            }
                            const auto x = stopFeatures(*searcher, inheritedVisits, checkpoint, budget,
                                bc.turn, gc.act, room, track);
                            if (stopTrace) {
                                traceStopCheckpoint(gc, combatId, decision, x, SilverSearcher::translateAction(
                                    searcher->bestAction(), searcher->rootSearchState(), bc));
                            } else if (checkpoint < budget && eligible) {
                                if (x[kStopLock] > 0) {
                                    ++g_learnedStops;
                                    ++g_nativeSilverCombatStats.lockStops;
                                    break;
                                }
                                if (!lockOnly && nativeSilverStopModelRisk(x) < g_options.learnedStopThreshold) {
                                    ++g_learnedStops;
                                    ++g_nativeSilverCombatStats.modelStops;
                                    break;
                                }
                            }
                        }
                        // Boss extension: a root that reached the 10k budget
                        // unstopped continues in 10k steps to the boss cap,
                        // until the leader is strictly locked against that cap.
                        if (learnedStop && !budgetOverride && eligible && simulations == budget
                            && gc.curRoom == Room::BOSS && g_options.learnedStopBossMax > budget) {
                            const auto cap = g_options.learnedStopBossMax;
                            while (simulations < cap) {
                                StopTrack extension;
                                const auto x = stopFeatures(*searcher, inheritedVisits, simulations, cap,
                                    bc.turn, gc.act, room, extension);
                                if (x[kStopLock] > 0) break;
                                const auto next = std::min(simulations + budget, cap);
                                searcher->search(next - simulations);
                                simulations = next;
                            }
                        }
                    } else if (adaptive) {
                        searcher->search(kAdaptiveInitial);
                        simulations = kAdaptiveInitial;
                        const bool retained = inheritedVisits > 0;
                        const bool stop = retained && searcher->rootNode().edges.size() > 1
                            && searcher->topTwoVisitShareGap() >= g_options.topGap;
                        if (!stop) {
                            searcher->search(kAdaptiveTotal - kAdaptiveInitial);
                            simulations = kAdaptiveTotal;
                        }
                    } else if (gumbelRoot) {
                        // STS_SILVER_GUMBEL_STOP_TRACE: rows at each halving boundary, written after the search
                        // with the final choice. The observer only reads the tree.
                        // STS_SILVER_GUMBEL_LEARNED_STOP: the policy reads the row the observer just built.
                        const bool gumbelTrace = wholeRunGumbel && !g_options.gumbelStopTrace.empty();
                        const bool gumbelStop = wholeRunGumbel && g_options.gumbelLearnedStop;
                        std::vector<GumbelStopRow> gumbelRows;
                        StopTrack gumbelTrack;
                        const double gumbelCpu0 = gumbelTrace || gumbelStop ? threadCpuSeconds() : 0;
                        if (gumbelTrace || gumbelStop) {
                            searcher->gumbelBoundaryObserver = [&](const SilverSearcher::GumbelBoundary &b) {
                                GumbelStopRow r;
                                r.cpuSeconds = threadCpuSeconds() - gumbelCpu0;
                                r.boundary = b.phase;
                                r.phases = b.phases;
                                r.candidates = static_cast<int>(b.ranked.size());
                                r.spent = b.spent;
                                const auto &edges = searcher->rootNode().edges;
                                const auto &prior = searcher->rootPrior;
                                const bool hasPrior = prior.size() == edges.size();
                                r.leader = b.ranked[0];
                                r.runnerUp = b.ranked.size() > 1 ? b.ranked[1] : -1;
                                r.leaderScore = b.scores[r.leader];
                                r.runnerUpScore = r.runnerUp >= 0 ? b.scores[r.runnerUp] : r.leaderScore;
                                r.leaderQ = std::isnan(b.q[r.leader]) ? 0 : b.q[r.leader];
                                r.runnerUpQ = r.runnerUp >= 0 && !std::isnan(b.q[r.runnerUp]) ? b.q[r.runnerUp] : 0;
                                r.qValid = r.runnerUp >= 0 && !std::isnan(b.q[r.leader]) && !std::isnan(b.q[r.runnerUp]);
                                r.leaderVisits = edges[r.leader].visitCount;
                                r.runnerUpVisits = r.runnerUp >= 0 ? edges[r.runnerUp].visitCount : 0;
                                for (const int c : b.ranked) r.candidateVisits += edges[c].visitCount;
                                r.leaderPrior = hasPrior ? prior[r.leader] : -1;
                                r.runnerUpPrior = hasPrior && r.runnerUp >= 0 ? prior[r.runnerUp] : -1;
                                r.x = stopFeatures(*searcher, inheritedVisits, b.spent, flatBudget, bc.turn, gc.act,
                                    stopRoomCode(gc.curRoom), gumbelTrack);
                                if (!gumbelRows.empty() && gumbelRows.back().leader == r.leader) {
                                    r.leaderSame = true;
                                    r.leaderStreak = gumbelRows.back().leaderStreak + 1;
                                }
                                gumbelRows.push_back(r);
                            };
                        }
                        if (gumbelStop) {
                            searcher->gumbelStopPolicy = [&](const SilverSearcher::GumbelBoundary &) {
                                auto &r = gumbelRows.back();
                                const auto f = gumbelStopFeatures(r, flatBudget,
                                    static_cast<int>(searcher->rootNode().edges.size()), inheritedVisits, gc.act,
                                    stopRoomCode(gc.curRoom), bc.turn);
                                r.stopRisk = nativeSilverGumbelStopModelRisk(f);
                                return r.stopRisk < g_options.gumbelLearnedStopThreshold;
                            };
                        }
                        struct ObserverReset {
                            SilverSearcher &s;
                            ~ObserverReset() { s.gumbelBoundaryObserver = nullptr; s.gumbelStopPolicy = nullptr; }
                        } observerReset{*searcher};
                        simulations = searcher->searchGumbelRoot(flatBudget, *gumbelRoot,
                            nativeSilverBattleSeed(bc) ^ (0x9e3779b97f4a7c15ULL * static_cast<std::uint64_t>(decision + 1)));
                        if (gumbelTrace) {
                            const int mb = g_options.gumbelRootMaxBackup;
                            traceGumbelStopRoot(gc, bc, combatId, decision, *searcher, gumbelRoot->k, mb,
                                inheritedVisits, flatBudget, simulations, threadCpuSeconds() - gumbelCpu0, gumbelRows);
                        }
                        ++g_nativeSilverCombatStats.gumbelRoots;
                        if (wholeRunGumbel) {
                            ++g_wholeRunGumbelRoots;
                            g_wholeRunGumbelSims += simulations;
                            if (gumbelStop && !gumbelRows.empty() && gumbelRows.back().stopRisk >= 0
                                    && gumbelRows.back().stopRisk < g_options.gumbelLearnedStopThreshold) {
                                ++g_wholeRunGumbelStops;
                                g_wholeRunGumbelStopSims += flatBudget - simulations;
                            }
                        }
                    } else {
                        searcher->search(flatBudget);
                        simulations = flatBudget;
                    }
                } catch (const std::exception &e) {
                    if (searcher->profile) writeTreeProfile(gc, bc, decision, combatId, *searcher, profiling.data,
                        inheritedVisits, configured, skipSearch, nullptr, e.what());
                    throw;
                }
                g_simulations += simulations;
                ++g_decisions;
                ++g_nativeSilverCombatStats.decisions;
                g_nativeSilverCombatStats.simulations += simulations;
                if (!skipSearch) {
                    const std::int64_t steps = static_cast<std::int64_t>(searcher->stats.steps - stepsBefore);
                    auto &stats = g_nativeSilverCombatStats;
                    stats.searchSteps += steps;
                    stats.minRootSteps = stats.minRootSteps < 0 ? steps : std::min(stats.minRootSteps, steps);
                    stats.maxRootSteps = std::max(stats.maxRootSteps, steps);
                    stats.rolloutPlayouts += searcher->stats.rolloutPlayouts - playoutsBefore;
                    stats.rolloutActions += searcher->stats.rolloutActions - rolloutActionsBefore;
                    stats.leafQValues += searcher->stats.leafQValues - leafQValuesBefore;
                    stats.leafQForwards += searcher->stats.leafQForwards - leafQForwardsBefore;
                    g_leafQValues += searcher->stats.leafQValues - leafQValuesBefore;
                    g_leafQForwards += searcher->stats.leafQForwards - leafQForwardsBefore;
                }
                agent.simulationCountTotal += simulations;
                // g_nativeSilverBudgetLadder: fresh searches of this root at each ladder budget; they read copies of
                // the root only, and the played searcher is not touched.
                std::vector<NativeSilverRootView::LadderPick> ladder;
                double mainCpu = -1;
                if (ladderOn && !skipSearch && searcher->rootNode().edges.size() > 1) {
                    mainCpu = threadCpuSeconds() - ladderCpu0;
                    const auto &mainEdges = searcher->rootNode().edges;
                    for (std::size_t li = 0; li < g_nativeSilverBudgetLadder.size(); ++li) {
                        const std::int64_t b = g_nativeSilverBudgetLadder[li];
                        std::unique_ptr<SilverSearcher> shadow;
                        prepareSearcher(shadow, root, false);
                        configureSearcher(*shadow);
                        shadow->leafSamples = nullptr;
                        shadow->outcomes = nullptr;
                        const double c0 = threadCpuSeconds();
                        const std::uint64_t salt = 0xb5ad4eceda1ce2a9ULL * static_cast<std::uint64_t>(li + 1);
                        const std::int64_t sims = shadow->searchGumbelRoot(b, *gumbelRoot,
                            nativeSilverBattleSeed(bc) ^ (0x9e3779b97f4a7c15ULL * static_cast<std::uint64_t>(decision + 1))
                            ^ salt);
                        const double cpu = threadCpuSeconds() - c0;
                        // Match on the live state up to search-equivalent card copies: the rerooted played tree and the
                        // fresh search can expand different copies of the same card. Exact bits are tried first.
                        const auto pick = SilverSearcher::translateAction(
                            shadow->bestAction(), shadow->rootSearchState(), bc);
                        int edge = -1;
                        for (int pass = 0; pass < 2 && edge < 0; ++pass)
                            for (std::size_t e = 0; e < mainEdges.size(); ++e) {
                                const auto mine = SilverSearcher::translateAction(
                                    mainEdges[e].action, searcher->rootSearchState(), bc);
                                if (pass == 0 ? mine.bits == pick.bits
                                              : SilverSearcher::actionsEquivalentOn(mine, pick, bc)) {
                                    edge = static_cast<int>(e);
                                    break;
                                }
                            }
                        ladder.push_back({b, edge, sims, cpu});
                    }
                }
                // g_nativeSilverExtraLabels: label interior tree nodes and sampled playout states by fresh searches.
                searcher->playoutSamples = nullptr;
                reservoirScope.s = nullptr;
                std::vector<NativeSilverRootView::ExtraLabel> extras;
                if (extrasOn && searcher->rootNode().edges.size() > 1) {
                    std::uint64_t pick = extraSeed;
                    const auto next = [&pick]() {
                        std::uint64_t z = (pick += 0x9e3779b97f4a7c15ULL);
                        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
                        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
                        return z ^ (z >> 31);
                    };
                    struct Candidate { BattleContext state; int source; int depth; int step; std::int64_t visits;
                                       std::vector<NativeSilverRootView::ExtraLabel::TreeEdge> edges; };
                    std::vector<Candidate> chosen;
                    if (extraCfg.nodes > 0) {
                        // Interior decision nodes in breadth-first order from the root (a transposition graph:
                        // each node once), then a uniform draw without replacement.
                        std::vector<std::pair<const SilverSearcher::Node *, int>> frontier{{&searcher->rootNode(), 0}};
                        std::vector<std::pair<const SilverSearcher::Node *, int>> found;
                        std::unordered_set<const SilverSearcher::Node *> seen{&searcher->rootNode()};
                        const auto visit = [&seen](const SilverSearcher::Node *n) { return seen.insert(n).second; };
                        for (std::size_t f = 0; f < frontier.size() && seen.size() < 200000; ++f) {
                            const auto [node, depth] = frontier[f];
                            for (const auto &e : node->edges) {
                                if (!e.node) continue;
                                std::vector<const SilverSearcher::Node *> children;
                                if (e.node->isRandomNode) {
                                    if (!visit(e.node)) continue;
                                    for (const auto &o : e.node->edges)
                                        if (o.node && !o.node->isRandomNode) children.push_back(o.node);
                                } else {
                                    children.push_back(e.node);
                                }
                                for (const auto *c : children) {
                                    if (!visit(c)) continue;
                                    frontier.push_back({c, depth + 1});
                                    if (c->state && c->simulationCount >= extraCfg.minVisits && c->edges.size() > 1
                                            && c->state->outcome == Outcome::UNDECIDED
                                            && c->state->inputState == InputState::PLAYER_NORMAL)
                                        found.push_back({c, depth + 1});
                                }
                            }
                        }
                        const int mb = searcher->maxBackupMinVisits;
                        for (int k = 0; k < extraCfg.nodes && !found.empty(); ++k) {
                            const std::size_t j = next() % found.size();
                            const auto [node, depth] = found[j];
                            found[j] = found.back();
                            found.pop_back();
                            std::vector<NativeSilverRootView::ExtraLabel::TreeEdge> te;
                            for (std::size_t i = 0; i < node->edges.size(); ++i) {
                                const auto &e = node->edges[i];
                                NativeSilverRootView::ExtraLabel::TreeEdge t;
                                t.bits = e.action.bits;
                                t.visits = e.visitCount;
                                t.childSims = e.node ? e.node->simulationCount : 0;
                                t.hasQ = e.node && e.node->simulationCount > 0;
                                if (t.hasQ) {
                                    t.q = e.node->evaluationSum / e.node->simulationCount;
                                    t.hasBacked = mb > 0;
                                    t.qBacked = mb > 0 && e.node->hasBackedValue && e.node->simulationCount >= mb
                                        ? e.node->backedValue : t.q;
                                }
                                t.hasPrior = node->prior.size() == node->edges.size();
                                if (t.hasPrior) t.prior = node->prior[i];
                                te.push_back(t);
                            }
                            chosen.push_back({*node->state, 0, depth, 0, node->simulationCount, std::move(te)});
                        }
                    }
                    for (const auto &p : playoutReservoir.samples)
                        chosen.push_back({p.state, 1, p.treeDepth, p.playoutStep, 0, {}});
                    for (std::size_t ci = 0; ci < chosen.size(); ++ci) {
                        auto &c = chosen[ci];
                        std::unique_ptr<SilverSearcher> shadow;
                        prepareSearcher(shadow, c.state, false);
                        configureSearcher(*shadow);
                        shadow->leafSamples = nullptr;
                        shadow->outcomes = nullptr;
                        if (shadow->prepareRootActions() <= 1) continue;
                        const double c0 = threadCpuSeconds();
                        const std::uint64_t salt = 0x6a09e667f3bcc909ULL * static_cast<std::uint64_t>(ci + 1);
                        const std::int64_t sims = shadow->searchGumbelRoot(extraCfg.sims, *gumbelRoot,
                                                                           extraSeed ^ salt);
                        NativeSilverRootView::ExtraLabel x;
                        x.source = c.source;
                        x.depth = c.depth;
                        x.playoutStep = c.step;
                        x.nodeVisits = c.visits;
                        x.treeEdges = std::move(c.edges);
                        x.sims = sims;
                        x.cpu = threadCpuSeconds() - c0;
                        x.label = std::shared_ptr<const SilverSearcher>(std::move(shadow));
                        extras.push_back(std::move(x));
                    }
                }
                searching.resume();

                const auto action = SilverSearcher::translateAction(
                    searcher->bestAction(), searcher->rootSearchState(), bc);
                if (!action.isValidAction(bc)) {
                    failState(gc, bc, "selected action is not valid on the live state");
                }
                if (g_options.planCommit && wholeRunGumbel) {
                    const auto chosen = searcher->bestAction();
                    for (const auto &e : searcher->rootNode().edges)
                        if (e.action.bits == chosen.bits) {
                            if (e.node && !e.node->isRandomNode) planNext = e.node;
                            break;
                        }
                }
                traceUselessAction(gc, bc, decision, *searcher, action, configured, simulations);
                tracePublicAction(gc, bc, knowledge, decision, *searcher, action,
                                  inheritedVisits, configured, simulations);
                if (g_nativeSilverRootObserver) {
                    KnowledgeObserverSuspension observing;
                    g_nativeSilverRootObserver({gc, bc, *searcher, decision, inheritedVisits, simulations,
                                                skipSearch, action, &preEdges,
                                                ladder.empty() ? nullptr : &ladder, mainCpu,
                                                extras.empty() ? nullptr : &extras});
                }
                if (searcher->profile) {
                    shapeRow["cpu_seconds"] = threadCpuSeconds() - cpuBefore;
                    shapeRow["wall_seconds"] = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - wallBefore).count();
                    shapeRow["simulations"] = simulations;
                    shapeRow["checkpoints"] = shapeCheckpoints;
                    shapeRow.update(treeShape(*searcher, profiling.data));
                    writeTreeProfile(gc, bc, decision, combatId, *searcher, profiling.data,
                        inheritedVisits, configured, skipSearch, action.bits, {}, shapeRow);
                }
                agent.takeAction(bc, action);
            }
        }

    }

    std::uint64_t nativeSilverBattleSeed(const BattleContext &bc) {
        std::uint64_t x = bc.seed ^ (static_cast<std::uint64_t>(bc.floorNum) << 32);
        x ^= 0x9e3779b97f4a7c15ULL + (x << 6) + (x >> 2);
        return x;
    }

    // The search view of the live state. The draw pile becomes the player's
    // information set (known bottom, unknown multiset, known top), or stays
    // concrete when its whole order is observed (Frozen Eye). The RNG streams
    // are replaced by public ones: the live streams determine the real future
    // (monster rolls, generated cards) and must never reach the search.
    //
    // Under Runic Dome the concrete rolled intents are hidden too: each
    // monster gets the public pre-roll move history and misc info from the
    // knowledge tracker, and the rolls still to happen are left pending so
    // the search samples them when the move is used or queried. Returns an
    // empty string, or why the live view cannot be represented.
    std::string nativeSilverSearchRoot(const BattleContext &live, const CombatKnowledgeState &knowledge,
                           BattleContext &root) {
        root = live;
        root.intentsHidden=knowledge.hiddenMonsterIntents;
        if(!knowledge.hiddenMonsterIntents) {
            // Visible constructor damage is an exact public scalar. Its raw
            // simulation metadata is irrelevant to the canonical public root.
            for(auto &m:root.monsters.arr) {
                m.latentDamageMask=0; m.latentDamageMaterialized=false;
            }
        }
        const auto view = makeSilverDrawPileObservation(live, knowledge);
        if (!view.fullOrderObserved) {
            root.cards.drawPile.assignInformationState(view.knownBottom, view.unknown, view.knownTop);
        }
        if (knowledge.hiddenMonsterIntents) {
            root.intentsHidden = true;
            for (int i = 0; i < root.monsters.monsterCount; ++i) {
                Monster &m = root.monsters.arr[i];
                if (m.idx < 0) continue;
                if (!knowledge.hasPublicMonsterState[i]) {
                    return "missing public hidden-intent state for monster " + std::to_string(i);
                }
                m.moveHistory[0] = static_cast<MMID>(knowledge.publicMonsterMoveHistory[i][0]);
                m.moveHistory[1] = static_cast<MMID>(knowledge.publicMonsterMoveHistory[i][1]);
                m.occupantGeneration = knowledge.monsterOccupantGeneration[i];
                m.latentDamageMask = knowledge.latentDamageMasks[i];
                m.latentDamageMaterialized = false;
                m.miscInfo = m.latentDamageMask ? 0 : knowledge.publicMonsterMiscInfo[i];
                m.pendingMoveRolls = knowledge.pendingHiddenIntentRolls[i];
                m.pendingRollInputs = knowledge.pendingHiddenIntentInputs[i];
                m.pendingRollInputHistory = knowledge.pendingHiddenIntentInputHistory[i];
                if (m.pendingRollInputHistory.size() == 1) m.pendingRollInputHistory.clear();
                m.pendingAttackPredicates = knowledge.pendingAttackPredicates[i];
                m.pendingDirectMoveChoice = 0;
                if (knowledge.hasUnrepresentableHiddenIntent[i]) {
                    // Looter/Mugger choose their next move directly after a Mug.
                    if (m.id == MonsterId::LOOTER && m.moveHistory[0] == MMID::LOOTER_MUG) {
                        m.pendingDirectMoveChoice = 1;
                    } else if (m.id == MonsterId::MUGGER && m.moveHistory[0] == MMID::MUGGER_MUG) {
                        m.pendingDirectMoveChoice = 2;
                    } else {
                        return "unsupported hidden direct intent for monster " + std::to_string(i);
                    }
                }
            }
        }
        if (const auto &planner = g_nativeSilverPlannerSeedOverride) {
            root.seed = *planner;   // SilverSearcher seeds its rollouts from root.seed
            seedSearchRng(root, nativeSilverBattleSeed(root));
        } else {
            seedSearchRng(root, nativeSilverBattleSeed(live));
        }
        return {};
    }

    bool nativeSilverCombatNetPriorOn() {
        const bool on = g_nativeSilverCombatNetPriorOverride.value_or(g_options.combatNetPrior);
        if (on && !g_combatNetPrior.loaded())
            throw std::runtime_error("the combat net prior requires STS_SILVER_COMBATNET_PRIOR_MODEL");
        return on;
    }

    std::vector<double> nativeSilverCombatNetRootPrior(const SilverSearcher &searcher) {
        // One forward pass per root (CombatTokNet: the root's wire and its edges' semantic actions).
        ++g_nativeSilverCombatStats.combatNetPriors;
        ++g_ctnRootForwards;
        return nativeSilverCombatNetPolicy(searcher.rootSearchState(), searcher.searchContext(),
                                           searcher.rootNode().edges);
    }

    std::vector<double> nativeSilverCombatNetPolicy(const BattleContext &state, const SilverSearchContext &context,
                                                    const std::vector<SilverSearcher::Edge> &edges) {
        thread_local CombatTokInputs in;
        thread_local CombatTokOutputs out;
        const auto boss = g_combatNetBoss.find(static_cast<int>(state.encounter));
        const CombatTokNet &net = boss != g_combatNetBoss.end() ? *boss->second : g_combatNetPrior;
        combatTokEncodeRoot(state, context, edges, in);
        net.forward(in, out);
        const double temp = g_nativeSilverCombatNetPriorTempOverride.value_or(g_options.combatNetPriorTemp);
        double top = -INFINITY;
        for (float v : out.logits) top = std::max(top, static_cast<double>(v) / temp);
        std::vector<double> prior(out.logits.size());
        double total = 0;
        for (std::size_t i = 0; i < prior.size(); ++i) {
            prior[i] = std::exp(static_cast<double>(out.logits[i]) / temp - top);
            total += prior[i];
        }
        for (auto &p : prior) p /= total;
        return prior;
    }

    std::vector<double> nativeSilverRootPrior(SilverSearcher &searcher) {
        if (g_nativeSilverRootPriorOverride == false) return {};
        if (!g_nativeSilverRootPriorOverride && g_options.rootPriorOverrideOnly) return {};
        if (g_nativeSilverRootPriorOverride == true && g_options.rootPriorPath.empty())
            throw std::runtime_error("root prior override requires STS_SILVER_ROOT_PRIOR");
        if (g_options.rootPriorPath.empty() || searcher.prepareRootActions() < 2) return {};
        return nativeSilverPolicyPrior(searcher.rootSearchState(), searcher.rootNode().edges);
    }

    std::vector<double> nativeSilverPolicyPrior(const BattleContext &state,
                                                const std::vector<SilverSearcher::Edge> &edges) {
        return nativeSilverPolicyPriorWith(
            g_nativeSilverPriorNetOverride ? *g_nativeSilverPriorNetOverride : g_rootPriorNet, state, edges);
    }

    namespace {
        // Scores of the distinct edges of `state` (edges with bit-identical action blocks and target are
        // scored once): scores[distinctOf[i]] is edge i's logit (MLP) or margin (tree ensemble).
        struct PriorScores {
            std::vector<int> distinctOf;
            std::vector<double> scores;
            bool mlp = false;
        };
        // The net's input for `state` and `edges`: the state block, the distinct action blocks with their target
        // slots and every edge's distinct index (PriorScores::distinctOf), in per-thread buffers.
        struct PriorInput {
            std::vector<float> features, actions;
            std::vector<std::uint16_t> touched;   // `features` is written only by combatExtractFeaturesReuse
            std::vector<int> targets;
            int distinct = 0;
            double t0 = 0;   // NativeSilverPriorTiming start
        };
        PriorInput &preparePolicyInput(const CombatValueNet &net, const BattleContext &state,
                                       const std::vector<SilverSearcher::Edge> &edges, PriorScores &out) {
            thread_local PriorInput in;
            in.t0 = g_nativeSilverPriorTiming ? threadCpuSeconds() : 0;
            const bool mlp = net.isPolicyMlp;
            const int stateCount = combatFeatureCount();
            const int actionCount = combatPolicyFeatureCount() - stateCount;
            const int n = static_cast<int>(edges.size());
            in.features.resize(stateCount);
            combatExtractFeaturesReuse(state, in.features.data(), in.touched);
            in.actions.resize(static_cast<std::size_t>(n) * actionCount);
            out.distinctOf.resize(n);
            in.targets.resize(n);
            int distinct = 0;
            for (int i = 0; i < n; ++i) {
                float *block = in.actions.data() + static_cast<std::size_t>(distinct) * actionCount;
                combatFillActionFeatures(state, edges[i].action, block);
                const int target = mlp ? combatActionTargetSlot(state, edges[i].action) : -1;
                int match = 0;
                while (match < distinct && (in.targets[match] != target
                           || std::memcmp(in.actions.data() + static_cast<std::size_t>(match) * actionCount,
                                          block, sizeof(float) * actionCount) != 0)) ++match;
                out.distinctOf[i] = match;
                if (match == distinct) in.targets[distinct++] = target;
            }
            in.distinct = distinct;
            out.mlp = mlp;
            return in;
        }
        void evaluatePolicyInput(const CombatValueNet &net, PriorInput &in, PriorScores &out) {
            NativeSilverPriorTiming *timing = g_nativeSilverPriorTiming;
            const int distinct = in.distinct;
            out.scores.resize(distinct);
            const double t1 = timing ? threadCpuSeconds() : 0;
            if (out.mlp) {
                // The state's nonzero features from the extractor's touched list (no scan of all features).
                thread_local std::vector<std::uint16_t> nonzero;
                nonzero.resize(in.features.size());
                const int count = combatNonzeroStateFeatures(in.features.data(), in.touched, nonzero.data());
                net.predictPolicyMlp(in.features.data(), nonzero.data(), count, in.actions.data(), in.targets.data(),
                                     distinct, out.scores.data());
                if (timing) {
                    timing->featureSeconds += t1 - in.t0;
                    timing->mlpSeconds += threadCpuSeconds() - t1;
                    ++timing->calls;
                    timing->edges += distinct;
                }
            } else {
                net.predictPolicyActions(in.features.data(), in.actions.data(), distinct, out.scores.data());
            }
        }
        const PriorScores &scorePolicyEdges(const CombatValueNet &net, const BattleContext &state,
                                            const std::vector<SilverSearcher::Edge> &edges) {
            thread_local PriorScores out;
            evaluatePolicyInput(net, preparePolicyInput(net, state, edges, out), out);
            return out;
        }
        // The first edge with the largest score.
        int policyArgmax(const PriorScores &ps, int n) {
            int best = 0;
            double bestScore = ps.scores[ps.distinctOf[0]];
            for (int i = 1; i < n; ++i) {
                const double v = ps.scores[ps.distinctOf[i]];
                if (v > bestScore) { bestScore = v; best = i; }
            }
            return best;
        }

        // Exact prior-playout pick cache (issue #1051, STS_SILVER_PRIOR_PICK_CACHE): the policy MLP's argmax edge
        // keyed by a 128-bit fingerprint of the MLP's whole input (net, state block, distinct action blocks,
        // targets and each edge's distinct index), so a hit returns the edge the MLP would pick, and play is
        // unchanged up to a fingerprint collision (120 of the 128 bits are compared: ~2^-120 per pair of inputs).
        // 4-way buckets of 16-byte slots (16 MB per thread at the default 2^20), allocated at first use, per thread,
        // never cleared: every entry stays valid, so lifetime and eviction affect only the hit rate.
        struct PriorPickCache {
            struct Slot { std::uint64_t a = 0, b = 0; };   // b's low 8 bits hold the pick + 1 (0 = empty)
            struct Free { void operator()(Slot *p) const { std::free(p); } };
            std::unique_ptr<Slot[], Free> slots;
            int log2 = 0;
            NativeSilverPriorPickCacheStats stats;
            // 2^log2 empty slots, 2 MB aligned and advised as huge pages (a lookup is one random access).
            void allocate(int lg) {
                const std::size_t bytes = std::max<std::size_t>(sizeof(Slot) << lg, std::size_t{1} << 21);
                void *p = std::aligned_alloc(std::size_t{1} << 21, bytes);
                if (!p) throw std::bad_alloc();
#ifdef MADV_HUGEPAGE
                madvise(p, bytes, MADV_HUGEPAGE);
#endif
                std::memset(p, 0, bytes);
                slots.reset(static_cast<Slot *>(p));
                log2 = lg;
            }
        };
        thread_local PriorPickCache t_priorPickCache;

        // The fingerprint of the MLP input preparePolicyInput left in `in` for `n` edges: the state block's words
        // (combatStateFingerprint, indices < 2^16) plus one tagged word per nonzero action-block entry, per
        // distinct target and per edge's distinct index, and the edge count; then the net's load id. Tags (bits
        // 48-63) keep the word kinds apart. False when the state block has no fingerprint.
        bool priorInputFingerprint(const CombatValueNet &net, const PriorInput &in, const PriorScores &ps, int n,
                                   std::uint64_t &a, std::uint64_t &b) {
            a = 0;
            b = 0;
            if (!combatStateFingerprint(in.features.data(), in.touched, a, b)) return false;
            auto add = [&](std::uint64_t w) { a += combatFingerprintMixA(w); b += combatFingerprintMixB(w); };
            const int actionCount = combatPolicyFeatureCount() - combatFeatureCount();
            const auto *words = reinterpret_cast<const std::uint32_t *>(in.actions.data());
            for (int d = 0; d < in.distinct; ++d) {
                for (int k = 0; k < actionCount; ++k) {
                    const std::uint32_t bits = words[static_cast<std::size_t>(d) * actionCount + k];
                    if (bits) add((std::uint64_t{1} << 48) | (static_cast<std::uint64_t>(d) << 40)
                                  | (static_cast<std::uint64_t>(k) << 32) | bits);
                }
                add((std::uint64_t{2} << 48) | (static_cast<std::uint64_t>(d) << 32)
                    | static_cast<std::uint32_t>(in.targets[d]));
            }
            for (int i = 0; i < n; ++i)
                add((std::uint64_t{3} << 48) | (static_cast<std::uint64_t>(i) << 32)
                    | static_cast<std::uint32_t>(ps.distinctOf[i]));
            add((std::uint64_t{4} << 48) | static_cast<std::uint32_t>(n));
            // The edge kernel (#1052): FMA and exact logits can pick different edges, and setPolicyMlpFma can switch
            // kernels within a process.
            add((std::uint64_t{5} << 48) | (policyMlpFmaActive() ? 1u : 0u));
            const std::uint64_t netWord = net.policyMlpLoadId;   // deterministic, unlike the net's address
            a = combatFingerprintMixA(a ^ netWord);
            b = combatFingerprintMixB(b + netWord);
            return true;
        }
    }

    NativeSilverPriorPickCacheStats nativeSilverPriorPickCacheStats() { return t_priorPickCache.stats; }

    std::vector<double> nativeSilverPolicyPriorWith(const CombatValueNet &net, const BattleContext &state,
                                                    const std::vector<SilverSearcher::Edge> &edges) {
        // The state block is extracted once; edges with bit-identical action
        // blocks (e.g. two copies of a card) are scored once. Same values as
        // predictVec per edge (CombatValueNet::predictPolicyActions).
        // A combat_policy_mlp_v1 model (or a per-thread override) also keys
        // edges by target slot and normalizes logits with a softmax.
        const PriorScores &ps = scorePolicyEdges(net, state, edges);
        const auto &scores = ps.scores;
        const auto &distinctOf = ps.distinctOf;
        const int n = static_cast<int>(edges.size());
        const int distinct = static_cast<int>(scores.size());
        if (ps.mlp) {
            double top = scores[0];
            for (int d = 1; d < distinct; ++d) top = std::max(top, scores[d]);
            std::vector<double> prior;
            prior.reserve(edges.size());
            double total = 0;
            for (int i = 0; i < n; ++i) {
                const double p = std::exp(scores[distinctOf[i]] - top);
                prior.push_back(p);
                total += p;
            }
            for (auto &p : prior) p /= total;
            return prior;
        }
        std::vector<double> prior;
        prior.reserve(edges.size());
        double total = 0;
        for (int i = 0; i < n; ++i) {
            // Trained with cross-entropy on root visit shares: sigmoid(margin).
            const double p = 1.0 / (1.0 + std::exp(-scores[distinctOf[i]]));
            prior.push_back(p);
            total += p;
        }
        for (auto &p : prior) p /= total;
        return prior;
    }

    int nativeSilverPolicyArgmax(const BattleContext &state, const std::vector<SilverSearcher::Edge> &edges) {
        const CombatValueNet &net = g_nativeSilverPriorNetOverride ? *g_nativeSilverPriorNetOverride : g_rootPriorNet;
        if (!net.isPolicyMlp) {
            const auto prior = nativeSilverPolicyPriorWith(net, state, edges);
            return static_cast<int>(std::max_element(prior.begin(), prior.end()) - prior.begin());
        }
        // The first edge with the largest logit. The softmax nativeSilverPolicyPrior normalizes with is
        // strictly increasing in the logit (exp of logit - top over a total >= 1; float logits that differ
        // stay apart in double), so this is std::max_element of that prior without the exp and division.
        const int n = static_cast<int>(edges.size());
        thread_local PriorScores ps;
        PriorInput &in = preparePolicyInput(net, state, edges, ps);
        PriorPickCache &cache = t_priorPickCache;
        const int log2 = g_options.priorPickCacheLog2;
        std::uint64_t a = 0, b = 0;
        if (log2 <= 0 || n > 255 || !priorInputFingerprint(net, in, ps, n, a, b)) {
            evaluatePolicyInput(net, in, ps);
            return policyArgmax(ps, n);
        }
        if (cache.log2 != log2) cache.allocate(log2);
        ++cache.stats.lookups;
        b &= ~std::uint64_t{0xff};
        auto *bucket = cache.slots.get() + (a & ((std::size_t{1} << log2) - 4));
        for (int w = 0; w < 4; ++w) {
            if (bucket[w].a == a && (bucket[w].b & ~std::uint64_t{0xff}) == b && (bucket[w].b & 0xff)) {
                ++cache.stats.hits;
                return static_cast<int>(bucket[w].b & 0xff) - 1;
            }
        }
        evaluatePolicyInput(net, in, ps);
        const int best = policyArgmax(ps, n);
        int way = static_cast<int>(a >> 62);   // replaced when the bucket is full
        for (int w = 0; w < 4; ++w) if (!(bucket[w].b & 0xff)) { way = w; break; }
        bucket[way] = {a, b | static_cast<std::uint64_t>(best + 1)};
        return best;
    }

    void nativeSilverRolloutRootTable(const BattleContext &state, const CombatValueNet &net, std::vector<int> &table) {
        // Every distinct (card id, upgraded) in hand, draw and discard pile is scored once as
        // "play it now" at the root state, aimed where the rollout aims it (attacks: lowest-HP
        // monster, other targeted cards: highest HP). Cards first seen inside a playout keep
        // their ADR-0040 entry, shifted by the mean gap between the two scales on the scored cards.
        constexpr int kEntries = 372 * 2;
        table.assign(kSilverRolloutCardTableG6, kSilverRolloutCardTableG6 + kEntries);
        int lowHp = -1, highHp = -1;
        for (int i = 0; i < state.monsters.monsterCount; ++i) {
            const auto &m = state.monsters.arr[i];
            if (!m.isTargetable()) continue;
            if (lowHp < 0 || m.curHp < state.monsters.arr[lowHp].curHp) lowHp = i;
            if (highHp < 0 || m.curHp > state.monsters.arr[highHp].curHp) highHp = i;
        }
        const int stateCount = combatFeatureCount();
        const int actionCount = combatPolicyFeatureCount() - stateCount;
        thread_local std::vector<float> features, actions;
        thread_local std::vector<int> keys, targets;
        thread_local std::vector<double> scores;
        features.resize(stateCount);
        combatExtractFeatures(state, features.data());
        keys.clear();
        targets.clear();
        std::bitset<kEntries> seen;
        auto add = [&](CardInstance c, bool inHand) {
            if (!inHand) c.costForTurn = c.cost;   // a pile copy's turn cost is stale
            const int id = static_cast<int>(c.getId());
            if (id < 0 || id >= 372) return;
            const int key = id * 2 + (c.isUpgraded() ? 1 : 0);
            if (seen.test(key)) return;
            seen.set(key);
            const int target = !c.requiresTarget() ? -1 : c.getType() == CardType::ATTACK ? lowHp : highHp;
            actions.resize(static_cast<std::size_t>(keys.size() + 1) * actionCount);
            combatFillCardPlayFeatures(state, c, target,
                                       actions.data() + static_cast<std::size_t>(keys.size()) * actionCount);
            keys.push_back(key);
            targets.push_back(target);
        };
        for (int i = 0; i < state.cards.cardsInHand; ++i) add(state.cards.hand[i], true);
        for (const auto &c : state.cards.drawPile) add(c, false);
        for (const auto &c : state.cards.discardPile) add(c, false);
        const int n = static_cast<int>(keys.size());
        if (n == 0) return;
        scores.resize(n);
        net.predictPolicyMlp(features.data(), actions.data(), targets.data(), n, scores.data());
        double shift = 0;
        for (int i = 0; i < n; ++i) shift += -scores[i] * 1000.0 - kSilverRolloutCardTableG6[keys[i]];
        shift /= n;
        for (int k = 0; k < kEntries; ++k) table[k] = static_cast<int>(std::lround(table[k] + shift));
        for (int i = 0; i < n; ++i) table[keys[i]] = static_cast<int>(std::lround(-scores[i] * 1000.0));
    }

    const std::string &nativeSilverRootPriorPath() {
        return g_options.rootPriorPath;
    }

    int nativeSilverTreePriorMinVisits() {
        return g_options.treePriorMinVisits;
    }

    double nativeSilverRootPriorWeight() {
        return g_options.rootPriorWeight;
    }

    bool nativeSilverBackendInstalled() {
        return g_options.installed;
    }

    bool nativeSilverAdaptiveEnabled() {
        return g_options.adaptive;
    }

    double nativeSilverAdaptiveTopGap() {
        return g_options.topGap;
    }

    bool nativeSilverExactRootBudgets() {
        return g_options.exactRootBudgets;
    }

    bool nativeSilverSearchesSingletonRoots() {
        return g_options.exactRootBudgets || g_options.searchSingletonRoots;
    }

    std::int64_t nativeSilverReuseCap() {
        return static_cast<std::int64_t>(g_options.reuseCap);
    }

    std::int64_t nativeSilverAct4HeartBudget() {
        return g_options.act4HeartBudget;
    }

    bool nativeSilverAct4Strong() {
        return g_options.act4Strong && g_options.learnedStop && g_options.stopTrace.empty()
            && !g_options.rootPriorPath.empty() && !g_options.rootPriorOverrideOnly;
    }

    const char *const kNativeSilverStopFeatureNames[kStopFeatureCount] = {
        "checkpoint", "inherited_visits", "fresh_root", "legal_actions", "top_share",
        "second_share", "gap_share", "entropy", "q_gap", "q_gap_valid", "root_visits",
        "turn", "act", "room", "leader_same", "leader_streak", "rho", "lock",
        "gap_share_delta", "top_share_delta", "q_gap_delta", "entropy_delta",
    };

    NativeSilverLeafSettings nativeSilverLeafSettings() {
        const auto &rollout = SilverSearcher::envRolloutConfig();
        const char *table = !rollout.cardTable ? "hand_written"
            : rollout.cardTable == kSilverRolloutCardTableG6 ? "g6_builtin" : "file";
        return {g_options.finalFightLeaf, g_options.noLossPotionCredit, g_options.relicHealLeaf,
                g_options.a20BossHealFix, g_options.escapePenalty, g_options.eliteEscapePenalty,
                table, rollout.uniform, rollout.perLeaf, rollout.zeroCostCap, rollout.actionCap,
                g_options.rolloutRootTablePath,
                g_options.priorPlayoutBossElite && !g_options.rootPriorPath.empty() && !g_options.rootPriorOverrideOnly,
                g_options.priorPlayoutElite, g_options.leafHeadPath, g_options.leafHeadTrunkPath,
                g_options.leafHeadBlend, g_options.leafHeadTurnPenalty, g_options.leafHeadWinCap,
                nativeSilverAct4Strong()};
    }

    bool nativeSilverLearnedStopEnabled() {
        return g_options.learnedStop;
    }

    double nativeSilverLearnedStopThreshold() {
        return g_options.learnedStopThreshold;
    }

    bool nativeSilverLearnedStopBossFallback() {
        return g_options.learnedStopBossFallback;
    }

    std::int64_t nativeSilverLearnedStopBossMax() {
        return g_options.learnedStopBossMax;
    }

    std::int64_t nativeSilverLearnedStops() {
        return g_learnedStops.load();
    }

    thread_local NativeSilverCombatStats g_nativeSilverCombatStats;
    thread_local std::optional<SilverSearcher::RolloutConfig> g_nativeSilverRolloutOverride;
    thread_local std::optional<int> g_nativeSilverMaxBackupOverride;
    thread_local std::optional<std::size_t> g_nativeSilverReuseCapOverride;
    thread_local std::optional<int> g_nativeSilverRolloutsPerLeafOverride;
    thread_local std::optional<SilverSearcher::GumbelRoot> g_nativeSilverGumbelRootOverride;
    thread_local std::optional<SilverSearcher::LeafHead> g_nativeSilverLeafHeadOverride;
    thread_local std::optional<NativeSilverBudgetOverride> g_nativeSilverBudgetOverride;
    thread_local std::optional<bool> g_nativeSilverPriorPlayoutEliteOverride;
    thread_local std::optional<double> g_nativeSilverPotionWeightOverride;
    thread_local std::optional<bool> g_nativeSilverRootPriorOverride;
    thread_local std::optional<bool> g_nativeSilverCombatNetPriorOverride;
    thread_local std::optional<int> g_nativeSilverLeafQNetOverride;
    thread_local std::optional<double> g_nativeSilverCombatNetPriorTempOverride;
    thread_local std::optional<int> g_nativeSilverTreePriorOverride;
    thread_local std::optional<double> g_nativeSilverPriorWeightOverride;
    thread_local bool g_nativeSilverRootPriorBonusOff = false;
    thread_local const CombatValueNet *g_nativeSilverPriorNetOverride = nullptr;
    thread_local const CombatValueNet *g_nativeSilverRolloutRootTableOverride = nullptr;
    thread_local std::optional<bool> g_nativeSilverFinalFightLeafOverride;
    thread_local std::optional<NativeSilverSearchParams> g_nativeSilverSearchParamOverride;
    thread_local std::optional<std::uint64_t> g_nativeSilverPlannerSeedOverride;
    thread_local std::function<void(const NativeSilverRootView &)> g_nativeSilverRootObserver;
    thread_local SilverLeafSamples *g_nativeSilverLeafSamples = nullptr;
    thread_local std::vector<std::int64_t> g_nativeSilverBudgetLadder;
    thread_local NativeSilverExtraLabels g_nativeSilverExtraLabels;
    thread_local NativeSilverPriorTiming *g_nativeSilverPriorTiming = nullptr;
    thread_local SilverOutcomeCapture *g_nativeSilverOutcomeCapture = nullptr;

    NativeSilverTotals nativeSilverTotals() {
        return {g_combats.load(), g_decisions.load(), g_simulations.load(), g_reroots.load(), g_freshRoots.load(),
                g_singletonSkips.load(), g_equivalentCopyReroots.load()};
    }

}
