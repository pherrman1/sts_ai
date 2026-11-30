// Exact expectimax baseline for native Silver on small combats (research tooling).
//
// Built only as the exact_combat_solver target, which compiles the engine with
// -DSTS_EXACT_CHANCE (include/game/ExactChance.h): every chance event of an
// information-set search state (draws from the unknown draw pile, monster move
// rolls, any other RNG draw) is enumerated exactly instead of sampled. Nothing
// here changes any other binary.
//
// For each source seed the tool plays the A20 Ironclad first fight (the seed's
// first Act-1 encounter, starter deck, no Neow bonus) once per config with
// native Silver, on the same battle. At the first searched root it solves the
// whole fight exactly from Silver's own information-set root state (memoized,
// shared by all configs): the optimal expected value of Silver's terminal
// evaluation (SilverSearcher::scoreEndState) over the full game tree. Every
// searched root of every config is then looked up: each legal root action's Q
// value, and the win probability and expected end HP of the optimal
// continuation. One JSON line per searched root, one summary line per config.
//
// usage: exact_combat_solver COUNT START_SEED OUT.jsonl [options]
//   --configs a,b,...  (default prod,live,flatprior:2500,flatprior:10000)
//       prod       learned stop (A20 default), STS_SILVER_ROOT_PRIOR root+tree prior from the environment
//       live       flat 10,000 per root, no prior (the live advisor's search)
//       flat:N     flat N per root, no prior
//       flatprior:N flat N per root, prior from the environment
//   --turn-cap T       an undecided fight past turn T scores as Silver's loss leaf (default 8; dominance
//                      and bounds need T <= 8, where a 1-HP win still beats any loss or cap leaf); every
//                      action reports the probability `capped` of reaching it under optimal play
//   --keep-energy-waste  keep Silver's loss-score energy-waste term (and the counter in the
//                        state key); by default it is dropped, which only changes losing leaves
//   --encounter NAME   force the encounter (CULTIST, JAW_WORM, TWO_LOUSE, SMALL_SLIMES)
//   --max-states N     give up on a fight above N memoized states (default 60,000,000)
//   --objective silver|hp   value optimised by the solver (default silver; hp = end HP, 0 on death)
//   --verify-memo      keep full states and check every memo hit with equalForSearch (slow)
//   --no-canonical-draws  enumerate draw orders too (slow; a check of the canonical-draw probabilities)
//   --no-dominance     solve every end-of-turn state; by default, in fights where it is exact
//                      (dominanceSafe), an end-of-turn state is skipped when another one reachable
//                      from the same state is at least as good in player block and every monster's
//                      HP, block, Vulnerable and Weak, and equal in everything else
//   --no-bounds        no alpha pruning; by default (same fights, no potions) chance and decision
//                      nodes stop once an upper bound shows they cannot beat a sibling; every
//                      reported value stays exact
//
// exact_combat_solver roots IN.jsonl OUT.jsonl [options] (research, see rootsMain): Silver's
// recorded roots of the last turns of real A20 elite and boss fights (one_combat
// endgamerootgen), each solved through a short horizon with proven bounds on every action.

#include "exact_solver/exact_solver.h"

using namespace exact_solver_detail;

namespace {

    // Research (--leaf-heads): a value head on the frozen trunk of a combat_policy_mlp prior (SilverValueHead.h);
    // tools in the leaf-value research folder export g7f_E's own value head and the probe head to its text format.
    using LeafHead = sts::search::SilverValueHead;

    struct Config {
        std::string name;
        sts::search::NativeSilverBudgetOverride budget;
        int flatSims = 10000;
        bool prior = false;
        std::optional<double> exploration;   // "@c=X" suffix: UCB exploration X at decision and chance edges
        std::optional<int> maxBackup;        // "@mb=K" suffix: STS_SILVER_MAX_BACKUP=K for this config
    };

    Config parseConfig(const std::string &full) {
        using P = sts::search::NativeSilverBudgetOverride::Policy;
        Config c;
        c.name = full;
        std::string name = full;
        if (const auto at = name.find("@mb="); at != std::string::npos) {
            c.maxBackup = std::stoi(name.substr(at + 4));
            name = name.substr(0, at);
        }
        if (const auto at = name.find("@c="); at != std::string::npos) {
            c.exploration = std::stod(name.substr(at + 3));
            name = name.substr(0, at);
        }
        c.budget.skipSingletonRoots = true;
        if (name == "prod") { c.budget.policy = P::LearnedStop; c.prior = true; }
        else if (name == "live") { c.budget.policy = P::Flat; }
        else if (name.rfind("flat:", 0) == 0) { c.budget.policy = P::Flat; c.flatSims = std::stoi(name.substr(5)); }
        else if (name.rfind("flatprior:", 0) == 0) { c.budget.policy = P::Flat; c.flatSims = std::stoi(name.substr(10)); c.prior = true; }
        else throw std::invalid_argument("unknown config " + name);
        return c;
    }

    // Diagnostic readout of Silver's tree (the search is untouched): a decision node is
    // worth its best child among those with at least minVisits simulations, a chance node
    // the visit-weighted mean of its outcomes, anything else (and every node below
    // minVisits) its mean playout value.
    double maxBackup(const SilverSearcher::Node *n, int minVisits,
                     std::unordered_map<const SilverSearcher::Node *, double> &memo, int depth) {
        const double mean = n->evaluationSum / std::max<std::int64_t>(1, n->simulationCount);
        if (n->simulationCount < minVisits || depth > 200) return mean;
        if (auto it = memo.find(n); it != memo.end()) return it->second;
        memo[n] = mean;   // cycle guard
        double v = mean;
        if (n->isRandomNode) {
            double sum = 0, w = 0;
            for (const auto &e : n->edges) {
                if (!e.node || e.visitCount == 0) continue;
                sum += e.visitCount * maxBackup(e.node, minVisits, memo, depth + 1);
                w += e.visitCount;
            }
            if (w > 0) v = sum / w;
        } else {
            double best = -1e300;
            for (const auto &e : n->edges)
                if (e.node && e.node->simulationCount >= minVisits)
                    best = std::max(best, maxBackup(e.node, minVisits, memo, depth + 1));
            if (best > -1e300) v = best;
        }
        memo[n] = v;
        return v;
    }
    double maxBackup(const SilverSearcher::Node *n, int minVisits) {
        std::unordered_map<const SilverSearcher::Node *, double> memo;
        return maxBackup(n, minVisits, memo, 0);
    }

}

