//
// Created by gamerpuppy on 7/8/2021.
//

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
#include "one_combat/combat_transition.h"
#include "ooc_test_state.h"
#include "constants/MonsterMoves.h"
#include "unit_tests/unit_tests.h"

int runOocRewardContinuationTests();
int runOocSemanticTests();
int runOocSemanticPipelineTests();
int runOocSemanticTransactionsTests();

using namespace sts;

void printSizes() {
    std::cout << "sizeof Map:" << sizeof(Map) << '\n';
    std::cout << "sizeof Player: " << sizeof(Player) << '\n';
    std::cout << "sizeof Monster: " << sizeof(Monster) << '\n';
    std::cout << "sizeof MonsterGroup : " << sizeof(MonsterGroup) << '\n';
    std::cout << "sizeof CardInstance: " << sizeof(CardInstance) << '\n';
    std::cout << "sizeof CardManager : " << sizeof(CardManager) << '\n';
    std::cout << "sizeof Action : " << sizeof(Action) << '\n';
    std::cout << "sizeof ActionQueue<40> : " << sizeof(ActionQueue<40>) << '\n';
    std::cout << "sizeof BattleContext: " << sizeof(BattleContext) << '\n';

    std::cout << "sizeof GameContext: " << sizeof(GameContext) << '\n';
    std::cout << "sizeof Deck: " << sizeof(Deck) << '\n';
    std::cout << "sizeof Card: " << sizeof(Card) << '\n';
    std::cout << "sizeof SelectScreenCard: " << sizeof(SelectScreenCard) << '\n';
}

void playFromSaveFile(const std::string &fname, const std::string &actionFile) {
    CharacterClass cc;
    switch (tolower(fname[0])) {
        case 'i':
            cc = sts::CharacterClass::IRONCLAD;
        default:
            cc = sts::CharacterClass::IRONCLAD;
    }

    SaveFile saveFile = SaveFile::loadFromPath(fname, cc);

    ConsoleSimulator sim;
    sim.setupGameFromSaveFile(saveFile);
    SimulatorContext simContext;
    simContext.quitOnTestFailed = false;



    std::ifstream actionListInputStream(actionFile);

    sim.play(actionListInputStream, std::cout, simContext);
    actionListInputStream.close();

//    simContext.printFirstLine = true;
    simContext.quitCommandGiven = false;
    sim.play(std::cin, std::cout, simContext);
}

void replayActionFile(const GameContext &startState, const std::string &fname) {
    std::ifstream ifs(fname);
    GameContext gc(startState);
    BattleContext bc;


    bool inBattle = false;

    int lineNum = 0;
    std::uint32_t actionBits;
    while (true) {
        if (inBattle) {
            if (bc.outcome != sts::Outcome::UNDECIDED) {
                bc.exitBattle(gc);
                inBattle = false;

            } else {
                ++lineNum;
                ifs >> std::hex >> actionBits;
                search::Action a(actionBits);
                a.printDesc(std::cout, bc) << std::endl;
                a.execute(bc);
            }

        } else {
            if (gc.outcome != GameOutcome::UNDECIDED) {
                break;
            }
            if (gc.screenState == sts::ScreenState::BATTLE) {
                bc = {};
                bc.init(gc);
                inBattle = true;

            } else {
                ++lineNum;
                ifs >> std::hex >> actionBits;
                search::GameAction a(actionBits);
                a.printDesc(std::cout, gc) << std::endl;
                a.execute(gc);
            }
        }
    }
}

struct AgentMtInfo {
    std::mutex m;

    std::uint64_t curSeed;
    std::uint64_t seedStart;
    std::uint64_t seedEnd;

    std::int64_t winCount = 0;
    std::int64_t lossCount = 0;
    std::int64_t floorSum = 0;
    std::int64_t totalSimulations = 0;
};

static int g_searchAscension = 0;
static int g_simulationCount = 5;
static int g_print_level = 0;

void agentMtRunner(AgentMtInfo *info) {
    std::uint64_t seed;
    {
        std::scoped_lock lock(info->m);
        seed = info->curSeed++;
    }

    while(true) {
        if (seed >= info->seedEnd) {
            break;
        }

        GameContext gc(CharacterClass::IRONCLAD, seed, g_searchAscension);
        search::ScumSearchAgent2 agent;
        agent.simulationCountBase = g_simulationCount;
        agent.rng = std::default_random_engine(gc.seed);

        agent.printActions = g_print_level & 0x1;
        agent.printLogs = g_print_level & 0x2;

        agent.playout(gc);

        printOutcome(std::cout, gc);

        {
            std::scoped_lock lock(info->m);
            info->floorSum += gc.floorNum;
            if (gc.outcome == sts::GameOutcome::PLAYER_VICTORY) {
                ++info->winCount;
            } else {
                ++info->lossCount;
            }
            info->totalSimulations += agent.simulationCountTotal;

            seed = info->curSeed++;
        }
    }
}

