// Moved verbatim from apps/test.cpp (unit-test target); see unit_tests.h.
#include "unit_tests.h"

using namespace sts;

namespace {

    BattleContext silverSearchRoot(const BattleContext &real) {
        BattleContext root = real;
        std::vector<CardInstance> unknown(real.cards.drawPile.begin(), real.cards.drawPile.end());
        root.cards.drawPile.assignInformationState({}, unknown, {});
        search::seedSearchRng(root, real.seed ^ 0x5EA5C4u);   // never the live streams
        return root;
    }

    struct SilverBattleResult {
        Outcome outcome = Outcome::UNDECIDED;
        int hp = 0;
        int turn = 0;
        int decisions = 0;
        int reroots = 0;
        std::vector<std::uint32_t> actions;
        std::vector<search::SearchRngState> rng;
    };

    SilverBattleResult playBattleWithSilverSearcher(std::uint64_t seed, MonsterEncounter encounter, int sims, bool profileEnabled = false, bool diagnose = false) {
        GameContext gc(CharacterClass::IRONCLAD, seed, 0);
        BattleContext bc;
        bc.init(gc, encounter);
        search::SilverSearchContext context;
        context.act = gc.act;
        std::unique_ptr<search::SilverSearcher> searcher;
        SilverBattleResult result;
        while (bc.outcome == Outcome::UNDECIDED && result.decisions < 2000) {
            const auto root = silverSearchRoot(bc);
            search::SilverSearcher::Node *node = searcher ? searcher->findNode(root) : nullptr;
            if (node != nullptr && !node->isRandomNode) {
                searcher->rerootAt(node, searcher->nodeCount() >= 32768);
                ++result.reroots;
            } else if (searcher) {
                searcher->setRoot(root);
            } else {
                searcher = std::make_unique<search::SilverSearcher>(root, context);
            }
            search::SilverTreeProfile profile;
            searcher->profile = profileEnabled ? &profile : nullptr;
            const auto allocatedBefore = static_cast<std::int64_t>(searcher->allocatedNodeCount());
            searcher->search(sims);
            searcher->profile = nullptr;
            if (profileEnabled && profile.completed != sims)
                throw std::runtime_error("profile denominator includes inherited visits or misses simulations");
            if (profileEnabled) {
                // #888 shape counters: every simulation has one stop reason and one growth entry,
                // growth adds up to the allocated nodes, and every endpoint has a round depth.
                std::int64_t stops = 0, growthSims = 0, grown = 0, rounds = 0;
                for (const auto n : profile.stops) stops += n;
                for (const auto &[k, n] : profile.newNodesPerSimulation) { growthSims += n; grown += k * n; }
                for (const auto &[k, n] : profile.treeRounds) rounds += n;
                const auto snap = searcher->treeSnapshot();
                if (stops != sims || growthSims != sims
                        || grown != snap.allocatedNodes - allocatedBefore
                        || grown != profile.expansionDecisionNodes + profile.wideningDecisionNodes + profile.chanceNodes
                        || rounds != profile.completed || snap.reachableDecisionNodes < 1
                        || snap.reachableDecisionNodes + snap.reachableChanceNodes > snap.allocatedNodes)
                    throw std::runtime_error("tree shape counters do not add up");
            }
            const auto action = search::SilverSearcher::translateAction(
                searcher->bestAction(), searcher->rootSearchState(), bc);
            if (!action.isValidAction(bc)) {
                std::cerr << "silver_searcher: invalid action chosen\n";
                break;
            }
            if (diagnose) (void)search::proveSilverUselessBlock(bc, action);
            result.actions.push_back(action.bits);
            action.execute(bc);
            result.rng.push_back(search::captureSearchRng(bc));
            ++result.decisions;
        }
        result.outcome = bc.outcome;
        result.hp = bc.player.curHp;
        result.turn = bc.turn;
        return result;
    }

}

// A constructed free draw/reshuffle cycle exercises the playout boundary
// without replaying the expensive historical self-play campaign (#544).
int testSilverRolloutLimit() {
    const GameContext gc(CharacterClass::IRONCLAD, 0x544u, 0);
    BattleContext bc; bc.init(gc, MonsterEncounter::CULTIST);
    while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED)
        bc.executeActions();
    bc.cards.cardsInHand = 1;
    bc.cards.hand[0] = CardInstance(CardId::FLASH_OF_STEEL); bc.cards.hand[0].uniqueId = 101;
    CardInstance other(CardId::FLASH_OF_STEEL); other.uniqueId = 102;
    bc.cards.drawPile.clear(); bc.cards.drawPile.addToTop(other);
    bc.cards.discardPile.clear(); bc.cards.exhaustPile.clear();
    bc.monsters.arr[0].buff<MS::INVINCIBLE>(1);
    bc.monsters.arr[0].setStatus<MS::INVINCIBLE>(0);
    search::SilverSearcher searcher(bc, {});
    searcher.rolloutConfig = {};
    search::SilverTreeProfile profile; searcher.profile = &profile;
    const double value = searcher.rolloutValue(bc);
    if (!std::isfinite(value) || searcher.stats.rolloutActions != 1000
            || searcher.stats.rolloutActionLimitHits != 1
            || profile.endpoints[search::SilverTreeProfile::NONTERMINAL].total[1000] != 1
            || bc.outcome != Outcome::UNDECIDED || bc.player.cardsPlayedThisTurn != 0) {
        std::cerr << "silver_rollout_limit FAIL actions=" << searcher.stats.rolloutActions << '\n';
        return 1;
    }
    // A terminating playout still takes its lethal action and records victory.
    bc.monsters.arr[0].removeStatus<MS::INVINCIBLE>(); bc.monsters.arr[0].curHp = 1;
    search::SilverSearcher lethal(bc, {}); lethal.rolloutConfig = {};
    search::SilverTreeProfile lethalProfile; lethal.profile = &lethalProfile;
    (void)lethal.rolloutValue(bc);
    if (lethal.stats.rolloutActions != 1 || lethal.stats.rolloutActionLimitHits != 0
            || lethalProfile.endpoints[search::SilverTreeProfile::VICTORY].total[1] != 1) return 1;
    // STS_SILVER_ROLLOUT_ACTION_CAP sets the bound (0 = uncapped, not exercised here).
    bc.monsters.arr[0].buff<MS::INVINCIBLE>(1); bc.monsters.arr[0].setStatus<MS::INVINCIBLE>(0);
    bc.monsters.arr[0].curHp = bc.monsters.arr[0].maxHp;
    search::SilverSearcher custom(bc, {}); custom.rolloutConfig = {}; custom.rolloutConfig.actionCap = 37;
    (void)custom.rolloutValue(bc);
    if (custom.stats.rolloutActions != 37 || custom.stats.rolloutActionLimitHits != 1) {
        std::cerr << "silver_rollout_limit FAIL custom cap actions=" << custom.stats.rolloutActions << '\n';
        return 1;
    }
    std::cout << "silver_rollout_limit PASS: bounded free draw cycle; terminal path preserved; cap configurable\n";
    return 0;
}

