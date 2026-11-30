// one_combat/ooc_counterfactual.cpp -- Combat-eval terminal labels and the OOC counterfactual continuation (finishOocCounterfactual).
// Moved verbatim from apps/one_combat.cpp (Refactor G8, move-only split).

#include "one_combat/driver_shared.h"
#include "one_combat/one_combat_internal.h"
#include "one_combat/heart1_policy.h"

using namespace sts;

// Rank every legal OOC action in one server request.  The model predicts the
// next-combat win probability and surviving HP fraction; the training score
// used for action selection is the same 10*P(win)+expected HP objective used
// by the offline transfer check.






struct PredictedCheckpointFight {
    double winProbability = 0.0;
    int endHpIfWin = 1;
    int maxHp = 1;
    bool predictedWin = false;
};

static PredictedCheckpointFight predictCheckpointFight(const GameContext &gc,
                                                        MonsterEncounter encounter);

// Remaining non-minion monster HP at combat end (terminal loss labels).
static void nonMinionMonsterHpTotals(const BattleContext &bc, int &curHpTotal, int &maxHpTotal) {
    curHpTotal = 0; maxHpTotal = 0;
    for (int i = 0; i < bc.monsters.monsterCount; ++i) {
        const auto &m = bc.monsters.arr[i];
        if (!m.hasStatus<MS::MINION>() && m.id != sts::MonsterId::INVALID) {
            curHpTotal += m.curHp;
            maxHpTotal += m.maxHp;
        }
    }
}

// Shared V1 labels: persistent pre-init features and terminal pre-exit outcome.
// Ambiguous Awakened One deaths retain V1's validity mask; loss-severity
// consumers must exclude progressAmbiguous, as the existing trainer does.
const char *combatEvalLabelHeader() {
    return "won,trueDeath,escaped,turnCapLoss,progressAmbiguous,labelValid,terminalCombatHp,terminalCombatMaxHp,terminalNonMinionCurHp,terminalNonMinionMaxHp,winHpFrac,lossRemainingFrac,signedOutcome,quarantineReason";
}
bool combatEvalEncounterValid(MonsterEncounter encounter) {
    const int index = static_cast<int>(encounter);
    return index >= 0 && index < static_cast<int>(sizeof(monsterEncounterStrings) / sizeof(monsterEncounterStrings[0]));
}
const char *combatEvalRoomClass(Room room) {
    return room == Room::MONSTER ? "NORMAL" : room == Room::ELITE ? "ELITE" : room == Room::BOSS ? "BOSS" : "OTHER";
}
CombatEvalLabel combatEvalTerminal(const BattleContext &bc, MonsterEncounter encounter,
                                         int hooks, int healthBefore, int healthAfter,
                                         bool allowInitializationTerminal) {
    constexpr double eps = 1e-3;
    const bool representableEncounter = combatEvalEncounterValid(encounter);
    bool decided = bc.outcome != Outcome::UNDECIDED;
    bool healthOk = search::isValidTrainingTerminal(decided, healthBefore,
                           healthAfter);
    bool escaped = bc.smokeBombUsed;
    bool trueDeath = bc.outcome == Outcome::PLAYER_LOSS && bc.player.curHp <= 0 && !escaped;
    bool won = bc.outcome == Outcome::PLAYER_VICTORY;
    // The simulator's terminal turn bound is 100.  An unresolved
    // battle below that bound is an invalid/non-death termination,
    // never a death label.
    constexpr int kCombatTurnCap = 100;
    bool turnCapLoss = !decided && bc.turn >= kCombatTurnCap;
    // Some start-of-combat effects can resolve a fight during BattleContext::init
    // before the first decision callback (for example Neow's Lament's final
    // charge).  The pre-init GameContext feature row is still a valid battle-start
    // example, but a missing hook remains fatal everywhere else.
    const bool initializationTerminal = allowInitializationTerminal
        && hooks == 0 && bc.turn == 0 && decided;
    const bool hasFirstDecisionBoundary = hooks > 0 || initializationTerminal;
    bool progressAmbiguous = trueDeath && encounter == MonsterEncounter::AWAKENED_ONE;
    bool labelValid = !escaped && representableEncounter && hasFirstDecisionBoundary
        && healthOk && (won || trueDeath);
    double terminalHp = std::max(0, bc.player.curHp), terminalMaxHp = std::max(0, bc.player.maxHp);
    double winHpFrac = std::max(eps, std::min(1.0, terminalMaxHp > 0 ? terminalHp / terminalMaxHp : eps));
    int enemyCurHp = 0, enemyMaxHp = 0;
    nonMinionMonsterHpTotals(bc, enemyCurHp, enemyMaxHp);
    double enemyRatio = (enemyCurHp == 0 || enemyMaxHp == 0) ? 0 : (double)enemyCurHp / enemyMaxHp;
    double lossRemainingFrac = std::max(eps, std::min(1.0, enemyRatio));
    double signedOutcome = labelValid ? (won ? winHpFrac : -lossRemainingFrac) : 0.0;
    const char *reason = !representableEncounter ? "unknown_encounter" : !hasFirstDecisionBoundary ? "missing_first_decision_hook" : !healthOk ? "simulator_health_failure" : escaped ? "escape" : turnCapLoss ? "turn_cap" : (decided && !trueDeath && !won) ? "non_death_loss" : "";
    return {decided, healthOk, escaped, trueDeath, won, turnCapLoss, progressAmbiguous, labelValid,
            terminalHp, terminalMaxHp, winHpFrac, lossRemainingFrac, signedOutcome, enemyCurHp, enemyMaxHp, reason};
}

