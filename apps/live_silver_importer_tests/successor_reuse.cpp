// Schema-v4 successors, deduplication, and retained-root reuse across decisions.
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runSuccessorAndRootReuseChecks(const std::vector<Fixture> &fixtures, const SilverSearchConfig &config) {
    const auto v4Successor = successorFixture(fixtures[0], CardId::STRIKE_RED);
    const auto v4Continuation = genericObservation(v4Successor, "v4-normal-card");
    const auto v4ContinuationImported = one_combat::advisor::importSilverRoot(v4Continuation);
    if (!v4ContinuationImported.ok)
        throw std::runtime_error("v4 continuation import failed: "
            + v4ContinuationImported.reason);
    auto v4ContinuationCanonical = v4Successor.wire;
    normalizeDynamicObservationIdentity(v4ContinuationCanonical);
    if (!v4ContinuationCanonical.discardPile.unknown.empty())
        v4ContinuationCanonical.curCardQueueItem.card.uniqueId =
            v4ContinuationCanonical.discardPile.unknown.front().uniqueId;
    v4ContinuationCanonical.isolatedSearchSeed = v4ContinuationImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(v4ContinuationCanonical,
                                       v4ContinuationImported.wire))
        throw std::runtime_error("v4 continuation search-state parity failed");
    // An observed pending card queue (a Double Tap copy of the played
    // card) is imported item by item with the played card's identity.
    {
        auto withQueue = v4Continuation;
        auto copy = producerQueueJson(v4Successor.wire.curCardQueueItem);
        copy["purgeOnUse"] = true;
        copy["autoplay"] = true;
        withQueue["silverRoot"]["combat"]["pendingCardQueue"] = json::array({copy});
        const auto queued = one_combat::advisor::importSilverRoot(withQueue);
        if (!queued.ok || !queued.wire.pendingCardQueueObserved || queued.wire.pendingCardQueue.size() != 1
            || !queued.wire.pendingCardQueue[0].purgeOnUse || !queued.wire.pendingCardQueue[0].autoplay
            || queued.wire.pendingCardQueue[0].card.uniqueId != queued.wire.curCardQueueItem.card.uniqueId)
            throw std::runtime_error("pending card queue was not imported");
        if (v4ContinuationImported.wire.pendingCardQueueObserved)
            throw std::runtime_error("absent pending card queue was treated as observed");
        auto generated = copy;
        generated["card"]["uuid"] = "generated-copy-not-in-any-pile";
        generated["energyOnUse"] = 2;
        generated["freeToPlay"] = true;
        generated["ignoreEnergyTotal"] = true;
        generated["exhaustOnUse"] = true;
        withQueue["silverRoot"]["combat"]["pendingCardQueue"] = json::array({generated, copy});
        const auto ordered = one_combat::advisor::importSilverRoot(withQueue);
        if (!ordered.ok || ordered.wire.pendingCardQueue.size()!=2
                || ordered.wire.pendingCardQueue[0].card.uniqueId == ordered.wire.curCardQueueItem.card.uniqueId
                || ordered.wire.pendingCardQueue[1].card.uniqueId != ordered.wire.curCardQueueItem.card.uniqueId)
            throw std::runtime_error("generated/same-instance pending queue identity or order lost");
        auto restored = battleContextFromWire(ordered.wire);
        if (restored.cardQueue.size!=2 || !restored.cardQueue.front().exhaustOnUse
                || !restored.cardQueue.front().ignoreEnergyTotal || !restored.cardQueue.front().freeToPlay
                || restored.cardQueue.front().energyOnUse!=2
                || restored.cardQueue.front().card.uniqueId != ordered.wire.pendingCardQueue[0].card.uniqueId)
            throw std::runtime_error("producer pending queue flags lost in native reconstruction");
        withQueue["silverRoot"]["combat"]["pendingCardQueue"] = json::array();
        const auto empty = one_combat::advisor::importSilverRoot(withQueue);
        if (!empty.ok || !empty.wire.pendingCardQueueObserved || !empty.wire.pendingCardQueue.empty())
            throw std::runtime_error("observed empty queue lost completeness");
        for (const char *field : {"isEndTurn", "triggerOnUse", "ignoreEnergyTotal", "freeToPlay", "randomTarget",
                                 "autoplay", "purgeOnUse", "exhaustOnUse", "target", "energyOnUse", "regretCardCount", "card"}) {
            auto malformed = copy; malformed.erase(field);
            withQueue["silverRoot"]["combat"]["pendingCardQueue"] = json::array({malformed});
            if (one_combat::advisor::importSilverRoot(withQueue).reason != "silver_card_queue_item")
                throw std::runtime_error(std::string("missing pending queue field accepted: ")+field);
        }
        for (auto malformed : {json{{"target",5}}, json{{"target",4}}, json{{"target",-1}}, json{{"energyOnUse",-1}},
                               json{{"autoplay","true"}}, json{{"energyOnUse",1.5}}, json{{"isEndTurn",true}}}) {
            auto bad = copy; bad.update(malformed);
            withQueue["silverRoot"]["combat"]["pendingCardQueue"] = json::array({bad});
            if (one_combat::advisor::importSilverRoot(withQueue).reason != "silver_card_queue_item")
                throw std::runtime_error("invalid pending queue flag/range accepted");
        }
        withQueue["silverRoot"]["combat"]["pendingCardQueue"] = json::array();
        for (int i=0;i<=sts::CardQueue::capacity;++i)
            withQueue["silverRoot"]["combat"]["pendingCardQueue"].push_back(copy);
        if (one_combat::advisor::importSilverRoot(withQueue).reason != "silver_card_queue_item")
            throw std::runtime_error("pending queue overflow accepted");
        auto failedCapture = v4Continuation;
        failedCapture["silverRoot"]["combat"]["pendingCardQueueError"] = "queue_not_settled";
        if (one_combat::advisor::importSilverRoot(failedCapture).reason != "silver_pending_card_queue_unrepresentable")
            throw std::runtime_error("failed pending queue capture fell back to replay");
        withQueue["silverRoot"]["combat"]["pendingCardQueue"] = 5;
        if (one_combat::advisor::importSilverRoot(withQueue).reason != "silver_card_queue_item")
            throw std::runtime_error("malformed pending card queue was accepted");
    }
    auto missingV4Queue = v4Continuation;
    missingV4Queue["silverRoot"]["combat"].erase("curCardQueueItem");
    if (one_combat::advisor::importSilverRoot(missingV4Queue).reason
        != "silver_card_queue_item")
        throw std::runtime_error("v4 continuation without CardQueueItem was accepted");
    auto dedupWire = one_combat::advisor::importSilverRoot(fixtures[0].observation).wire;
    std::vector<CardWire> allCards = dedupWire.hand;
    allCards.insert(allCards.end(), dedupWire.drawPile.unknown.begin(), dedupWire.drawPile.unknown.end());
    dedupWire.hand.clear();
    const auto appendCards = [&](CardId id, int count) {
        for (const auto &card : allCards) {
            if (card.id != static_cast<std::int16_t>(id) || count == 0) continue;
            dedupWire.hand.push_back(card);
            --count;
        }
        if (count != 0) throw std::runtime_error("dedup fixture card count unavailable");
    };
    appendCards(CardId::STRIKE_RED, 2);
    appendCards(CardId::DEFEND_RED, 2);
    appendCards(CardId::BASH, 1);
    auto dedupActions = enumerateSilverLegalActions(dedupWire);
    if (cardActionCount(dedupActions, CardId::STRIKE_RED) != 1
        || cardActionCount(dedupActions, CardId::DEFEND_RED) != 1
        || cardActionCount(dedupActions, CardId::BASH) != 1)
        throw std::runtime_error("live root did not collapse equivalent starter card actions");
    dedupWire.hand[1].retain = true;
    auto distinctActions = enumerateSilverLegalActions(dedupWire);
    if (cardActionCount(distinctActions, CardId::STRIKE_RED) != 2)
        throw std::runtime_error("relevant card-state difference was incorrectly deduplicated");
    auto unsupported = successorFixture(fixtures[0], CardId::DEFEND_RED).observation;
    unsupported["silverRoot"]["combat"]["playedThisTurn"][0]["id"] = "Bash";
    if (one_combat::advisor::importSilverRoot(unsupported).reason
        != "silver_unsupported_continuation")
        throw std::runtime_error("Bash continuation was not rejected");
    unsupported = successorFixture(fixtures[0], CardId::DEFEND_RED).observation;
    unsupported["silverRoot"]["combat"]["playerPowers"] = json::array({json{{"id", "Metallicize"}}});
    if (one_combat::advisor::importSilverRoot(unsupported).reason
        != "silver_unmapped_player_power")
        throw std::runtime_error("player power was not rejected");
    unsupported = successorFixture(fixtures[0], CardId::DEFEND_RED).observation;
    unsupported["silverRoot"]["combat"]["monsters"][0]["powers"] = json::array({json{{"id", "Ritual"}}});
    if (one_combat::advisor::importSilverRoot(unsupported).reason
        != "silver_unmapped_monster_power")
        throw std::runtime_error("monster power was not rejected");
    auto nonstarter = fixtures[0].observation;
    nonstarter["silverRoot"]["combat"]["draw"][0]["upgraded"] = true;
    if (one_combat::advisor::importSilverRoot(nonstarter).reason != "silver_nonstarter_deck")
        throw std::runtime_error("upgraded starter card was not rejected");
    const auto seed0 = one_combat::advisor::importSilverRoot(fixtures[0].observation).wire.isolatedSearchSeed;
    const auto seed1 = one_combat::advisor::importSilverRoot(
        successorFixture(fixtures[0], CardId::DEFEND_RED).observation).wire.isolatedSearchSeed;
    const auto seedOtherCombat = one_combat::advisor::importSilverRoot(fixtures[1].observation).wire.isolatedSearchSeed;
    if (seed0 != seed1 || seed0 == seedOtherCombat)
        throw std::runtime_error("Silver seed is not stable per combat");

    const Fixture *rerootRoot = nullptr;
    one_combat::advisor::SilverRootImportResult rerootImported;
    SilverDecisionResult rerootFirst;
    std::shared_ptr<SilverSearchSession> rerootSession;
    for (const auto &candidate : fixtures) {
        const auto entry = candidate.observation.value("combatEntryHash", "entry-v4");
        auto imported = one_combat::advisor::importSilverRoot(
            genericObservation(candidate, entry.c_str()));
        auto session = makeSilverSearchSession();
        auto decision = runSilverDecision(*session, imported.wire, config);
        if (decision.accepted && decision.action.type == silver_bridge::SemanticActionType::CARD
            && (decision.action.card.id == static_cast<std::int16_t>(CardId::STRIKE_RED)
                || decision.action.card.id == static_cast<std::int16_t>(CardId::DEFEND_RED))) {
            rerootRoot = &candidate;
            rerootImported = std::move(imported);
            rerootFirst = std::move(decision);
            rerootSession = std::move(session);
            break;
        }
    }
    if (rerootRoot == nullptr) throw std::runtime_error("no deterministic supported 1k root action");

    const auto exactSuccessor = successorForSemantic(*rerootRoot, rerootFirst.action);
    const auto exactImported = one_combat::advisor::importSilverRoot(exactSuccessor.observation);
    const auto exactDecision = runSilverDecision(*rerootSession, exactImported.wire, config);
    if (!exactDecision.accepted || !exactDecision.diagnostic.exactReroot
        || exactDecision.diagnostic.fallback || exactDecision.diagnostic.inheritedVisits <= 0)
        throw std::runtime_error("exact representative did not exact-reroot with inherited visits");

    auto disagreementSession = makeSilverSearchSession();
    const auto disagreementFirst = runSilverDecision(*disagreementSession, rerootImported.wire, config);
    auto otherAction = disagreementFirst.action;
    const auto otherCard = disagreementFirst.action.card.id
            == static_cast<std::int16_t>(CardId::STRIKE_RED)
        ? CardId::DEFEND_RED : CardId::STRIKE_RED;
    bool foundOther = false;
    for (const auto &action : enumerateSilverLegalActions(rerootImported.wire)) {
        if (action.type == silver_bridge::SemanticActionType::CARD
            && action.card.id == static_cast<std::int16_t>(otherCard)) {
            otherAction = action;
            foundOther = true;
            break;
        }
    }
    if (!foundOther) throw std::runtime_error("different supported action is absent");
    const auto disagreementSuccessor = successorForSemantic(*rerootRoot, otherAction);
    const auto disagreementImported = one_combat::advisor::importSilverRoot(disagreementSuccessor.observation);
    const auto disagreementDecision = runSilverDecision(
        *disagreementSession, disagreementImported.wire, config);
    if (!disagreementDecision.accepted || !disagreementDecision.diagnostic.exactReroot
        || disagreementDecision.diagnostic.fallback
        || disagreementDecision.diagnostic.fallbackReason != "none"
        || disagreementDecision.diagnostic.inheritedVisits <= 0
        || disagreementDecision.rootActionSummaries.empty())
        throw std::runtime_error("different listed action did not reuse its retained branch");

    auto otherEquivalentSession = makeSilverSearchSession();
    const auto otherEquivalentFirst = runSilverDecision(
        *otherEquivalentSession, rerootImported.wire, config);
    const auto otherEquivalentSuccessor = successorForSemantic(*rerootRoot, otherAction, true);
    const auto otherEquivalentImported = one_combat::advisor::importSilverRoot(
        otherEquivalentSuccessor.observation);
    const auto otherEquivalentDecision = runSilverDecision(
        *otherEquivalentSession, otherEquivalentImported.wire, config);
    // A different physical copy of an equivalent card reuses the retained
    // branch through findNodeUpToEquivalentCopy.
    if (!otherEquivalentFirst.accepted || !otherEquivalentDecision.accepted
        || otherEquivalentDecision.diagnostic.exactReroot
        || !otherEquivalentDecision.diagnostic.equivalentCopyReroot
        || otherEquivalentDecision.diagnostic.fallback
        || otherEquivalentDecision.diagnostic.fallbackReason != "none"
        || otherEquivalentDecision.diagnostic.inheritedVisits <= 0)
        throw std::runtime_error(
            "different listed action's equivalent copy did not reuse its retained branch");

    auto equivalentSession = makeSilverSearchSession();
    const auto equivalentFirst = runSilverDecision(*equivalentSession, rerootImported.wire, config);
    const auto equivalentSuccessor = successorForSemantic(*rerootRoot, equivalentFirst.action, true);
    const auto equivalentImported = one_combat::advisor::importSilverRoot(equivalentSuccessor.observation);
    if (convertedStatesEqualForSearch(exactImported.wire, equivalentImported.wire))
        throw std::runtime_error("equivalent-copy reroot test accidentally relaxed global equality");
    const auto equivalentDecision = runSilverDecision(*equivalentSession, equivalentImported.wire, config);
    if (!equivalentDecision.accepted || equivalentDecision.diagnostic.exactReroot
        || !equivalentDecision.diagnostic.equivalentCopyReroot
        || equivalentDecision.diagnostic.fallback
        || equivalentDecision.diagnostic.fallbackReason != "none"
        || equivalentDecision.diagnostic.inheritedVisits <= 0
        || equivalentDecision.rootActionSummaries.empty())
        throw std::runtime_error("equivalent physical copy did not reuse the retained root: exact="
            + std::to_string(equivalentDecision.diagnostic.exactReroot)
            + " fallback=" + std::to_string(equivalentDecision.diagnostic.fallback)
            + " reason=" + equivalentDecision.diagnostic.fallbackReason
            + " inherited=" + std::to_string(equivalentDecision.diagnostic.inheritedVisits));
    // The retained root names the other copy; actions must name live hand cards.
    for (const auto &summary : equivalentDecision.rootActionSummaries) {
        if (summary.action.type != silver_bridge::SemanticActionType::CARD) continue;
        const bool inHand = std::any_of(equivalentImported.wire.hand.begin(), equivalentImported.wire.hand.end(),
            [&](const CardWire &card) { return card.uniqueId == summary.action.card.uniqueId; });
        if (!inHand) throw std::runtime_error("equivalent-copy reroot lowered a card that is not in the live hand");
    }

    auto changedStateSession = makeSilverSearchSession();
    const auto changedStateFirst = runSilverDecision(*changedStateSession, rerootImported.wire, config);
    auto changedStateWire = equivalentImported.wire;
    if (changedStateWire.hand.empty()) throw std::runtime_error("changed-state fixture has no hand");
    changedStateWire.hand.front().retain = !changedStateWire.hand.front().retain;
    const auto changedStateDecision = runSilverDecision(*changedStateSession, changedStateWire, config);
    if (!changedStateFirst.accepted || !changedStateDecision.accepted
        || changedStateDecision.diagnostic.exactReroot
        || changedStateDecision.diagnostic.equivalentCopyReroot
        || !changedStateDecision.diagnostic.fallback
        || changedStateDecision.diagnostic.fallbackReason != "candidate_missing"
        || changedStateDecision.diagnostic.inheritedVisits != 0)
        throw std::runtime_error("non-equivalent card state incorrectly reused the retained root");
}
