// Whole-combat, combat-eval, combat-transition and counterfactual-surrogate dataset generators.
//
// Split out of apps/one_combat.cpp; shared declarations live in
// one_combat/driver_shared.h.
//
// This internal header holds the single definition of the structs and the declarations
// of the helpers that the files in apps/one_combat/datasets/ (formerly one file,
// apps/one_combat/combat_datasets.cpp) share. Not for use outside that directory.
#pragma once

#include "one_combat/driver_shared.h"
#include "one_combat/combat_predictor_input.h"
#include "one_combat/ritual_writhing_setup.h"
#include "one_combat/combat_transition_runtime.h"
#include "ooc_strategic_tok_net.h"
#include "one_combat/screen_leaf_s0.h"
#include "one_combat/ooc_native_fallback.h"
#include "one_combat/run_driver.h"
#include "combat/BattleContextBinary.h"
#include "sim/search/SilverRolloutAgent.h"
#include "sim/search/SilverRolloutCardTable.h"
#include "sim/search/SilverValueHead.h"
#include "sim/search/SilverWireState.h"
#include "sim/search/RunGoal.h"
#include "one_combat/heart1_policy.h"
#include "one_combat/silver_price_table.h"
#include "one_combat/silver_synth_keys.h"
#include "sim/search/PotionRewardPolicy.h"

#include <regex>
#include <cstdio>
#include <iomanip>
#include <openssl/evp.h>
#include <set>
#ifndef _WIN32
#include <sys/file.h>
#include <unistd.h>
#endif


// V1 producer: capture the persistent GameContext before BattleContext::init;
// read terminal labels from BattleContext before exitBattle/afterBattle.
// The optional runout record deliberately separates a completed trajectory
// from the existing per-combat label validity.  An escape is still a bad V1
// combat label, but it need not invalidate the eventual-run outcome.
struct CombatEvalSeedResult {
    std::string rows;
    std::uint64_t sourceSeed = 0;
    GameOutcome finalOutcome = GameOutcome::UNDECIDED;
    int finalFloor = 0;
    int finalHp = 0;
    int fightCount = 0;
    int invalidCombatRows = 0;
    int simulatorHealthFailures = 0;
    bool sourceValid = true;
    bool trajectoryComplete = false;
    bool trajectoryValid = false;
    bool fatalFailure = false;
};

struct VwinOption {
    std::string key;
    std::uint32_t primitiveBits = 0;
    bool mapPrimitive = false;
    std::optional<search::OocSemanticAction> semantic;
};

struct VwinDecisionSnapshot {
    std::string screen, screenContentsJson, features;
    std::vector<std::string> candidateKeys;
    bool supported = false, complete = false;
};

enum class VwinContinuation { NONE, CARD_REWARD_FALLBACK_DRAIN };

struct VwinSampledDecision {
    VwinContinuation continuation = VwinContinuation::NONE;
    int decisionIdx = -1;
    int fightIdx = 0;
    std::string type;
    std::string chosenKey;
    std::unique_ptr<GameContext> pre;
    PathHistory path;
    search::ScumSearchAgent2 agentAfter;
    OocPolicyThreadState policyAfter;
    std::vector<VwinOption> options;
    std::size_t sourceTraceIndex = 0;
};

struct VwinMapRow {
    std::string branchId;
    int deviationIdx = 0, rowIdx = 0, act = 0, floor = 0, mapX = 0, mapY = 0;
    std::string features;
};

struct VwinRawRow {
    std::string branchId;
    int deviationIdx = 0, rowIdx = 0, act = 0, floor = 0, mapX = 0, mapY = 0;
    std::string roomClass, encounter, features;
    int actBoss = 0, preHp = 0, preMaxHp = 0, prePotions = 0, preGold = 0;
    int postAfterBattleHp = -1;
};

struct VwinDecisionSinkRow {
    std::string branchId, screen, features, screenContentsJson, chosenKey;
    int deviationIdx = 0, rowIdx = 0, decisionIdx = 0, act = 0, floor = 0;
    std::vector<std::string> candidateKeys;
    bool supported = false, complete = false;
};

struct VwinDecisionRow {
    std::string branchId;
    int deviationIdx = 0, decisionIdx = 0, act = 0, floor = 0, screen = 0;
    std::string type, chosenKey, error;
    bool supported = false, complete = false;
    std::vector<std::string> candidateKeys;
};

struct VwinBossEntry {
    std::unique_ptr<GameContext> pre;
    PathHistory path;
    search::ScumSearchAgent2 agent;
    OocPolicyThreadState policy;
    int fightIdx = 0, act = 0, floor = 0, sourceWon = -1;
    int terminalHp = -1, postAfterBattleHp = -1, firstActionBits = -1;
    double signedOutcome = 0.0;
    bool labelValid = false, sourceTrajectoryValid = false;
    std::string encounter, roomClass;
    std::optional<one_combat::CombatTransitionPersistentState> rawPost;
    int rawCaptureCount = 0;
};

