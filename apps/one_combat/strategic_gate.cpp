// one_combat/strategic_gate.cpp -- Strategic datagen header/fingerprint and the Wave B regret gate (regretGateTail).
// Moved verbatim from apps/one_combat.cpp (Refactor G8, move-only split).

#include "one_combat/driver_shared.h"
#include "one_combat/one_combat_internal.h"

using namespace sts;

// Wave B regret decision: returns the index of the action to take (Q-max when
// Qmax − Q(a_heur) > eps, else a_heur), or -1 when a_heur is unidentifiable
// (caller falls back to the margin rule). Runs `heuristic` on a pre-state copy
// with a copied agent RNG stream and matches the successor fingerprint.
static int regretGateChoose(const GameContext &, const std::vector<search::GameAction> &,
                            const std::vector<double> &, double,
                            void (*)(GameContext &, search::ScumSearchAgent2 &),
                            const search::ScumSearchAgent2 &);
// ---------------------------------------------------------------------------
// STRATEGIC data generation: one CSV row per LEGAL action at each OOC decision,
// with full rich state, structured candidate fields, a chosen flag, and the
// terminal outcome. Feeds Phase 5 run-level model training.
// Row schema (strategicHeader()):
//   seed,decIdx,screen,action,actionType,c1,c2,c3,cand1,cand2,cand3,chosen,
//   <1017 rich state>,won,endFloor,endHp
// - action: raw packed GameAction bits (uint32).
// - actionType: rewardsActionType (0..6) on REWARDS/SHOP, CardSelectScreenType
//   on CARD_SELECT, else -1.
// - c1..c3: raw GameAction indices (idx1..idx3), 0 when unused.
// - cand1..c3: screen-specific resolved candidate identities (-1 when N/A):
//   REWARDS: GOLD=gold amt; CARD=cardId,upgraded; RELIC=relicId; POTION=potionId;
//            KEY=2 (emerald) / 3 (sapphire).
//   SHOP:    CARD=cardId,price,upgraded; RELIC=relicId,price; POTION=potionId,price;
//            CARD_REMOVE=removeCost.
//   EVENT:   eventId, option index.  MAP: childX, childY, childRoom.
//   BOSS_RELIC_REWARDS: relicId.  CARD_SELECT: cardId, selectScreenType.
//   REST/TREASURE: -1 (option semantics live in c1 / screen state).
static std::string strategicStateCols() {
    std::string h = richHeader();                       // "seed,<state...>,curMapY,won,finalFloor,endHp"
    const auto comma = h.find(',');
    std::string rest = h.substr(comma + 1);             // drop the "seed," prefix
    const auto wonPos = rest.rfind(",won,finalFloor,endHp");
    return rest.substr(0, wonPos);                      // state columns only, in richRow() order
}

std::string strategicHeader() {
    return "seed,decIdx,screen,action,actionType,c1,c2,c3,cand1,cand2,cand3,chosen,"
         + strategicStateCols() + ",won,endFloor,endHp\n";
}

StratFingerprint stratFingerprint(const GameContext &gc) {
    StratFingerprint f{};
    f.screen = (int)gc.screenState; f.act = gc.act; f.floor = gc.floorNum;
    f.hp = gc.curHp; f.maxHp = gc.maxHp; f.gold = gc.gold;
    f.keys[0] = gc.blueKey ? 1 : 0; f.keys[1] = gc.greenKey ? 1 : 0; f.keys[2] = gc.redKey ? 1 : 0;
    f.potionCount = gc.potionCount;
    for (int i = 0; i < 5; ++i)
        f.potions[i] = (i < (int)gc.potions.size()) ? (int)gc.potions[i] : -1;
    f.deckSize = (int)gc.deck.size();
    f.bottledLast = -1;
    for (int i = 0; i < f.deckSize; ++i) {
        const Card &c = gc.deck.cards[i];
        const int id = (int)c.getId();
        f.deckSum += id; f.deckUpSum += c.isUpgraded() ? id : 0;
        f.deckHash = f.deckHash * 31 + id * 2 + (c.isUpgraded() ? 1 : 0);
        if (gc.deck.isCardBottled(i)) f.bottledLast = id;
    }
    f.relicCount = (int)gc.relics.relics.size();
    for (const auto &ri : gc.relics.relics) {
        const int rid = (int)ri.id;
        f.relicSum += rid; f.relicHash = f.relicHash * 31 + rid + 1;
    }
    for (const auto &sc : gc.info.haveSelectedCards) {
        const int sid = (int)sc.card.getId();
        f.selSum += sid * 2 + (sc.card.isUpgraded() ? 1 : 0);
        f.selHash = f.selHash * 31 + sc.deckIdx + 1;
    }
    const auto &r = gc.info.rewardsContainer;
    f.goldRew = r.goldRewardCount; f.cardRew = r.cardRewardCount;
    f.relicRew = r.relicCount; f.potionRew = r.potionCount;
    f.emeraldKey = r.emeraldKey ? 1 : 0; f.sapphireKey = r.sapphireKey ? 1 : 0;
    f.mapX = gc.curMapNodeX; f.mapY = gc.curMapNodeY;
    f.selectSize = (int)gc.info.toSelectCards.size();
    return f;
}

