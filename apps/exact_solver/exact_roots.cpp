// exact_combat_solver roots: Silver roots of real elite and boss fights (research tooling;
// see apps/exact_combat_solver.cpp).
#include "exact_solver.h"

namespace {

    // ---- roots: Silver roots of real elite and boss fights (one_combat endgamerootgen) ----

    // The recorder's snapshot back into the search root (as its round-trip check does).
    BattleContext restoreRoot(const json &j) {
        const std::string hex = j.at("state");
        std::vector<std::uint8_t> bytes(hex.size() / 2);
        for (std::size_t i = 0; i < bytes.size(); ++i)
            bytes[i] = static_cast<std::uint8_t>(std::stoi(hex.substr(2 * i, 2), nullptr, 16));
        BattleContext bc = deserializeBattleContext(bytes.data(), bytes.size());
        const auto &x = j.at("extras");
        bc.energyWasted = x.at("energyWasted"); bc.cardsDrawn = x.at("cardsDrawn");
        bc.miscBits = std::bitset<32>(x.at("miscBits").get<unsigned long>());
        bc.smokeBombUsed = x.at("smokeBombUsed"); bc.monsterTurnIdx = x.at("monsterTurnIdx");
        bc.endTurnQueued = x.at("endTurnQueued"); bc.turnHasEnded = x.at("turnHasEnded");
        bc.skipMonsterTurn = x.at("skipMonsterTurn"); bc.intentsHidden = x.at("intentsHidden");
        bc.haveUsedDiscoveryAction = x.at("haveUsedDiscoveryAction");
        if (!j.at("drawConcrete").get<bool>()) {
            const std::vector<CardInstance> all(bc.cards.drawPile.begin(), bc.cards.drawPile.end());
            const int bottom = j.at("drawKnownBottom"), top = j.at("drawKnownTop");
            bc.cards.drawPile.assignInformationState(
                std::vector<CardInstance>(all.begin(), all.begin() + bottom),
                std::vector<CardInstance>(all.begin() + bottom, all.end() - top),
                std::vector<CardInstance>(all.end() - top, all.end()));
        }
        if (bc.turn != j.at("turn").get<int>() || bc.player.curHp != j.at("hp").get<int>()
                || bc.cards.cardsInHand != j.at("handSize").get<int>())
            throw std::runtime_error("roots: the snapshot does not decode to the recorded root");
        return bc;
    }

    sts::search::SilverSearchContext contextOf(const json &c) {
        sts::search::SilverSearchContext x;
        x.act = c.at("act"); x.actBossRoom = c.at("actBossRoom"); x.omamoriCharged = c.at("omamoriCharged");
        x.eliteRewards = c.at("eliteRewards"); x.finalBossBinary = c.at("finalBossBinary");
        x.finalFightLeaf = c.at("finalFightLeaf"); x.actHealFollows = c.at("actHealFollows");
        x.noLossPotionCredit = c.at("noLossPotionCredit"); x.relicHealLeaf = c.at("relicHealLeaf");
        x.escapeForfeitsRun = c.at("escapeForfeitsRun");
        return x;
    }

    void weightsOf(const json &w, sts::search::SilverEvalWeights &x) {
        x.winBonus = w.at("winBonus"); x.potionWeight = w.at("potionWeight");
        x.victoryTurnPenalty = w.at("victoryTurnPenalty"); x.monsterDamageWeight = w.at("monsterDamageWeight");
        x.aliveWeight = w.at("aliveWeight"); x.energyWasteWeight = w.at("energyWasteWeight");
        x.drawWeight = w.at("drawWeight"); x.turnSurvivalWeight = w.at("turnSurvivalWeight");
        x.goldWeight = w.at("goldWeight"); x.maxHpWeight = w.at("maxHpWeight"); x.parasitePenalty = w.at("parasitePenalty");
        x.escapePenalty = w.at("escapePenalty"); x.eliteEscapePenalty = w.at("eliteEscapePenalty");
        x.potionTypeWeightsOn = w.at("potionTypeWeightsOn");
        const auto types = w.at("potionTypeWeights").get<std::vector<double>>();
        for (std::size_t i = 0; i < types.size() && i < x.potionTypeWeights.size(); ++i) x.potionTypeWeights[i] = types[i];
        x.concaveHpK = w.at("concaveHpK");
    }

}