struct VwinPendingDecision {
    std::size_t rowIndex = 0;
    std::string chosenKey;
    CardSelectScreenType selector = CardSelectScreenType::INVALID;
    std::vector<VwinOption> options;
    std::unique_ptr<GameContext> pre;
    PathHistory path;
    std::vector<std::uint32_t> observedPrimitiveBits;
};

struct VwinPendingSinkDecision {
    std::size_t rowIndex = 0, logIndex = 0;
    CardSelectScreenType selector = CardSelectScreenType::INVALID;
    std::unique_ptr<GameContext> pre;
    std::vector<VwinOption> options;
    std::vector<std::uint32_t> observedPrimitiveBits;
};

struct VwinCfTarget {
    int act = 0, floor = 0, decisionIdx = -1;
    std::string publicStateSha256;
    std::string preflightReceiptPath, preflightReceiptSha256;
    std::vector<std::string> optionKeys;
};

struct VwinCollector {
    std::uint64_t sourceSeed = 0;
    int samplesPerType = 0;
    std::string branchId = "source";
    int deviationIdx = 0;
    bool captureRefresh = false, captureBoss = false, allowSampling = false;
    bool captureAllCombatEntries = false;   // with captureBoss: every fight, not only bosses (#400)
    bool captureRawCombatEntries = false; // teacher_a20: exact source/control RAW boundary
    bool captureDecisionSink = false;
    bool cfOptionCapV2 = false;             // ooccfpilotgen GEN=2 option cap (see vwinCfLimitOptions)
    std::optional<VwinCfTarget> cfTarget;   // GEN=2 diagnostic: exact initial REST screen only
    int decisionIdx = 0, fightIdx = 0, mapRowIdx = 0, rawRowIdx = 0, decisionSinkRowIdx = 0;
    std::map<std::string, int> eligibleByType;
    std::map<std::string, std::mt19937_64> reservoirRng;
    std::map<std::string, std::vector<VwinSampledDecision>> sampled;
    std::vector<VwinMapRow> mapRows;
    std::vector<VwinRawRow> rawRows;
    std::vector<VwinDecisionRow> decisions;
    std::vector<VwinDecisionSinkRow> decisionSinkRows;
    nlohmann::json decisionSinkLog = nlohmann::json::array();
    std::optional<VwinPendingSinkDecision> pendingSinkAction;
    std::vector<VwinBossEntry> bossEntries;
    std::string combatRows;
    std::vector<std::string> trace;
    std::optional<VwinPendingDecision> pendingAction;
    int pendingRawIndex = -1;
    int rawCaptureCount = 0;
    int winCount = 0;
};

// Counterfactual pilot horizon: the first `bosses` boss fights after the branch
// (GEN=1), or the whole run (GEN=2, `fullRun`).
struct CfHorizon {
    int bosses = 1, bossesBeaten = 0;
    bool fullRun = false;
    bool reached = false, diedBeforeBoss = false;
    int bossWon = -1, hp = -1, maxHp = -1, act = -1, floor = -1, fights = 0;
    int finalWon = -1;                         // GEN=2 label: run won (1), lost (0)
    int firstBossWon = -1, firstBossHp = -1, firstBossMaxHp = -1, firstBossAct = -1;
    std::string afterFeatures;   // rich row right after the forced option
    // GEN=2: first MAP screen after the branch screen is finished.
    bool mapRecorded = false;
    int mapAct = -1, mapFloor = -1;
    std::string mapFeatures;
};

struct VwinBranchStart {
    const VwinSampledDecision *decision = nullptr;
    VwinOption option;
    std::string branchId;
    // Counterfactual pilot only: redraw hidden futures from this seed after the
    // forced option (before it with `redrawBeforeOption`, GEN=2), and stop at
    // the horizon. #334 sets neither.
    std::optional<std::uint64_t> futureSeed;
    CfHorizon *horizon = nullptr;
    bool redrawBeforeOption = false;
};

struct VwinArmResult {
    int won = -1, terminalHp = -1, postAfterBattleHp = -1, firstActionBits = -1, potionsAfter = -1;
    double signedOutcome = 0.0, cpuSeconds = 0.0;
    std::uint64_t simulations = 0, decisions = 0;
    std::int64_t lockStops = 0, modelStops = 0;
    std::int64_t rolloutPlayouts = 0, rolloutActions = 0;
    bool valid = false;
    std::string outcome, quarantineReason;
};

void vwinObserveDecisionScreen(VwinCollector &, const GameContext &,
                                      const PathHistory &, std::uint32_t, int);
void vwinFinishDecisionSink(VwinCollector &, const GameContext *, bool = false);

// Helpers defined in one file of this directory and used by another.

// ctm_silver_compare.cpp
bool ctmTeacherA20ValidEscape(const std::string &reason, int won, int terminalHp,
                                    const std::optional<one_combat::CombatTransitionPersistentState> &raw,
                                    int rawCaptureCount);