// Continue a copied run after any out-of-combat counterfactual action. Every
// branch in one decision uses the same agent seed and copied GameContext RNG
// state (common random numbers).  maxFights < 0 means finish the whole run.  A
// bounded branch resolves rewards/path choices after its last fight, stops at
// the next battle, then bootstraps expected final floor and P(win).
OocCounterfactualResult
finishOocCounterfactual(GameContext gc, int sims, std::uint64_t agentSeed,
                        PathHistory path, int maxFights, bool bootstrap,
                        FutureFightProbe *probe, int stopAfterAct,
                        const std::vector<int> *fightSimsSeq,
                        bool usePredict,
                        const OocPrefixObserver *prefixObserver,
                        OocContinuationCost *finalCost,
                        bool useFrozenV4,
                        std::vector<CombatEvalFight> *combatCapture,
                        const OocFightEndObserver *fightEndObserver,
                        const OocFightStartObserver *fightStartObserver) {
    const int healthBefore = search::g_simHealthFailureCount;
    const auto continuationWallStart = std::chrono::steady_clock::now();
    const std::clock_t continuationCpuStart = std::clock();
    OocContinuationCost continuationCost;
    search::ScumSearchAgent2 agent;
    agent.simulationCountBase = sims;
    agent.simulationCountTotal = 0;
    agent.rng = std::default_random_engine(agentSeed);
    t_curPath = &path;
    // ooc=ppo (fightendpairgen): the PPO net decides first, as in the PPO runner; counters per call.
    std::uint64_t ppoIndex = 0;
    if (t_counterfactualPpo) one_combat::heart1::ppoBeginGame(gc.seed);
    struct ContinuationScope {
        bool saved = t_oocContinuation;
        ContinuationScope() { t_oocContinuation = true; }
        ~ContinuationScope() { t_oocContinuation = saved; }
    } continuationScope;
    (void)useFrozenV4;
    int fights = 0;
    int observedFights = 0;
    while (gc.outcome == GameOutcome::UNDECIDED) {
        path.update(gc);
        if (gc.screenState == ScreenState::BATTLE) {
            // A completed fight's checkpoint is observed only after the normal
            // OOC continuation has reached the following battle. The callback
            // receives a const state and must not consume live RNG.
            if (prefixObserver && fights > observedFights) {
                continuationCost.cpuMs = 1000.0 * (std::clock() - continuationCpuStart) / CLOCKS_PER_SEC;
                continuationCost.wallMs = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - continuationWallStart).count();
                (*prefixObserver)(gc, fights, continuationCost);
                observedFights = fights;
            }
            if (maxFights >= 0 && fights >= maxFights) break;
            const Room room = gc.curRoom;
            const int battleAct = gc.act;
            agent.simulationCountBase = fightSimsSeq && !fightSimsSeq->empty()
                ? (*fightSimsSeq)[std::min(fights, (int)fightSimsSeq->size() - 1)]
                : fightSims(gc, sims);
            BattleContext bc;
            bool passed; int endHp, endMaxHp;
            if (usePredict) {
                bc.init(gc);
                const auto prediction = predictCheckpointFight(gc, bc.encounter);
                passed = prediction.predictedWin;
                endHp = passed ? prediction.endHpIfWin : 0;
                endMaxHp = prediction.maxHp;
                if (!passed) {
                    gc.outcome = GameOutcome::PLAYER_LOSS;
                } else {
                    BattleContext virtualBattle{};
                    virtualBattle.init(gc, bc.encounter);
                    virtualBattle.player.curHp = prediction.endHpIfWin;
                    virtualBattle.outcome = Outcome::PLAYER_VICTORY;
                    virtualBattle.exitBattle(gc);
                }
            } else {
                if (fightStartObserver)
                    (*fightStartObserver)(gc, OocFightStart{fights, battleAct, gc.floorNum, room, gc.info.encounter,
                                                            agent.simulationCountBase});
                const std::int64_t simulationsBefore = agent.simulationCountTotal;
                const int fightHealthBefore = search::g_simHealthFailureCount;
                std::optional<CombatEvalFight> captured;
                if (combatCapture) captured = CombatEvalFight{gc.act, gc.floorNum, gc.curRoom, gc.info.encounter, vFeatCsv(gc)};
                {
                    CombatEvalDecisionScope observer(combatCapture != nullptr);
                    agent.playoutBattle(gc, bc);
                    if (captured) {
                        captured->label = combatEvalTerminal(bc, captured->encounter, observer.hooks,
                                                            fightHealthBefore, search::g_simHealthFailureCount);
                        combatCapture->push_back(std::move(*captured));
                    }
                }
                continuationCost.silverSimulations += static_cast<std::uint64_t>(
                    std::max<std::int64_t>(0, agent.simulationCountTotal - simulationsBefore));
                continuationCost.combatDecisions += static_cast<std::uint64_t>(
                    search::g_nativeSilverCombatStats.decisions);
                passed = bc.outcome == Outcome::PLAYER_VICTORY;
                endHp = passed ? gc.curHp : 0;
                endMaxHp = gc.maxHp;
                bc.exitBattle(gc);
                if (fightEndObserver)
                    (*fightEndObserver)(gc, OocFightEnd{fights, battleAct, gc.floorNum, room, bc.encounter, passed});
            }
            if (probe) {
                probe->fights.push_back({room, bc.encounter, gc.floorNum, endHp,
                                         endMaxHp, passed});
                if (!probe->nextCombatSeen) {
                    probe->nextCombatSeen = true;
                    probe->nextCombatPassed = passed;
                }
                if (room == Room::ELITE && !probe->nextEliteSeen) {
                    probe->nextEliteSeen = true;
                    probe->nextElitePassed = passed;
                }
                if (room == Room::BOSS && !probe->nextBossSeen) {
                    probe->nextBossSeen = true;
                    probe->nextBossPassed = passed;
                }
            }
            ++fights;
            // This is deliberately after recording the boss outcome: a full-act
            // evaluator stops at the current act's boss rather than leaking a
            // candidate's score into Act+1 rewards/fights.
            if (stopAfterAct > 0 && battleAct == stopAfterAct && room == Room::BOSS) break;
        } else {
            // The deployed OOC step (§431); useFrozenV4 selects the same step.
            if (gc.screenState == ScreenState::REST_ROOM
                && search::GameAction::getAllActionsInState(gc).empty()) break;
            const bool byPpo = t_counterfactualPpo && one_combat::heart1::ppoStep(gc, ppoIndex++) != nullptr;
            if (!byPpo && !(t_counterfactualHeart1 && one_combat::heart1::policyStep(gc)))
                deployedOocPolicyStep(gc, agent);
        }
    }
    if (prefixObserver && fights > observedFights) {
        continuationCost.cpuMs = 1000.0 * (std::clock() - continuationCpuStart) / CLOCKS_PER_SEC;
        continuationCost.wallMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - continuationWallStart).count();
        (*prefixObserver)(gc, fights, continuationCost);
    }
    double won = gc.outcome == GameOutcome::PLAYER_VICTORY ? 1.0 : 0.0;
    double floor = gc.floorNum;
    int bootstrapped = 0;
    double altWon = won, altFloor = floor;
    if (bootstrap && gc.outcome == GameOutcome::UNDECIDED) {
        const double vf = vStateRaw(gc);
        const double vw = vStateWin(gc);
        if (std::isfinite(vf) && vf >= gc.floorNum && vf <= 60) floor = vf;
        if (std::isfinite(vw) && vw >= 0 && vw <= 1) won = vw;
        bootstrapped = 1;
        if (altBootstrapEnabled()) {
            const double af = one_combat::nativeOocValue(gc, path, g_altBootFloorNet);
            const double aw = one_combat::nativeOocValue(gc, path, g_altBootWinNet);
            altFloor = (std::isfinite(af) && af >= gc.floorNum && af <= 60) ? af : gc.floorNum;
            altWon = (std::isfinite(aw) && aw >= 0 && aw <= 1) ? aw : 0.0;
        }
    }
    const bool survivedH = gc.outcome != GameOutcome::PLAYER_LOSS;
    continuationCost.cpuMs = 1000.0 * (std::clock() - continuationCpuStart) / CLOCKS_PER_SEC;
    continuationCost.wallMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - continuationWallStart).count();
    if (finalCost) *finalCost = continuationCost;
    const bool valid = search::isValidTrainingTerminal(
        gc.outcome != GameOutcome::UNDECIDED, healthBefore,
        search::g_simHealthFailureCount,
        bootstrap && gc.outcome == GameOutcome::UNDECIDED);
    if (!valid && t_trainingRunActive) {
        g_trainingHealthFailures += std::max(0, search::g_simHealthFailureCount - healthBefore);
        t_trainingBranchHealthFailures += std::max(0, search::g_simHealthFailureCount - healthBefore);
    }
    // Branch health belongs to this branch, not to the enclosing source run.
    if (probe) probe->completed = valid && gc.outcome != GameOutcome::UNDECIDED;
    t_curPath = nullptr;
    return {valid ? won : 0.0, valid ? floor : 0.0,
            valid ? (double)gc.curHp : 0.0, valid ? bootstrapped : -1, valid,
            valid && survivedH, valid ? altWon : 0.0, valid ? altFloor : 0.0};
}

