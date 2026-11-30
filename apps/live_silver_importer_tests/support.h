// Shared fixtures and helpers for the live Silver importer test (apps/live_silver_importer_test.cpp).
// The helpers lived in that file's anonymous namespace; main() runs the test families declared at the end.
#pragma once

#include "one_combat/live_silver_importer.h"
#include "one_combat/live_silver_mapping.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <optional>
#include <fstream>
#include <stdexcept>
#include <string>
#include <set>
#include <utility>
#include <vector>
#include <tuple>

#include "combat/Actions.h"
#include "combat/BattleContext.h"
#include "combat/BattleContextBinary.h"
#include "constants/Cards.h"
#include "constants/MonsterMoves.h"
#include "game/GameContext.h"
#include "sim/search/CombatKnowledge.h"
#include "sim/search/SilverBridge.h"
#include "sim/search/SilverConversion.h"
#include "sim/search/SilverWireJson.h"
#include "sim/search/SilverWireState.h"
#include "sim/search/SilverSemanticAction.h"
#include "sim/search/Action.h"
#include "sim/search/SilverRolloutAgent.h"
#include "one_combat/native_silver_advisor.h"

using nlohmann::json;
using namespace sts;
using namespace sts::search;
using silver_bridge::BattleStateWire;
using silver_bridge::CardWire;
using silver_bridge::CardQueueItemWire;
using silver_bridge::MonsterWire;

namespace live_silver_importer_test {

// The native Silver search the advisor runs, under the names this test used
// for the retired vendored session (ADR-0022).
struct SilverSearchConfig {
    std::int64_t simulationsPerDecision = 1000;
    bool collectRootActionSummaries = false;
    bool collectDecisionDiagnostics = false;
    bool adaptiveEnabled = false;
    bool exactVisitLockEnabled = false;
    bool rhoRacingEnabled = false;
};
using SilverRootActionSummary = one_combat::advisor::NativeSilverRootSummary;
using SilverSearchSession = one_combat::advisor::NativeSilverAdvisorSession;
struct SilverDecisionResult {
    bool accepted = false;
    silver_bridge::SemanticAction action;
    std::vector<SilverRootActionSummary> rootActionSummaries;
    one_combat::advisor::NativeSilverDecision diagnostic;
};
struct Fixture { const char *name; int move; const char *room; BattleStateWire wire; json observation; };
json observation(const BattleStateWire &, const char *, int, const char *,
                 int = 0, json = json::array());
json cardJson(const CardWire &);
json genericObservation(const Fixture &, const char *);
void setProducerV4CardObservation(json &, const BattleStateWire &);

std::shared_ptr<SilverSearchSession> makeSilverSearchSession();
SilverDecisionResult runSilverDecision(SilverSearchSession &session, const BattleStateWire &wire,
                                       const SilverSearchConfig &config);
SilverDecisionResult runSilverDecision(const BattleStateWire &wire, const SilverSearchConfig &config);
std::vector<silver_bridge::SemanticAction> enumerateSilverLegalActions(const BattleStateWire &wire);
bool convertedStatesEqualForSearch(const BattleStateWire &a, const BattleStateWire &b);
std::string semanticActionFingerprint(const silver_bridge::SemanticAction &action);
const char *cardId(CardId id);
int javaMove(MonsterMoveId move);
const char *monsterName(MonsterId id);
const char *nativeJavaMonsterName(MonsterId id);
int javaMoveByte(const char *name, MonsterMoveId nativeMove);
const char *nativeMonsterPowerName(int status);
int nativeMonsterPowerAmount(const MonsterWire &monster, int status);
json nativeMonsterPowers(const MonsterWire &monster);
json nativeObservation(const BattleStateWire &wire, const char *room, const char *instance);
json javaLikeDynamicObservation(const BattleStateWire &wire, const char *room,
                                const char *instance);
void normalizeFirstObservationIdentity(BattleStateWire &wire);
void normalizeDynamicObservationIdentity(BattleStateWire &wire);
void assertAbsentLimboAndStasisLayout(const BattleStateWire &wire, const char *source);
void resolveMonsterTransition(BattleContext &live, int monsterIdx);
void assertDynamicParity(const char *name, BattleContext &live, CombatKnowledgeState &knowledge,
                         const GameContext &game);
void verifyDynamicTransitionCorpus();
std::string uuid(const CardWire &c);
json pileJson(const std::vector<CardWire> &cards);
Fixture successorFixture(const Fixture &root, CardId wanted, int occurrence = 0);
Fixture successorForSemantic(const Fixture &root,
                             const silver_bridge::SemanticAction &semantic,
                             bool differentEquivalentCopy = false);
Fixture fixture(MonsterEncounter encounter, const char *name, int move,
                const char *room, std::uint64_t seed);
Fixture multiFixture();
Fixture multiHitFixture();
void verifyRuntimeMoveBoundary();
void verifyEncounterManifestAndNativeSweep();
void verifyThiefStolenGoldFlag();
json producerQueueJson(const CardQueueItemWire &queue);
json producerCleanupJson(const json &queue);
bool sameSummaries(const std::vector<SilverRootActionSummary> &a,
                   const std::vector<SilverRootActionSummary> &b);
int cardActionCount(const std::vector<silver_bridge::SemanticAction> &actions, CardId id);

}  // namespace live_silver_importer_test

using namespace live_silver_importer_test;

void verifyGuardianProducerThresholds();
json act4DomeRow(const json &monster,int slot,const std::string &id,int turn,const std::vector<int> &moves,int known,int firstHp,int firstMaxHp,int alive);
void makeAct4Dome(json &observation,int turn,const json &rows);
void verifyRunicDomeAct4Heart();

// Test families, in the order main() runs them.
void runCapturedFixtureChecks(int argc, char **argv);
void runCardMiscAndRunicDomeChecks(const std::vector<Fixture> &fixtures);
void runMultiMonsterChecks(const std::vector<Fixture> &fixtures);
void runSearchSummaryAndMechanicsChecks(const std::vector<Fixture> &fixtures, const SilverSearchConfig &config);
void runCardSelectionChecks(const std::vector<Fixture> &fixtures);
void runHeadbuttGridChecks();
void runSuccessorAndRootReuseChecks(const std::vector<Fixture> &fixtures, const SilverSearchConfig &config);
void runGenericImportChecks(const std::vector<Fixture> &fixtures);