int testSilverSearcher() {
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        if (!ok) {
            std::cerr << "silver_searcher FAIL: " << what << '\n';
            ++failures;
        }
    };

    // Campaign opt-in: after the final A0 boss only actual victory matters.
    // Terminal constructors expose the evaluator through the root's value;
    // these fixtures do not run combat search or consume a live future.
    {
        GameContext gc(CharacterClass::IRONCLAD, 91, 0);
        BattleContext ended; ended.init(gc, MonsterEncounter::TIME_EATER);
        ended.player.curHp = 1;
        ended.potionCount = 0;
        ended.turn = 20;
        ended.outcome = Outcome::PLAYER_VICTORY;
        search::SilverSearchContext finalBoss;
        finalBoss.act = 3;
        finalBoss.actBossRoom = true;
        finalBoss.finalBossBinary = true;
        const auto value = [](const BattleContext &bc, const search::SilverSearchContext &ctx) {
            search::SilverSearcher s(bc, ctx);
            return s.rootNode().evaluationSum;
        };
        const double lowResourceWin = value(ended, finalBoss);
        check(lowResourceWin == 100.0, "final boss low-HP resource-empty victory scores 100");
        ended.player.curHp = ended.player.maxHp;
        ended.potionCount = 3;
        ended.player.gold += 1000;
        ended.turn = 1;
        check(value(ended, finalBoss) == lowResourceWin,
              "final boss unspent resources and winning speed have no terminal utility");
        ended.outcome = Outcome::PLAYER_LOSS;
        ended.player.curHp = 0;
        ended.turn = 100;
        ended.cardsDrawn = 10000;
        for (int i = 0; i < ended.monsters.monsterCount; ++i)
            ended.monsters.arr[i].curHp = 1;
        check(value(ended, finalBoss) == 0.0 && lowResourceWin > value(ended, finalBoss),
              "final boss victory dominates long near-lethal resource-rich loss");

        // Both the context and A0 restriction are checked at the evaluator.
        for (const auto setting : {std::pair<int, bool>{1, true}, {2, true}, {3, false}}) {
            auto scoped = finalBoss;
            scoped.act = setting.first;
            scoped.actBossRoom = setting.second;
            auto original = scoped; original.finalBossBinary = false;
            check(value(ended, scoped) == value(ended, original),
                  "final-boss opt-in leaves earlier and non-boss combat values unchanged");
        }
        ended.ascension = 1;
        auto original = finalBoss; original.finalBossBinary = false;
        check(value(ended, finalBoss) == value(ended, original),
              "final-boss opt-in is restricted to A0");
        ended.ascension = 0;
        ended.outcome = Outcome::PLAYER_VICTORY;
        ended.player.curHp = 1;
        ended.potionCount = 0;
        ended.turn = 20;
        search::SilverSearcher defaultSearcher(ended, original);
        const double legacyExpected = 53.0 + ended.player.maxHp - 20 * 0.4;
        check(defaultSearcher.rootNode().evaluationSum == legacyExpected,
              "default final-boss evaluator retains handcrafted score");
    }

    // Research opt-in (STS_SILVER_FINAL_FIGHT_LEAF): in a run-ending fight
    // every victory scores the same and a loss earns no potion credit.
    {
        GameContext gc(CharacterClass::IRONCLAD, 91, 0);
        BattleContext ended; ended.init(gc, MonsterEncounter::TIME_EATER);
        search::SilverSearchContext finalFight;
        finalFight.act = 3;
        finalFight.actBossRoom = true;
        finalFight.finalFightLeaf = true;
        const auto value = [](const BattleContext &bc, const search::SilverSearchContext &ctx) {
            search::SilverSearcher s(bc, ctx);
            return s.rootNode().evaluationSum;
        };
        ended.outcome = Outcome::PLAYER_VICTORY;
        ended.player.curHp = 1; ended.potionCount = 0; ended.turn = 20;
        const double lowWin = value(ended, finalFight);
        check(lowWin == 53.0 + ended.player.maxHp, "final-fight leaf victory scores win bonus plus max HP");
        ended.player.curHp = ended.player.maxHp; ended.potionCount = 3; ended.turn = 1;
        ended.player.gold += 1000;
        check(value(ended, finalFight) == lowWin, "final-fight leaf ignores HP, potions, gold and speed");
        ended.outcome = Outcome::PLAYER_LOSS;
        ended.player.curHp = 0; ended.turn = 10;
        auto noPotions = ended; noPotions.potionCount = 0;
        check(value(ended, finalFight) == value(noPotions, finalFight), "final-fight leaf loss has no potion credit");
        auto original = finalFight; original.finalFightLeaf = false;
        check(value(ended, original) > value(noPotions, original), "default loss keeps potion credit");
        check(value(ended, original) - value(ended, finalFight) == 3 * 11.0 / 2,
              "final-fight leaf loss differs from default only by the potion credit");
        check(lowWin > value(ended, finalFight), "final-fight leaf victory dominates a loss");
    }

    // Research opt-ins STS_SILVER_RELIC_HEAL_LEAF / STS_SILVER_NO_LOSS_POTION_CREDIT
    // and the A20 first act-3 boss heal fix (actHealFollows).
    {
        const auto value = [](const BattleContext &bc, const search::SilverSearchContext &ctx) {
            search::SilverSearcher s(bc, ctx);
            return s.rootNode().evaluationSum;
        };
        GameContext gc(CharacterClass::IRONCLAD, 91, 0);
        BattleContext won; won.init(gc, MonsterEncounter::JAW_WORM);
        won.outcome = Outcome::PLAYER_VICTORY;
        won.potionCount = 0; won.turn = 5;
        won.player.curHp = won.player.maxHp - 2;   // Burning Blood would heal to full
        search::SilverSearchContext plain, relic; relic.relicHealLeaf = true;
        check(value(won, relic) - value(won, plain) == 2.0, "relic heal leaf credits the Burning Blood heal up to max HP");
        won.player.curHp = 20;
        check(value(won, relic) - value(won, plain) == 6.0, "relic heal leaf credits the full Burning Blood heal");

        BattleContext lost = won; lost.outcome = Outcome::PLAYER_LOSS; lost.player.curHp = 0; lost.potionCount = 2;
        search::SilverSearchContext noCredit; noCredit.noLossPotionCredit = true;
        check(value(lost, plain) - value(lost, noCredit) == 11.0, "no-loss-potion-credit drops 5.5 per held potion");
        check(value(won, noCredit) == value(won, plain), "no-loss-potion-credit leaves victories unchanged");

        GameContext gc20(CharacterClass::IRONCLAD, 91, 20);
        BattleContext boss; boss.init(gc20, MonsterEncounter::TIME_EATER);
        boss.outcome = Outcome::PLAYER_VICTORY; boss.potionCount = 0; boss.turn = 10;
        boss.player.curHp = 20;
        search::SilverSearchContext heal; heal.act = 3; heal.actBossRoom = true;
        auto noHeal = heal; noHeal.actHealFollows = false;
        const int healed = 20 + static_cast<int>(std::round((boss.player.maxHp - 20) * 0.75f));
        check(value(boss, heal) - value(boss, noHeal) == healed - 20,
              "first A20 act-3 boss earns no act-transition heal credit");
    }

    // Final choice is edge visits only; even Q ties keep enumeration order.
    {
        GameContext gc(CharacterClass::IRONCLAD, 91, 0);
        BattleContext bc; bc.init(gc, MonsterEncounter::CULTIST);
        search::SilverSearcher searcher(silverSearchRoot(bc), {});
        searcher.prepareRootActions();
        auto *root = &const_cast<search::SilverSearcher::Node &>(searcher.rootNode());
        check(root && root->edges.size() >= 2, "root selection fixture has two actions");
        if (root && root->edges.size() >= 2) {
            root->edges.resize(2);
            search::SilverSearcher::Node low, high;
            low.simulationCount = high.simulationCount = 10;
            low.evaluationSum = 1; high.evaluationSum = 1000;
            root->edges[0].node = &low; root->edges[1].node = &high;
            root->edges[0].visitCount = 20; root->edges[1].visitCount = 10;
            check(searcher.bestAction().bits == root->edges[0].action.bits,
                  "more visits beats higher mean Q");
            root->edges[1].visitCount = 20;
            check(searcher.bestAction().bits == root->edges[0].action.bits,
                  "visit tie ignores Q and keeps first edge");
            std::swap(root->edges[0], root->edges[1]);
            check(searcher.bestAction().bits == root->edges[0].action.bits,
                  "tie follows enumeration order rather than action identity");
        }
    }
    {
        GameContext gc(CharacterClass::IRONCLAD, 0x5EEDu, 0);
        BattleContext bc; bc.init(gc, MonsterEncounter::CULTIST);
        bc.cards.cardsInHand = 1;
        bc.cards.hand[0] = CardInstance(CardId::DEFEND_RED);
        bc.cards.hand[0].uniqueId = 81;
        bc.potionCount = 0;
        for (auto &p : bc.potions) p = Potion::EMPTY_POTION_SLOT;
        const search::Action defend(search::ActionType::CARD, 0, 0);
        const auto before = bc;
        const auto proof = search::proveSilverUselessBlock(bc, defend);
        if (!proof.verified) std::cerr << "useless block fixture rejected: " << proof.reason << '\n';
        check(proof.verified && proof.energySpent == 1 && proof.blockGained == 5
              && proof.energyWasteDelta == -1 && !proof.snapshot.empty(),
              "last-card temporary block has an equivalent forced End Turn continuation");
        check(bc == before, "diagnostic never changes live state or RNG");
        auto changed = bc;
        changed.player.setHasStatus<PlayerStatus::BARRICADE>(true);
        check(!search::proveSilverUselessBlock(changed, defend).verified, "retained block fails closed");
        changed = bc; changed.player.buff<PlayerStatus::JUGGERNAUT>(5);
        check(!search::proveSilverUselessBlock(changed, defend).verified, "block damage trigger fails closed");
        changed = bc; changed.player.setHasRelic<RelicId::INK_BOTTLE>(true);
        check(!search::proveSilverUselessBlock(changed, defend).verified, "card-play relic fails closed");
        changed = bc; changed.monsters.arr[0].moveHistory[0] = MMID::CULTIST_DARK_STRIKE;
        check(!search::proveSilverUselessBlock(changed, defend).verified, "incoming damage fails closed");
        changed = bc; changed.cards.cardsInHand = 2;
        check(!search::proveSilverUselessBlock(changed, defend).verified, "unforced continuation fails closed");
        changed = bc; changed.cards.hand[0] = CardInstance(CardId::SHRUG_IT_OFF);
        check(!search::proveSilverUselessBlock(changed, defend).verified, "draw effect is outside qualified class");
        const auto off = playBattleWithSilverSearcher(123, MonsterEncounter::CULTIST, 200);
        const auto on = playBattleWithSilverSearcher(123, MonsterEncounter::CULTIST, 200, false, true);
        check(off.actions == on.actions && off.rng == on.rng && off.hp == on.hp
            && off.turn == on.turn && off.outcome == on.outcome,
            "diagnostics preserve every full-fight action, RNG stream, and result");

    }

    // Leaf sampling (silversynthgen) is observational: the search is unchanged.
    {
        const GameContext gc(CharacterClass::IRONCLAD, 0x51A7u, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::JAW_WORM);
        search::SilverSearcher plain(silverSearchRoot(bc), {});
        search::SilverSearcher sampled(silverSearchRoot(bc), {});
        search::SilverLeafSamples leaves;
        leaves.stride = 7;
        leaves.max = 5;
        sampled.leafSamples = &leaves;
        plain.search(500);
        sampled.search(500);
        const auto &a = plain.rootNode(), &b = sampled.rootNode();
        bool same = a.simulationCount == b.simulationCount && a.evaluationSum == b.evaluationSum
            && a.edges.size() == b.edges.size();
        for (std::size_t i = 0; same && i < a.edges.size(); ++i) {
            same = a.edges[i].visitCount == b.edges[i].visitCount && a.edges[i].action.bits == b.edges[i].action.bits;
        }
        check(same && plain.nodeCount() == sampled.nodeCount(), "leaf sampling leaves the search unchanged");
        check(leaves.samples.size() == 5 && leaves.counter >= 35, "leaf sampling keeps every stride-th start up to max");
        bool startsValid = true;
        for (const auto &leaf : leaves.samples) {
            startsValid = startsValid && leaf.start.outcome == Outcome::UNDECIDED && leaf.pathNodes >= 2;
        }
        check(startsValid, "sampled leaves are nonterminal rollout starts below the root");
        check(sampled.scoreEndState(bc) == plain.scoreEndState(bc), "terminal score is searcher independent");
    }

    // Root prior bonus (silversynthreplay): weight 0 or a uniform prior over
    // the root is today's search; a prior on one edge moves visits to it.
    {
        const GameContext gc(CharacterClass::IRONCLAD, 0x51A7u, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::JAW_WORM);
        auto run = [&](std::vector<double> prior, double weight) {
            search::SilverSearcher s(silverSearchRoot(bc), {});
            const auto n = s.prepareRootActions();
            if (!prior.empty()) prior.resize(n, prior.back());
            s.rootPrior = prior;
            s.rootPriorWeight = weight;
            s.search(400);
            std::vector<std::int32_t> visits;
            for (const auto &e : s.rootNode().edges) visits.push_back(e.visitCount);
            return visits;
        };
        const auto plain = run({}, 0);
        check(plain.size() >= 3, "root prior fixture has three actions");
        check(run({1.0}, 0) == plain, "zero prior weight leaves the search unchanged");
        auto last = std::vector<double>(plain.size(), 0.0);
        last.back() = 1.0;
        const auto pushed = run(last, 400);
        check(pushed.back() > plain.back(), "root prior bonus adds visits to the favored edge");
        bool tried = true;
        for (const auto v : pushed) tried = tried && v >= 1;
        check(tried, "root prior bonus still tries every root action");

        // combat_policy_trees_v1 (the exported root prior) reads the policy layout.
        const auto path = std::filesystem::temp_directory_path() / "silver_root_prior_test.txt";
        std::ofstream(path) << "combat_policy_trees_v1\nnfeat 1\nfeat aIsEndTurn\nbase_score 0.25\n"
                               "ntrees 1\ntree 0 3\nS 0 0.5 1 2\nL -1\nL 2\n";
        search::CombatValueNet net;
        check(net.load(path.string()) && net.isPolicy, "policy trees load against the policy layout");
        search::SilverSearcher s(silverSearchRoot(bc), {});
        s.prepareRootActions();
        bool sawEnd = false, sawOther = false;
        for (const auto &e : s.rootNode().edges) {
            const double v = net.predictAction(s.rootSearchState(), e.action);
            const bool end = e.action.getActionType() == search::ActionType::END_TURN;
            sawEnd = sawEnd || (end && v == 2.25);
            sawOther = sawOther || (!end && v == -0.75);
        }
        check(sawEnd && sawOther, "policy trees score each root action from its action features");
        std::filesystem::remove(path);

        // predictPolicyActions (batched, state prefix walked once) equals
        // predictVec bit for bit, on the flattened path and on the fallback
        // used when a tree's children do not follow their parent.
        const auto mixed = std::filesystem::temp_directory_path() / "silver_policy_batch_test.txt";
        auto batchMatches = [&](const std::string &trees) {
            std::ofstream(mixed) << "combat_policy_trees_v1\nnfeat 3\nfeat curHp\nfeat aCardCost\nfeat turn\n"
                                    "base_score 0.1\n" << trees;
            search::CombatValueNet m;
            if (!m.load(mixed.string())) return std::make_pair(false, false);
            const int stateCount = search::combatFeatureCount();
            const int actionCount = search::combatPolicyFeatureCount() - stateCount;
            std::vector<float> state(search::combatPolicyFeatureCount(), 0.f), actions(4 * actionCount, 0.f);
            bool same = true;
            for (int trial = 0; trial < 64; ++trial) {
                state[3] = static_cast<float>(trial % 9) * 10.f;     // curHp
                state[2] = static_cast<float>(trial % 4);            // turn
                for (int i = 0; i < 4; ++i) actions[i * actionCount + 5] = static_cast<float>((trial + i) % 4);
                double batch[4];
                m.predictPolicyActions(state.data(), actions.data(), 4, batch);
                for (int i = 0; i < 4; ++i) {
                    std::copy(actions.begin() + i * actionCount, actions.begin() + (i + 1) * actionCount,
                              state.begin() + stateCount);
                    same = same && batch[i] == m.predictVec(state.data());
                }
            }
            return std::make_pair(same, !m.flatRoots.empty());
        };
        const auto flat = batchMatches("ntrees 4\n"
            "tree 0 5\nS 0 40 1 2\nS 1 2 3 4\nL 0.3\nL -0.7\nL 1.1\n"
            "tree 1 5\nS 1 1 1 2\nS 2 1.5 3 4\nL 0.01\nL 0.2\nL -0.4\n"
            "tree 2 1\nL 0.125\n"
            "tree 3 3\nS 2 2.5 1 2\nL 0.9\nL -0.33\n");
        check(flat.first && flat.second, "batched policy trees match predictVec on the flattened path");
        const auto fallback = batchMatches("ntrees 1\ntree 0 3\nS 1 1.5 2 1\nL 0.75\nS 0 40 1 1\n");
        check(fallback.first && !fallback.second, "batched policy trees fall back to predictVec for unordered trees");
        std::filesystem::remove(mixed);
    }

    // Tree prior (§452, research): an unreachable visit threshold is today's
    // search; at K = 1 internal decision nodes get a prior sized like their
    // edges, and the root's first try follows the root prior.
    {
        const GameContext gc(CharacterClass::IRONCLAD, 0x51A7u, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::JAW_WORM);
        auto visitsOf = [](const search::SilverSearcher &s) {
            std::vector<std::int32_t> visits;
            for (const auto &e : s.rootNode().edges) visits.push_back(e.visitCount);
            return visits;
        };
        search::SilverSearcher plain(silverSearchRoot(bc), {});
        plain.search(400);
        int calls = 0;
        bool sized = true;
        auto uniform = [&](const BattleContext &, const std::vector<search::SilverSearcher::Edge> &edges) {
            ++calls;
            sized = sized && edges.size() >= 2;
            return std::vector<double>(edges.size(), 1.0 / static_cast<double>(edges.size()));
        };
        search::SilverSearcher unreachable(silverSearchRoot(bc), {});
        unreachable.nodePrior = uniform;
        unreachable.treePriorMinVisits = 1 << 30;
        unreachable.search(400);
        check(visitsOf(unreachable) == visitsOf(plain) && unreachable.nodeCount() == plain.nodeCount() && calls == 0,
              "tree prior with an unreachable threshold leaves the search unchanged");

        search::SilverSearcher tree(silverSearchRoot(bc), {});
        const auto n = tree.prepareRootActions();
        std::vector<double> last(n, 0.0);
        last.back() = 1.0;
        tree.rootPrior = last;
        tree.rootPriorWeight = 400;
        tree.nodePrior = uniform;
        tree.treePriorMinVisits = 1;
        tree.search(1);
        check(visitsOf(tree).back() == 1, "tree prior tries the highest-prior root action first");
        tree.search(399);
        check(calls > 0 && sized, "tree prior scores internal decision nodes with two or more edges");
        bool tried = true;
        for (const auto v : visitsOf(tree)) tried = tried && v >= 1;
        check(tried, "tree prior still tries every root action");

        // Silver AZ self-play teacher: without the root bonus and without a
        // tree prior, a root prior changes nothing; with the tree prior the
        // root still tries its highest-prior action first.
        search::SilverSearcher noBonus(silverSearchRoot(bc), {});
        noBonus.prepareRootActions();
        noBonus.rootPrior = last;
        noBonus.rootPriorWeight = 400;
        noBonus.rootPriorBonus = false;
        noBonus.search(400);
        check(visitsOf(noBonus) == visitsOf(plain), "root prior without its bonus leaves the search unchanged");
        search::SilverSearcher noBonusTree(silverSearchRoot(bc), {});
        noBonusTree.prepareRootActions();
        noBonusTree.rootPrior = last;
        noBonusTree.rootPriorWeight = 400;
        noBonusTree.rootPriorBonus = false;
        noBonusTree.nodePrior = uniform;
        noBonusTree.search(1);
        check(visitsOf(noBonusTree).back() == 1, "tree prior without the root bonus keeps prior-ordered first tries");
    }

    // combat_policy_mlp_v1 (Silver AZ MLP prior): one hand-computed edge with
    // a state weight, the action block, the card table and the target gather,
    // and one edge without card or target.
    {
        const auto &names = search::combatPolicyFeatureNames();
        const int S = search::combatFeatureCount(), A = static_cast<int>(names.size()) - S;
        const auto path = std::filesystem::temp_directory_path() / "sts_policy_mlp_test.txt";
        {
            std::ofstream f(path);
            f << "combat_policy_mlp_v1\nh1 2\nh2 1\nnstate " << S << "\nnaction " << A << "\nncard 372\nntarget 9\n";
            for (const auto &n : names) f << "feat " << n << '\n';
            auto rows = [&](const char *key, int nrows, std::map<int, std::pair<float, float>> set) {
                f << key << '\n';
                for (int r = 0; r < nrows; ++r) {
                    const auto it = set.find(r);
                    f << (it == set.end() ? 0.f : it->second.first) << ' ' << (it == set.end() ? 0.f : it->second.second) << ' ';
                }
                f << '\n';
            };
            rows("state_w", S, {{3, {0.01f, 0.f}}});
            rows("action_w", A, {{0, {1.f, -1.f}}});
            rows("card", 372, {{6, {0.5f, 0.f}}});
            rows("target_w", 9, {{1, {0.1f, 0.f}}});
            f << "b1\n0 2\nw2\n1 1\nb2\n0\nw3\n2\nb3\n0.25\n";
        }
        search::CombatValueNet mlp;
        const bool loaded = mlp.load(path.string()) && mlp.isPolicyMlp && mlp.isPolicy;
        check(loaded, "combat_policy_mlp_v1 loads");
        std::vector<float> state(S, 0.f), actions(2 * A, 0.f);
        state[3] = 10.f;                                       // curHp
        state[search::combatMonsterSlotOffset() + search::kCombatMonsterSlotFeatures + 1] = 7.f;   // m1Hp
        actions[0] = 1.f; actions[4] = 5.f;                    // aIsCard, aCardId 5 -> card row 6
        actions[A + 4] = -1.f;                                 // no card -> card row 0
        const int targets[2] = {1, -1};
        double out[2] = {0, 0};
        if (loaded) mlp.predictPolicyMlp(state.data(), actions.data(), targets, 2, out);
        check(std::abs(out[0] - 6.85) < 1e-5 && std::abs(out[1] - 4.45) < 1e-5,
              "combat_policy_mlp_v1 logits match the hand computation");
        // combat_policy_mlp_v2 embedding tables: encounter 5 -> enc row 5, m0 id 7
        // -> mon_id row 8, m0 incoming damage 3 -> mon_dmg row 3; the empty slot
        // m1 (id -1, damage 9) must add nothing, so rows 0 and 9 carry large
        // poison values. The same tables under the v1 header must not load.
        {
            std::ofstream f(path, std::ios::app);
            auto table = [&](const char *key, std::map<int, std::pair<float, float>> set) {
                f << key << " 128\n";
                for (int r = 0; r < 128; ++r) {
                    const auto it = set.find(r);
                    f << (it == set.end() ? 0.f : it->second.first) << ' ' << (it == set.end() ? 0.f : it->second.second) << ' ';
                }
                f << '\n';
            };
            table("enc", {{5, {1.f, 0.f}}});
            table("mon_id", {{0, {100.f, 100.f}}, {8, {0.5f, 0.f}}});
            table("mon_dmg", {{3, {0.f, 0.25f}}, {9, {100.f, 100.f}}});
        }
        search::CombatValueNet v1Tables;
        check(!v1Tables.load(path.string()), "combat_policy_mlp_v1 with embedding tables is rejected");
        {
            std::ifstream in(path);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            text.replace(0, std::string("combat_policy_mlp_v1").size(), "combat_policy_mlp_v2");
            std::ofstream(path) << text;
        }
        search::CombatValueNet emb;
        const bool embLoaded = emb.load(path.string()) && emb.isPolicyMlp;
        check(embLoaded, "combat_policy_mlp_v2 with embedding tables loads");
        const int mon = search::combatMonsterSlotOffset(), mf = search::kCombatMonsterSlotFeatures;
        state[1] = 5.f;                                        // encounter
        state[mon] = 7.f; state[mon + 4] = 3.f;                // m0Id, m0 incoming damage
        state[mon + mf] = -1.f; state[mon + mf + 4] = 9.f;     // m1: empty slot
        if (embLoaded) emb.predictPolicyMlp(state.data(), actions.data(), targets, 2, out);
        check(std::abs(out[0] - 10.35) < 1e-5 && std::abs(out[1] - 7.95) < 1e-5,
              "policy MLP embedding tables add per node and skip empty slots");
        std::filesystem::remove(path);
    }

    // Exact endpoint/depth fixtures and opt-in observational parity.
    {
        using Profile = search::SilverTreeProfile;
        const GameContext gc(CharacterClass::IRONCLAD, 0x5EEDu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        bc.monsters.arr[0].curHp = 1;
        bc.monsters.arr[0].block = 0;
        bc.cards.cardsInHand = 1;
        bc.cards.hand[0] = CardInstance(CardId::STRIKE_RED);
        bc.cards.hand[0].uniqueId = 81;
        search::SilverSearcher searcher(silverSearchRoot(bc), {});
        check(searcher.profile == nullptr, "profiling defaults off");
        Profile profile;
        searcher.profile = &profile;
        searcher.search(1);
        check(profile.completed == 1 && profile.endpoints[Profile::VICTORY].tree[1] == 1
              && profile.endpoints[Profile::VICTORY].total[1] == 1,
              "one lethal action ends at tree/total depth one");
        BattleContext stochastic;
        stochastic.init(gc, MonsterEncounter::CULTIST);
        stochastic.player.energy = 0;
        search::SilverSearcher chanceSearcher(silverSearchRoot(stochastic), {});
        Profile chanceProfile;
        chanceSearcher.profile = &chanceProfile;
        chanceSearcher.search(1);
        std::int64_t depthOne = 0;
        for (const auto &endpoint : chanceProfile.endpoints) {
            const auto it = endpoint.tree.find(1);
            if (it != endpoint.tree.end()) depthOne += it->second;
        }
        check(chanceSearcher.stats.chanceOutcomesSampled > 0 && depthOne == 1,
              "chance outcome edge does not add another action to tree depth");
        chanceSearcher.search(63);
        {
            // #888: the root's only action is End Turn, a chance node widened by DPW.
            const auto snap = chanceSearcher.treeSnapshot();
            const auto &t = snap.firstEndTurns;
            const int cap = static_cast<int>(std::ceil(chanceSearcher.endTurnWideningC
                * std::pow(static_cast<double>(t.empty() ? 0 : t[0].visits + 1), chanceSearcher.endTurnWideningAlpha)));
            check(t.size() == 1 && t[0].stochastic && t[0].onPv && t[0].visits == 64 && t[0].edgeVisits == 64
                  && t[0].draws >= t[0].children && t[0].children >= t[0].observable && t[0].observable >= 1
                  && t[0].cap == cap && t[0].children <= cap && t[0].actionsFromRoot == 1
                  && !snap.pv.empty() && snap.pv[0].endTurn && snap.pv[0].rounds == 1
                  && chanceProfile.stops[Profile::NEW_LEAF] + chanceProfile.stops[Profile::UNVISITED_NODE]
                      + chanceProfile.stops[Profile::TERMINAL_REVISIT] + chanceProfile.stops[Profile::CYCLE] > 0,
                  "first End Turn chance coverage reads the root's widened outcomes");
        }
        bc.inputState = InputState::CHOOSE_STANCE_ACTION;
        searcher.setRoot(silverSearchRoot(bc));
        profile = {};
        searcher.search(3);
        searcher.search(4);
        check(profile.completed == 7 && profile.endpoints[Profile::NONTERMINAL].tree[0] == 7
              && profile.endpoints[Profile::NONTERMINAL].total[0] == 7,
              "no-action nonterminal root and chunked denominator are exact");
        bc.outcome = Outcome::PLAYER_LOSS;
        bc.player.curHp = 0;
        profile = {};
        profile.record(bc, 2, 3);
        check(profile.endpoints[Profile::DEATH].tree[2] == 1
              && profile.endpoints[Profile::DEATH].total[5] == 1, "death depths separate tree and rollout");
        bc.player.curHp = 20;
        profile.record(bc, 4, 0);
        check(profile.endpoints[Profile::ENGINE_STOP].tree[4] == 1, "non-death engine loss stays separate");
        bc.turn = 501;
        profile.record(bc, 5, 1);
        check(profile.endpoints[Profile::TURN_LIMIT].total[6] == 1, "turn limit stays separate");
        searcher.setRoot(silverSearchRoot(bc));
        profile = {};
        searcher.search(7);
        check(profile.completed == 0, "terminal-root initialization is not a completed simulation");

        const auto off = playBattleWithSilverSearcher(123, MonsterEncounter::CULTIST, 200);
        const auto on = playBattleWithSilverSearcher(123, MonsterEncounter::CULTIST, 200, true);
        check(off.actions == on.actions && off.rng == on.rng && off.hp == on.hp
              && off.turn == on.turn && off.outcome == on.outcome && off.reroots == on.reroots,
              "profile on/off preserves every action, all six RNG streams, and final result");
        check(on.reroots > 0, "profile parity fixture exercises rerooted searches");
        const auto both = playBattleWithSilverSearcher(123, MonsterEncounter::CULTIST, 200, true, true);
        check(off.actions == both.actions && off.rng == both.rng && off.hp == both.hp
              && off.turn == both.turn && off.outcome == both.outcome && off.reroots == both.reroots,
              "combined tree profiling and useless-action proof preserve fight and RNG");
    }

    // Lethal is found: a nearly dead Cultist and a Strike in hand.
    {
        const GameContext gc(CharacterClass::IRONCLAD, 0x5EEDu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        search::SimpleAgent agent;
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        bc.monsters.arr[0].curHp = 3;
        bc.monsters.arr[0].block = 0;
        bc.cards.cardsInHand = 2;
        bc.cards.hand[0] = CardInstance(CardId::DEFEND_RED);
        bc.cards.hand[0].uniqueId = 80;
        bc.cards.hand[1] = CardInstance(CardId::STRIKE_RED);
        bc.cards.hand[1].uniqueId = 81;
        search::SilverSearcher searcher(silverSearchRoot(bc), {});
        searcher.search(300);
        const auto action = search::SilverSearcher::translateAction(
            searcher.bestAction(), searcher.rootSearchState(), bc);
        check(action.getActionType() == search::ActionType::CARD && action.getSourceIdx() == 1,
              "plays the lethal Strike");
    }

    // Playing a different physical copy of an equivalent card finds the node
    // the search expanded for the other copy, and its actions map back.
    {
        const GameContext gc(CharacterClass::IRONCLAD, 0x5EEFu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        bc.cards.cardsInHand = 3;
        bc.cards.hand[0] = CardInstance(CardId::STRIKE_RED);
        bc.cards.hand[0].uniqueId = 90;
        bc.cards.hand[1] = CardInstance(CardId::STRIKE_RED);
        bc.cards.hand[1].uniqueId = 91;
        bc.cards.hand[2] = CardInstance(CardId::DEFEND_RED);
        bc.cards.hand[2].uniqueId = 92;
        const BattleContext root = silverSearchRoot(bc);
        search::SilverSearcher searcher(root, {});
        searcher.search(400);
        // The search expanded one Strike (the deduplicated edge); play the other.
        int expanded = -1;
        for (const auto &edge : searcher.rootNode().edges) {
            if (edge.action.getActionType() == search::ActionType::CARD
                    && root.cards.hand[edge.action.getSourceIdx()].id == CardId::STRIKE_RED) {
                expanded = edge.action.getSourceIdx();
            }
        }
        check(expanded >= 0, "search expanded a Strike");
        BattleContext played = root;
        search::Action(search::ActionType::CARD, expanded == 0 ? 1 : 0, 0).execute(played);
        check(searcher.findNode(played) == nullptr, "the other copy is a different exact state");
        auto *node = searcher.findNodeUpToEquivalentCopy(played);
        check(node != nullptr && node->simulationCount > 0, "equivalent-copy lookup finds the expanded child");
        if (node != nullptr) {
            searcher.rerootAt(node, false);
            searcher.search(50);
            const auto action = search::SilverSearcher::translateAction(
                searcher.bestAction(), searcher.rootSearchState(), played);
            check(action.isValidAction(played), "retained action maps onto the played state");
        }
        BattleContext changed = root;
        search::Action(search::ActionType::CARD, expanded == 0 ? 1 : 0, 0).execute(changed);
        for (int i = 0; i < changed.cards.cardsInHand; ++i) {
            if (changed.cards.hand[i].id == CardId::DEFEND_RED) changed.cards.hand[i].costForTurn = 0;
        }
        check(searcher.findNodeUpToEquivalentCopy(changed) == nullptr,
              "a non-equivalent card difference is not remapped");
    }

    // SwapHasher: the hash of a state with two card uniqueIds exchanged equals
    // hashBattleState of the swapped copy, for every pair (concrete and
    // information-set draw piles, known top, discard and exhaust, an id absent
    // from every pile). findNodeUpToEquivalentCopy skips pairs on it.
    {
        const auto swapIds = [](BattleContext &b, std::int16_t x, std::int16_t y) {
            const auto swap = [x, y](CardInstance &c) {
                if (c.uniqueId == x) c.uniqueId = y;
                else if (c.uniqueId == y) c.uniqueId = x;
            };
            for (int i = 0; i < b.cards.cardsInHand; ++i) swap(b.cards.hand[i]);
            b.cards.drawPile.mutateAll(swap);
            for (auto &c : b.cards.discardPile) swap(c);
            for (auto &c : b.cards.exhaustPile) swap(c);
        };
        const auto checkAll = [&](const BattleContext &s, const char *what) {
            std::vector<std::int16_t> ids {999};
            for (int i = 0; i < s.cards.cardsInHand; ++i) ids.push_back(s.cards.hand[i].uniqueId);
            for (const auto &c : s.cards.drawPile) ids.push_back(c.uniqueId);
            for (const auto &c : s.cards.discardPile) ids.push_back(c.uniqueId);
            for (const auto &c : s.cards.exhaustPile) ids.push_back(c.uniqueId);
            const search::SwapHasher hasher(s);
            int bad = 0;
            for (const auto a : ids) {
                for (const auto b : ids) {
                    BattleContext c = s;
                    swapIds(c, a, b);
                    if (hasher.hashWithSwap(a, b) != search::hashBattleState(c)) ++bad;
                }
            }
            check(bad == 0 && ids.size() > 8, what);
        };
        const GameContext gc(CharacterClass::IRONCLAD, 0x5EF0u, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        CardInstance strike(CardId::STRIKE_RED);
        strike.uniqueId = 70;
        bc.cards.discardPile.push_back(strike);
        strike.uniqueId = 71;
        bc.cards.exhaustPile.push_back(strike);
        checkAll(bc, "swap hash: concrete draw pile");
        BattleContext root = silverSearchRoot(bc);
        check(!root.cards.drawPile.isConcrete(), "swap hash: search root has an information-set draw pile");
        checkAll(root, "swap hash: information-set draw pile");
        strike.uniqueId = 72;
        root.cards.drawPile.addToTop(strike);
        root.cards.drawPile.addToBottom(CardInstance(CardId::DEFEND_RED));
        checkAll(root, "swap hash: known top and bottom");
        root.cards.drawPile.addToTop(root.cards.hand[0]);
        checkAll(root, "swap hash: duplicate uniqueId");
    }

    // A root with one legal action exposes it without any simulation.
    {
        const GameContext gc(CharacterClass::IRONCLAD, 0x5EEEu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        bc.cards.cardsInHand = 0;
        for (auto &p : bc.potions) p = Potion::EMPTY_POTION_SLOT;
        bc.potionCount = 0;
        search::SilverSearcher searcher(silverSearchRoot(bc), {});
        check(searcher.prepareRootActions() == 1, "empty hand leaves one root action");
        check(searcher.rootNode().simulationCount == 0, "preparing root actions runs no simulation");
        check(searcher.bestAction().getActionType() == search::ActionType::END_TURN,
              "the sole root action is END_TURN");
        searcher.search(50);
        check(searcher.rootNode().edges.size() == 1 && searcher.rootNode().simulationCount == 50,
              "search after preparing root actions keeps the same edge");
    }

    // Whole battles: the search wins clearly more than the greedy rollout policy alone.
    const MonsterEncounter encounters[] = {
        MonsterEncounter::JAW_WORM, MonsterEncounter::GREMLIN_NOB, MonsterEncounter::LAGAVULIN,
        MonsterEncounter::THE_GUARDIAN, MonsterEncounter::HEXAGHOST, MonsterEncounter::SLIME_BOSS,
    };
    int searchWins = 0;
    int greedyWins = 0;
    int battles = 0;
    int decisions = 0;
    int reroots = 0;
    for (std::uint64_t seed = 1; seed <= 4; ++seed) {
        for (const auto encounter : encounters) {
            const auto r = playBattleWithSilverSearcher(seed, encounter, 200);
            check(r.outcome != Outcome::UNDECIDED, "battle finished");
            searchWins += r.outcome == Outcome::PLAYER_VICTORY;
            decisions += r.decisions;
            reroots += r.reroots;
            ++battles;

            GameContext gc(CharacterClass::IRONCLAD, seed, 0);
            BattleContext bc;
            bc.init(gc, encounter);
            search::SimpleAgent greedy;
            greedy.curGameContext = &gc;
            greedy.playoutBattle(bc);
            greedyWins += bc.outcome == Outcome::PLAYER_VICTORY;
        }
    }
    std::cout << "silver_searcher battles=" << battles << " searchWins=" << searchWins
              << " greedyWins=" << greedyWins << " decisions=" << decisions
              << " reroots=" << reroots << '\n';
    check(searchWins > greedyWins, "search beats the greedy policy");

    // Hidden intents (Runic Dome search mode): a pending roll is part of the
    // search state, search does not resolve it at the root, and materializing
    // it rolls a move.
    {
        const GameContext gc(CharacterClass::IRONCLAD, 0xD0E5u, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::JAW_WORM);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        BattleContext root = silverSearchRoot(bc);
        root.intentsHidden = true;
        auto &worm = root.monsters.arr[0];
        worm.pendingRollInputs = worm.captureRollInputs(root);
        worm.pendingMoveRolls = 1;
        BattleContext rolled = root;
        rolled.monsters.arr[0].materializePendingMove(rolled);
        check(rolled.monsters.arr[0].pendingMoveRolls == 0 && !root.equalForSearch(rolled),
              "pending and rolled intents are different search states");
        search::SilverSearcher searcher(root, {});
        searcher.search(300);
        check(searcher.rootSearchState().monsters.arr[0].pendingMoveRolls == 1,
              "search keeps the root intent hidden");
        check(search::SilverSearcher::translateAction(searcher.bestAction(), searcher.rootSearchState(), bc)
                  .isValidAction(bc), "hidden-intent search returns a valid action");
    }

    std::cout << "silver_searcher " << (failures == 0 ? "PASS" : "FAIL") << '\n';
    return failures == 0 ? 0 : 1;
}

// Throughput profile of native Silver search (issue #350). Collects the
// decision roots of a mid-run Ironclad deck fighting encounters from all three
// acts (played at 100 simulations a decision), then times a search of `sims`
// simulations from every `stride`-th root, one searcher per combat as in
// production. Output is deterministic apart from the timings; `digest`
// fingerprints every root's edge visits.
int silverProfile(std::int64_t sims, int stride) {
    const std::pair<MonsterEncounter, int> encounters[] = {
        {MonsterEncounter::JAW_WORM, 1}, {MonsterEncounter::GREMLIN_NOB, 1},
        {MonsterEncounter::LAGAVULIN, 1}, {MonsterEncounter::THE_GUARDIAN, 1},
        {MonsterEncounter::HEXAGHOST, 1}, {MonsterEncounter::CHOSEN, 2},
        {MonsterEncounter::BOOK_OF_STABBING, 2}, {MonsterEncounter::AUTOMATON, 2},
        {MonsterEncounter::CHAMP, 2}, {MonsterEncounter::THREE_DARKLINGS, 3},
        {MonsterEncounter::NEMESIS, 3}, {MonsterEncounter::TIME_EATER, 3},
    };
    const CardId extraCards[] = {
        CardId::INFLAME, CardId::SHRUG_IT_OFF, CardId::POMMEL_STRIKE, CardId::CARNAGE,
        CardId::BATTLE_TRANCE, CardId::UPPERCUT, CardId::FEEL_NO_PAIN, CardId::TWIN_STRIKE,
        CardId::HEADBUTT, CardId::TRUE_GRIT, CardId::METALLICIZE, CardId::HEMOKINESIS,
    };
    struct Combat {
        search::SilverSearchContext context;
        std::vector<BattleContext> roots;
    };
    std::vector<Combat> combats;
    std::size_t rootCount = 0;
    int decisions = 0;
    for (const auto &[encounter, act] : encounters) {
        GameContext gc(CharacterClass::IRONCLAD, 7, 0);
        gc.act = act;
        gc.curHp = gc.maxHp = 80;
        for (const auto id : extraCards) gc.deck.obtainRaw(Card(id));
        gc.obtainRelic(RelicId::VAJRA);
        gc.obtainRelic(RelicId::ORICHALCUM);
        gc.potions[0] = Potion::FIRE_POTION;
        gc.potions[1] = Potion::BLOCK_POTION;
        gc.potionCount = 2;

        BattleContext bc;
        search::CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(bc);
        knowledge.beginCombatInitialization();
        search::g_combatKnowledgeObserver = &knowledge;
        bc.init(gc, encounter);
        knowledge.synchronizeAfterCombatInitialization(bc);
        search::SilverSearchContext context;
        context.act = act;
        combats.push_back({context, {}});
        int steps = 0;
        while (bc.outcome == Outcome::UNDECIDED && ++steps < 400) {
            knowledge.reconcilePublicDrawPileCardinality(bc);
            BattleContext root;
            if (!search::nativeSilverSearchRoot(bc, knowledge, root).empty()) break;
            if (decisions++ % stride == 0) {
                combats.back().roots.push_back(root);
                ++rootCount;
            }
            search::g_combatKnowledgeObserver = nullptr;
            search::SilverSearcher searcher(root, context);
            searcher.search(100);
            search::g_combatKnowledgeObserver = &knowledge;
            const auto action = search::SilverSearcher::translateAction(
                searcher.bestAction(), searcher.rootSearchState(), bc);
            if (!action.isValidAction(bc)) break;
            action.execute(bc);
        }
        search::g_combatKnowledgeObserver = nullptr;
    }

    // As in production: one searcher per combat, re-rooted at each decision.
    std::int64_t totalSims = 0;
    std::int64_t totalNodes = 0;
    std::uint64_t digest = 0;
    double seconds = 0.0;
    for (const auto &combat : combats) {
        if (combat.roots.empty()) continue;
        search::SilverSearcher searcher(combat.roots.front(), combat.context);
        for (const auto &root : combat.roots) {
            const auto start = std::chrono::steady_clock::now();
            searcher.setRoot(root);
            searcher.search(sims);
            seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            totalSims += searcher.rootNode().simulationCount;
            // Search outcome fingerprint: parity checks for speed changes.
            for (const auto &edge : searcher.rootNode().edges) {
                digest = digest * 1000003 + static_cast<std::uint64_t>(edge.visitCount);
            }
            digest = digest * 1000003 + static_cast<std::uint64_t>(search::hashBattleState(root));
        }
        totalNodes += searcher.stats.nodesCreated;
    }
    std::cout << "silver_profile roots=" << rootCount << " decisions=" << decisions
              << " sims=" << totalSims << " nodes=" << totalNodes << " digest=" << digest
              << " seconds=" << seconds
              << " sims_per_s=" << (seconds > 0 ? static_cast<double>(totalSims) / seconds : 0.0) << '\n';
    return 0;
}

// Silver escape valuation (#370): a Smoke Bomb escape forfeits rewards.
int testSilverEscapePenalty() {
    auto fail = [&](const std::string &msg) {
        std::cout << "silver_escape_penalty FAIL: " << msg << '\n';
        return 1;
    };
    // Whether Silver's first action is to drink the Smoke Bomb in slot 0.
    auto flees = [](int hp, MonsterEncounter encounter, bool elite, double penalty, bool forfeitsRun = false) {
        GameContext gc(CharacterClass::IRONCLAD, 424242, 0);
        gc.curRoom = elite ? Room::ELITE : Room::MONSTER;
        gc.curHp = hp;
        gc.potions[0] = Potion::SMOKE_BOMB;
        gc.potionCount = 1;
        BattleContext bc;
        bc.init(gc, encounter);
        search::SilverSearchContext context;
        context.act = 1;
        context.eliteRewards = elite;
        context.escapeForfeitsRun = forfeitsRun;
        search::SilverSearcher searcher(silverSearchRoot(bc), context);
        searcher.evalWeights.escapePenalty = elite ? 0 : penalty;
        searcher.evalWeights.eliteEscapePenalty = elite ? penalty : 0;
        searcher.search(3000);
        const auto action = searcher.bestAction();
        return action.getActionType() == search::ActionType::POTION && action.getSourceIdx() == 0;
    };
    // Historical valuation: an escape counts as a full victory, so Silver
    // flees even an easy normal fight at full HP.
    if (!flees(80, MonsterEncounter::CULTIST, false, 0)) return fail("fixture: no escape without penalty");
    // Forfeited rewards make Silver fight easy normal fights with HP to spare.
    for (auto encounter : {MonsterEncounter::CULTIST, MonsterEncounter::JAW_WORM}) {
        for (int hp : {40, 80}) {
            if (flees(hp, encounter, false, 15)) return fail("penalty still flees an easy fight");
        }
    }
    // The HP cap keeps a low-HP emergency escape preferred.
    if (!flees(10, MonsterEncounter::GREMLIN_NOB, true, 40)) return fail("low-HP elite escape suppressed");
    if (!flees(10, MonsterEncounter::JAW_WORM, false, 15)) return fail("low-HP escape suppressed");
    // ADR-0041: escaping the act-3 burning elite without the Emerald Key rules out the Heart.
    if (flees(10, MonsterEncounter::GREMLIN_NOB, true, 40, true)) return fail("run-forfeiting escape still taken");
    if (flees(80, MonsterEncounter::CULTIST, false, 0, true)) return fail("run-forfeiting escape still taken at full HP");
    // The live wire path has no room: elite-trigger fights come from the encounter.
    auto wireElite = [](Room room, MonsterEncounter encounter) {
        GameContext gc(CharacterClass::IRONCLAD, 424242, 0);
        gc.curRoom = room;
        BattleContext bc;
        bc.init(gc, encounter);
        search::CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(bc);
        const auto wire = search::makeSilverBattleStateWire(bc, knowledge, search::makeSilverRunContext(gc), 0x5eedu);
        return search::searchContextFromWire(wire).eliteRewards;
    };
    if (!wireElite(Room::ELITE, MonsterEncounter::GREMLIN_NOB)) return fail("wire elite fight not elite");
    if (wireElite(Room::MONSTER, MonsterEncounter::JAW_WORM)) return fail("wire normal fight marked elite");
    if (!wireElite(Room::EVENT, MonsterEncounter::LAGAVULIN_EVENT)) return fail("wire Dead Adventurer fight not elite");
    std::cout << "silver_escape_penalty PASS\n";
    return 0;
}

// Research-only per-type potion weights (STS_SILVER_POTION_WEIGHTS).
int testSilverPotionWeights() {
    auto fail = [&](const std::string &msg) {
        std::cout << "silver_potion_weights FAIL: " << msg << '\n';
        return 1;
    };
    const auto w = search::parseSilverPotionWeights("ATTACK_POTION=20,SWIFT_POTION=0.5,*=7", 11);
    if (w[static_cast<int>(Potion::ATTACK_POTION)] != 20 || w[static_cast<int>(Potion::SWIFT_POTION)] != 0.5
        || w[static_cast<int>(Potion::BLOCK_POTION)] != 7) return fail("parse with default");
    if (search::parseSilverPotionWeights("FIRE_POTION=3", 11)[static_cast<int>(Potion::SMOKE_BOMB)] != 11)
        return fail("fallback weight");
    for (const char *bad : {"NOT_A_POTION=1", "FIRE_POTION", "FIRE_POTION=x", "FIRE_POTION=1x"}) {
        bool threw = false;
        try { search::parseSilverPotionWeights(bad, 11); } catch (const std::runtime_error &) { threw = true; }
        if (!threw) return fail(std::string("accepted ") + bad);
    }
    GameContext gc(CharacterClass::IRONCLAD, 424242, 0);
    gc.curRoom = Room::MONSTER;
    gc.potions[0] = Potion::ATTACK_POTION;
    gc.potions[1] = Potion::SWIFT_POTION;
    gc.potionCount = 2;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    search::SilverSearchContext context;
    context.act = 1;
    search::SilverSearcher searcher(silverSearchRoot(bc), context);
    BattleContext end = bc;
    end.outcome = Outcome::PLAYER_VICTORY;
    const double flat = searcher.scoreEndState(end);
    searcher.evalWeights.potionTypeWeightsOn = true;
    searcher.evalWeights.potionTypeWeights = w;
    const double typed = searcher.scoreEndState(end);
    if (std::abs((typed - flat) - (20.5 - 2 * 11)) > 1e-9) return fail("victory potion score not per type");
    std::cout << "silver_potion_weights PASS\n";
    return 0;
}

// Research-only concave-HP victory leaf (STS_SILVER_CONCAVE_HP_LEAF).
int testSilverConcaveHpLeaf() {
    auto fail = [&](const std::string &msg) {
        std::cout << "silver_concave_hp_leaf FAIL: " << msg << '\n';
        return 1;
    };
    GameContext gc(CharacterClass::IRONCLAD, 424243, 0);
    gc.curRoom = Room::MONSTER;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    search::SilverSearchContext context;
    context.act = 1;
    search::SilverSearcher searcher(silverSearchRoot(bc), context);
    const int m = bc.player.maxHp;
    auto score = [&](int hp, int potions) {
        BattleContext end = bc;
        end.outcome = Outcome::PLAYER_VICTORY;
        end.player.curHp = hp;
        for (int i = 0; i < potions; ++i) end.potions[i] = Potion::FIRE_POTION;
        end.potionCount = potions;
        return searcher.scoreEndState(end);
    };
    const double k = 2.7;
    auto u = [&](double hp) { return m / k * std::exp(0.75 * k) * (1 - std::exp(-k * hp / m)); };
    const int lo = m / 5, hi = m - 1;
    const double flatDiff = score(hi, 0) - score(lo, 0);
    if (std::abs(flatDiff - (hi - lo)) > 1e-9) return fail("off: HP not linear");
    searcher.evalWeights.concaveHpK = k;
    if (std::abs((score(hi, 0) - score(lo, 0)) - (u(hi) - u(lo))) > 1e-9) return fail("HP term is not u(h)");
    if (!(score(lo + 1, 0) - score(lo, 0) > 2.5 * (score(hi, 0) - score(hi - 1, 0))))
        return fail("low HP not worth more than high HP");
    for (const int hp : {lo, hi}) {
        const double pot = score(hp, 1) - score(hp, 0);
        const double want = 11 * std::exp(-0.5 * k * (static_cast<double>(hp) / m - 0.75));
        if (std::abs(pot - want) > 1e-9) return fail("potion term not scaled by sqrt(u')");
    }
    BattleContext loss = bc;
    loss.outcome = Outcome::PLAYER_LOSS;
    const double lossOn = searcher.scoreEndState(loss);
    searcher.evalWeights.concaveHpK = 0;
    if (lossOn != searcher.scoreEndState(loss)) return fail("loss branch changed");
    std::cout << "silver_concave_hp_leaf PASS\n";
    return 0;
}

// #880: the per-turn victory penalty (STS_SILVER_VICTORY_TURN_PENALTY) moves only
// won leaves; at 0 equal-resource wins score the same at any turn.
int testSilverVictoryTurnPenalty() {
    auto fail = [&](const std::string &msg) {
        std::cout << "silver_victory_turn_penalty FAIL: " << msg << '\n';
        return 1;
    };
    GameContext gc(CharacterClass::IRONCLAD, 424243, 0);
    gc.curRoom = Room::MONSTER;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    search::SilverSearchContext context;
    context.act = 1;
    search::SilverSearcher searcher(silverSearchRoot(bc), context);
    auto score = [&](Outcome outcome, int turn) {
        BattleContext end = bc;
        end.outcome = outcome;
        end.turn = turn;
        return searcher.scoreEndState(end);
    };
    if (searcher.evalWeights.victoryTurnPenalty != 0.4) return fail("default is not 0.4");
    if (std::abs((score(Outcome::PLAYER_VICTORY, 3) - score(Outcome::PLAYER_VICTORY, 13)) - 4.0) > 1e-9)
        return fail("default: 10 turns do not cost 4");
    const double loss = score(Outcome::PLAYER_LOSS, 7);
    searcher.evalWeights.victoryTurnPenalty = 0;
    if (score(Outcome::PLAYER_VICTORY, 3) != score(Outcome::PLAYER_VICTORY, 13)) return fail("0: win depends on turn");
    if (loss != score(Outcome::PLAYER_LOSS, 7)) return fail("loss branch changed");
    std::cout << "silver_victory_turn_penalty PASS\n";
    return 0;
}

// STS_SILVER_RISK_VETO (research, default off). Part 1: on a real A20 Gremlin Nob search, recording the
// per-edge playout ends never changes the search (same root visits as off) and off records nothing.
// Part 2: on that root with set visits and playout counts, bestAction keeps the most-visited edge b unless
// another edge j with at least share * b's visits and minSamples resolved playouts dies at least delta less
// often than b; then it plays the most-visited such j. The expected pick is recomputed here for a grid of
// settings and checked against named cases.
// Research (STS_SILVER_GUMBEL_STOP_TRACE): SilverSearcher::gumbelBoundaryObserver. On the Nob root with k = 4 and
// k = 8 (and back-loaded halving): an observed search repeats the unobserved one exactly (same pick, same visits
// per root edge, same spend), the observer sees boundary 0 at spent 0 and one boundary per phase with rising spend,
// halving candidate counts, the leader ranked first by score, and the last boundary's leader is the pick.
int testSilverGumbelBoundaryObserver() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    GameContext gc(CharacterClass::IRONCLAD, 0x415C5u, 20);
    gc.curRoom = Room::ELITE;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::GREMLIN_NOB);
    search::SilverSearchContext context;
    context.act = 1;
    constexpr std::int64_t kSims = 2000;
    struct Seen { int phase, phases, candidates; std::int64_t spent; int leader; bool sorted; };
    for (const int k : {4, 8}) {
        for (const bool backLoaded : {false, true}) {
            const auto run = [&](std::vector<Seen> *seen) {
                auto s = std::make_unique<search::SilverSearcher>(silverSearchRoot(bc), context);
                s->riskVeto = {};
                const auto n = s->prepareRootActions();
                s->rootPrior.assign(n, 0.0);
                for (std::size_t i = 0; i < n; ++i) s->rootPrior[i] = 1.0 / static_cast<double>(i + 1);
                if (seen) {
                    s->gumbelBoundaryObserver = [seen](const search::SilverSearcher::GumbelBoundary &b) {
                        bool sorted = true;
                        for (std::size_t i = 1; i < b.ranked.size(); ++i)
                            sorted = sorted && b.scores[b.ranked[i - 1]] >= b.scores[b.ranked[i]];
                        seen->push_back({b.phase, b.phases, static_cast<int>(b.ranked.size()), b.spent,
                                         b.ranked.front(), sorted});
                    };
                }
                search::SilverSearcher::GumbelRoot g;
                g.k = k;
                g.backLoaded = backLoaded;
                const auto spent = s->searchGumbelRoot(kSims, g, 7);
                return std::make_pair(std::move(s), spent);
            };
            const std::string tag = " (k=" + std::to_string(k) + (backLoaded ? ", back-loaded)" : ")");
            auto [plain, spentPlain] = run(nullptr);
            std::vector<Seen> seen;
            auto [traced, spentTraced] = run(&seen);
            bool same = spentPlain == spentTraced && plain->lastGumbelEdge() == traced->lastGumbelEdge()
                && plain->rootNode().edges.size() == traced->rootNode().edges.size();
            for (std::size_t i = 0; same && i < plain->rootNode().edges.size(); ++i)
                same = plain->rootNode().edges[i].visitCount == traced->rootNode().edges[i].visitCount
                    && plain->rootNode().edges[i].action.bits == traced->rootNode().edges[i].action.bits;
            check(same, "the observer leaves the search unchanged" + tag);
            const int n = static_cast<int>(traced->rootNode().edges.size());
            const int cands = std::min(n, k);
            const int phases = static_cast<int>(std::ceil(std::log2(static_cast<double>(cands))));
            check(static_cast<int>(seen.size()) == phases + 1, "one boundary before the first phase and one per phase" + tag);
            if (seen.empty()) continue;
            check(seen.front().phase == 0 && seen.front().spent == 0 && seen.front().candidates == cands,
                  "boundary 0 has spent 0 and all candidates" + tag);
            int expect = cands;
            bool ok = true;
            for (std::size_t i = 0; i < seen.size(); ++i) {
                ok = ok && seen[i].phase == static_cast<int>(i) && seen[i].phases == phases
                    && seen[i].candidates == expect && seen[i].sorted
                    && (i == 0 || seen[i].spent > seen[i - 1].spent);
                if (i > 0) expect = (expect + 1) / 2;
            }
            check(ok, "boundaries count up, spend rises, candidates halve, ranking is by score" + tag);
            check(seen.back().spent == spentTraced, "the last boundary has the full spend" + tag);
            check(seen.back().leader == traced->lastGumbelEdge(), "the last boundary's leader is the pick" + tag);
        }
    }
    if (failures == 0) { std::cout << "silver_gumbel_boundary_observer PASS\n"; return 0; }
    std::cout << "silver_gumbel_boundary_observer FAIL (" << failures << " cases)\n";
    return 1;
}

// Research (STS_SILVER_GUMBEL_LEARNED_STOP): SilverSearcher::gumbelStopPolicy on the Nob root with k = 8. A policy that
// never stops repeats the plain search (pick, visits, spend) and is asked at every boundary before the last; a policy
// that stops at boundary b returns that boundary's leader with that boundary's spend. The generated model reproduces
// probe risks from tools/gumbel_learned_stop.py train (probe.json) to 1e-9.
int testSilverGumbelLearnedStop() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    GameContext gc(CharacterClass::IRONCLAD, 0x415C5u, 20);
    gc.curRoom = Room::ELITE;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::GREMLIN_NOB);
    search::SilverSearchContext context;
    context.act = 1;
    constexpr std::int64_t kSims = 2000;
    struct Seen { int phase; std::int64_t spent; int leader; };
    const auto run = [&](int stopAt, std::vector<Seen> *seen, std::vector<int> *asked) {
        auto s = std::make_unique<search::SilverSearcher>(silverSearchRoot(bc), context);
        s->riskVeto = {};
        const auto n = s->prepareRootActions();
        s->rootPrior.assign(n, 0.0);
        for (std::size_t i = 0; i < n; ++i) s->rootPrior[i] = 1.0 / static_cast<double>(i + 1);
        if (seen) {
            s->gumbelBoundaryObserver = [seen](const search::SilverSearcher::GumbelBoundary &b) {
                seen->push_back({b.phase, b.spent, b.ranked.front()});
            };
        }
        if (asked) {
            s->gumbelStopPolicy = [asked, stopAt](const search::SilverSearcher::GumbelBoundary &b) {
                asked->push_back(b.phase);
                return b.phase == stopAt;
            };
        }
        search::SilverSearcher::GumbelRoot g;
        g.k = 8;
        const auto spent = s->searchGumbelRoot(kSims, g, 7);
        return std::make_pair(std::move(s), spent);
    };
    auto [plain, spentPlain] = run(-1, nullptr, nullptr);
    std::vector<Seen> seen;
    std::vector<int> asked;
    auto [never, spentNever] = run(-1, &seen, &asked);
    bool same = spentPlain == spentNever && plain->lastGumbelEdge() == never->lastGumbelEdge()
        && plain->rootNode().edges.size() == never->rootNode().edges.size();
    for (std::size_t i = 0; same && i < plain->rootNode().edges.size(); ++i)
        same = plain->rootNode().edges[i].visitCount == never->rootNode().edges[i].visitCount;
    check(same, "a policy that never stops leaves the search unchanged");
    const int phases = static_cast<int>(seen.size()) - 1;
    check(phases >= 2, "the root has at least two halving phases");
    bool askedOk = static_cast<int>(asked.size()) == phases;
    for (int b = 0; askedOk && b < phases; ++b) askedOk = asked[b] == b;
    check(askedOk, "the policy is asked at boundaries 0..phases-1, not after the last phase");
    for (int b = 0; b < phases && b < static_cast<int>(seen.size()); ++b) {
        std::vector<int> stopAsked;
        auto [stopped, spentStopped] = run(b, nullptr, &stopAsked);
        const std::string tag = " (stop at boundary " + std::to_string(b) + ")";
        check(spentStopped == seen[b].spent, "the stop returns the boundary's spend" + tag);
        check(stopped->lastGumbelEdge() == seen[b].leader, "the stop picks the boundary's leader" + tag);
        check(static_cast<int>(stopAsked.size()) == b + 1, "no boundary after the stop is asked" + tag);
    }
    {
        // After an early stop the searcher is reusable (the forced-root state was reset).
        std::vector<int> a;
        auto [s, spent] = run(0, nullptr, &a);
        check(spent == 0, "a stop at boundary 0 spends nothing");
        s->gumbelStopPolicy = nullptr;
        const auto again = s->searchGumbelRoot(kSims, search::SilverSearcher::GumbelRoot{}, 9);
        check(again > 0, "the searcher still searches after an early stop");
    }
    struct Probe { search::NativeSilverGumbelStopFeatures x; double risk; };
    const Probe probes[] = {
        {{1.0, 2.0, 1.0, 4.0, 0.5, 4.0, 7917.0, 1.0, 0.0, 1.0, 7021.554052490861, 0.7101804442693296, 11.269454184934162, 1.0, 0.6180573008293541, 0.718053185012205, 0.15653248898877542, 0.5615206960234296, 1.0, 2.0, 1.0846108779137895, 10.5877381090353, 15917.0}, 0.0004966861120452294},
        {{0.0, 1.0, 1.0, 2.0, 0.0, 2.0, 17324.0, 1.0, 0.0, 2.0, 1.3846100593242965, 8.344040371967557e-05, 2.239824580394611, 1.0, 0.9550308837961092, 0.8645913656976224, 0.13540863430237754, 0.7291827313952448, 0.0, 1.0, 0.1834267741778937, 2.0543747642638834, 17324.0}, 0.004099337144016602},
        {{1.0, 3.0, 2.0, 5.0, 0.333125, 5.0, 5580.0, 1.0, 0.0, 3.0, 0.17889811267059486, 6.052033581549217e-05, 1.6200374375330284e-12, 1.0, 0.26638555321294344, 0.3565836064196634, 0.2882379829826389, 0.0683456234370245, 1.0, 2.0, 1.5255362015860634, 0.31787368568157603, 10910.0}, 0.007072568636186421},
        {{1.0, 2.0, 1.0, 3.0, 0.499875, 3.0, 9746.0, 1.0, 0.0, 0.0, 2593.5997457360754, 0.25286143567671593, 0.741980490549679, 1.0, 0.5752691202164234, 0.6660117380990251, 0.274801603476141, 0.3912101346228841, 1.0, 2.0, 0.9656073640598668, 1.0695920279736555, 17744.0}, 0.03401340086068087},
        {{1.0, 3.0, 2.0, 5.0, 0.333125, 5.0, 4763.0, 1.0, 0.0, 0.0, 588.0068510830688, 0.11063158063651342, 1.0502660223381213, 1.0, 0.5217003567181926, 0.19063346982793553, 0.2600301818014968, -0.06939671197356126, 1.0, 2.0, 1.3535881260086247, 1.9522293931873662, 10093.0}, 0.11308092150099053},
        {{1.0, 2.0, 1.0, 3.0, 0.499875, 3.0, 246.0, 1.0, 0.0, 1.0, 52.15039469808562, 0.018356351530477162, 0.04172880424931691, 1.0, 0.33859031905859516, 0.6360907531651117, 0.28682343570264757, 0.3492673174624641, 1.0, 2.0, 1.0985075011575645, 0.39407341619714487, 8244.0}, 0.388976707203102},
        {{1.0, 3.0, 2.0, 7.0, 0.3329375, 7.0, 0.0, 1.0, 0.0, 0.0, 26.974209045491193, 0.033260430389015036, 0.37036738595176644, 1.0, 0.14285714285714285, 0.09923971010631553, 0.10959163398069983, -0.0103519238743843, 0.0, 1.0, 1.945910149055313, -2.137187910644073, 5327.0}, 0.6765218624600045},
        {{0.0, 2.0, 2.0, 3.0, 0.0, 3.0, 9711.0, 1.0, 0.0, 0.0, 0.45569974375654476, 0.0011087585006241964, -3.586636143864723, 1.0, 0.037178166838311016, 0.3669817727241489, 0.5378955916467331, -0.17091381892258417, 0.0, 1.0, 0.22720166761517854, 3.94212134611449, 9711.0}, 0.9646831932390276},
    };
    for (const auto &p : probes) {
        const double r = search::nativeSilverGumbelStopModelRisk(p.x);
        check(std::abs(r - p.risk) < 1e-9, "model risk " + std::to_string(r) + " matches probe " + std::to_string(p.risk));
    }
    check(std::string(search::nativeSilverGumbelStopModelId()).rfind("ggbt-", 0) == 0, "model id has the ggbt- prefix");
    const double t = search::nativeSilverGumbelStopModelDefaultThreshold();
    check(t > 0 && t < 1, "default threshold is in (0, 1)");
    if (failures == 0) { std::cout << "silver_gumbel_learned_stop PASS\n"; return 0; }
    std::cout << "silver_gumbel_learned_stop FAIL (" << failures << " cases)\n";
    return 1;
}

