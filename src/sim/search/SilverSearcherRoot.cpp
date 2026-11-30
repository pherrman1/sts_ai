// Root-level entry points of SilverSearcher: root action preparation, the
// Gumbel sequential-halving root search and the root result readers (split
// out of SilverSearcher.cpp). See SilverSearcher.h.

#include "sim/search/SilverSearcher.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

#include "sim/search/SilverDominance.h"

using namespace sts;

std::size_t search::SilverSearcher::prepareRootActions() {
    if (root->state->outcome == Outcome::UNDECIDED && root->edges.empty()) {
        enumerateActionsForNode(*root, *root->state);
    }
    return root->edges.size();
}

search::Action search::SilverSearcher::bestAction() const {
    if (root->edges.empty()) {
        throw std::runtime_error("SilverSearcher::bestAction() called with no available actions");
    }
    if (gumbelChoice >= 0 && gumbelChoice < static_cast<int>(root->edges.size())) {
        return root->edges[gumbelChoice].action;
    }
    int bestEdgeIdx = 0;
    std::int32_t maxVisits = root->edges[0].visitCount;
    for (int i = 1; i < static_cast<int>(root->edges.size()); ++i) {
        if (root->edges[i].visitCount > maxVisits) {
            maxVisits = root->edges[i].visitCount;
            bestEdgeIdx = i;
        }
    }
    return root->edges[bestEdgeIdx].action;
}

std::int64_t search::SilverSearcher::searchGumbelRoot(std::int64_t simulations, const GumbelRoot &gumbel,
                                                      std::uint64_t seed) {
    gumbelChoice = -1;
    if (root->state->outcome != Outcome::UNDECIDED) return 0;
    if (prepareRootActions() < 2 || simulations <= 0) return 0;
    if (profile) profile->rootTurn = root->state->turn;
    const int n = static_cast<int>(root->edges.size());
    const bool usePrior = static_cast<int>(rootPrior.size()) == n;
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> unit(std::nextafter(0.0, 1.0), 1.0);
    std::vector<double> base(n);   // g + logit
    for (int i = 0; i < n; ++i) {
        const double logit = usePrior ? std::log(std::max(rootPrior[i], 1e-12)) : 0.0;
        base[i] = gumbel.noise * -std::log(-std::log(unit(rng))) + logit;
    }
    std::vector<int> candidates(n);
    for (int i = 0; i < n; ++i) candidates[i] = i;
    // DOM_ROOT (#1057): a root End Turn that "card c, then End Turn" dominates (DOM_END_ADJ) is no candidate. The
    // other edges keep their Gumbel draws, so the remaining candidates are those of the same seed without it.
    if (orderDominance & DOM_ROOT) {
        if (root->pruneEpoch != pruneEpochNow) {
            const unsigned saved = dominanceObserve;
            dominanceObserve |= DOM_END_ADJ | (orderDominance & DOM_RELAX);
            applyOrderDominance(*root, nullptr, -1, root);
            dominanceObserve = saved;
        }
        candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&](int i) {
            return (root->edges[i].domMask & DOM_END_ADJ) != 0;
        }), candidates.end());
        if (candidates.empty()) for (int i = 0; i < n; ++i) candidates.push_back(i);
    }
    std::stable_sort(candidates.begin(), candidates.end(), [&](int a, int b) { return base[a] > base[b]; });
    candidates.resize(std::min(static_cast<int>(candidates.size()), std::max(1, gumbel.k)));
    const auto score = [&](int i) {
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        std::int32_t maxVisits = 0;
        for (const auto &e : root->edges) {
            maxVisits = std::max(maxVisits, e.visitCount);
            if (e.visitCount == 0 || e.node == nullptr || e.node->simulationCount == 0) continue;
            const double q = selectionValue(*e.node);
            lo = std::min(lo, q);
            hi = std::max(hi, q);
        }
        const auto &e = root->edges[i];
        double q01 = 0;
        if (e.visitCount > 0 && e.node != nullptr && e.node->simulationCount > 0)
            q01 = hi > lo ? (selectionValue(*e.node) - lo) / (hi - lo) : 0.5;
        return base[i] + (gumbel.cVisit + maxVisits) * gumbel.cScale * q01;
    };
    const int phases = std::max(1, static_cast<int>(std::ceil(std::log2(static_cast<double>(candidates.size())))));
    std::int64_t spent = 0;
    struct ForcedReset {
        int &edge;
        const GumbelRoot *&nonRoot;
        ~ForcedReset() { edge = -1; nonRoot = nullptr; }
    } forcedReset{forcedRootEdge, gumbelNonRoot};
    gumbelNonRoot = gumbel.nonRoot ? &gumbel : nullptr;
    // Returns true when gumbelStopPolicy ends the search at this boundary (only before the last one).
    const auto observe = [&](int boundary, const std::vector<double> &scores) {
        const bool canStop = gumbelStopPolicy && boundary < phases;
        if (!gumbelBoundaryObserver && !canStop) return false;
        std::vector<double> q(n, std::numeric_limits<double>::quiet_NaN());
        for (int i = 0; i < n; ++i) {
            const auto &e = root->edges[i];
            if (e.visitCount > 0 && e.node != nullptr && e.node->simulationCount > 0) q[i] = selectionValue(*e.node);
        }
        const GumbelBoundary b{boundary, phases, spent, candidates, scores, q};
        if (gumbelBoundaryObserver) gumbelBoundaryObserver(b);
        return canStop && gumbelStopPolicy(b);
    };
    if (candidates.size() > 1 && observe(0, base)) {
        gumbelChoice = candidates.front();
        return spent;
    }
    for (int phase = 0; phase < phases && candidates.size() > 1; ++phase) {
        const std::int64_t left = simulations - spent;
        const int phasesLeft = phases - phase;
        const auto cands = static_cast<std::int64_t>(candidates.size());
        // backLoaded: phase p gets 2^p / (2^P - 2^p) of what is left (the last phase all of it).
        const std::int64_t each = gumbel.backLoaded
            ? std::max<std::int64_t>(1, static_cast<std::int64_t>(static_cast<double>(left) * std::ldexp(1.0, phase)
                  / (std::ldexp(1.0, phases) - std::ldexp(1.0, phase))) / cands)
            : std::max<std::int64_t>(1, left / (phasesLeft * cands));
        for (const int c : candidates) {
            forcedRootEdge = c;
            for (std::int64_t s = 0; s < each; ++s) step();
            spent += each;
        }
        std::vector<double> scores(n);
        for (const int c : candidates) scores[c] = score(c);
        std::stable_sort(candidates.begin(), candidates.end(), [&](int a, int b) { return scores[a] > scores[b]; });
        if (observe(phase + 1, scores)) {
            gumbelChoice = candidates.front();
            return spent;
        }
        candidates.resize((candidates.size() + 1) / 2);
    }
    gumbelChoice = candidates.front();
    return spent;
}

double search::SilverSearcher::topTwoVisitShareGap() const {
    if (root->edges.size() < 2) {
        return 1.0;
    }
    std::int64_t first = 0;
    std::int64_t second = 0;
    std::int64_t total = 0;
    for (const auto &e : root->edges) {
        total += e.visitCount;
        if (e.visitCount > first) {
            second = first;
            first = e.visitCount;
        } else if (e.visitCount > second) {
            second = e.visitCount;
        }
    }
    return total > 0 ? static_cast<double>(first - second) / static_cast<double>(total) : 0.0;
}
