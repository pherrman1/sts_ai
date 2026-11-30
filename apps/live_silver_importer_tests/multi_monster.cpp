// Multi-monster import, half-dead and multi-hit fixtures.
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runMultiMonsterChecks(const std::vector<Fixture> &fixtures) {
    const auto multi = multiFixture();
    auto multiImported = one_combat::advisor::importSilverRoot(multi.observation);
    if (!multiImported.ok) throw std::runtime_error("multi-enemy import failed: " + multiImported.reason);
    auto multiCanonical = multi.wire;
    multiCanonical.isolatedSearchSeed = multiImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(multiCanonical, multiImported.wire))
        throw std::runtime_error("multi-enemy native parity failed: count="
            + std::to_string(multiCanonical.monsterCount) + "/"
            + std::to_string(multiImported.wire.monsterCount)
            + " alive=" + std::to_string(multiCanonical.monstersAlive) + "/"
            + std::to_string(multiImported.wire.monstersAlive)
            + " encounter=" + std::to_string(multiCanonical.encounter) + "/"
            + std::to_string(multiImported.wire.encounter)
            + " m0move=" + std::to_string(multiCanonical.monsters[0].moveHistory[0]) + "/"
            + std::to_string(multiImported.wire.monsters[0].moveHistory[0])
            + " m1move=" + std::to_string(multiCanonical.monsters[1].moveHistory[0]) + "/"
            + std::to_string(multiImported.wire.monsters[1].moveHistory[0]));
    {
        // Final-HP capture: each simulation at the current root is one
        // sample, root edges partition the root layer, extends accumulate,
        // a new root restarts, and capturing never changes the search.
        using Capture = sts::search::SilverOutcomeCapture;
        const auto &wire = fixtures[1].wire;
        const auto samples = [](const Capture::Layer &layer) {
            std::int64_t sum = 0;
            for (const auto n : layer.hpCounts) sum += n;
            const auto deathBin = layer.hpCounts.empty() ? 0 : layer.hpCounts[0];
            if (sum != layer.count || deathBin != layer.deaths || layer.unresolved < 0)
                throw std::runtime_error("final-HP layer counts are inconsistent");
            return layer.count + layer.unresolved;
        };
        const auto partitions = [&](const one_combat::advisor::NativeSilverDecision &d,
                                    std::int64_t expected) {
            const auto &root = d.outcomes.root;
            if (!d.accepted || samples(root) != expected
                || d.outcomes.edges.size() != d.rootActionSummaries.size()
                || d.rootHp != wire.player.curHp || d.rootMaxHp != wire.player.maxHp)
                throw std::runtime_error("final-HP root layer does not match the search");
            std::int64_t edgeSamples = 0, deaths = 0, unresolved = 0;
            std::vector<std::int64_t> hp(root.hpCounts.size(), 0);
            for (const auto &edge : d.outcomes.edges) {
                edgeSamples += samples(edge);
                deaths += edge.deaths;
                unresolved += edge.unresolved;
                if (edge.hpCounts.size() > hp.size())
                    throw std::runtime_error("final-HP edge exceeds the root axis");
                for (std::size_t i = 0; i < edge.hpCounts.size(); ++i) hp[i] += edge.hpCounts[i];
            }
            if (edgeSamples != expected || deaths != root.deaths
                || unresolved != root.unresolved || hp != root.hpCounts)
                throw std::runtime_error("final-HP root edges do not partition the root layer");
        };
        SilverSearchSession session;
        const auto first = session.decide(wire, 96);
        partitions(first, 96);
        for (std::size_t i = 0; i < first.rootActionSummaries.size(); ++i)
            if (samples(first.outcomes.edges[i]) != first.rootActionSummaries[i].edgeVisits)
                throw std::runtime_error("fresh-root edge samples differ from edge visits");
        if (first.outcomes.root.count == 0)
            throw std::runtime_error("final-HP capture recorded no resolved combat");
        partitions(session.extend(32), 128);
        const auto other = session.decide(fixtures[0].wire, 40);
        if (!other.accepted || samples(other.outcomes.root) != 40)
            throw std::runtime_error("a new root did not restart the final-HP capture");

        SilverSearcher plain(battleContextFromWire(wire), searchContextFromWire(wire));
        SilverSearcher captured(battleContextFromWire(wire), searchContextFromWire(wire));
        Capture capture;
        captured.outcomes = &capture;
        plain.search(200);
        captured.search(200);
        const auto &a = plain.rootNode(), &b = captured.rootNode();
        bool same = a.edges.size() == b.edges.size() && a.simulationCount == b.simulationCount
            && a.evaluationSum == b.evaluationSum
            && plain.bestAction().bits == captured.bestAction().bits;
        for (std::size_t i = 0; same && i < a.edges.size(); ++i)
            same = a.edges[i].visitCount == b.edges[i].visitCount;
        if (!same || samples(capture.root) != 200)
            throw std::runtime_error("final-HP capture changed the Silver search");
    }
    {
        // The Java v4 producer does not emit monsterTurnIdx at a stable
        // player decision. A missing field must retain the native player-
        // turn sentinel, not schedule monsters after the next card play.
        auto producerShaped = multi.observation;
        producerShaped["silverRoot"]["combat"].erase("monsterTurnIdx");
        const auto imported = one_combat::advisor::importSilverRoot(producerShaped);
        if (!imported.ok || imported.wire.monsterTurnIdx != multi.wire.monsterTurnIdx)
            throw std::runtime_error("missing producer monsterTurnIdx changed player-turn phase");
        auto session = makeSilverSearchSession();
        SilverSearchConfig config;
        config.simulationsPerDecision = 64;
        config.adaptiveEnabled = false;
        const auto decision = runSilverDecision(*session, imported.wire, config);
        const auto tree = session->snapshot(256);
        if (!decision.accepted || !tree.accepted)
            throw std::runtime_error("producer-shaped root search failed");
        bool sawCard = false;
        for (const auto &edge : tree.edges) {
            if (edge.parentId != tree.rootId || !edge.hasAction
                || edge.action.type != silver_bridge::SemanticActionType::CARD) continue;
            sawCard = true;
            const auto child = std::find_if(tree.nodes.begin(), tree.nodes.end(),
                [&](const auto &node) { return node.id == edge.childId; });
            if (child == tree.nodes.end() || child->isChanceNode || !child->hasState
                || child->state.player.curHp != imported.wire.player.curHp
                || child->state.monsterTurnIdx != imported.wire.monsterTurnIdx)
                throw std::runtime_error("card play scheduled a monster turn at player boundary");
        }
        if (!sawCard) throw std::runtime_error("producer-shaped search explored no root card");
    }
    {
        // Render an actual targeted card successor through the public v4
        // fields.  Do not copy native status bits or infer the target from
        // actionManager.lastCard: the Java queue item owns the resolved
        // AbstractMonster identity.
        GameContext game(CharacterClass::IRONCLAD, multi.wire.isolatedSearchSeed, 0);
        game.act = 1;
        game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::THREE_CULTIST);
        for (int i = 0; i < multi.wire.monsterCount; ++i)
            live.monsters.arr[i].moveHistory[0] = static_cast<MMID>(
                multi.wire.monsters[i].moveHistory[0]);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        int handIndex = -1;
        for (int i = 0; i < live.cards.cardsInHand; ++i) {
            if (live.cards.hand[i].id == CardId::STRIKE_RED) {
                handIndex = i;
                break;
            }
        }
        if (handIndex < 0) throw std::runtime_error("multi-target Strike is absent");
        sts::search::Action(sts::search::ActionType::CARD, handIndex, 2).execute(live);
        auto successorWire = makeSilverBattleStateWire(
            live, knowledge, makeSilverRunContext(game), multi.wire.isolatedSearchSeed);
        if (!successorWire.valid || successorWire.curCardQueueItem.target != 2
            || successorWire.player.lastTargetedMonster != 2)
            throw std::runtime_error("native multi-target queue state did not resolve slot 2");
        auto rendered = javaLikeDynamicObservation(
            successorWire, "MONSTER", "three-cultist-card-successor");
        setProducerV4CardObservation(rendered, successorWire);
        const auto imported = one_combat::advisor::importSilverRoot(rendered);
        if (!imported.ok)
            throw std::runtime_error("v4 multi-target successor import failed: "
                + imported.reason);
        if (imported.wire.curCardQueueItem.target != 2
            || imported.wire.player.lastTargetedMonster != 2)
            throw std::runtime_error("v4 multi-target queue target was not preserved");
    }
    auto sparseSlots = multi.observation;
    sparseSlots["silverRoot"]["combat"]["monsters"].erase(
        sparseSlots["silverRoot"]["combat"]["monsters"].begin() + 1);
    const auto sparseImported = one_combat::advisor::importSilverRoot(sparseSlots);
    if (!sparseImported.ok || sparseImported.wire.monsterCount != 3
        || sparseImported.wire.monsters[1].id != static_cast<std::int16_t>(MonsterId::INVALID)
        || sparseImported.wire.monsters[2].idx != 2)
        throw std::runtime_error("stable monster-slot identity was compacted after a death");
    auto halfDead = multi.observation;
    halfDead["silverRoot"]["combat"]["monsters"][0]["halfDead"] = true;
    halfDead["silverRoot"]["combat"]["monsters"][0]["dead"] = false;
    const auto halfDeadImported = one_combat::advisor::importSilverRoot(halfDead);
    if (!halfDeadImported.ok || !halfDeadImported.wire.monsters[0].halfDead
        || halfDeadImported.wire.monstersAlive != 2)
        throw std::runtime_error("half-dead monster state was not preserved");
    {
        // Java publishes a fleeing thief as dead (isDeadOrEscaped) with HP
        // left before "escaping" (AbstractMonster.escaped) flips at the end
        // of the escape animation; the live target list already drops it.
        auto fleeing = multi.observation;
        auto &fleeingCombat = fleeing["silverRoot"]["combat"];
        fleeingCombat["monsters"][0]["dead"] = true;
        fleeingCombat["monsters"][0]["escaping"] = false;
        fleeingCombat["monstersAlive"] = 2;
        for (const char *flag : {"1", "0"}) {
            setenv("STS_IMPORTER_ESCAPING_MONSTER_FIX", flag, 1);
            const bool fixed = std::string(flag) == "1";
            one_combat::advisor::SilverImportContext context;
            const auto imported = one_combat::advisor::importSilverRoot(fleeing, context);
            if (!imported.ok || imported.wire.monstersAlive != 2
                || imported.wire.monsters[0].isEscapingB != fixed
                || imported.wire.monsters[0].curHp <= 0)
                throw std::runtime_error(std::string("fleeing monster import, flag=") + flag);
            SilverSearchSession session;
            const auto decision = session.decide(imported.wire, 200);
            if (!decision.accepted) throw std::runtime_error("fleeing monster search: " + decision.failureReason);
            bool targetedFleeing = false, unlowered = false;
            for (const auto &action : decision.legalActions) {
                targetedFleeing = targetedFleeing || action.target == 0;
                const auto live = one_combat::advisor::selectedLiveAction(action, context, fleeing);
                unlowered = unlowered || live.is_null();
                if (!live.is_null() && action.target > 0 && live.value("targetIndex", -1) != action.target)
                    throw std::runtime_error("fleeing monster shifted the live target index");
            }
            if (fixed ? (targetedFleeing || unlowered) : !(targetedFleeing && unlowered))
                throw std::runtime_error(std::string("fleeing monster targeting, flag=") + flag);
        }
        unsetenv("STS_IMPORTER_ESCAPING_MONSTER_FIX");
    }
    const auto multiHit = multiHitFixture();
    auto multiHitImported = one_combat::advisor::importSilverRoot(
        genericObservation(multiHit, "multi-hit-damage-entry"));
    if (!multiHitImported.ok)
        throw std::runtime_error("multi-hit damage import failed: " + multiHitImported.reason);
    auto multiHitCanonical = multiHit.wire;
    multiHitCanonical.isolatedSearchSeed = multiHitImported.wire.isolatedSearchSeed;
    if (multiHitImported.wire.player.timesDamagedThisCombat != 6
        || multiHitImported.wire.player.lastAttackUnblockedDamage != 4
        || !convertedStatesEqualForSearch(multiHitCanonical, multiHitImported.wire))
        throw std::runtime_error("multi-hit damage parity failed: "
            + json::diff(battleStateWireEnvelope(multiHitCanonical),
                         battleStateWireEnvelope(multiHitImported.wire)).dump());
}