void agentMt(int threadCount, std::uint64_t startSeed, int playoutCount) {
    auto startTime = std::chrono::high_resolution_clock::now();
    std::vector<std::unique_ptr<std::thread>> threads;

    AgentMtInfo info;
    info.curSeed = startSeed;
    info.seedStart = startSeed;
    info.seedEnd = startSeed + playoutCount;


    if (threadCount == 1) { // doing this for more consistency when benchmarking
        agentMtRunner(&info);

    } else {
        for (int tid = 0; tid < threadCount; ++tid) {
            threads.emplace_back(new std::thread(agentMtRunner, &info));
        }
    }

    for (int tid = 0; tid < threadCount; ++tid) {
        if (threadCount > 1) {
            threads[tid]->join();
        }
    }

    auto endTime = std::chrono::high_resolution_clock::now();
    double duration = std::chrono::duration<double>(endTime-startTime).count();

    std::cout << "w/l: (" << info.winCount  << ", " << info.lossCount << ")"
        << " percentWin: " << static_cast<double>(info.winCount) / playoutCount * 100 << "%"
        << " avgFloorReached: " << static_cast<double>(info.floorSum) / playoutCount << '\n'
        << " totalSimulations: " << info.totalSimulations
        << " avgPerFloor: " << (double)info.totalSimulations/info.floorSum << '\n';

    std::cout << "threads: " << threadCount
              << " playoutCount: " << playoutCount
              << " depth: " << g_simulationCount
        << " asc: " << g_searchAscension
        << " elapsed: " << duration
        << std::endl;
}

// Happy Flower counter arithmetic across battles: the run-level relic counter
// (relic data) ticks once at battle start (initRelics) plus once per turn
// start; ending a fight on a chosen turn leaves the counter at
// (entry counter + 1 + bc.turn) mod 3, exitBattle writes it back, and a
// counter of 2 at battle start charges +1 energy immediately in the next
// combat. This is the mechanical basis of cross-combat "setup".
int testHappyFlowerCounter(std::uint64_t seed) {
    auto fail = [&](const char *msg) {
        std::cout << "happy_flower FAIL: " << msg << '\n';
        return 1;
    };
    GameContext gc(CharacterClass::IRONCLAD, seed, 0);
    gc.relics.add({RelicId::HAPPY_FLOWER, 1});
    {
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        if (bc.player.happyFlowerCounter != 2) return fail("battle-start tick from run counter 1");
        if (bc.player.energy != 3) return fail("no trigger on battle-start tick 2");
        search::Action a1(search::ActionType::END_TURN);
        a1.execute(bc);
        // turn 1 start: counter 2 -> 3 -> trigger (+1 energy), counter resets to 0
        if (bc.player.happyFlowerCounter != 0) return fail("turn-1 tick trigger did not reset counter");
        if (bc.player.energy != 4) return fail("turn-1 tick trigger energy missing");
        search::Action a2(search::ActionType::END_TURN);
        a2.execute(bc);
        if (bc.player.happyFlowerCounter != 1) return fail("turn-2 tick");
        search::Action a3(search::ActionType::END_TURN);
        a3.execute(bc);
        // 4 player turns total (bc.turn == 3): end counter = (1 + 1 + 3) mod 3 == 2
        if (bc.player.happyFlowerCounter != 2) return fail("end counter (1+1+3) mod 3 != 2");
        bc.updateRelicsOnExit(gc);   // the exitBattle transfer the terminal bonus mirrors
        if (gc.relics.getRelicValue(RelicId::HAPPY_FLOWER) != 2) return fail("updateRelicsOnExit write-back");
    }
    {
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        if (bc.player.happyFlowerCounter != 0) return fail("charged battle start resets counter");
        if (bc.player.energy != 4) return fail("charged battle start grants energy");
    }
    {
        GameContext gc2(CharacterClass::IRONCLAD, seed + 1, 0);
        gc2.relics.add({RelicId::HAPPY_FLOWER, 0});
        BattleContext bc;
        bc.init(gc2, MonsterEncounter::CULTIST);
        if (bc.player.happyFlowerCounter != 1) return fail("battle-start tick from run counter 0");
        if (bc.player.energy != 3) return fail("no trigger from run counter 0");
    }
    std::cout << "happy_flower PASS\n";
    return 0;
}

