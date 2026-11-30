// Internal header of the unit-test executable (apps/test.cpp dispatcher and the
// test families in apps/unit_tests/*.cpp). Not part of include/.
#pragma once

#include <iostream>
#include <chrono>
#include <cstdint>
#include <thread>
#include <memory>
#include <mutex>
#include <set>
#include <algorithm>
#include <cstdlib>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <initializer_list>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

#include "data_structure/fixed_list.h"
#include "constants/Cards.h"
#include "constants/Events.h"
#include "constants/CardPools.h"
#include "constants/Potions.h"
#include "game/Game.h"
#include "game/Map.h"
#include "game/Neow.h"
#include "game/SaveFile.h"
#include "combat/BattleContext.h"
#include "sim/ConsoleSimulator.h"
#include "sim/PrintHelpers.h"
#include "sim/search/ScumSearchAgent2.h"
#include "sim/search/SimpleAgent.h"
#include "sim/search/RunGoal.h"

#include "sim/search/CombatObservation.h"
#include "sim/search/CombatValueNet.h"
#include "sim/search/SimHealth.h"
#include "sim/search/TrainingIntegrity.h"
#include "sim/search/CombatKnowledge.h"
#include "sim/search/SilverConversion.h"
#include "sim/search/SilverBridge.h"
#include "sim/search/NativeSilverGumbelStopModel.h"
#include "sim/search/SilverSemanticAction.h"
#include "sim/search/OocSemanticAction.h"
#include "sim/search/MatchAndKeepPolicy.h"
#include "combat/BattleContextBinary.h"
#include "combat/PublicDamageBelief.h"
#include "sim/search/SearchStateHash.h"
#include "sim/search/SilverSearcher.h"
#include "sim/search/SilverDominance.h"
#include "sim/search/SilverUselessAction.h"
#include "sim/search/SilverWireState.h"
#include "sim/search/SilverWireJson.h"
#include "sim/search/NativeSilverBackend.h"
#include "sim/search/SearchRng.h"
#include "../one_combat/combat_transition.h"
#include "../ooc_test_state.h"
#include "constants/MonsterMoves.h"

// Test entry points dispatched by apps/test.cpp::main.
// card_pile_tests.cpp
int testCardPile();
int testCardPileEngine();
int testViolenceLargeDrawPile();
int testStasisLargePile();
int testCardSelectParity();
int testCardSelectCanonical();
// silver_search_tests.cpp
int testSilverRolloutLimit();
int testSilverSearcher();
int silverProfile(std::int64_t sims, int stride);
int testSilverEscapePenalty();
int testSilverPotionWeights();
int testSilverConcaveHpLeaf();
int testSilverVictoryTurnPenalty();
int testSilverGumbelBoundaryObserver();
int testSilverGumbelLearnedStop();
int testSilverOrderDominance();
int testSilverGumbelRoot();
int testSilverRiskVeto();
int testSilverHiddenInfoDecisionInvariance();
int testSilverLossCeiling();
int testSilverIncenseHeartPhase();
int testSilverRolloutZeroCostLoop();
// silver_wire_tests.cpp
int testPersistentLatentDamage();
int testSilverWireState();
int testBattleEquality();
int testIroncladCombatCardCoverage();
int testE2cObserverScope();
int testCombatTransitionOracle();
int testCombatKnowledgeBoundary();
int testSilverSemanticActionResolution();
// simulator_fidelity_tests.cpp
int testRelicRewardSapphire();
int testSimulatorRelicFidelity();
int testMatchAndKeep();
int testSimulatorCorrectnessPr9To19();
int testIssueFixes();
int testObsIdentity(std::uint64_t seed);
int testBattleContextRoundtrip();
int testSimHealthGambleEmptyHand();
int testGamblersBrewLegality();
int testSimHealthSelectionFailure();
int testTrainingIntegrity();
int simHealthLoad(const std::string &path);
int testDesignerInSpireOptions();
int testCardQueueOverflow();
int testKeyCollection();
int testThornsRetaliationVictory();
int testAwakenedOneStage2();
int testPoisonLoseHp();
int testTimeEaterExhaust();
int testDarklingVictory();
int testFirstStrongExclusions();
// java_parity_tests.cpp
int testIroncladCardJavaParity();
int testMonsterAiJavaParity();
// ooc_semantic_smith_tests.cpp
int testOocSemanticSmith();

// Fixtures shared by several test families (test_support.cpp).
sts::BattleContext simulatorCorrectnessBattle(std::initializer_list<sts::RelicId> relics,
                                              sts::Card card = sts::Card(sts::CardId::FLEX),
                                              int cardCount = 10,
                                              sts::MonsterEncounter encounter = sts::MonsterEncounter::JAW_WORM);
void simulatorCorrectnessPlay(sts::BattleContext &bc, int handIdx = 0, int targetIdx = 0);
std::vector<std::uint32_t> cardSelectGroundTruth(const sts::BattleContext &bc);
std::vector<std::uint32_t> playerNormalGroundTruth(const sts::BattleContext &bc);
sts::BattleContext cardSelectFixture(sts::CardSelectTask task, int pickCount, bool largeHand);
sts::BattleContext playerNormalFixture(std::uint64_t seed, int energy);