// Research (#1057): order dominance of card plays (SilverDominance.h) and its use in SilverSearcher. On a Jaw Worm
// root with Strike, Defend and Bash in hand: Bash after Strike is dominated by Bash before it (Vulnerable before
// the hit), the reverse is not, a commuting pair (Defend, Strike) is equal and not strict; the Champ guards the test.
// In the search the pruned edge is never visited, the root is never pruned, a reroot clears the new root's flags,
// and the same seed repeats the search.
int testSilverOrderDominance() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    const GameContext gc(CharacterClass::IRONCLAD, 0xD0A1u, 20);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::JAW_WORM);
    bc.cards.cardsInHand = 3;
    bc.cards.hand[0] = CardInstance(CardId::STRIKE_RED);
    bc.cards.hand[0].uniqueId = 90;
    bc.cards.hand[1] = CardInstance(CardId::DEFEND_RED);
    bc.cards.hand[1].uniqueId = 91;
    bc.cards.hand[2] = CardInstance(CardId::BASH);
    bc.cards.hand[2].uniqueId = 92;
    bc.player.energy = 3;
    bc.monsters.arr[0].block = 0;
    const BattleContext p = silverSearchRoot(bc);
    const search::Action strike(search::ActionType::CARD, 0, 0), defend(search::ActionType::CARD, 1, 0),
        bash(search::ActionType::CARD, 2, 0);
    check(!search::orderDominanceGuarded(p), "Jaw Worm is not guarded");
    BattleContext scratch;
    const auto pair = [&](const search::Action &b, const search::Action &aAtP) {
        BattleContext x = p;
        if (!search::playDeterministicCard(x, b)) return search::OrderDominanceResult::SKIPPED;
        const auto a = search::sameCardPlayOn(aAtP, p, x);
        BattleContext xa = x;
        if (a.bits == search::Action().bits || !search::playDeterministicCard(xa, a))
            return search::OrderDominanceResult::SKIPPED;
        return search::testOrderDominance(p, b, x, a, xa, scratch);
    };
    using R = search::OrderDominanceResult;
    check(pair(strike, bash) == R::DOMINATED, "Strike then Bash is dominated by Bash then Strike");
    check(pair(bash, strike) == R::NOT_DOMINATED, "Bash then Strike is not dominated");
    check(pair(defend, strike) == R::NOT_DOMINATED, "a commuting pair is equal, not dominated");
    check(pair(strike, strike) == R::SKIPPED, "a card cannot be swapped with itself");
    check(!search::dominatesByMonsterHp(p, p), "a state does not dominate itself");
    {
        BattleContext lower = p;
        lower.monsters.arr[0].curHp -= 1;
        check(search::dominatesByMonsterHp(lower, p) && !search::dominatesByMonsterHp(p, lower),
              "lower monster HP dominates, higher does not");
        lower.player.block += 1;
        check(!search::dominatesByMonsterHp(lower, p), "player block must be equal");
    }
    {
        BattleContext champ;
        champ.init(gc, MonsterEncounter::CHAMP);
        check(search::orderDominanceGuarded(champ), "the Champ guards the test");
    }

    const auto run = [&](bool on, std::int64_t sims) {
        auto s = std::make_unique<search::SilverSearcher>(p, search::SilverSearchContext{});
        s->riskVeto = {};
        s->orderDominance = on;
        s->search(sims);
        return s;
    };
    auto off = run(false, 3000);
    check(off->orderDominanceStats.nodes == 0 && off->orderDominanceStats.pruned == 0, "off tests nothing");
    auto on = run(true, 3000);
    const auto &st = on->orderDominanceStats;
    check(st.nodes > 0 && st.tests > 0 && st.pruned > 0, "on prunes at least one edge");
    for (const auto &e : on->rootNode().edges) check(!e.pruned, "the root is never pruned");
    // Below the root edge Strike: the Bash edge is pruned and was never visited.
    const search::SilverSearcher::Node *afterStrike = nullptr;
    for (const auto &e : on->rootNode().edges)
        if (e.action.bits == strike.bits) afterStrike = e.node;
    check(afterStrike != nullptr && !afterStrike->isRandomNode, "Strike leads to a decision node");
    bool sawBash = false;
    std::int64_t prunedVisits = 0, allPruned = 0;
    const std::function<void(const search::SilverSearcher::Node &, int)> walk =
        [&](const search::SilverSearcher::Node &n, int depth) {
            if (depth > 6) return;
            for (const auto &e : n.edges) {
                if (e.pruned) { ++allPruned; prunedVisits += e.visitCount; }
                if (e.node) walk(*e.node, depth + 1);
            }
        };
    walk(on->rootNode(), 0);
    check(allPruned > 0 && prunedVisits == 0, "pruned edges are never visited in a fresh search");
    if (afterStrike != nullptr) {
        for (const auto &e : afterStrike->edges)
            if (e.action.getActionType() == search::ActionType::CARD
                    && afterStrike->state->cards.hand[e.action.getSourceIdx()].getId() == CardId::BASH)
                sawBash = sawBash || e.pruned;
    }
    check(sawBash, "Bash after Strike is pruned");
    auto again = run(true, 3000);
    bool same = again->rootNode().edges.size() == on->rootNode().edges.size()
        && again->orderDominanceStats.pruned == st.pruned;
    for (std::size_t i = 0; same && i < on->rootNode().edges.size(); ++i)
        same = again->rootNode().edges[i].visitCount == on->rootNode().edges[i].visitCount;
    check(same, "the same search repeats with pruning on");
    // Reroot to Strike's child: its Bash edge was pruned against the old root, which is gone.
    if (afterStrike != nullptr) {
        on->rerootAt(const_cast<search::SilverSearcher::Node *>(afterStrike), true);
        on->search(1);
        for (const auto &e : on->rootNode().edges) check(!e.pruned, "the new root's flags are cleared");
    }
    // Round 2 (#1057): relaxed comparison, end states and the rule masks.
    {
        using search::DominanceCompare;
        BattleContext blocked = p;
        blocked.player.block += 5;
        check(!search::dominatesState(blocked, p, DominanceCompare{false, false}), "strict: more block is not compared");
        check(search::dominatesState(blocked, p, DominanceCompare{true, false})
              && !search::dominatesState(p, blocked, DominanceCompare{true, false}), "relax: more player block dominates");
        BattleContext monsterBlock = p;
        monsterBlock.monsters.arr[0].block += 3;
        check(search::dominatesState(p, monsterBlock, DominanceCompare{true, false}),
              "relax: less monster block dominates");
        BattleContext richer = p;
        richer.player.energy += 1;
        check(search::dominatesState(richer, p, DominanceCompare{true, false}), "relax: more energy dominates");
        BattleContext ePlain, eDefend, eStrike, afterDefend = p, afterStrike = p;
        check(search::endOfTurnState(p, ePlain), "End Turn at the root reaches an end state");
        check(ePlain.turnHasEnded && ePlain.turn == p.turn && ePlain.cards.cardsInHand == 0,
              "the end state stops before the monsters act, hand discarded");
        check(search::playDeterministicCard(afterDefend, defend) && search::endOfTurnState(afterDefend, eDefend),
              "Defend then End Turn reaches an end state");
        check(search::dominatesState(eDefend, ePlain, DominanceCompare{true, true}),
              "relax: Defend then End Turn dominates End Turn");
        check(!search::dominatesState(eDefend, ePlain, DominanceCompare{false, true}),
              "strict: the block difference is not compared");
        check(search::playDeterministicCard(afterStrike, strike) && search::endOfTurnState(afterStrike, eStrike)
              && search::dominatesState(eStrike, ePlain, DominanceCompare{false, true}),
              "Strike then End Turn dominates End Turn (energy is ignored at the end of the turn)");
        BattleContext keyScratch;
        check(search::dominanceKey(eDefend, DominanceCompare{true, true}, keyScratch)
              == search::dominanceKey(ePlain, DominanceCompare{true, true}, keyScratch),
              "dominated end states share a bucket key");
        check(!search::relaxGuarded(p), "the starter deck is not relax-guarded");
        BattleContext skull = p;
        skull.player.setHasRelic<RelicId::RED_SKULL>(true);
        check(search::relaxGuarded(skull), "Red Skull guards the relaxed comparison");

        auto plain = run(false, 3000);
        auto observed = std::make_unique<search::SilverSearcher>(p, search::SilverSearchContext{});
        observed->riskVeto = {};
        observed->orderDominance = 0;
        observed->dominanceObserve = search::DOM_ALL;
        observed->search(3000);
        bool sameVisits = observed->rootNode().edges.size() == plain->rootNode().edges.size();
        for (std::size_t i = 0; sameVisits && i < plain->rootNode().edges.size(); ++i)
            sameVisits = observed->rootNode().edges[i].visitCount == plain->rootNode().edges[i].visitCount;
        check(sameVisits, "observe only: the search is unchanged");
        const auto &os = observed->orderDominanceStats;
        check(os.endAdjFlagged > 0 && os.segStateFlagged > 0 && os.segEndFlagged > 0,
              "observe: every round-2 rule flags something on this hand");
        const auto w = observed->dominanceWaste();
        check(w.rootSims == observed->rootNode().simulationCount && w.endAdj > 0 && w.any >= w.endAdj
              && w.any >= w.swap && w.any <= w.rootSims, "dominanceWaste counts flagged simulations");
        bool rootEndFlagged = false;
        for (const auto &e : observed->rootNode().edges)
            if (e.action.getActionType() == search::ActionType::END_TURN)
                rootEndFlagged = (e.domMask & search::DOM_END_ADJ) && !e.pruned;
        check(rootEndFlagged, "the root's End Turn is flagged, never pruned");

        auto all = std::make_unique<search::SilverSearcher>(p, search::SilverSearchContext{});
        all->riskVeto = {};
        all->orderDominance = search::DOM_ALL;
        all->search(3000);
        std::int64_t endAdjVisits = 0, endAdjEdges = 0;
        const std::function<void(const search::SilverSearcher::Node &, int)> walk2 =
            [&](const search::SilverSearcher::Node &n, int depth) {
                if (depth > 6) return;
                for (const auto &e : n.edges) {
                    if (&n != &all->rootNode() && (e.domMask & search::DOM_END_ADJ)) {
                        ++endAdjEdges;
                        endAdjVisits += e.visitCount;
                    }
                    if (e.node) walk2(*e.node, depth + 1);
                }
            };
        walk2(all->rootNode(), 0);
        check(endAdjEdges > 0 && endAdjVisits == 0, "honored: End Turn edges flagged at first visit are never searched");
        bool differs = false;
        for (std::size_t i = 0; i < plain->rootNode().edges.size() && i < all->rootNode().edges.size(); ++i)
            differs = differs || all->rootNode().edges[i].visitCount != plain->rootNode().edges[i].visitCount;
        check(differs, "honored rules change the search");

        // DOM_ROOT: the Gumbel root drops its dominated End Turn (Defend, then End Turn, is better).
        const auto gumbelRun = [&](unsigned rules) {
            auto g = std::make_unique<search::SilverSearcher>(p, search::SilverSearchContext{});
            g->riskVeto = {};
            g->orderDominance = rules;
            search::SilverSearcher::GumbelRoot gr;
            gr.k = 16;
            g->searchGumbelRoot(2000, gr, 5);
            std::int32_t endVisits = -1;
            for (const auto &e : g->rootNode().edges)
                if (e.action.getActionType() == search::ActionType::END_TURN) endVisits = e.visitCount;
            return endVisits;
        };
        check(gumbelRun(0) > 0, "without DOM_ROOT the root's End Turn is a candidate");
        check(gumbelRun(search::DOM_ROOT | search::DOM_RELAX) == 0, "DOM_ROOT drops the dominated root End Turn");
    }
    if (failures == 0) { std::cout << "silver_order_dominance PASS\n"; return 0; }
    std::cout << "silver_order_dominance FAIL (" << failures << " cases)\n";
    return 1;
}