namespace exact_solver_detail {

    // exact_combat_solver roots IN.jsonl OUT.jsonl [options]: every recorded root of the
    // selected turns (--to-end: turns before the fight's last turn, default 0,1) solved through
    // --horizon more turns (default 0: the root's own turn) under --objective win (Silver's
    // victory score, 0 for a loss; the default) or hp (end HP, 0 for a loss). Two passes per
    // root: a fight still undecided past the horizon is worth 0 (the lower pass) or the
    // general upper bound (the upper pass), so each action gets a proven interval [lo, hi]
    // of its value under optimal play. --objective survive is exact in one pass: the
    // probability of a win or of still being alive past the horizon (lo = hi). Ending the
    // horizon's last turn enumerates no chance event its leaves cannot see (--collapse all,
    // the default; draws: only its draws; none). One JSON line per root.
    int rootsMain(int argc, char **argv) {
        if (argc < 4) {
            std::cerr << "usage: exact_combat_solver roots IN.jsonl OUT.jsonl [--horizon H] [--to-end 0,1]"
                         " [--objective win|hp|survive] [--rooms ELITE,BOSS] [--max-states N] [--time-limit S] [--skip N]"
                         " [--take N] [--verify-memo] [--no-canonical-draws] [--collapse all|draws|none] [--no-bounds]"
                         " [--policy-lower P] [--explain INDEX]\n";
            return 2;
        }
        std::ifstream in(argv[2]);
        if (!in) throw std::runtime_error(std::string("cannot open ") + argv[2]);
        std::ofstream out(argv[3], std::ios::app);
        if (!out) throw std::runtime_error(std::string("cannot open ") + argv[3]);
        int horizon = 0, policyLower = 0;
        std::vector<int> toEnd{0, 1};
        std::vector<std::string> rooms{"ELITE", "BOSS"};
        bool hpObjective = false, surviveObjective = false, verify = false, canonicalOff = false, boundsOff = false;
        std::string collapse = "all";
        std::int64_t maxStates = 12'000'000, skip = 0, take = -1, explainIndex = -1;
        double timeLimit = 600;
        for (int i = 4; i < argc; ++i) {
            const std::string arg = argv[i];
            auto value = [&]() -> std::string {
                if (i + 1 >= argc) throw std::invalid_argument(arg + " needs a value");
                return argv[++i];
            };
            if (arg == "--horizon") horizon = std::stoi(value());
            else if (arg == "--to-end") {
                toEnd.clear();
                std::stringstream list(value());
                for (std::string item; std::getline(list, item, ',');) toEnd.push_back(std::stoi(item));
            } else if (arg == "--rooms") {
                rooms.clear();
                std::stringstream list(value());
                for (std::string item; std::getline(list, item, ',');) rooms.push_back(item);
            } else if (arg == "--objective") {
                const auto v = value();
                if (v != "win" && v != "hp" && v != "survive") throw std::invalid_argument("--objective win|hp|survive");
                hpObjective = v == "hp";
                surviveObjective = v == "survive";
            } else if (arg == "--max-states") maxStates = std::stoll(value());
            else if (arg == "--time-limit") timeLimit = std::stod(value());
            else if (arg == "--skip") skip = std::stoll(value());
            else if (arg == "--take") take = std::stoll(value());
            else if (arg == "--verify-memo") verify = true;
            else if (arg == "--no-canonical-draws") canonicalOff = true;
            else if (arg == "--collapse") {
                collapse = value();
                if (collapse != "all" && collapse != "draws" && collapse != "none")
                    throw std::invalid_argument("--collapse all|draws|none");
            } else if (arg == "--no-collapse") collapse = "none";
            else if (arg == "--no-bounds") boundsOff = true;
            else if (arg == "--explain") explainIndex = std::stoll(value());
            else if (arg == "--policy-lower") policyLower = std::stoi(value());
            else throw std::invalid_argument("unknown option " + arg);
        }
        if (surviveObjective && policyLower > 0) throw std::invalid_argument("--objective survive is exact: no --policy-lower");
        sts::search::installNativeSilverBackend();
        std::int64_t eligible = 0, solved = 0;
        for (std::string line; std::getline(in, line);) {
            if (line.empty()) continue;
            const json j = json::parse(line);
            if (j.contains("summary")) continue;
            if (std::find(toEnd.begin(), toEnd.end(), j.at("turnsToEnd").get<int>()) == toEnd.end()) continue;
            if (std::find(rooms.begin(), rooms.end(), j.at("room").get<std::string>()) == rooms.end()) continue;
            if (j.at("skipped").get<bool>() || j.at("edges").size() < 2) continue;
            const std::int64_t index = eligible++;
            if (index < skip || (take >= 0 && index >= skip + take)) continue;
            json row = {{"index", index}};
            for (const char *k : {"seed", "fight", "floor", "act", "room", "encounter", "decision", "turn", "endTurn",
                                  "turnsToEnd", "won", "endHp", "hp", "maxHp", "block", "energy", "handSize",
                                  "monstersAlive", "simulations", "inheritedVisits", "chosen", "chosenLabel"})
                row[k] = j.at(k);
            row["horizon"] = horizon;
            row["policyLower"] = policyLower;
            row["objective"] = hpObjective ? "hp" : surviveObjective ? "survive" : "win";
            row["collapse"] = collapse;
            const auto t0 = std::chrono::steady_clock::now();
            try {
                if (!j.value("roundTrip", false) || j.at("inputState").get<int>() != static_cast<int>(InputState::PLAYER_NORMAL))
                    throw std::runtime_error("unsupported: not a restorable quiet player decision");
                const BattleContext root = restoreRoot(j);
                if (!quiet(root)) throw std::runtime_error("unsupported: not a quiet player decision");
                SilverSearcher live(root, contextOf(j.at("context")));
                weightsOf(j.at("weights"), live.evalWeights);
                // Silver's playout policy of this root (its card table, block rule), for --policy-lower.
                std::vector<int> cardTable;
                if (j.contains("rollout")) {
                    const auto &r = j.at("rollout");
                    if (!r.at("cardTable").is_null()) {
                        cardTable = r.at("cardTable").get<std::vector<int>>();
                        live.rolloutConfig.cardTable = cardTable.data();
                    }
                    live.rolloutConfig.zeroCostCap = r.at("zeroCostCap");
                    live.rolloutConfig.blockRule = {r.at("blockFirstMargin").get<int>(), r.at("blockLethalCheck").get<bool>(),
                                                    r.at("blockOffset").get<int>()};
                }
                if (!hpObjective && live.evalWeights.concaveHpK != 0)
                    throw std::runtime_error("unsupported: concave HP leaf (the potion term is not monotone)");
                if (!hpObjective && live.evalWeights.potionTypeWeightsOn)
                    for (const double w : live.evalWeights.potionTypeWeights)
                        if (w < 0) throw std::runtime_error("unsupported: negative potion weight");
                std::map<std::uint32_t, json> edges;
                for (const auto &e : j.at("edges")) edges[e.at(0).get<std::uint32_t>()] = e;
                json acts = json::array();
                std::vector<double> lo, hi;
                int chosenIdx = -1;
                for (int pass = 0; pass < (surviveObjective ? 1 : 2); ++pass) {
                    const auto tp = std::chrono::steady_clock::now();
                    ExactSolver solver(root, live, hpObjective, maxStates, verify, !canonicalOff, true);
                    solver.general_ = true;
                    solver.capUpper_ = pass == 1;
                    solver.winObjective_ = !hpObjective && !surviveObjective;
                    solver.surviveObjective_ = surviveObjective;
                    solver.dropCardsDrawn_ = true;
                    solver.collapseCapDraws_ = collapse != "none";
                    solver.collapseCapAll_ = collapse == "all";
                    solver.bounds_ = !boundsOff;
                    solver.turnCap_ = root.turn + horizon;
                    if (pass == 0 && policyLower > 0) {
                        // A lower bound needs only some play: after the horizon, Silver's playout
                        // policy for policyLower more turns (exactly in expectation), then 0.
                        solver.setPolicy(root.turn + horizon + 1, live);
                        solver.turnCap_ += policyLower;
                    }
                    solver.deadline_ = tp + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                        std::chrono::duration<double>(timeLimit));
                    const auto actions = solver.actions(root);
                    if (actions.size() != edges.size()) row["edgeMismatch"] = true;
                    if (pass == 0) {
                        const auto c = solver.ceilings(root);
                        row["ceilHp"] = c.hp; row["ceilMaxHp"] = c.maxHp; row["ceilGold"] = c.gold;
                    }
                    for (std::size_t i = 0; i < actions.size(); ++i) {
                        const Val v = solver.q(root, actions[i]);
                        if (!v.exact) throw std::runtime_error("roots: a root value came back as a bound");
                        if (pass == 0) {
                            json act = {{"label", actionLabel(actions[i], root)}, {"bits", actions[i].bits}, {"lo", v.v},
                                        {"loWin", v.win}, {"loCapped", v.capped}};
                            if (auto it = edges.find(actions[i].bits); it != edges.end()) {
                                act["visits"] = it->second.at(1);
                                act["silverQ"] = it->second.at(2);
                            }
                            if (actions[i].bits == j.at("chosen").get<std::uint32_t>()) chosenIdx = static_cast<int>(i);
                            if (surviveObjective) { act["hi"] = v.v; hi.push_back(v.v); }
                            if (actions[i].getActionType() != search::ActionType::END_TURN) {
                                // What the action does by itself (its most likely outcome): block gained,
                                // monster HP and block removed, player HP change.
                                const auto outs = solver.outcomesOf(root, actions[i]);
                                if (!outs.empty()) {
                                    auto pool = [](const BattleContext &b) {
                                        int t = 0;
                                        for (int m = 0; m < b.monsters.monsterCount; ++m)
                                            if (b.monsters.arr[m].isAlive()) t += b.monsters.arr[m].curHp + b.monsters.arr[m].block;
                                        return t;
                                    };
                                    const auto &n = outs[0].state;
                                    act["dBlock"] = n.player.block - root.player.block;
                                    act["dDmg"] = pool(root) - pool(n);
                                    act["dHp"] = n.player.curHp - root.player.curHp;
                                }
                            }
                            acts.push_back(act);
                            lo.push_back(v.v);
                        } else {
                            acts[i]["hi"] = v.v;
                            acts[i]["hiCapped"] = v.capped;
                            hi.push_back(v.v);
                        }
                    }
                    if (index == explainIndex) {
                        std::cerr << "root " << index << (pass == 0 ? " lower" : " upper") << " pass, best line:\n";
                        solver.explain(root, std::cerr);
                        std::cerr << "  Silver's line:\n";
                        for (const auto &a : actions)
                            if (a.bits == j.at("chosen").get<std::uint32_t>()) {
                                auto outs = solver.outcomesOf(root, a);
                                std::cerr << "    " << actionLabel(a, root) << " (" << outs.size() << " outcomes)\n";
                                solver.explain(outs[0].state, std::cerr, 1);
                            }
                    }
                    const std::string tag = pass == 0 ? "lower" : "upper";
                    if (!solver.collapseRefused_.empty()) row["collapseRefused"] = solver.collapseRefused_;
                    row[tag + "States"] = solver.memoSize();
                    row[tag + "Replays"] = solver.replays();
                    row[tag + "Seconds"] = seconds(tp);
                }
                row["actions"] = acts;
                row["chosenIdx"] = chosenIdx;
                if (chosenIdx < 0) throw std::runtime_error("roots: Silver's action is not among the solver's actions");
                const double bestLo = *std::max_element(lo.begin(), lo.end());
                const double bestHi = *std::max_element(hi.begin(), hi.end());
                row["bestLo"] = bestLo;
                row["bestHi"] = bestHi;
                row["regretLo"] = std::max(0.0, bestLo - hi[chosenIdx]);
                row["regretHi"] = std::max(0.0, bestHi - lo[chosenIdx]);
                row["status"] = "ok";
                ++solved;
            } catch (const Infeasible &e) {
                row["status"] = std::string("infeasible: ") + e.what();
            } catch (const std::exception &e) {
                row["status"] = std::string(e.what()).rfind("unsupported", 0) == 0 ? e.what()
                                                                                    : std::string("unsupported: ") + e.what();
            }
            row["seconds"] = seconds(t0);
            out << row.dump() << '\n';
            out.flush();
        }
        std::cerr << "roots: " << solved << " solved of " << eligible << " eligible\n";
        return 0;
    }

}