// vwin_collector.cpp
std::string vwinSha256(const std::string &text);
std::string vwinOptionKey(const search::OocSemanticAction &action);
std::string vwinScreenDecisionType(const GameContext &gc);
std::vector<VwinOption> vwinOptions(const GameContext &gc,
                                           bool &supported, bool &complete,
                                           std::string &error);
nlohmann::json vwinCardContents(const Card &card);
nlohmann::json vwinDecisionScreenContents(
        const GameContext &gc, const std::vector<VwinOption> &options);
bool vwinIsCardRewardChoice(const VwinOption &option);
std::string vwinDecisionType(const GameContext &gc,
                                    const std::vector<VwinOption> &options,
                                    const std::string &chosenKey,
                                    std::uint32_t chosenPrimitiveBits);
std::vector<VwinOption> vwinCardRewardGroupOptions(
        const std::vector<VwinOption> &options, const std::string &chosenKey);
std::vector<VwinOption> vwinLimitOptions(const std::vector<VwinOption> &options,
                                                const std::string &chosenKey,
                                                std::uint64_t seed, int decisionIdx);
std::optional<std::size_t> vwinReservoirSlot(std::mt19937_64 &rng, int seen,
                                                     int capacity, std::size_t retained);
std::size_t vwinBeginDecision(VwinCollector &capture, const GameContext &gc,
                                     const PathHistory &path,
                                     const std::vector<VwinOption> &options,
                                     const std::string &decisionType,
                                     const std::string &chosenKey,
                                     bool supported, bool complete,
                                     const std::string &error,
                                     bool deferSampling = false);
void vwinFinishDecision(VwinCollector &capture, VwinPendingDecision pending,
                               const search::ScumSearchAgent2 &agent,
                               const OocPolicyThreadState &policyState);
bool vwinPendingAwaitsSelector(const VwinPendingDecision &pending,
                                      const GameContext &gc);
void vwinObservePolicyStep(VwinCollector &capture, GameContext &gc,
                                  PathHistory &path, search::ScumSearchAgent2 &agent,
                                  const std::function<void()> &step);
void vwinRefreshRunPolicyStep(VwinCollector &capture, GameContext &gc,
                                     PathHistory &path, search::ScumSearchAgent2 &agent);
void vwinResumeContinuation(const VwinSampledDecision &decision,
                                   VwinCollector &capture, GameContext &gc,
                                   PathHistory &path, search::ScumSearchAgent2 &agent);
bool vwinSelectedDecision(const VwinCollector &capture, int decisionIdx);
std::string vwinRunoutHeader();
std::string vwinCombatHeader();
std::string vwinMapHeader();
std::string vwinRawHeader();
std::string vwinDecisionHeader();
std::string vwinDecisionSinkHeader();
std::string vwinBranchHeader();
void vwinCaptureForcedDecision(VwinCollector &capture, GameContext before,
                                      const PathHistory &path,
                                      const std::vector<std::uint32_t> &bits,
                                      int decisionIdx);
std::uint64_t vwinThreadCpuNanos();
const char *combatEvalGameOutcome(GameOutcome outcome);
int combatEvalFinalWon(GameOutcome outcome);
bool vwinTeacherNativeOocEnabled(const nlohmann::json &policy);
bool vwinTeacherFlagEnabled(const nlohmann::json &flags, const char *name);
void vwinRequireProductionPolicy(const WholeCombatTeacher &teacher);
void vwinWriteCollector(std::ostream &mapOut, std::ostream &rawOut,
                               std::ostream &decisionOut, std::ostream *decisionSinkOut,
                               std::ostream &combatOut, std::uint64_t sourceSeed,
                               const VwinCollector &capture, int won,
                               const WholeCombatTeacher &teacher);
void vwinWriteRunout(std::ostream &out, std::uint64_t sourceSeed,
                            const VwinCollector &capture,
                            const CombatEvalSeedResult &result,
                            const WholeCombatTeacher &teacher,
                            const char *branchParity);
std::vector<VwinSampledDecision *> vwinSamplesInSourceOrder(VwinCollector &capture);

// combat_eval_gen.cpp
CombatEvalSeedResult runCombatEvalGenSeed(std::uint64_t seed, int sims, int asc,
                                                 const WholeCombatTeacher &teacher,
                                                 bool captureCombat = true,
                                                 VwinCollector *vwin = nullptr,
                                                 const VwinBranchStart *branch = nullptr,
                                                 bool forceMissingCombatDecisionHookForTest = false);

// vwin_refresh.cpp
VwinCfTarget vwinParseCfTarget(const nlohmann::json &doc,
                                      std::uint64_t sourceSeed, bool preflight);
std::vector<VwinOption> vwinCfTargetOptions(const std::vector<VwinOption> &options,
        const std::string &chosenKey, const std::vector<std::string> &requested,
        bool inventoryOnly);
nlohmann::json vwinCfPublicTargetState(const VwinSampledDecision &sample);
VwinArmResult vwinRunBossArm(const VwinBossEntry &entry, int budget,
                                    const search::NativeSilverSearchParams *params = nullptr);