// Research (combat plan stage 1): SilverSearcher::searchGumbelRoot. On a Nob root: the pick is a root edge,
// at most `simulations` run and every one of them is a root visit, every candidate kept to the last phase
// has the most visits, the same seed repeats the search exactly, bestAction returns the pick, and a plain
// search afterwards forgets it and is free to pick by visits again.
int testSilverGumbelRoot() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    GameContext gc(CharacterClass::IRONCLAD, 0x415C5u, 20);
    gc.curRoom = Room::ELITE;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::GREMLIN_NOB);
    search::SilverSearchContext context;
    context.act = 1;
    constexpr std::int64_t kSims = 2000;
    const auto run = [&](std::uint64_t seed, int k, bool prior) {
        auto s = std::make_unique<search::SilverSearcher>(silverSearchRoot(bc), context);
        s->riskVeto = {};
        const auto n = s->prepareRootActions();
        if (prior) {
            s->rootPrior.assign(n, 0.0);
            for (std::size_t i = 0; i < n; ++i) s->rootPrior[i] = 1.0 / static_cast<double>(i + 1);
        }
        search::SilverSearcher::GumbelRoot g;
        g.k = k;
        const auto spent = s->searchGumbelRoot(kSims, g, seed);
        return std::make_pair(std::move(s), spent);
    };
    auto [a, spentA] = run(7, 4, true);
    const auto &edges = a->rootNode().edges;
    check(edges.size() >= 4, "fixture has >= 4 root edges");
    const int pick = a->lastGumbelEdge();
    check(pick >= 0 && pick < static_cast<int>(edges.size()), "the pick is a root edge");
    check(spentA > 0 && spentA <= kSims, "spent within the budget");
    std::int64_t rootVisits = 0;
    int visited = 0;
    for (const auto &e : edges) { rootVisits += e.visitCount; visited += e.visitCount > 0; }
    check(rootVisits == spentA, "every simulation is a root visit");
    check(visited <= 4, "only the k = 4 sampled edges are searched");
    std::int32_t maxVisits = 0;
    for (const auto &e : edges) maxVisits = std::max(maxVisits, e.visitCount);
    check(pick >= 0 && edges[pick].visitCount == maxVisits, "the last candidate has the most visits");
    check(pick >= 0 && a->bestAction().bits == edges[pick].action.bits, "bestAction returns the pick");

    auto [b, spentB] = run(7, 4, true);
    bool same = spentA == spentB && b->lastGumbelEdge() == pick && b->rootNode().edges.size() == edges.size();
    for (std::size_t i = 0; same && i < edges.size(); ++i)
        same = b->rootNode().edges[i].visitCount == edges[i].visitCount;
    check(same, "the same seed repeats the search");

    bool seedMatters = false;
    auto [ref, spentRef] = run(7, 2, false);
    for (std::uint64_t seed = 8; seed < 40 && !seedMatters; ++seed) {
        auto [c, spentC] = run(seed, 2, false);
        for (std::size_t i = 0; i < edges.size() && i < c->rootNode().edges.size(); ++i)
            seedMatters = seedMatters
                || (c->rootNode().edges[i].visitCount > 0) != (ref->rootNode().edges[i].visitCount > 0);
    }
    check(seedMatters, "other seeds sample other candidate sets");

    auto [u, spentU] = run(11, 64, false);
    check(u->lastGumbelEdge() >= 0, "uniform prior with k above the edge count picks an edge");
    int visitedU = 0;
    for (const auto &e : u->rootNode().edges) visitedU += e.visitCount > 0;
    check(visitedU == static_cast<int>(u->rootNode().edges.size()), "k above the edge count searches every edge");

    // Tuning knobs (GumbelRoot::noise, backLoaded, nonRoot) on the prior 1 / (i + 1).
    const auto runWith = [&](std::uint64_t seed, const search::SilverSearcher::GumbelRoot &g) {
        auto s = std::make_unique<search::SilverSearcher>(silverSearchRoot(bc), context);
        s->riskVeto = {};
        const auto n = s->prepareRootActions();
        s->rootPrior.assign(n, 0.0);
        for (std::size_t i = 0; i < n; ++i) s->rootPrior[i] = 1.0 / static_cast<double>(i + 1);
        const auto spent = s->searchGumbelRoot(kSims, g, seed);
        return std::make_pair(std::move(s), spent);
    };
    search::SilverSearcher::GumbelRoot noNoise;
    noNoise.k = 4;
    noNoise.noise = 0;
    for (const std::uint64_t seed : {7ULL, 21ULL, 33ULL}) {
        auto [z, spentZ] = runWith(seed, noNoise);
        bool topK = true;
        for (std::size_t i = 0; i < z->rootNode().edges.size(); ++i)
            topK = topK && (z->rootNode().edges[i].visitCount > 0) == (i < 4);
        check(topK, "noise 0 searches the k highest-prior edges whatever the seed");
    }
    search::SilverSearcher::GumbelRoot back;
    back.k = 4;
    back.backLoaded = true;
    auto [bl, spentBl] = runWith(7, back);
    std::vector<std::int32_t> blVisits;
    std::int64_t blTotal = 0;
    for (const auto &e : bl->rootNode().edges) {
        blTotal += e.visitCount;
        if (e.visitCount > 0) blVisits.push_back(e.visitCount);
    }
    std::sort(blVisits.begin(), blVisits.end());
    // 2 phases: phase 0 gives each of 4 candidates (kSims / 3) / 4, phase 1 the rest to the 2 kept.
    const std::int32_t phase0 = static_cast<std::int32_t>(kSims / 3 / 4);
    check(blVisits.size() == 4 && blVisits[0] == phase0 && blVisits[1] == phase0,
          "back-loaded halving gives the first phase a third of the budget");
    check(blTotal == spentBl && spentBl <= kSims && spentBl >= kSims - 8, "back-loaded halving spends the budget");
    search::SilverSearcher::GumbelRoot gnr;
    gnr.k = 4;
    gnr.nonRoot = true;
    auto [m1, spentM1] = runWith(7, gnr);
    auto [m2, spentM2] = runWith(7, gnr);
    const int pickM = m1->lastGumbelEdge();
    check(pickM >= 0 && spentM1 > 0 && spentM1 <= kSims, "Gumbel non-root selection picks a root edge in budget");
    bool sameM = spentM1 == spentM2 && m2->lastGumbelEdge() == pickM;
    for (std::size_t i = 0; sameM && i < m1->rootNode().edges.size(); ++i)
        sameM = m1->rootNode().edges[i].visitCount == m2->rootNode().edges[i].visitCount;
    check(sameM, "Gumbel non-root selection is deterministic");
    auto [plain, spentPlain] = runWith(7, [] { search::SilverSearcher::GumbelRoot g; g.k = 4; return g; }());
    bool sameCandidates = true;
    for (std::size_t i = 0; i < plain->rootNode().edges.size(); ++i)
        sameCandidates = sameCandidates
            && (plain->rootNode().edges[i].visitCount > 0) == (m1->rootNode().edges[i].visitCount > 0);
    check(sameCandidates, "Gumbel non-root selection leaves the sampled candidates alone");
    // A no-op gnr would repeat the plain search (same seed, same candidates): the visits two levels below the root
    // and the values backed up to the root's children must differ.
    const auto below = [](const search::SilverSearcher &s) {
        std::vector<double> sig;
        for (const auto &e : s.rootNode().edges) {
            if (e.node == nullptr) continue;
            sig.push_back(e.node->evaluationSum);
            for (const auto &c : e.node->edges) {
                sig.push_back(c.visitCount);
                if (c.node != nullptr)
                    for (const auto &g : c.node->edges) sig.push_back(g.visitCount);
            }
        }
        return sig;
    };
    check(!below(*plain).empty() && below(*plain) != below(*m1),
          "Gumbel non-root selection changes the search below the root");

    a->search(500);
    check(a->lastGumbelEdge() == -1, "a plain search forgets the pick");
    int most = 0;
    for (int i = 1; i < static_cast<int>(edges.size()); ++i)
        if (edges[i].visitCount > edges[most].visitCount) most = i;
    check(a->bestAction().bits == edges[most].action.bits, "after a plain search bestAction is most visits");

    if (failures == 0) { std::cout << "silver_gumbel_root PASS\n"; return 0; }
    std::cout << "silver_gumbel_root FAIL (" << failures << " cases)\n";
    return 1;
}

