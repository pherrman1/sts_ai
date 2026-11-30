// one_combat/act_fight_probe.cpp -- Act-fight probe card-draft policy (STS_ACT_FIGHT_PROBE_*).
// Moved verbatim from apps/one_combat.cpp (Refactor G8, move-only split).

#include "one_combat/driver_shared.h"
#include "one_combat/one_combat_internal.h"

using namespace sts;

// Death itself is a discontinuity, and HP is most valuable near the danger
// boundary rather than linearly.  This utility is deliberately encounter-agnostic:
// a hard fight matters because it lowers survival/HP in the simulations, not
// because we gave it a hand-authored tier.
static double nonlinearHpSafety(int hp, int maxHp) {
    const double fraction = maxHp > 0 ? (double)hp / maxHp : 0.0;
    return 1.0 / (1.0 + std::exp(-(fraction - 0.35) / 0.10));
}

static double allActFightUtility(const FutureFightProbe &probe, int decisionFloor) {
    double utility = 0.0;
    for (const auto &f : probe.fights) {
        const int floorsAway = std::max(0, f.floor - decisionFloor);
        const double urgency = std::pow(g_actFightProbeFloorDecay, floorsAway);
        // Reaching this record is its occurrence indicator.  Averaging over
        // sampled queues thus estimates P(occurs) * P(survives | occurs), while
        // the sigmoid values a post-fight safety buffer without treating HP as
        // a linear resource.
        utility += urgency * (f.passed ? nonlinearHpSafety(f.hp, f.maxHp) : -1.0);
    }
    return utility;
}