// GameContext normally shares its Map through a shared_ptr. A counterfactual may
// reach the next act and regenerate that map; detach it so speculative branches
// cannot overwrite the live run's current-act map.
GameContext detachedCounterfactualCopy(const GameContext &gc) {
    GameContext copy = gc;
    if (gc.map) copy.map = std::make_shared<Map>(*gc.map);
    return copy;
}

// Draw one encounter from the game pool.  We use this rather than an equal
// encounter average: Slay the Spire's pools are weighted, and the no-repeat
// rule makes a sequence's conditional distribution depend on its prior two
// encounters.
static MonsterEncounter sampleEncounterWeighted(const MonsterEncounter *pool,
                                                const float *weights, int count,
                                                Random &rng) {
    const float roll = rng.random();
    float cumulative = 0.0f;
    for (int i = 0; i < count; ++i) {
        cumulative += weights[i];
        if (roll < cumulative) return pool[i];
    }
    return pool[count - 1];
}

// Replace only the unseen normal/elite encounter queues in a copied run.  A
// live GameContext has a concrete queue for its seed, but that information is
// hidden from a player.  Sampling this conditional queue is therefore the
// appropriate information-set evaluation for a card pick.  The act boss is
// deliberately NOT resampled: it is chosen at act generation and visible to
// the player, so every candidate must evaluate the known gc.boss.  Map layout
// and all non-combat RNG stay fixed so alternatives differ principally in
// combat fit.
void resampleRemainingActEncounters(GameContext &gc, std::uint64_t branchSeed) {
    const int actIdx = std::max(0, std::min(2, gc.act - 1));
    Random rng(branchSeed);
    const int weakCount = gc.act == 1 ? 3 : 2;
    for (int i = gc.monsterListOffset; i < (int)gc.monsterList.size(); ++i) {
        const bool weak = i < weakCount;
        const MonsterEncounter *pool = weak ? MonsterEncounterPool::weakEnemies[actIdx]
                                            : MonsterEncounterPool::strongEnemies[actIdx];
        const float *weights = weak ? MonsterEncounterPool::weakWeights[actIdx]
                                    : MonsterEncounterPool::strongWeights[actIdx];
        const int count = weak ? MonsterEncounterPool::weakCount[actIdx]
                               : MonsterEncounterPool::strongCount[actIdx];
        MonsterEncounter draw;
        do {
            draw = sampleEncounterWeighted(pool, weights, count, rng);
        } while ((i > 0 && draw == gc.monsterList[i - 1]) ||
                 (i > 1 && draw == gc.monsterList[i - 2]));
        gc.monsterList[i] = draw;
    }
    for (int i = gc.eliteMonsterListOffset; i < (int)gc.eliteMonsterList.size(); ++i) {
        MonsterEncounter draw;
        do {
            draw = MonsterEncounterPool::elites[actIdx][rng.random(2)];
        } while (i > 0 && draw == gc.eliteMonsterList[i - 1]);
        gc.eliteMonsterList[i] = draw;
    }
}


static PredictedCheckpointFight predictCheckpointFight(const GameContext &gc,
                                                        MonsterEncounter encounter) {
    BattleContext bc{};
    bc.init(gc, encounter);
    const auto prediction = g_actFightProbePredictNet.predictOutcome(bc);
    const int maxHp = std::max(1, bc.player.maxHp);
    return {
        std::max(0.0, std::min(1.0, prediction.winProbability)),
        std::max(1, std::min(maxHp, (int)std::lround(prediction.endHpFractionIfWin * maxHp))),
        maxHp,
        prediction.winProbability >= g_actFightProbePredictWinThreshold,
    };
}