int testSilverRiskVeto() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    GameContext gc(CharacterClass::IRONCLAD, 0x415C5u, 20);
    gc.curRoom = Room::ELITE;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::GREMLIN_NOB);
    bc.player.curHp = 60;   // the playouts both win and die here
    search::SilverSearchContext context;
    context.act = 1;
    constexpr int kSims = 3000;
    search::SilverSearcher off(silverSearchRoot(bc), context);
    off.riskVeto = {};
    off.search(kSims);
    search::SilverSearcher on(silverSearchRoot(bc), context);
    on.riskVeto = {0.05, 0.25, 32};
    on.search(kSims);
    const auto &offEdges = off.rootNode().edges;
    auto &onEdges = const_cast<search::SilverSearcher::Node &>(on.rootNode()).edges;
    check(offEdges.size() == onEdges.size() && offEdges.size() >= 4, "fixture has the same >= 4 root edges");
    if (offEdges.size() != onEdges.size() || onEdges.size() < 4) {
        std::cout << "silver_risk_veto FAIL (fixture)\n";
        return 1;
    }
    bool sameVisits = true;
    for (std::size_t i = 0; i < offEdges.size(); ++i)
        sameVisits = sameVisits && offEdges[i].visitCount == onEdges[i].visitCount
            && offEdges[i].action.bits == onEdges[i].action.bits;
    check(sameVisits, "recording for the veto changed the search");
    check(off.riskOutcomeCapture().root.count == 0, "off records nothing");
    const auto &real = on.riskOutcomeCapture();
    std::int64_t edgeSum = 0;
    for (const auto &l : real.edges) edgeSum += l.count + l.unresolved;
    check(real.root.deaths > 0 && real.root.deaths < real.root.count, "fixture has both deaths and wins");
    check(edgeSum == real.root.count + real.root.unresolved && real.root.count + real.root.unresolved >= kSims,
          "every playout end is recorded under its root edge");

    // Part 2: set visits and per-edge (deaths, resolved playouts) on the same root.
    auto &cap = const_cast<search::SilverOutcomeCapture &>(real);
    const auto set = [&](int i, std::int32_t visits, std::int64_t deaths, std::int64_t count) {
        onEdges[i].visitCount = visits;
        if (cap.edges.size() <= static_cast<std::size_t>(i)) cap.edges.resize(i + 1);
        cap.edges[i] = {};
        cap.edges[i].deaths = deaths;
        cap.edges[i].count = count;
    };
    for (int i = 4; i < static_cast<int>(onEdges.size()); ++i) set(i, 0, 0, 0);
    set(0, 100, 50, 100);   // b: death 0.50
    set(1, 60, 20, 60);     // 0.33, share 0.6
    set(2, 20, 2, 40);      // 0.05, share 0.2
    set(3, 5, 0, 40);       // 0.00, share 0.05
    const auto played = [&]() {
        const auto a = on.bestAction();
        for (int i = 0; i < static_cast<int>(onEdges.size()); ++i) if (onEdges[i].action.bits == a.bits) return i;
        return -1;
    };
    const auto expected = [&](const search::SilverSearcher::RiskVeto &v) {
        int best = 0;
        for (int i = 1; i < static_cast<int>(onEdges.size()); ++i)
            if (onEdges[i].visitCount > onEdges[best].visitCount) best = i;
        const auto rate = [&](int i) -> double {
            if (i >= static_cast<int>(cap.edges.size()) || cap.edges[i].count < v.minSamples) return -1;
            return static_cast<double>(cap.edges[i].deaths) / static_cast<double>(cap.edges[i].count);
        };
        if (v.delta <= 0 || rate(best) < 0) return best;
        int pick = -1;
        for (int i = 0; i < static_cast<int>(onEdges.size()); ++i) {
            if (i == best || rate(i) < 0 || onEdges[i].visitCount < v.minShare * onEdges[best].visitCount) continue;
            if (rate(best) - rate(i) < v.delta) continue;
            if (pick < 0 || onEdges[i].visitCount > onEdges[pick].visitCount) pick = i;
        }
        return pick < 0 ? best : pick;
    };
    struct Case { double delta, share; std::int64_t samples; int want; const char *what; };
    const Case cases[] = {
        {0.0, 0.25, 32, 0, "delta 0 is off"},
        {0.1, 0.25, 32, 1, "a safer edge with enough visits overrules b"},
        {0.2, 0.25, 32, 0, "edge 1 is not delta safer; edge 2 lacks visits"},
        {0.2, 0.1, 32, 2, "lower share admits edge 2"},
        {0.1, 0.1, 32, 1, "most-visited safe edge wins over the safest"},
        {0.1, 0.0, 32, 1, "share 0 admits all edges, most visited safe edge plays"},
        {0.6, 0.0, 32, 0, "no edge is 0.6 safer"},
        {0.2, 0.1, 50, 0, "edge 2 lacks resolved playouts"},
        {0.1, 0.25, 101, 0, "b lacks resolved playouts"},
        {0.5, 0.0, 1, 3, "equal-to-delta difference counts"},
    };
    for (const auto &c : cases) {
        on.riskVeto = {c.delta, c.share, c.samples};
        check(played() == c.want, std::string("case: ") + c.what);
        check((on.lastRiskVetoEdge() >= 0) == (c.want != 0), std::string("telemetry: ") + c.what);
    }
    for (const double delta : {0.0, 1e-9, 0.02, 0.05, 0.1, 0.2, 0.3, 0.45, 0.5, 1.0})
        for (const double share : {0.0, 0.05, 0.1, 0.2, 0.25, 0.5, 0.6, 1.0})
            for (const std::int64_t samples : {std::int64_t{1}, std::int64_t{32}, std::int64_t{41}, std::int64_t{100000}}) {
                on.riskVeto = {delta, share, samples};
                check(played() == expected(on.riskVeto), "grid pick differs from the rule");
            }
    on.setRoot(silverSearchRoot(bc));
    check(on.riskOutcomeCapture().root.count == 0 && on.riskOutcomeCapture().edges.empty(), "setRoot clears the capture");
    if (failures == 0) { std::cout << "silver_risk_veto PASS\n"; return 0; }
    std::cout << "silver_risk_veto FAIL (" << failures << " cases)\n";
    return 1;
}