int main(int argc, char **argv) {
    try {
        if (argc > 1 && std::string(argv[1]) == "roots") return rootsMain(argc, argv);
        if (argc < 4) {
            std::cerr << "usage: exact_combat_solver COUNT START_SEED OUT.jsonl [--configs a,b,...] [--encounter NAME]"
                         " [--max-states N] [--objective silver|hp] [--keep-energy-waste] [--verify-memo]"
                         " [--no-canonical-draws] [--no-dominance] [--no-bounds]\n";
            return 2;
        }
        const int count = std::stoi(argv[1]);
        const std::uint64_t startSeed = std::stoull(argv[2]);
        std::ofstream out(argv[3], std::ios::app);
        if (!out) throw std::runtime_error(std::string("cannot open ") + argv[3]);
        std::vector<Config> configs;
        std::optional<MonsterEncounter> forced;
        std::int64_t maxStates = 60'000'000;
        bool hpObjective = false, verify = false, canonicalOff = false, keepEnergyWaste = false, noDominance = false, noBounds = false;
        bool stats = false, firstRootOnly = false, oraclePass = false, oracleOrder = false, oracleBoundsOff = false;
        bool orderDiag = false;
        int orderHeuristic = -1, oracleCap = -1;
        bool twinOrder = false;
        bool lipschitz = false, interpolate = false, endTwin = false, intentBound = false, intentCheck = false;
        bool relaxedBound = false, relaxedCheck = false, relaxedFree = false, relaxedOrder = false;
        bool abstractCheck = false, abstractOnly = false;
        double epsilon = 0;
        int turnCap = 8;
        std::vector<int> policyTurns;   // --policy-turns: k = optimal turns before the rollout policy takes over
        int policyTurnCap = 30;
        bool policyThisTurn = false;    // --policy-this-turn: the rollout policy for the root's turn, then exact
        bool policyThenExact = false;   // --policy-then-exact: each --policy-turns k also as "<variant>kT":
                                        // the rollout policy for one turn only, then the exact value
        // --leaf-oracles M,M,...: every config plays each fight once per mode, its own search valuing
        // the leaves with the abstract exact model of the fight instead of the playout (rows and
        // summaries carry the mode as "leafOracle"). none = the playout; exact = V*(leaf) (a perfect
        // value net, no playout); turn = the rollout policy to the end of the leaf's turn, then the
        // exact value of ending it (a perfect afterstate net behind a greedy finish of the turn);
        // turnstart = turn, but a leaf where no card has been played this turn gets V*(leaf);
        // blend:L = L * V* + (1 - L) * playout. A suffix @S adds a fixed N(0, S^2) error per valued
        // state (ExactSolver::noiseAt). Leaves the model cannot value keep their playout (counted).
        // head:NAME = the --leaf-heads value head NAME instead of the playout; hblend:NAME:L = L * head
        // + (1 - L) * playout. A suffix /P on either takes P points off the head's value for every turn the
        // leaf lies beyond the root (so a head cannot prefer stalling over winning now); a final +cap first
        // caps the head at the leaf's win-now value (SilverSearcher::LeafHead::winCap), +capM at win-now + M
        // points (research: how much of the cap's cost is its tightness).
        struct LeafModeSpec {
            std::string tag, mode, head;
            double noise = 0, blend = 0.5, turnPenalty = 0, winCapMargin = 0;
            bool winCap = false;
        };
        std::vector<LeafModeSpec> leafModes;
        // --leaf-heads NAME=PATH,...: value heads on the trunk of --leaf-trunk (default g7f_E);
        // --leaf-head-dump PATH writes the first 300 head-valued leaves (state block, trunk, value).
        std::map<std::string, LeafHead> leafHeads;
        std::string leafTrunkPath = "models/combat_policy_mlp_g7f_E.txt", leafHeadDump;
        // --leaf-label-dump PATH: every --leaf-label-every-th leaf of an "exact" mode (no @S) is written with its
        // state block and V* (training labels for a value head on these fights).
        std::string leafLabelDump;
        int leafLabelEvery = 40;
        // Playout variants evaluated by --policy-turns: "pol" is the production block rule;
        // --policy-block-first adds "polB" (margin 0); --policy-grid M:K:L,... adds "gM_K_L"
        // (margin M, offset K, lethal check L; M = -1 keeps block-first off).
        using BlockRule = sts::search::SilverRolloutAgent::BlockRule;
        std::vector<std::pair<std::string, BlockRule>> policyVariants{{"pol", BlockRule{}}};
        for (int i = 4; i < argc; ++i) {
            const std::string arg = argv[i];
            auto value = [&]() -> std::string {
                if (i + 1 >= argc) throw std::invalid_argument(arg + " needs a value");
                return argv[++i];
            };
            if (arg == "--configs") {
                std::stringstream list(value());
                for (std::string item; std::getline(list, item, ',');) configs.push_back(parseConfig(item));
            } else if (arg == "--encounter") forced = parseEncounter(value());
            else if (arg == "--max-states") maxStates = std::stoll(value());
            else if (arg == "--objective") {
                const auto v = value();
                if (v != "silver" && v != "hp") throw std::invalid_argument("--objective silver|hp");
                hpObjective = v == "hp";
            } else if (arg == "--verify-memo") verify = true;
            else if (arg == "--no-canonical-draws") canonicalOff = true;
            else if (arg == "--no-dominance") noDominance = true;
            else if (arg == "--no-bounds") noBounds = true;
            else if (arg == "--keep-energy-waste") keepEnergyWaste = true;
            else if (arg == "--turn-cap") turnCap = std::stoi(value());
            else if (arg == "--stats") stats = true;
            else if (arg == "--first-root-only") firstRootOnly = true;
            else if (arg == "--oracle-pass") oraclePass = true;
            else if (arg == "--oracle-order") oracleOrder = true;
            else if (arg == "--oracle-no-bounds") oracleBoundsOff = true;
            else if (arg == "--order-diag") orderDiag = true;
            else if (arg == "--oracle-cap") oracleCap = std::stoi(value());
            else if (arg == "--twin-order") twinOrder = true;
            else if (arg == "--order-lambda") g_orderLambda = std::stod(value());
            else if (arg == "--order-vuln") g_orderVuln = std::stod(value());
            else if (arg == "--order-heuristic") orderHeuristic = std::stoi(value());
            else if (arg == "--lipschitz") lipschitz = true;
            else if (arg == "--interpolate") interpolate = true;
            else if (arg == "--end-twin") endTwin = true;
            else if (arg == "--intent-bound") intentBound = true;
            else if (arg == "--intent-check") intentCheck = true;
            else if (arg == "--relaxed-bound") relaxedBound = true;
            else if (arg == "--relaxed-check") relaxedCheck = true;
            else if (arg == "--relaxed-free-draws") relaxedFree = true;
            else if (arg == "--relaxed-order") relaxedOrder = true;
            else if (arg == "--abstract-check") abstractCheck = true;
            else if (arg == "--abstract-only") abstractOnly = true;
            else if (arg == "--epsilon") epsilon = std::stod(value());
            else if (arg == "--policy-turns") {
                std::stringstream list(value());
                for (std::string item; std::getline(list, item, ',');) policyTurns.push_back(std::stoi(item));
            } else if (arg == "--policy-turn-cap") policyTurnCap = std::stoi(value());
            else if (arg == "--policy-this-turn") policyThisTurn = true;
            else if (arg == "--policy-then-exact") policyThenExact = true;
            else if (arg == "--leaf-oracles") {
                std::stringstream list(value());
                for (std::string item; std::getline(list, item, ',');) {
                    LeafModeSpec m{item, item};
                    if (const auto cap = m.mode.rfind("+cap"); cap != std::string::npos && cap > 0) {
                        m.winCap = true;
                        if (const auto margin = m.mode.substr(cap + 4); !margin.empty()) {
                            std::size_t used = 0;
                            m.winCapMargin = std::stod(margin, &used);
                            if (used != margin.size() || m.winCapMargin < 0)
                                throw std::invalid_argument("--leaf-oracles: +capM needs a margin M >= 0");
                        }
                        m.mode.resize(cap);
                    }
                    if (const auto at = m.mode.find('@'); at != std::string::npos) {
                        m.noise = std::stod(m.mode.substr(at + 1));
                        m.mode.resize(at);
                    }
                    if (const auto slash = m.mode.find('/'); slash != std::string::npos) {
                        m.turnPenalty = std::stod(m.mode.substr(slash + 1));
                        m.mode.resize(slash);
                    }
                    if (m.mode.rfind("blend:", 0) == 0) { m.blend = std::stod(m.mode.substr(6)); m.mode = "blend"; }
                    else if (m.mode.rfind("head:", 0) == 0) { m.head = m.mode.substr(5); m.mode = "head"; }
                    else if (m.mode.rfind("hblend:", 0) == 0) {
                        const auto colon = m.mode.find(':', 7);
                        if (colon == std::string::npos) throw std::invalid_argument("--leaf-oracles hblend:NAME:L");
                        m.head = m.mode.substr(7, colon - 7);
                        m.blend = std::stod(m.mode.substr(colon + 1));
                        m.mode = "hblend";
                    }
                    if (m.mode != "none" && m.mode != "exact" && m.mode != "turn" && m.mode != "turnstart" && m.mode != "blend"
                            && m.mode != "head" && m.mode != "hblend")
                        throw std::invalid_argument("--leaf-oracles items are none|exact|turn|turnstart|blend:L|head:NAME|hblend:NAME:L,"
                                                    " optionally @S (/P and +cap or +capM on a head)");
                    if (!m.head.empty() && m.noise != 0) throw std::invalid_argument("--leaf-oracles: no @S on a head");
                    if (m.head.empty() && (m.turnPenalty != 0 || m.winCap))
                        throw std::invalid_argument("--leaf-oracles: /P and +cap only on head:NAME and hblend:NAME:L");
                    leafModes.push_back(m);
                }
            }
            else if (arg == "--leaf-heads") {
                std::stringstream list(value());
                for (std::string item; std::getline(list, item, ',');) {
                    const auto eq = item.find('=');
                    if (eq == std::string::npos) throw std::invalid_argument("--leaf-heads items are NAME=PATH");
                    leafHeads[item.substr(0, eq)] = LeafHead::load(item.substr(eq + 1));
                }
            }
            else if (arg == "--leaf-trunk") leafTrunkPath = value();
            else if (arg == "--leaf-label-dump") leafLabelDump = value();
            else if (arg == "--leaf-label-every") leafLabelEvery = std::stoi(value());
            else if (arg == "--leaf-head-dump") leafHeadDump = value();
            else if (arg == "--policy-block-first") policyVariants.push_back({"polB", BlockRule{0, true, 4}});
            else if (arg == "--policy-grid") {
                std::stringstream list(value());
                for (std::string item; std::getline(list, item, ',');) {
                    BlockRule r;
                    char c1 = 0, c2 = 0;
                    int l = 1;
                    std::stringstream one(item);
                    if (!(one >> r.blockFirstMargin >> c1 >> r.blockOffset >> c2 >> l) || c1 != ':' || c2 != ':')
                        throw std::invalid_argument("--policy-grid entries are M:K:L");
                    r.blockLethalCheck = l != 0;
                    policyVariants.push_back({"g" + std::to_string(r.blockFirstMargin) + "_" + std::to_string(r.blockOffset)
                                              + "_" + std::to_string(l), r});
                }
            }
            else throw std::invalid_argument("unknown option " + arg);
        }
        if (configs.empty()) configs = {parseConfig("prod"), parseConfig("live"),
                                        parseConfig("flatprior:2500"), parseConfig("flatprior:10000")};
        sts::search::CombatValueNet leafTrunk;
        for (const auto &m : leafModes)
            if (!m.head.empty() && !leafHeads.count(m.head))
                throw std::invalid_argument("--leaf-oracles: no --leaf-heads entry " + m.head);
        if (!leafHeads.empty()) {
            if (!leafTrunk.load(leafTrunkPath) || !leafTrunk.isPolicyMlp)
                throw std::runtime_error("--leaf-trunk: cannot load a combat_policy_mlp model from " + leafTrunkPath);
            for (const auto &[name, h] : leafHeads)
                if (h.in != leafTrunk.pmH1) throw std::invalid_argument("--leaf-heads " + name + ": input width is not the trunk's h1");
        }
        std::ofstream leafDump, labelDump;
        int leafDumped = 0;
        std::int64_t labelCalls = 0;
        if (!leafHeadDump.empty()) leafDump.open(leafHeadDump);
        if (!leafLabelDump.empty()) labelDump.open(leafLabelDump);
        // A head's value of a state; feat and base keep the state block and relu(trunk base).
        std::vector<float> feat, base;
        auto headValue = [&](const BattleContext &state, const LeafHead &h) { return h.value(state, leafTrunk, feat, base); };
        const std::string objective = std::string(hpObjective ? "hp" : "silver") + (keepEnergyWaste ? "" : "-noew");
        if ((lipschitz || interpolate) && !hpObjective)
            throw std::invalid_argument("--lipschitz and --interpolate need --objective hp (Silver's value is not Lipschitz in HP)");

        sts::search::installNativeSilverBackend();
        for (const auto &c : configs)
            if (c.prior && sts::search::nativeSilverRootPriorPath().empty())
                throw std::runtime_error("config " + c.name + " needs STS_SILVER_ROOT_PRIOR (and _WEIGHT) in the environment");

        for (int n = 0; n < count; ++n) {
            const std::uint64_t seed = startSeed + static_cast<std::uint64_t>(n);
            GameContext start(CharacterClass::IRONCLAD, seed, 20);
            const MonsterEncounter encounter = forced ? *forced : start.monsterList[0];
            start.floorNum = 1;
            start.curRoom = Room::MONSTER;
            start.info.encounter = encounter;
            const std::string encounterName = monsterEncounterEnumNames[static_cast<int>(encounter)];

            // One exact solve per fight, built at the first searched root and
            // shared by every config: each config's decisions are looked up in it.
            std::unique_ptr<ExactSolver> solver;
            // Policy-evaluation solvers by (absolute switch turn, rollout card table).
            std::map<std::pair<int, std::vector<int>>, std::unique_ptr<ExactSolver>> policySolvers;
            std::string fightFailure;
            double solveSeconds = 0;
            // A solve that outgrows --max-states is dropped and retried from the
            // first root of a later turn: roots up to this turn stay unscored.
            int unsolvableThroughTurn = -1;
            json infeasibleSolves = json::array();
            // Research (--leaf-oracles): Silver's own leaves valued by the abstract exact model of
            // this fight, built from the fight's first searched root and shared by every mode.
            std::unique_ptr<ExactSolver> leafOracle;
            bool leafOracleReady = false, inLeafPlayout = false;
            std::int64_t leafCalls = 0, leafFallbacks = 0, leafCapBinds = 0;
            double leafCapCut = 0;   // summed head value the cap removed
            const LeafModeSpec *leaf = nullptr;   // the mode of the fight being played
            const Config *leafConfig = nullptr;   // and its config (--leaf-label-dump rows)
            if (!leafModes.empty()) {
                sts::search::g_silverLeafOverride = [&](SilverSearcher &searcher, BattleContext &state, double &value) {
                    if (!leaf || leaf->mode == "none" || inLeafPlayout) return false;   // the playout (also the blend's own)
                    if (!leaf->head.empty()) {
                        ++leafCalls;
                        const LeafHead &h = leafHeads.at(leaf->head);
                        double v = headValue(state, h);
                        if (h.shortfall) v = searcher.winNowValue(state) - std::max(0.0, v);
                        else if (leaf->winCap) {
                            const double cap = searcher.winNowValue(state) + leaf->winCapMargin;
                            if (v > cap) { ++leafCapBinds; leafCapCut += v - cap; v = cap; }
                        }
                        v -= leaf->turnPenalty * std::max(0, state.turn - searcher.rootSearchState().turn);
                        if (leafDump.is_open() && leafDumped < 300) {
                            json d = {{"head", leaf->head}, {"value", v}, {"turn", state.turn},
                                      {"curHp", state.player.curHp}, {"trunk", base}};
                            json nz = json::array();
                            for (int i = 0; i < static_cast<int>(feat.size()); ++i)
                                if (feat[i] != 0.f) nz.push_back({i, feat[i]});
                            d["state"] = nz;
                            leafDump << d.dump() << '\n';
                            ++leafDumped;
                        }
                        if (leaf->mode == "hblend") {
                            inLeafPlayout = true;
                            const double p = searcher.rolloutValue(state);
                            inLeafPlayout = false;
                            v = leaf->blend * v + (1 - leaf->blend) * p;
                        }
                        value = v;
                        return true;
                    }
                    if (!leafOracle) {
                        const BattleContext &r = searcher.rootSearchState();
                        leafOracle = std::make_unique<ExactSolver>(r, searcher, hpObjective, maxStates, false,
                                                                   !canonicalOff && canonicalDrawsSafe(r), !keepEnergyWaste);
                        leafOracle->turnCap_ = turnCap;
                        leafOracleReady = leafOracle->relaxedInit();
                    }
                    ++leafCalls;
                    leafOracle->leafNoise_ = leaf->noise;
                    double v = 0;
                    bool ok = false;
                    const bool playable = state.inputState == InputState::PLAYER_NORMAL
                        || state.inputState == InputState::CARD_SELECT;
                    if (leafOracleReady && playable && (leaf->mode == "turn"
                            || (leaf->mode == "turnstart" && state.player.cardsPlayedThisTurn > 0))) {
                        // The rollout policy to the end of the leaf's turn, then the exact value of ending it.
                        leafOracle->setPolicy(1 << 30, searcher);
                        const SAction next = state.inputState == InputState::PLAYER_NORMAL
                            ? leafOracle->policy_.chooseBattleCardPlay(state) : leafOracle->policy_.chooseBattleCardSelect(state);
                        ok = leafOracle->turnPolicyQ(state, next, v);
                    } else if (leafOracleReady) {
                        ok = leafOracle->abstractValue(state, v);
                        if (ok && labelDump.is_open() && leaf->mode == "exact" && leaf->noise == 0
                                && ++labelCalls % leafLabelEvery == 0) {
                            std::vector<float> x(sts::search::combatFeatureCount(), 0.f);
                            sts::search::combatExtractFeatures(state, x.data());
                            json nz = json::array();
                            for (int i = 0; i < static_cast<int>(x.size()); ++i)
                                if (x[i] != 0.f) nz.push_back({i, x[i]});
                            labelDump << json{{"seed", seed}, {"encounter", encounterName},
                                              {"config", leafConfig ? leafConfig->name : ""}, {"turn", state.turn},
                                              {"played", state.player.cardsPlayedThisTurn},
                                              {"input", static_cast<int>(state.inputState)}, {"v", v},
                                              {"state", nz}}.dump() << '\n';
                        }
                        if (ok) v += leafOracle->noiseAt(state);
                    }
                    if (!ok) { ++leafFallbacks; return false; }
                    if (leaf->mode == "blend") {
                        inLeafPlayout = true;
                        const double p = searcher.rolloutValue(state);
                        inLeafPlayout = false;
                        v = leaf->blend * v + (1 - leaf->blend) * p;
                    }
                    value = v;
                    return true;
                };
            }
            const std::vector<LeafModeSpec> modes = leafModes.empty() ? std::vector<LeafModeSpec>{LeafModeSpec{}} : leafModes;
            for (const auto &config : configs) for (const auto &mode : modes) {
                if (!fightFailure.empty()) break;
                leaf = &mode;
                leafConfig = &config;
                sts::search::g_nativeSilverBudgetOverride = config.budget;
                sts::search::g_nativeSilverMaxBackupOverride = config.maxBackup;
                sts::search::g_nativeSilverSearchParamOverride.reset();
                if (config.exploration) {
                    sts::search::NativeSilverSearchParams params;
                    params.exploration = params.explorationChance = *config.exploration;
                    sts::search::g_nativeSilverSearchParamOverride = params;
                }
                if (config.prior) sts::search::g_nativeSilverRootPriorOverride.reset();
                else sts::search::g_nativeSilverRootPriorOverride = false;
                int searchedRoots = 0, optimalRoots = 0, unscoredRoots = 0;
                double regretSum = 0, hpLossSum = 0, winLossSum = 0;
                const auto fightStart = std::chrono::steady_clock::now();
                bool firstRootDone = false;
                sts::search::g_nativeSilverRootObserver = [&](const sts::search::NativeSilverRootView &view) {
                    if (view.skipped || !fightFailure.empty()) return;
                    if (firstRootOnly && firstRootDone) return;
                    const SilverSearcher &searcher = view.searcher;
                    const BattleContext &root = searcher.rootSearchState();
                    if (root.turn <= unsolvableThroughTurn) { ++unscoredRoots; return; }
                    try {
                        if (!solver) {
                            solver = std::make_unique<ExactSolver>(root, searcher, hpObjective, maxStates, verify,
                                                                   !canonicalOff && canonicalDrawsSafe(root), !keepEnergyWaste);
                            // --oracle-cap: the first solve runs at a smaller cap and only orders the second
                            // (iterative deepening); the reported Q values are then the first solve's.
                            solver->turnCap_ = oracleCap >= 0 ? oracleCap : turnCap;
                            solver->stats_ = stats;
                            solver->orderHeuristic_ = orderHeuristic;
                            solver->twinOrder_ = twinOrder;
                            solver->eps_ = epsilon;
                            // Energy left over is not compared, so the energy-waste term must be off.
                            const bool safe = !keepEnergyWaste && dominanceSafe(root) && solver->monotone();
                            solver->prune_ = !noDominance && safe;
                            solver->bounds_ = !noBounds && safe && root.potionCount == 0
                                && searcher.evalWeights.victoryTurnPenalty >= 0;
                            // The HP-twin rules rest on the same gate (HP changes nothing but death, and never rises).
                            solver->lipschitz_ = lipschitz && solver->bounds_;
                            solver->interpolate_ = interpolate && solver->bounds_;
                            solver->endTwin_ = (endTwin || lipschitz) && solver->bounds_;
                            solver->intentBound_ = intentBound && solver->bounds_;
                            solver->intentCheck_ = intentCheck && solver->bounds_;
                            if ((relaxedBound || relaxedCheck || relaxedOrder || abstractCheck || abstractOnly) && solver->bounds_) {
                                solver->relaxedFreeDraws_ = relaxedFree;
                                if (solver->relaxedInit()) {
                                    solver->relaxedBound_ = relaxedBound;
                                    solver->relaxedCheck_ = relaxedCheck;
                                    solver->relaxedOrder_ = relaxedOrder;
                                    solver->abstractCheck_ = abstractCheck;
                                } else {
                                    std::cerr << "relaxed bound: this fight is not modelled; flag ignored\n";
                                }
                            }
                        }
                        const auto t0 = std::chrono::steady_clock::now();
                        const auto &edges = searcher.rootNode().edges;
                        const SAction chosen = searcher.bestAction();
                        json acts = json::array();
                        double best = -1e300;
                        int bestIdx = -1, chosenIdx = -1;
                        std::vector<Val> qs;
                        // Research: every root action's value from the abstract exact recursion, from fresh tables.
                        json qAbstract = json::array();
                        double abstractRootSeconds = 0;
                        if ((abstractCheck || abstractOnly) && solver->relaxedReady()) {
                            const auto ta = std::chrono::steady_clock::now();
                            for (const auto &e : edges) {
                                double qa = 0;
                                qAbstract.push_back(solver->abstractQ(root, e.action, qa) ? json(qa) : json(nullptr));
                            }
                            abstractRootSeconds = seconds(ta);
                        }
                        if (abstractOnly && qAbstract.size() != edges.size())
                            throw std::runtime_error("--abstract-only: this fight is not modelled");
                        for (std::size_t i = 0; i < edges.size(); ++i) {
                            Val v;
                            if (abstractOnly) {
                                if (qAbstract[i].is_null()) throw std::runtime_error("--abstract-only: a root action is not modelled");
                                v.v = qAbstract[i].get<double>();
                                v.score = v.hp = v.win = v.capped = -1;   // not tracked by the recursion
                            } else {
                                v = solver->q(root, edges[i].action);
                            }
                            if (!v.exact) throw std::runtime_error("exact solver: a root value came back as a bound");
                            qs.push_back(v);
                            if (v.v > best) { best = v.v; bestIdx = static_cast<int>(i); }
                            if (edges[i].action == chosen) chosenIdx = static_cast<int>(i);
                            json act = {{"label", actionLabel(edges[i].action, root)}, {"q", v.v}, {"score", v.score},
                                        {"hp", v.hp}, {"win", v.win}, {"capped", v.capped},
                                        {"visits", edges[i].visitCount}};
                            if (edges[i].node && edges[i].node->simulationCount > 0) {
                                act["silverQ"] = edges[i].node->evaluationSum / edges[i].node->simulationCount;
                                for (const int k : {8, 32, 128}) act["silverMaxQ" + std::to_string(k)] = maxBackup(edges[i].node, k);
                            }
                            acts.push_back(act);
                        }
                        for (const int k : policyTurns) for (std::size_t variant = 0; variant < policyVariants.size(); ++variant)
                        for (const bool exactTail : {false, true}) {
                            if (exactTail && !policyThenExact) continue;
                            if (exactTail && !solver->relaxedReady()) throw std::runtime_error("--policy-then-exact: this fight is not modelled");
                            const auto &[variantName, rule] = policyVariants[variant];
                            const int from = root.turn + k;
                            std::vector<int> table;
                            if (searcher.rolloutConfig.cardTable)
                                table.assign(searcher.rolloutConfig.cardTable, searcher.rolloutConfig.cardTable + 372 * 2);
                            table.push_back(static_cast<int>(variant) + (exactTail ? 1000 : 0));   // part of the solver key only
                            // A per-root rollout table (prod) changes the policy at every root: keep
                            // only solvers whose table is the current one, or memory grows per root.
                            for (auto it = policySolvers.begin(); it != policySolvers.end();)
                                it = std::equal(table.begin(), table.end() - 1, it->first.second.begin(),
                                                it->first.second.end() - 1) ? std::next(it) : policySolvers.erase(it);
                            auto &ps = policySolvers[{from, table}];
                            if (!ps) {
                                ps = std::make_unique<ExactSolver>(root, searcher, hpObjective, maxStates, false,
                                                                   !canonicalOff && canonicalDrawsSafe(root), !keepEnergyWaste);
                                ps->turnCap_ = policyTurnCap;
                                ps->setPolicy(from, searcher);
                                ps->policy_.blockRule = rule;
                                if (exactTail) {
                                    ps->exactFromTurn_ = from + 1;
                                    ps->exactSource_ = solver.get();
                                }
                            }
                            for (std::size_t i = 0; i < edges.size(); ++i) {
                                const Val v = ps->q(root, edges[i].action);
                                const std::string tag = variantName + std::to_string(k) + (exactTail ? "T" : "");
                                acts[i][tag] = v.v;
                                acts[i][tag + "Hp"] = v.hp;
                                acts[i][tag + "Win"] = v.win;
                                acts[i][tag + "Capped"] = v.capped;
                            }
                        }
                        // "<variant>T": the variant's playout policy for the rest of the root's turn, then the
                        // abstract exact value (the headroom of a perfect turn-start leaf behind a greedy turn).
                        if (policyThisTurn) {
                            if (!solver->relaxedReady()) throw std::runtime_error("--policy-this-turn: this fight is not modelled");
                            for (const auto &[variantName, rule] : policyVariants) {
                                solver->setPolicy(1 << 30, searcher);   // this root's card table; the solver itself stays optimal
                                solver->policy_.blockRule = rule;
                                for (std::size_t i = 0; i < edges.size(); ++i) {
                                    double v = 0;
                                    acts[i][variantName + "T"] = solver->turnPolicyQ(root, edges[i].action, v) ? json(v) : json(nullptr);
                                }
                            }
                        }
                        solveSeconds += seconds(t0);
                        if (chosenIdx < 0) throw std::runtime_error("Silver's chosen action is not a root edge");
                        json row = {{"seed", seed}, {"config", config.name}, {"objective", objective},
                                    {"encounter", encounterName}, {"decision", view.decision}, {"turn", root.turn},
                                    {"hp", root.player.curHp}, {"energy", root.player.energy},
                                    {"simulations", view.simulations}, {"inheritedVisits", view.inheritedVisits},
                                    {"actions", acts}, {"chosen", chosenIdx}, {"best", bestIdx},
                                    {"regret", best - qs[chosenIdx].v}, {"optimal", qs[chosenIdx].v >= best - 1e-9},
                                    {"states", solver->states()}};
                        if (verify) row["verifiedHits"] = solver->verifiedHits();
                        if (!leafModes.empty()) row["leafOracle"] = mode.tag;
                        if (!mode.head.empty()) row["headRoot"] = headValue(root, leafHeads.at(mode.head));   // vs max q: the head's level error
                        if (!qAbstract.empty()) {
                            row["qAbstract"] = qAbstract;
                            row["abstractRootSeconds"] = abstractRootSeconds;
                            row["abstractOnly"] = abstractOnly;
                        }
                        row["solveSecondsSoFar"] = solveSeconds;
                        if (stats && !firstRootDone) {
                            ExactSolver::SolutionStats opt, all;
                            solver->solutionGraph(root, opt);
                            std::vector<SAction> rootActs;
                            for (const auto &e : edges) rootActs.push_back(e.action);
                            solver->solutionGraphForActions(root, rootActs, all);
                            json byTurn = json::object();
                            for (const auto &[t, n] : opt.byTurn) byTurn[std::to_string(t)] = n;
                            json byTurnAll = json::object();
                            for (const auto &[t, n] : all.byTurn) byTurnAll[std::to_string(t)] = n;
                            row["stats"] = {{"memoByTurnKind", solver->statsJson()},
                                            {"solutionDecision", opt.decision.size()}, {"solutionEndTurn", opt.endTurn.size()},
                                            {"solutionByTurn", byTurn}, {"solutionTies", opt.ties},
                                            {"solutionInexactTurns", opt.inexactTurns},
                                            {"allActionsDecision", all.decision.size()}, {"allActionsEndTurn", all.endTurn.size()},
                                            {"allActionsByTurn", byTurnAll}};
                        }
                        if (oraclePass && !firstRootDone) {
                            // A second solve of the same root whose upper bounds are the first solve's
                            // values: the state count perfect bounds would leave with this search order.
                            ExactSolver second(root, searcher, hpObjective, maxStates, false,
                                               !canonicalOff && canonicalDrawsSafe(root), !keepEnergyWaste);
                            second.turnCap_ = turnCap;
                            second.prune_ = solver->prune_;
                            second.bounds_ = solver->bounds_;
                            second.oracle_ = &solver->memo();
                            second.oracleOrder_ = oracleOrder;
                            second.oracleBoundsOn_ = !oracleBoundsOff;
                            second.orderDiag_ = orderDiag;
                            second.orderHeuristic_ = orderHeuristic;
                            const auto t1 = std::chrono::steady_clock::now();
                            double maxDiff = 0;
                            for (std::size_t i = 0; i < edges.size(); ++i) {
                                const Val v = second.q(root, edges[i].action);
                                maxDiff = std::max(maxDiff, std::abs(v.v - qs[i].v));
                            }
                            row["oracle"] = {{"states", second.states()}, {"seconds", seconds(t1)},
                                             {"maxAbsDiffQ", maxDiff}, {"oracleBounds", second.oracleBounds_},
                                             {"cutoffs", second.cutoffs_}};
                            if (orderDiag) {
                                json hits = json::array();
                                for (int h = 0; h < ExactSolver::kHeuristics; ++h) hits.push_back(second.diagHits_[h]);
                                json mh = json::array(), sh = json::array();
                                for (int b = 0; b < 7; ++b) { mh.push_back(second.marginHist_[b]); sh.push_back(second.slackHist_[b]); }
                                row["oracle"]["orderDiag"] = {{"total", second.diagTotal_}, {"firstIsOptimal", hits},
                                                              {"marginHist<.5,1,2,4,8,16,inf", mh}, {"oneTurnSlackHist", sh},
                                                              {"oneTurnBoundRefutes", second.oneTurnRefutes_}};
                            }
                        }
                        firstRootDone = true;
                        out << row.dump() << '\n';
                        out.flush();
                        ++searchedRoots;
                        if (qs[chosenIdx].v >= best - 1e-9) ++optimalRoots;
                        regretSum += best - qs[chosenIdx].v;
                        hpLossSum += qs[bestIdx].hp - qs[chosenIdx].hp;
                        winLossSum += qs[bestIdx].win - qs[chosenIdx].win;
                    } catch (const Infeasible &e) {
                        infeasibleSolves.push_back({{"config", config.name}, {"turn", root.turn},
                                                    {"decision", view.decision}, {"reason", e.what()}});
                        std::cerr << "infeasible from turn " << root.turn << " (" << e.what() << "); retrying later\n";
                        solver->clear();
                        unsolvableThroughTurn = root.turn;
                        ++unscoredRoots;
                    } catch (const std::exception &e) {
                        fightFailure = e.what();
                    }
                };
                GameContext gc = start;
                sts::search::ScumSearchAgent2 agent;
                agent.simulationCountBase = config.flatSims;
                BattleContext bc;
                agent.playoutBattle(gc, bc);
                sts::search::g_nativeSilverRootObserver = nullptr;
                json summary = {{"seed", seed}, {"config", config.name}, {"objective", objective},
                                {"encounter", encounterName}, {"summary", true},
                                {"outcome", bc.outcome == Outcome::PLAYER_VICTORY ? "win" : "loss"},
                                {"endHp", bc.player.curHp}, {"turns", bc.turn}, {"searchedRoots", searchedRoots},
                                {"optimalRoots", optimalRoots}, {"unscoredRoots", unscoredRoots},
                                {"unsolvableThroughTurn", unsolvableThroughTurn}, {"infeasibleSolves", infeasibleSolves},
                                {"regretSum", regretSum}, {"hpLossSum", hpLossSum},
                                {"winLossSum", winLossSum}, {"states", solver ? solver->states() : 0},
                                {"dominance", solver && solver->prune_},
                                {"endTurnCandidates", solver ? solver->candidates_ : 0},
                                {"dominated", solver ? solver->dominated_ : 0},
                                {"chanceTurns", solver ? solver->chanceTurns_ : 0},
                                {"bounds", solver && solver->bounds_}, {"cutoffs", solver ? solver->cutoffs_ : 0},
                                {"twinBounds", solver ? solver->twinBounds_ : 0}, {"turnCap", turnCap},
                                {"hashMoveHits", solver ? solver->hashMoveHits_ : 0},
                                {"interpolations", solver ? solver->interpolations_ : 0},
                                {"endTwinCutoffs", solver ? solver->endTwinCutoffs_ : 0},
                                {"intentCutoffs", solver ? solver->intentCutoffs_ : 0},
                                {"intentViolations", solver ? solver->intentViolations_ : 0},
                                {"endCalls", solver ? solver->endCalls_ : 0},
                                {"endReplays", solver ? solver->endReplays_ : 0},
                                {"endFirstCuts", solver ? solver->endFirstCuts_ : 0},
                                {"endFirstCutReplays", solver ? solver->endFirstCutReplays_ : 0},
                                {"replays", solver ? solver->replays() : 0},
                                {"relaxed", solver && (solver->relaxedBound_ || solver->relaxedCheck_)},
                                {"relaxedCutoffs", solver ? solver->relaxedCutoffs_ : 0},
                                {"relaxedDecTighter", solver ? solver->relaxedDecTighter_ : 0},
                                {"relaxedViolations", solver ? solver->relaxedViolations_ : 0},
                                {"relaxedMirrorMismatches", solver ? solver->relaxedMirror_ : 0},
                                {"relaxedMirrorChecked", solver ? solver->relaxedChecked_ : 0},
                                {"relaxedGateMisses", solver ? solver->relaxedGateMisses_ : 0},
                                {"relaxedEndChecks", solver ? solver->relaxedEndChecks_ : 0},
                                {"relaxedDecChecks", solver ? solver->relaxedDecChecks_ : 0},
                                {"relaxedEndSlack<.5,1,2,4,8,16,inf", solver ? json(std::vector<std::int64_t>(solver->relaxedEndSlack_, solver->relaxedEndSlack_ + 7)) : json::array()},
                                {"relaxedDecSlack<.5,1,2,4,8,16,inf", solver ? json(std::vector<std::int64_t>(solver->relaxedDecSlack_, solver->relaxedDecSlack_ + 7)) : json::array()},
                                {"relaxedIntentSlack<.5,1,2,4,8,16,inf", solver ? json(std::vector<std::int64_t>(solver->relaxedIntentSlack_, solver->relaxedIntentSlack_ + 7)) : json::array()},
                                {"relaxedWouldCut", solver ? solver->relaxedWouldCut_ : 0},
                                {"relaxedStates", solver ? solver->relaxedStates() : 0},
                                {"relaxedSeconds", solver ? solver->rxSeconds_[0] : 0.0},
                                {"abstractChecks", solver ? solver->abstractChecks_ : 0},
                                {"abstractMismatches", solver ? solver->abstractMismatches_ : 0},
                                {"abstractMaxDiff", solver ? solver->abstractMaxDiff_ : 0.0},
                                {"abstractStates", solver ? solver->abstractStates() : 0},
                                {"abstractSeconds", solver ? solver->rxSeconds_[1] : 0.0},
                                {"lipschitzTighter", solver ? solver->lipschitzTighter_ : 0},
                                {"interpNoLo", solver ? solver->interpNoLo_ : 0},
                                {"interpNoHi", solver ? solver->interpNoHi_ : 0},
                                {"slopeHist<.001,.5,.9,.99,1-,1,>1", solver ? json(std::vector<std::int64_t>(solver->slopeHist_, solver->slopeHist_ + 7)) : json::array()},
                                {"solveSeconds", solveSeconds}, {"seconds", seconds(fightStart)}};
                if (solver) {
                    json bt = json::object();
                    for (const auto &[t, n] : solver->statesByTurn_) bt[std::to_string(t)] = n;
                    summary["decisionStatesByTurn"] = bt;
                }
                if (!fightFailure.empty()) summary["failure"] = fightFailure;
                if (!leafModes.empty()) {
                    summary["leafOracle"] = mode.tag;
                    summary["leafOracleCalls"] = leafCalls;
                    summary["leafOracleFallbacks"] = leafFallbacks;
                    if (mode.winCap) { summary["leafCapBinds"] = leafCapBinds; summary["leafCapCut"] = leafCapCut; }
                    leafCalls = leafFallbacks = leafCapBinds = 0;
                    leafCapCut = 0;
                }
                out << summary.dump() << '\n';
                out.flush();
                std::cerr << summary.dump() << '\n';
            }
            sts::search::g_silverLeafOverride = nullptr;
        }
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "exact_combat_solver: " << e.what() << '\n';
        return 1;
    }
}