// Full-act, encounter-distribution card policy.  Candidates are card offers
// plus Skip.  Every candidate sees the same sampled hidden encounter queues
// (common random numbers), follows the actual selected map route to the boss,
// and is ranked solely by allActFightUtility -- no V/card scorer is queried for
// this immediate decision.
bool actFightProbeDraftPolicy(GameContext &gc) {
    if (t_oocContinuation) return false;  // branch continuations never consult oracles
    if (!g_actFightProbeDraft) return false;
    using RT = search::GameAction::RewardsActionType;
    auto &r = gc.info.rewardsContainer;
    const PathHistory *const savedPath = t_curPath;
    const PathHistory basePath = savedPath ? *savedPath : PathHistory{};
    while (r.cardRewardCount > 0) {
        const int rIdx = r.cardRewardCount - 1;
        const int nCards = r.cardRewards[rIdx].size();
        double bestScore = -1e100;
        int bestIdx = 5;  // the simulator evaluates Skip as a normal candidate
        // Diagnostic: compute the baseline floor-model pick for comparison
        int baselinePick = 5;
        if (g_actFightProbeTrace)
            baselinePick = nativeFloorCardPick(gc, rIdx);
        // Per-candidate per-future probes saved for trace breakdown
        std::vector<std::vector<FutureFightProbe>> traceFutureProbes;
        if (g_actFightProbeTrace)
            traceFutureProbes.resize(nCards + 1);
        std::vector<double> candidateScores(nCards + 1, 0.0);
        for (int cand = 0; cand <= nCards; ++cand) {
            const int cardIdx = cand < nCards ? cand : 5;
            double total = 0.0;
            for (int f = 0; f < g_actFightProbeFutures; ++f) {
                // Depends on the decision/future but never on candidate: exact
                // same encounter possibilities for each offered card.
                const std::uint64_t branchSeed = gc.seed
                    ^ (0x9e3779b97f4a7c15ULL * (std::uint64_t)(f + 1))
                    ^ (0xbf58476d1ce4e5b9ULL * (std::uint64_t)(gc.floorNum + 31 * rIdx));
                GameContext branch = detachedCounterfactualCopy(gc);
                search::GameAction(RT::CARD, rIdx, cardIdx).execute(branch);
                resampleRemainingActEncounters(branch, branchSeed);
                FutureFightProbe probe;
                finishOocCounterfactual(std::move(branch), g_actFightProbeSims,
                                        branchSeed, basePath, -1, false, &probe, gc.act,
                                        nullptr, g_actFightProbePredict);
                total += allActFightUtility(probe, gc.floorNum);
                if (g_actFightProbeTrace)
                    traceFutureProbes[cand].push_back(probe);
            }
            const double score = total / std::max(1, g_actFightProbeFutures);
            candidateScores[cand] = score;
            if (score > bestScore) { bestScore = score; bestIdx = cardIdx; }
        }
        if (g_actFightProbeTrace) {
            // Consecutive-oracle-override counter
            static int consecutiveOverrideCount = 0;
            const bool oracleOverrides = (bestIdx != baselinePick);
            if (oracleOverrides) ++consecutiveOverrideCount;
            else consecutiveOverrideCount = 0;
            std::cerr << "[act-fight draft floor=" << gc.floorNum << " act=" << gc.act
                      << " baseline=" << (baselinePick == 5 ? "skip" : r.cardRewards[rIdx][baselinePick].getName())
                      << "(" << baselinePick << ")"
                      << " overrides=" << consecutiveOverrideCount << "]\n  scores:";
            for (int cand = 0; cand <= nCards; ++cand) {
                if (cand == nCards) std::cerr << " skip=" << candidateScores[cand];
                else std::cerr << ' ' << r.cardRewards[rIdx][cand].getName()
                               << '=' << candidateScores[cand];
            }
            std::cerr << " -> " << (bestIdx == 5 ? "skip" : r.cardRewards[rIdx][bestIdx].getName());
            if (oracleOverrides)
                std::cerr << " OVERRIDES";
            std::cerr << '\n';
            // Per-future fight breakdown for the winning candidate
            const int winCand = (bestIdx == 5) ? nCards : bestIdx;
            std::cerr << "  futures=" << g_actFightProbeFutures
                      << " floor-dcy=" << g_actFightProbeFloorDecay << ':';
            for (int f = 0; f < (int)traceFutureProbes[winCand].size()
                              && f < g_actFightProbeFutures; ++f) {
                const auto &probe = traceFutureProbes[winCand][f];
                double futUtil = allActFightUtility(probe, gc.floorNum);
                std::cerr << (f ? " |" : " [") << "f" << f
                          << " util=" << futUtil;
                for (const auto &fight : probe.fights) {
                    const int floorsAway = std::max(0, fight.floor - gc.floorNum);
                    const double urgency = std::pow(g_actFightProbeFloorDecay, floorsAway);
                    const double safety = fight.passed
                        ? nonlinearHpSafety(fight.hp, fight.maxHp) : -1.0;
                    std::cerr << " " << (fight.passed ? "W" : "L")
                              << " f" << fight.floor
                              << " " << monsterEncounterEnumNames[(int)fight.encounter]
                              << " hp" << fight.hp << "/" << fight.maxHp
                              << " d" << floorsAway
                              << " u" << urgency
                              << " s" << safety;
                }
                std::cerr << ']';
            }
            std::cerr << '\n';
        }
        // Margin gate: if the oracle isn't confident enough about its best pick,
        // fall through to the baseline card policy for this rewards screen.
        if (g_actFightProbeMargin > 0.0) {
            double secondScore = -1e100;
            for (int cand = 0; cand <= nCards; ++cand) {
                const int cardIdx = cand < nCards ? cand : 5;
                if (cardIdx == bestIdx) continue;
                if (candidateScores[cand] > secondScore) secondScore = candidateScores[cand];
            }
            const double margin = bestScore - secondScore;
            if (margin < g_actFightProbeMargin) {
                if (g_actFightProbeTrace)
                    std::cerr << "  margin=" << margin << " < " << g_actFightProbeMargin
                              << " -> fallback\n";
                t_curPath = savedPath;
                return false;
            }
            if (g_actFightProbeTrace)
                std::cerr << "  margin=" << margin << " >= " << g_actFightProbeMargin << " fire\n";
        }
        search::GameAction(RT::CARD, rIdx, bestIdx).execute(gc);
    }
    t_curPath = savedPath;
    return true;
}