// Stage 0 of the combat-network plan: the production search root (nativeSilverSearchRoot) is a function
// of public information only. Two live states that differ only in the order of the unobserved draw pile
// and in all six live combat RNG streams must give the same root and, under a plain SilverSearcher (no
// root or tree prior, learned stop or leaf models; turn-0 A20 starter fights), the same root visit counts
// and the same played action, with the risk veto off and on.
int testSilverHiddenInfoDecisionInvariance() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    int compared = 0;
    for (const auto encounter : {MonsterEncounter::GREMLIN_NOB, MonsterEncounter::JAW_WORM, MonsterEncounter::LAGAVULIN}) {
        GameContext gc(CharacterClass::IRONCLAD, 0xFA1Bu + static_cast<int>(encounter), 20);
        gc.curRoom = encounter == MonsterEncounter::JAW_WORM ? Room::MONSTER : Room::ELITE;
        BattleContext live;
        live.init(gc, encounter);
        BattleContext other = live;
        auto &pile = other.cards.drawPile.concreteCards();
        check(pile.size() >= 2, "fixture draw pile has two cards");
        if (pile.size() < 2) continue;
        std::reverse(pile.begin(), pile.end());
        other.aiRng = Random(101); other.cardRandomRng = Random(102); other.miscRng = Random(103);
        other.monsterHpRng = Random(104); other.potionRng = Random(105); other.shuffleRng = Random(106);
        for (const double delta : {0.0, 0.05}) {
            search::CombatKnowledgeState liveKnowledge, otherKnowledge;
            liveKnowledge.initializeFromLiveBattle(live);
            otherKnowledge.initializeFromLiveBattle(other);
            BattleContext liveRoot, otherRoot;
            const auto e1 = search::nativeSilverSearchRoot(live, liveKnowledge, liveRoot);
            const auto e2 = search::nativeSilverSearchRoot(other, otherKnowledge, otherRoot);
            check(e1.empty() && e2.empty(), "native root not representable: " + e1 + e2);
            if (!e1.empty() || !e2.empty()) continue;
            check(liveRoot.equalForSearch(otherRoot), "hidden draw order or live RNG reached the search root");
            search::SilverSearchContext context;
            context.act = 1;
            search::SilverSearcher a(liveRoot, context), b(otherRoot, context);
            a.riskVeto = b.riskVeto = {delta, 0.25, 32};
            a.search(2000);
            b.search(2000);
            const auto &ea = a.rootNode().edges, &eb = b.rootNode().edges;
            bool same = ea.size() == eb.size();
            for (std::size_t i = 0; same && i < ea.size(); ++i)
                same = ea[i].visitCount == eb[i].visitCount && ea[i].action.bits == eb[i].action.bits;
            check(same, "root visits differ under hidden-information changes");
            check(a.bestAction().bits == b.bestAction().bits, "played action differs under hidden-information changes");
            ++compared;
        }
    }
    check(compared == 6, "not every fixture was compared");
    if (failures == 0) { std::cout << "silver_hidden_info_invariance PASS\n"; return 0; }
    std::cout << "silver_hidden_info_invariance FAIL (" << failures << " cases)\n";
    return 1;
}

