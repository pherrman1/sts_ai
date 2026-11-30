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

    namespace native_silver_detail {

        void tracePublicAction(const GameContext &gc, const BattleContext &bc,
                               const CombatKnowledgeState &knowledge, int decision,
                               const SilverSearcher &searcher, const Action &chosen,
                               std::int64_t inherited, std::int64_t configured,
                               std::int64_t completed) {
            if (g_publicTrace.empty() || !g_publicTarget
                || gc.seed != g_publicTarget->first || bc.floorNum != g_publicTarget->second) return;
            using nlohmann::json;
            json row = {{"schema", "silver_public_decision_v1"}, {"seed", std::to_string(gc.seed)},
                {"act", gc.act}, {"floor", bc.floorNum}, {"turn", bc.turn}, {"decision", decision},
                {"encounter", monsterEncounterEnumNames[int(bc.encounter)]},
                {"configured_simulations", configured}, {"completed_simulations", completed},
                {"inherited_visits", inherited}, {"root_visits", searcher.rootNode().simulationCount},
                {"selection_rule", "most_edge_visits_first_enumerated_tie"}, {"capture_valid", false}};
            try {
                // Use the same public observation boundary as the native advisor:
                // no concrete hidden draw order, live RNG, or hidden rolled intent.
                // A constant diagnostic seed keeps even replay metadata in
                // the wire independent of the run's identity and RNG state.
                const auto conversion = makeSilverBattleStateConversion(
                    bc, knowledge, makeSilverRunContext(gc), 0);
                if (!conversion.wire.valid)
                    throw std::runtime_error("public conversion: " + conversion.failureReason);
                json actions = json::array();
                for (const auto &edge : searcher.rootNode().edges) {
                    const auto live = SilverSearcher::translateAction(edge.action, searcher.rootSearchState(), bc);
                    const auto semantic = semanticFromSearchAction(bc, live);
                    const bool hasQ = edge.node && edge.node->simulationCount > 0;
                    actions.push_back({{"action", semantic}, {"fingerprint", semanticFingerprint(semantic)},
                        {"primitive_bits", live.bits}, {"selected", live == chosen},
                        {"edge_visits", edge.visitCount},
                        {"child_visits", edge.node ? edge.node->simulationCount : 0},
                        {"q", hasQ ? json(edge.node->evaluationSum / edge.node->simulationCount) : json(nullptr)}});
                }
                const auto selected = semanticFromSearchAction(bc, chosen);
                row["public_wire"] = silver_bridge::battleStateWireEnvelope(conversion.wire);
                row["legal_actions"] = std::move(actions);
                row["chosen_action"] = selected;
                row["chosen_fingerprint"] = semanticFingerprint(selected);
                row["chosen_primitive_bits"] = chosen.bits;
                row["capture_valid"] = true;
            } catch (const std::exception &error) {
                // An unsupported diagnostic is explicit and does not replace
                // the already selected legal production action.
                row.erase("public_wire"); row.erase("legal_actions");
                row["capture_error"] = error.what();
            }
            std::lock_guard<std::mutex> lock(g_uselessMutex);
            std::ofstream out(g_publicTrace, std::ios::app);
            if (!out || !(out << row.dump() << '\n'))
                throw std::runtime_error("cannot write STS_SILVER_PUBLIC_TRACE");
        }

        void traceUselessAction(const GameContext &gc, const BattleContext &bc, int decision,
                               const SilverSearcher &searcher, const Action &chosen,
                               std::int64_t configured, std::int64_t completed) {
            if (g_uselessTrace.empty()) return;
            const auto proof = proveSilverUselessBlock(bc, chosen);
            using nlohmann::json;
            json row = {{"schema", 1}, {"seed", std::to_string(gc.seed)}, {"act", gc.act},
                {"floor", bc.floorNum}, {"encounter", monsterEncounterEnumNames[int(bc.encounter)]},
                {"turn", bc.turn}, {"decision", decision}, {"chosen_action", chosen.bits},
                {"configured_simulations", configured}, {"completed_simulations", completed},
                {"provably_useless", proof.verified}, {"reason", proof.reason},
                {"proof_scope", "frozen_concrete_state_forced_end_turn"},
                {"selection_rule", "most_edge_visits_first_enumerated_tie"}};
            if (proof.verified) {
                json actions = json::array();
                double chosenQ = 0, comparatorQ = 0;
                bool hasChosenQ = false, hasComparatorQ = false;
                for (const auto &edge : searcher.rootNode().edges) {
                    const auto live = SilverSearcher::translateAction(edge.action, searcher.rootSearchState(), bc);
                    const bool hasQ = edge.node && edge.node->simulationCount > 0;
                    const double q = hasQ ? edge.node->evaluationSum / edge.node->simulationCount : 0;
                    actions.push_back({{"action", live.bits}, {"edge_visits", edge.visitCount},
                        {"child_visits", edge.node ? edge.node->simulationCount : 0},
                        {"q", hasQ ? json(q) : json(nullptr)}, {"prior", nullptr}});
                    if (live.bits == chosen.bits) { chosenQ = q; hasChosenQ = hasQ; }
                    if (live.getActionType() == ActionType::END_TURN) { comparatorQ = q; hasComparatorQ = hasQ; }
                }
                row["root_actions"] = actions;
                row["comparator_action"] = Action(ActionType::END_TURN).bits;
                row["snapshot"] = proof.snapshot;
                std::uint64_t fingerprint = 14695981039346656037ULL;
                for (const auto byte : proof.snapshot) { fingerprint ^= byte; fingerprint *= 1099511628211ULL; }
                row["snapshot_fnv1a64"] = std::to_string(fingerprint);
                row["root_loop_count"] = bc.loopCount;
                row["root_energy_wasted"] = bc.energyWasted;
                row["energy_spent"] = proof.energySpent; row["block_gained"] = proof.blockGained;
                row["energy_wasted_delta"] = proof.energyWasteDelta;
                row["extra_loop_steps"] = proof.extraLoopSteps;
                row["classification"] = !hasChosenQ || !hasComparatorQ ? "missing_q"
                    : std::abs(chosenQ - comparatorQ) <= 1e-6 ? "near_equal_q"
                    : chosenQ > comparatorQ ? "higher_q_for_useless_action" : "lower_q_but_selected";
                row["q_difference"] = hasChosenQ && hasComparatorQ ? json(chosenQ - comparatorQ) : json(nullptr);
            }
            std::lock_guard<std::mutex> lock(g_uselessMutex);
            std::ofstream out(g_uselessTrace, std::ios::app);
            if (!out || !(out << row.dump() << '\n')) throw std::runtime_error("cannot write STS_SILVER_USELESS_TRACE");
        }

    }

    namespace {

        nlohmann::json histogram(const std::map<int, std::int64_t> &counts) {
            auto result = nlohmann::json::object();
            for (const auto &[depth, count] : counts) result[std::to_string(depth)] = count;
            return result;
        }

    }

    namespace native_silver_detail {

        // Search-shape fields of a tree-profile row (#888): per-simulation
        // horizons in rounds, node growth and stop reasons, and a read of the
        // graph after the search.
        nlohmann::json treeShape(const SilverSearcher &searcher, const SilverTreeProfile &profile) {
            using nlohmann::json;
            const auto snap = searcher.treeSnapshot();
            json stops = json::object();
            for (int i = 0; i < SilverTreeProfile::STOP_COUNT; ++i)
                stops[SilverTreeProfile::stopNames[i]] = profile.stops[i];
            json pv = json::array();
            for (const auto &p : snap.pv) pv.push_back({p.actions, p.rounds, p.visits, p.endTurn});
            json endTurns = json::array();
            for (const auto &t : snap.firstEndTurns) {
                endTurns.push_back({{"stochastic", t.stochastic}, {"edge_visits", t.edgeVisits},
                    {"visits", t.visits}, {"children", t.children}, {"draws", t.draws},
                    {"observable", t.observable}, {"terminal_children", t.terminalChildren}, {"cap", t.cap},
                    {"max_child_visits", t.maxChildVisits}, {"effective_children", t.effectiveChildren},
                    {"actions_from_root", t.actionsFromRoot}, {"on_pv", t.onPv}});
            }
            return {
                {"tree_rounds", histogram(profile.treeRounds)}, {"rollout_rounds", histogram(profile.rolloutRounds)},
                {"total_rounds", histogram(profile.totalRounds)},
                {"rollout_actions", histogram(profile.rolloutActions)},
                {"stops", stops}, {"new_nodes_per_simulation", histogram(profile.newNodesPerSimulation)},
                {"expansion_decision_nodes", profile.expansionDecisionNodes},
                {"widening_decision_nodes", profile.wideningDecisionNodes},
                {"chance_nodes_created", profile.chanceNodes},
                {"widening_draws", profile.wideningDraws},
                {"widening_sibling_repeats", profile.wideningSiblingRepeats},
                {"widening_transpositions", profile.wideningTranspositions},
                {"allocated_nodes", snap.allocatedNodes}, {"allocated_chance_nodes", snap.allocatedChanceNodes},
                {"reachable_decision_nodes", snap.reachableDecisionNodes},
                {"reachable_chance_nodes", snap.reachableChanceNodes},
                {"reachable_outcome_edges", snap.reachableOutcomeEdges},
                {"reachable_action_edges", snap.reachableExpandedActionEdges},
                {"root_visits", searcher.rootNode().simulationCount},
                {"pv", pv}, {"first_end_turns", endTurns}};
        }

        void writeTreeProfile(const GameContext &gc, const BattleContext &bc, int decision,
                              std::int64_t combatId, const SilverSearcher &searcher, const SilverTreeProfile &profile,
                              std::int64_t inherited, std::int64_t configured, bool skipped,
                              const nlohmann::json &action, const std::string &error = {},
                              const nlohmann::json &search = nullptr) {
            using nlohmann::json;
            json endpoints = json::object();
            for (int i = 0; i < SilverTreeProfile::COUNT; ++i) {
                const auto &d = profile.endpoints[i];
                std::int64_t count = 0;
                for (const auto &[depth, n] : d.tree) count += n;
                endpoints[SilverTreeProfile::names[i]] = {
                    {"count", count}, {"tree_depth", histogram(d.tree)},
                    {"total_depth", histogram(d.total)}};
            }
            int enemyHp = 0;
            for (int i = 0; i < bc.monsters.monsterCount; ++i)
                if (!bc.monsters.arr[i].isDeadOrEscaped()) enemyHp += bc.monsters.arr[i].curHp;
            const json row = {
                {"schema", 1}, {"combat_id", combatId}, {"seed", std::to_string(gc.seed)}, {"act", gc.act},
                {"floor", bc.floorNum}, {"room", roomStrings[static_cast<int>(gc.curRoom)]},
                {"encounter", monsterEncounterEnumNames[static_cast<int>(bc.encounter)]},
                {"turn", bc.turn}, {"decision", decision}, {"hp", bc.player.curHp},
                {"max_hp", bc.player.maxHp}, {"enemy_hp", enemyHp},
                {"configured_simulations", configured}, {"completed_simulations", profile.completed},
                {"inherited_visits", inherited}, {"nodes", searcher.nodeCount()},
                {"root_actions", searcher.rootNode().edges.size()},
                {"singleton_skip", skipped}, {"adaptive", g_options.adaptive},
                {"heuristic_evaluations", profile.completed}, {"neural_evaluations", 0},
                {"rollout_calls", profile.rolloutCalls}, {"cycle_rollouts", profile.cycleRollouts},
                {"nonterminal_rollout_starts", profile.nonterminalRolloutStarts},
                {"descent_aborts", profile.descentAborts}, {"endpoints", endpoints},
                {"action", action}, {"error", error}, {"search", search}};
            std::lock_guard<std::mutex> lock(g_treeProfileMutex);
            g_treeProfile << row.dump() << '\n';
            g_treeProfile.flush();
            if (!g_treeProfile) throw std::runtime_error("cannot write STS_SILVER_TREE_PROFILE");
        }

        void traceStopCheckpoint(const GameContext &gc, std::int64_t combatId, int decision,
                                 const NativeSilverStopFeatures &x, const Action &leader) {
            std::lock_guard lock(g_stopTraceMutex);
            g_stopTraceFile << gc.seed << ',' << combatId << ',' << decision << ',' << gc.floorNum << ','
                << static_cast<std::int64_t>(x[kStopCheckpoint]) << ',' << leader.bits;
            for (const double v : x) g_stopTraceFile << ',' << v;
            g_stopTraceFile << '\n';
        }

        void traceGumbelStopRoot(const GameContext &gc, const BattleContext &bc, std::int64_t combatId, int decision,
                                 const SilverSearcher &searcher, int k, int maxBackup, std::int64_t inheritedVisits,
                                 std::int64_t budget, std::int64_t rootSims, double rootCpu,
                                 const std::vector<GumbelStopRow> &rows) {
            if (rows.empty()) return;
            const auto &edges = searcher.rootNode().edges;
            const int finalEdge = searcher.lastGumbelEdge();
            const auto bits = [&](int edge) -> long long {
                if (edge < 0 || edge >= static_cast<int>(edges.size())) return -1;
                return static_cast<long long>(
                    SilverSearcher::translateAction(edges[edge].action, searcher.rootSearchState(), bc).bits);
            };
            const long long finalBits = bits(finalEdge);
            std::ostringstream out;
            out.precision(17);
            for (const auto &r : rows) {
                const double total = static_cast<double>(std::max<std::int64_t>(r.candidateVisits, 1));
                out << gc.seed << ',' << combatId << ',' << decision << ',' << gc.floorNum << ',' << gc.act << ','
                    << stopRoomCode(gc.curRoom) << ',' << bc.turn << ',' << k << ',' << maxBackup << ','
                    << edges.size() << ',' << inheritedVisits << ',' << budget << ','
                    << r.boundary << ',' << r.phases << ',' << r.candidates << ',' << r.spent << ','
                    << r.cpuSeconds << ',' << rootCpu << ',' << rootSims << ','
                    << bits(r.leader) << ',' << bits(r.runnerUp) << ',' << finalBits << ','
                    << r.leader << ',' << r.runnerUp << ',' << finalEdge << ',' << (r.leader == finalEdge ? 1 : 0) << ','
                    << r.leaderScore << ',' << r.runnerUpScore << ',' << r.leaderScore - r.runnerUpScore << ','
                    << r.leaderQ << ',' << r.runnerUpQ << ',' << (r.qValid ? r.leaderQ - r.runnerUpQ : 0.0) << ','
                    << (r.qValid ? 1 : 0) << ',' << r.leaderVisits << ',' << r.runnerUpVisits << ','
                    << r.candidateVisits << ',' << static_cast<double>(r.leaderVisits) / total << ','
                    << r.leaderPrior << ',' << r.runnerUpPrior;
                for (const double v : r.x) out << ',' << v;
                out << ',' << r.stopRisk << '\n';
            }
            std::lock_guard lock(g_gumbelStopTraceMutex);
            g_gumbelStopTraceFile << out.str();
            g_gumbelStopTraceFile.flush();
        }

    }

}