// Wave B regret gate (ooc-qwin-continuation.md Step 5): decide between the
// Q-max action and the deployed-default heuristic action a_heur.  a_heur is
// identified by the datagen-proven successor-fingerprint match
// (runStrategicGenSeed, one_combat.cpp:5844): the per-screen deployed-default
// heuristic runs on a pre-state copy (agent RNG stream copied, map detached)
// and the legal action whose successor matches the heuristic's successor wins.
// Returns the index of the action to take (Q-max when Qmax − Q(a_heur) > eps,
// else a_heur), or -1 when the heuristic action is unidentifiable — the
// RNG-tied fallback case (RNG-consuming heuristics, multi-step heuristics,
// indistinguishable successors), where the caller falls back to the margin rule.
static int regretGateChoose(const GameContext &pre,
                            const std::vector<search::GameAction> &actions,
                            const std::vector<double> &q, double eps,
                            void (*heuristic)(GameContext &, search::ScumSearchAgent2 &),
                            const search::ScumSearchAgent2 &liveAgent) {
    GameContext probe = pre;
    probe.map = std::make_shared<Map>(*pre.map);        // detach the shared map before probing
    search::ScumSearchAgent2 probeAgent;
    probeAgent.rng = liveAgent.rng;                     // the probe consumes the same stream the
    probeAgent.simulationCountBase = liveAgent.simulationCountBase;  // live heuristic would use
    heuristic(probe, probeAgent);
    const StratFingerprint realFp = stratFingerprint(probe);
    int heurIdx = -1;
    for (int i = 0; i < (int)actions.size(); ++i) {
        GameContext probe2 = pre;
        probe2.map = std::make_shared<Map>(*pre.map);
        actions[i].execute(probe2);                     // same per-action probe as the datagen
        if (stratFingerprint(probe2) == realFp) { heurIdx = i; break; }
    }
    if (heurIdx < 0) return -1;
    int bestIdx = -1;
    double best = -1e100;
    for (int i = 0; i < (int)q.size(); ++i) if (q[i] > best) { best = q[i]; bestIdx = i; }
    if (bestIdx < 0) return -1;
    return (best - q[heurIdx] > eps) ? bestIdx : heurIdx;
}

static void writeOocTrace(const GameContext &gc,
                          const std::vector<search::GameAction> &actions,
                          const std::vector<double> &q, int bestIdx, int takeIdx,
                          double best, double second, double threshold,
                          const char *rule, bool owned) {
    if (g_oocStrategicTracePath.empty()) return;
    t_oocStrategicTraceRows += std::to_string(gc.seed) + ','
        + std::to_string(t_oocStrategicTraceDecision++) + ','
        + std::to_string(gc.act) + ',' + std::to_string(gc.floorNum) + ','
        + std::to_string((int)gc.screenState) + ',' + std::to_string(actions.size()) + ',';
    for (size_t i = 0; i < actions.size(); ++i) {
        if (i) t_oocStrategicTraceRows += '|';
        t_oocStrategicTraceRows += std::to_string(actions[i].bits);
    }
    t_oocStrategicTraceRows += ",";
    for (size_t i = 0; i < q.size(); ++i) {
        if (i) t_oocStrategicTraceRows += '|';
        std::ostringstream s; s << q[i];
        t_oocStrategicTraceRows += s.str();
    }
    t_oocStrategicTraceRows += ',' + std::to_string(bestIdx) + ','
        + std::to_string(second > -1e90 ? best - second : -1.0) + ','
        + std::to_string(threshold) + ",-1," + std::to_string(takeIdx) + ','
        + rule + ',' + (owned ? "1" : "0") + '\n';
}

// Shared decision tail of every one-ply gate and the M2 route search: in
// regret mode (STS_OOC_STRATEGIC_GATE=regret) the Q-max action replaces the
// heuristic only when Qmax(s) − Q(a_heur) > ε; when a_heur is unidentifiable
// the decision falls back to the margin rule.  Returns whether the policy
// executed an action (the heuristic layer runs otherwise).
bool regretGateTail(GameContext &gc, const std::vector<search::GameAction> &actions,
                           const std::vector<double> &q, int bestIdx, double best, double second,
                           double margin, double eps,
                           void (*heuristic)(GameContext &, search::ScumSearchAgent2 &),
                           const search::ScumSearchAgent2 &agent) {
    if (g_oocStrategicGateRegret) {
        const int take = regretGateChoose(gc, actions, q, eps, heuristic, agent);
        if (take >= 0) {
            if (!g_oocStrategicTracePath.empty())
                writeOocTrace(gc, actions, q, bestIdx, take, best, second, eps, "regret", true);
            actions[take].execute(gc);
            return true;
        }
    }
    if (bestIdx < 0 || best - second < margin) {
        if (!g_oocStrategicTracePath.empty())
            writeOocTrace(gc, actions, q, bestIdx, -1, best, second, margin, "margin", false);
        return false;
    }
    if (!g_oocStrategicTracePath.empty())
        writeOocTrace(gc, actions, q, bestIdx, bestIdx, best, second, margin, "margin", true);
    actions[bestIdx].execute(gc);
    return true;
}