// STS_SILVER_LOSS_CEILING: off is the default leaf; on, every non-win end maps its default loss value L to
// W - G exp(-L/G) (W = 0-HP win at that turn, G = winBonus): losses keep their order, wins keep their value,
// and neither a turn-65 death with survival credit nor a turn-cap stalemate outranks a low-HP win.
int testSilverLossCeiling() {
    auto fail = [&](const std::string &msg) {
        std::cout << "silver_loss_ceiling FAIL: " << msg << '\n';
        return 1;
    };
    GameContext gc(CharacterClass::IRONCLAD, 424243, 20);
    gc.curRoom = Room::MONSTER;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    search::SilverSearchContext context;
    context.act = 1;
    context.noLossPotionCredit = true;
    search::SilverSearcher searcher(silverSearchRoot(bc), context);
    auto end = [&](Outcome outcome, int turn, int hp, int draws, int monsterHp) {
        BattleContext e = bc;
        e.outcome = outcome;
        e.turn = turn;
        e.player.curHp = hp;
        e.cardsDrawn = draws;
        e.potionCount = 0;
        e.monsters.arr[0].curHp = monsterHp;
        return e;
    };
    const int half = bc.monsters.arr[0].maxHp / 2;
    const auto capLoss = end(Outcome::PLAYER_LOSS, 501, 40, 2100, half);
    const auto unresolved = end(Outcome::UNDECIDED, 453, 40, 2100, half);
    const auto lateDeath = end(Outcome::PLAYER_LOSS, 65, 0, 300, 1);
    const auto earlyDeath = end(Outcome::PLAYER_LOSS, 5, 0, 20, half);
    const auto lowWin = end(Outcome::PLAYER_VICTORY, 4, 1, 20, 0);
    const auto lateWin = end(Outcome::PLAYER_VICTORY, 400, 1, 2000, 0);
    const auto v = [&](const BattleContext &e) { return searcher.scoreEndState(e); };
    const double offCap = v(capLoss), offLateDeath = v(lateDeath), offLowWin = v(lowWin), offLateWin = v(lateWin);
    if (!(offCap > offLateWin)) return fail("fixture lost the default stalemate inversion");
    if (!(offLateDeath > offLowWin)) return fail("fixture lost the default death inversion");
    searcher.evalWeights.lossCeiling = true;
    if (!(v(capLoss) < v(lateWin))) return fail("cap loss still above a late win");
    if (!(v(unresolved) < v(lateWin))) return fail("unresolved playout still above a later win");
    if (!(v(lateDeath) < v(lowWin))) return fail("late death still above a low-HP win");
    if (!(v(lateDeath) > v(earlyDeath))) return fail("loss order lost");
    if (v(lowWin) != offLowWin || v(lateWin) != offLateWin) return fail("win changed");
    const double g = searcher.evalWeights.winBonus;
    const double expected = g - 65 * searcher.evalWeights.victoryTurnPenalty - g * std::exp(-offLateDeath / g);
    if (std::abs(v(lateDeath) - expected) > 1e-9) return fail("mapping is not W - G exp(-L/G)");
    auto finalCtx = context; finalCtx.finalFightLeaf = true;
    search::SilverSearcher finalSearcher(silverSearchRoot(bc), finalCtx);
    finalSearcher.evalWeights.lossCeiling = true;
    if (!(finalSearcher.scoreEndState(lateDeath) < finalSearcher.scoreEndState(lowWin)))
        return fail("final-fight leaf death above its win");
    searcher.evalWeights.lossCeiling = false;
    if (v(capLoss) != offCap || v(lateDeath) != offLateDeath) return fail("off is not the default");
    std::cout << "silver_loss_ceiling PASS\n";
    return 0;
}