int main(int argc, const char* argv[]) {

    if (argc < 2) {
        std::cout << "incorrect arguments" << std::endl;
        return 0;
    }

    const std::string command(argv[1]);

    if (command == "replay") {
        const std::uint64_t seed = std::stoull(argv[2]);
        const int ascension = std::stoi(argv[3]);
        const std::string actionFile(argv[4]);
        replayActionFile(GameContext(sts::CharacterClass::IRONCLAD, seed, ascension), actionFile);

    } else if (command == "save") {
        playFromSaveFile(argv[2], argv[3]);

    } if (command == "agent_mt") { // actually doing tree search now
        const int threadCount(std::stoi(argv[2]));
        const int depthArg = std::stoi(argv[3]);
        const int ascensionIn = std::stoi(argv[4]);
        const std::uint64_t startSeedLong(std::stoull(argv[5]));
        const int playoutCount(std::stoi(argv[6]));
        const int printLevel = std::stoi(argv[7]);
        g_print_level = printLevel;
        g_searchAscension = ascensionIn;
        g_simulationCount = depthArg;

        agentMt(threadCount, startSeedLong, playoutCount);

    } if (command == "simple_agent_mt") { // actually doing tree search now
        const int threadCount(std::stoi(argv[2]));
        const std::uint64_t startSeedLong(std::stoull(argv[3]));
        const int playoutCount(std::stoi(argv[4]));

        bool print = false;
        if (argc > 5) {
            print = true;
        }

        search::SimpleAgent::runAgentsMt(threadCount, startSeedLong, playoutCount, print);

    } else if (command == "json") {
        const std::string saveFilePath(argv[2]);
        const std::string jsonOutPath(argv[3]);
        std::ofstream outFileStream(jsonOutPath);
        outFileStream << SaveFile::getJsonFromSaveFile(saveFilePath);
        outFileStream.close();

    } else if (command == "json_to_save") {
        const std::string jsonInPath(argv[2]);
        const std::string saveFileOutPath(argv[3]);

        std::ifstream jsonIfStream(jsonInPath);
        SaveFile::writeJsonToSaveFile(jsonIfStream, saveFileOutPath);

    }  else if (command == "scum_searcher") {
        const std::uint64_t startSeedLong(std::stoull(argv[2]));
        const int playoutCount(std::stoi(argv[3]));

        for (std::uint64_t seed = startSeedLong; seed < startSeedLong+playoutCount; ++seed) {
//            playRandom4(startSeedLong);
        }

    } else if (command == "obs_identity") {
        return testObsIdentity(std::stoull(argv[2]));
    } else if (command == "happy_flower") {
        return testHappyFlowerCounter(std::stoull(argv[2]));
    } else if (command == "issue_fixes") {
        return testIssueFixes();
    } else if (command == "first_strong_exclusions") {
        return testFirstStrongExclusions();
    } else if (command == "simulator_correctness_pr9_19") {
        return testSimulatorCorrectnessPr9To19();
    } else if (command == "silver_escape_penalty") {
        return testSilverEscapePenalty();
    } else if (command == "silver_potion_weights") {
        return testSilverPotionWeights();
    } else if (command == "silver_concave_hp_leaf") {
        return testSilverConcaveHpLeaf();
    } else if (command == "silver_victory_turn_penalty") {
        return testSilverVictoryTurnPenalty();
    } else if (command == "silver_loss_ceiling") {
        return testSilverLossCeiling();
    } else if (command == "silver_risk_veto") {
        return testSilverRiskVeto();
    } else if (command == "silver_order_dominance") {
        return testSilverOrderDominance();
    } else if (command == "silver_gumbel_root") {
        return testSilverGumbelRoot();
    } else if (command == "silver_gumbel_boundary_observer") {
        return testSilverGumbelBoundaryObserver();
    } else if (command == "silver_gumbel_learned_stop") {
        return testSilverGumbelLearnedStop();
    } else if (command == "silver_hidden_info_invariance") {
        return testSilverHiddenInfoDecisionInvariance();
    } else if (command == "silver_incense_heart_phase") {
        return testSilverIncenseHeartPhase();
    } else if (command == "silver_rollout_zero_cost_loop") {
        return testSilverRolloutZeroCostLoop();
    } else if (command == "match_and_keep") {
        return testMatchAndKeep();
    } else if (command == "simulator_relic_fidelity") {
        return testSimulatorRelicFidelity();
    } else if (command == "ironclad_card_java_parity") {
        return testIroncladCardJavaParity();
    } else if (command == "monster_ai_java_parity") {
        return testMonsterAiJavaParity();
    } else if (command == "relic_reward_sapphire") {
        return testRelicRewardSapphire();
    } else if (command == "cardselect_parity") {
        return testCardSelectParity();
    } else if (command == "cardselect_canonical") {
        return testCardSelectCanonical();
    } else if (command == "battlecontext_roundtrip") {
        return testBattleContextRoundtrip();
    } else if (command == "designer_in_spire") {
        return testDesignerInSpireOptions();
    } else if (command == "cardqueue_overflow") {
        return testCardQueueOverflow();
    } else if (command == "keys_collect") {
        return testKeyCollection();
    } else if (command == "thorns_retaliation") {
        return testThornsRetaliationVictory();
    } else if (command == "awakened_one_stage2") {
        return testAwakenedOneStage2();
    } else if (command == "darkling_victory") {
        return testDarklingVictory();
    } else if (command == "poison_lose_hp") {
        return testPoisonLoseHp();
    } else if (command == "time_eater_exhaust") {
        return testTimeEaterExhaust();
    } else if (command == "simhealth_gamble_empty_hand") {
        return testSimHealthGambleEmptyHand();
    } else if (command == "gamblers_brew_legality") {
        return testGamblersBrewLegality();
    } else if (command == "simhealth_selection_failure") {
        return testSimHealthSelectionFailure();
    } else if (command == "training_integrity") {
        return testTrainingIntegrity();
    } else if (command == "e2c_observer_scope") {
        return testE2cObserverScope();
    } else if (command == "combat_transition_oracle") {
        return testCombatTransitionOracle();
    } else if (command == "combat_knowledge") {
        return testCombatKnowledgeBoundary();
    } else if (command == "card_pile_engine") {
        return testCardPileEngine();
    } else if (command == "silver_rollout_limit") {
        return testSilverRolloutLimit();
    } else if (command == "silver_searcher") {
        return testSilverSearcher();
    } else if (command == "persistent_latent_damage") {
        return testPersistentLatentDamage();
    } else if (command == "silver_wire_state") {
        return testSilverWireState();
    } else if (command == "silver_profile") {
        const std::int64_t sims = argc > 2 ? std::stoll(argv[2]) : 2000;
        const int stride = argc > 3 ? std::max(1, std::stoi(argv[3])) : 1;
        return silverProfile(sims, stride);
    } else if (command == "violence_large_draw_pile") {
        return testViolenceLargeDrawPile();
    } else if (command == "stasis_large_pile") {
        return testStasisLargePile();
    } else if (command == "card_pile") {
        return testCardPile();
    } else if (command == "battle_equality") {
        return testBattleEquality();
    } else if (command == "silver_semantic_action") {
        return testSilverSemanticActionResolution();
    } else if (command == "ooc_semantic") {
        return runOocSemanticTests();
    } else if (command == "ooc_semantic_pipeline") {
        return runOocSemanticPipelineTests();
    } else if (command == "ooc_semantic_transactions") {
        return runOocSemanticTransactionsTests();
    } else if (command == "ironclad_card_coverage") {
        return testIroncladCombatCardCoverage();
    } else if (command == "ooc_reward_continuation") {
        return runOocRewardContinuationTests();
    } else if (command == "ooc_semantic_smith") {
        return testOocSemanticSmith();
    } else if (command == "simhealth_load") {
        if (argc < 3) {
            std::cout << "usage: test simhealth_load <capture.bin>\n";
            return 1;
        }
        return simHealthLoad(argv[2]);
    }

    //    printSizes();
//    std::cout << SeedHelper::getString(77) << '\n';
//    playRandom();
//    std::cout << getSeedWithGuardian();
//    replayActionList(argv[1]);

    if (command == "replay" || command == "save" || command == "agent_mt" ||
        command == "simple_agent_mt" || command == "json" ||
        command == "json_to_save" || command == "scum_searcher") {
        return 0;
    }

    std::cerr << "unknown test command: " << command << '\n';
    return 2;
}