// Incense Heart phase (STS_SILVER_INCENSE_HEART_PHASE): off by default; on, a Shield & Spear win
// with Incense Burner moves by scale × the probe's pp for the counter; no other fight, no loss.
int testSilverIncenseHeartPhase() {
    auto fail = [&](const std::string &msg) {
        std::cout << "silver_incense_heart_phase FAIL: " << msg << '\n';
        return 1;
    };
    GameContext gc(CharacterClass::IRONCLAD, 424243, 20);
    gc.relics.add({RelicId::INCENSE_BURNER, 0});
    gc.curRoom = Room::ELITE;
    BattleContext bc;
    bc.init(gc, MonsterEncounter::SHIELD_AND_SPEAR);
    search::SilverSearchContext context;
    context.act = 4;
    search::SilverSearcher searcher(silverSearchRoot(bc), context);
    auto score = [&](const BattleContext &base, Outcome outcome, int counter) {
        BattleContext end = base;
        end.outcome = outcome;
        end.player.incenseBurnerCounter = counter;
        return searcher.scoreEndState(end);
    };
    if (searcher.evalWeights.incenseHeartPhaseScale != 0) return fail("default is not off");
    if (score(bc, Outcome::PLAYER_VICTORY, 4) != score(bc, Outcome::PLAYER_VICTORY, 2)) return fail("off: counter moves win");
    const double loss = score(bc, Outcome::PLAYER_LOSS, 4);
    searcher.evalWeights.incenseHeartPhaseScale = search::kDefaultIncenseHeartPhaseScale;
    const double expect = search::kDefaultIncenseHeartPhaseScale
        * (search::kIncenseHeartPhaseKillPp[4] - search::kIncenseHeartPhaseKillPp[2]);
    if (std::abs((score(bc, Outcome::PLAYER_VICTORY, 4) - score(bc, Outcome::PLAYER_VICTORY, 2)) - expect) > 1e-9)
        return fail("on: counter 4 vs 2 is not the priced difference");
    if (loss != score(bc, Outcome::PLAYER_LOSS, 4)) return fail("loss branch changed");
    BattleContext other;
    other.init(gc, MonsterEncounter::GREMLIN_NOB);
    if (score(other, Outcome::PLAYER_VICTORY, 4) != score(other, Outcome::PLAYER_VICTORY, 2))
        return fail("on: another fight depends on the counter");
    std::cout << "silver_incense_heart_phase PASS\n";
    return 0;
}

// #544: a replayable zero-cost draw (two Finesse) must not trap Silver's
// rollout policy in a loop that never attacks. Before the fix every playout
// here ran ~142k actions to the engine's loop guard and scored that loss
// above a win through the per-draw bonus.
int testSilverRolloutZeroCostLoop() {
    auto fail = [&](const std::string &msg) {
        std::cout << "silver_rollout_zero_cost_loop FAIL: " << msg << '\n';
        return 1;
    };
    GameContext gc(CharacterClass::IRONCLAD, 111129000, 20);
    gc.curRoom = Room::MONSTER;
    gc.deck = {};
    for (int i = 0; i < 2; ++i) gc.deck.obtainRaw(Card(CardId::STRIKE_RED));
    for (int i = 0; i < 2; ++i) gc.deck.obtainRaw(Card(CardId::DEFEND_RED));
    for (int i = 0; i < 2; ++i) gc.deck.obtainRaw(Card(CardId::FINESSE));
    BattleContext bc;
    bc.init(gc, MonsterEncounter::JAW_WORM);
    search::SilverSearchContext context;
    context.act = 1;
    search::SilverSearcher searcher(silverSearchRoot(bc), context);
    const double value = searcher.rolloutValue(silverSearchRoot(bc));
    if (searcher.stats.rolloutPlayouts != 1) return fail("expected one playout");
    if (searcher.stats.rolloutActions > 2000)
        return fail("playout took " + std::to_string(searcher.stats.rolloutActions) + " actions");
    if (value < searcher.evalWeights.winBonus) return fail("playout did not win: value " + std::to_string(value));
    searcher.search(200);
    if (searcher.stats.rolloutActions > 200 * 2000) return fail("search playouts still loop");
    std::cout << "silver_rollout_zero_cost_loop PASS\n";
    return 0;
}
