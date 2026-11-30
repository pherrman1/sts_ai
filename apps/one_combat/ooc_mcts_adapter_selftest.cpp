#include "sim/search/RunGoal.h"
#include "sim/search/OocHiddenFuture.h"
#include <ctime>
#include <map>
#include <sstream>
#include "run_profile.h"
#include "ooc_mcts_adapter.h"
#ifndef STS_LIVE_ADVISOR
#include "screen_leaf_net.h"
#include "screen_leaf_gbm.h"
#include "compact_tree.h"
#include "screen_leaf_s0.h"
#include "ooc_leaf_capture.h"
#include "ooc_selective_silver_audit.h"
#include "ooc_leaf_capture_sink.h"
#include "driver_shared.h"
#include <cerrno>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/wait.h>
#endif
#include "ooc_profile.h"
#include "combat_transition_runtime.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <numeric>
#include <time.h>
#include <unistd.h>
#include "../ooc_strategic_tok_net.h"
#include "run_driver.h"
#include "heart1_policy.h"
#include "screen_leaf_snapshot.h"
#include "heart_leaf.h"
#include "ooc_checkpoint_policy.h"
#include "ooc_native_fallback.h"
#include "ooc_policy.h"
#include "combat/BattleContext.h"
#include "sim/search/NativeSilverBackend.h"
#include "../ooc_test_state.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <limits>
#include "sim/search/PotionRewardPolicy.h"
#include <iomanip>
#include <iostream>
#include <set>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <nlohmann/json.hpp>
#include "ooc_mcts_live_state.h"

#ifndef STS_LIVE_ADVISOR
#include "../../tests/data/ooc_v4_policy_fixture.h"
namespace one_combat {
void oocMctsAdapterSelfTest() {
    runFloorProfileSelfTest();
    oocLeafCandidateInputSelfTest();
    oocLeafCaptureSinkSelfTest();
    using namespace sts;
    using namespace sts::search;
    {
        GameContext counters(CharacterClass::IRONCLAD, 1234, 0);
        counters.act = 2;
        counters.floorNum = 23;
        for (int seed = 0; seed < 128; ++seed) {
            std::mt19937_64 rng(seed);
            sampleLiveOocHiddenCounters(counters, rng, 0);
            require(counters.monsterChance == 0.1f && counters.shopChance == 0.03f
                    && counters.treasureChance == 0.02f,
                    "zero current-act event rooms must reset room-chance counters");
            sampleLiveOocHiddenCounters(counters, rng, 1);
            const bool monster = counters.monsterChance == 0.1f
                && counters.shopChance == 0.03f + 0.03f
                && counters.treasureChance == 0.02f + 0.02f;
            const bool shop = counters.monsterChance == 0.1f + 0.1f
                && counters.shopChance == 0.03f
                && counters.treasureChance == 0.02f + 0.02f;
            const bool treasure = counters.monsterChance == 0.1f + 0.1f
                && counters.shopChance == 0.03f + 0.03f
                && counters.treasureChance == 0.02f;
            const bool event = counters.monsterChance == 0.1f + 0.1f
                && counters.shopChance == 0.03f + 0.03f
                && counters.treasureChance == 0.02f + 0.02f;
            require(monster || shop || treasure || event,
                    "one event-room outcome must produce a reachable joint chance state");
        }
    }
    // Inspect the actual configured option before fixture-specific resets.
    require(!liveEnabled || liveOptions.sampleNoncombat,
        "enabled live OOC MCTS must sample noncombat outcomes after all startup resets");
    std::cout << std::setprecision(12);
    require(g_oocStrategicTokNet.path == "selfplay/models/ooc_strategic_tok_final.native"
        || g_oocStrategicTokNet.path.find("/selfplay/models/ooc_strategic_tok_final.native") != std::string::npos,
        "policy parity requires tracked final V4 artifact");
    {
        // The simulator's actual ordered driver and the advisor's shared
        // native fallback must reach identical checkpoints from the same
        // public state. Disable the optional V4 gate for this fallback seam;
        // its Q/margin gate has separate parity fixtures below.
        CompactTreeNet floor, win;
        require(floor.load("models/v_rich_trees.txt", richIdxMap(), "ParityFloor")
                && win.load("models/v_win_trees.txt", richIdxMap(), "ParityWin"),
            "checkpoint parity model artifacts unavailable");
        const bool savedV4 = g_oocStrategicTokNet.ok;
        const auto *savedPath = t_curPath;
        g_oocStrategicTokNet.ok = false;
        PathHistory parityPath;
        t_curPath = &parityPath;
        auto compare = [&](GameContext original, const std::function<void(GameContext &)> &advisorStep,
                           const char *reason) {
            original.regainControlAction = [](GameContext &state) {
                state.screenState = ScreenState::MAP_SCREEN;
                state.regainControlAction = nullptr;
            };
            auto oracle = detachedCopy(original), advisor = detachedCopy(original);
            ScumSearchAgent2 agent;
            agent.rng.seed(0);
            runFullRunOocPolicyStep(oracle, agent, false, true);
            advisorStep(advisor);
            require(test::oocStateFingerprint(oracle) == test::oocStateFingerprint(advisor), reason);
        };
        GameContext parity(CharacterClass::IRONCLAD, 0x51514Du, 0);
        parity.screenState = ScreenState::REWARDS;
        parity.curRoom = Room::MONSTER;
        parity.info.rewardsContainer.clear();
        CardReward cards;
        cards.push_back(Card(CardId::ANGER)); cards.push_back(Card(CardId::BASH));
        parity.info.rewardsContainer.addCardReward(cards);
        compare(parity, [&](GameContext &state) {
            const int pick = nativeFloorCardPick(state, parityPath, floor, 0, -0.5);
            GameAction(GameAction::RewardsActionType::CARD, 0, pick).execute(state);
        }, "card-reward simulator/advisor checkpoint mismatch");
        parity.screenState = ScreenState::REST_ROOM;
        parity.curRoom = Room::REST;
        parity.curHp = 30;
        compare(parity, [&](GameContext &state) {
            if (!nativeWinRestStep(state, parityPath, win, false)) {
                ScumSearchAgent2 agent; agent.rng.seed(0); agent.stepOutOfCombatPolicy(state);
            }
        }, "rest simulator/advisor checkpoint mismatch");
        parity.openCardSelectScreen(CardSelectScreenType::UPGRADE, 1);
        compare(parity, [&](GameContext &state) {
            nativeWinUpgradeSelectStep(state, parityPath, win);
        }, "upgrade-selector simulator/advisor checkpoint mismatch");
        parity = GameContext(CharacterClass::IRONCLAD, 0x51514Du, 0);
        parity.screenState = ScreenState::SHOP_ROOM;
        parity.curRoom = Room::SHOP;
        parity.gold = 100;
        for (int i = 0; i < 7; ++i) parity.info.shop.cardPrice(i) = -1;
        for (int i = 0; i < 3; ++i) {
            parity.info.shop.relicPrice(i) = -1;
            parity.info.shop.potionPrice(i) = -1;
        }
        parity.info.shop.cards[0] = Card(CardId::ANGER);
        parity.info.shop.cardPrice(0) = 50;
        parity.info.shop.removeCost = -1;
        compare(parity, [&](GameContext &state) {
            nativeFloorShopStep(state, parityPath, floor);
        }, "shop simulator/advisor checkpoint mismatch");
        parity.openCardSelectScreen(CardSelectScreenType::REMOVE, 1);
        compare(parity, [&](GameContext &state) {
            std::vector<int> ids;
            for (int i = 0; i < state.info.toSelectCards.size(); ++i)
                ids.push_back(static_cast<int>(state.info.toSelectCards[i].card.getId()));
            GameAction(nativeFloorRemovePick(state, parityPath, floor, ids), 0).execute(state);
        }, "shop remove-selector simulator/advisor checkpoint mismatch");
        parity = GameContext(CharacterClass::IRONCLAD, 0x51514Du, 0);
        parity.screenState = ScreenState::EVENT_SCREEN;
        parity.curRoom = Room::EVENT;
        parity.curEvent = Event::THE_WOMAN_IN_BLUE;
        parity.gold = 100;
        compare(parity, [&](GameContext &state) {
            ScumSearchAgent2 agent; agent.rng.seed(0); agent.stepOutOfCombatPolicy(state);
        }, "event simulator/advisor checkpoint mismatch");
        parity.openCardSelectScreen(CardSelectScreenType::TRANSFORM, 1);
        compare(parity, [&](GameContext &state) {
            ScumSearchAgent2 agent; agent.rng.seed(0); agent.stepOutOfCombatPolicy(state);
        }, "transform-selector simulator/advisor checkpoint mismatch");
        g_oocStrategicTokNet.ok = savedV4;
        require(savedV4, "V4 checkpoint parity requires loaded token model");
        parity = GameContext(CharacterClass::IRONCLAD, 0x51514Du, 0);
        parity.screenState = ScreenState::REWARDS;
        parity.curRoom = Room::MONSTER;
        parity.info.rewardsContainer.clear();
        parity.info.rewardsContainer.addCardReward(cards);
        compare(parity, [&](GameContext &state) {
            const double margin = g_oocStrategicMarginCard >= 0.0
                ? g_oocStrategicMarginCard : g_oocStrategicMargin;
            if (!takeQualifiedV4CardReward(state, parityPath, g_oocStrategicTokNet, margin)) {
                const int pick = nativeFloorCardPick(state, parityPath, floor, 0, -0.5);
                GameAction(GameAction::RewardsActionType::CARD, 0, pick).execute(state);
            }
        }, "V4 card-reward simulator/advisor checkpoint mismatch");
        t_curPath = savedPath;
    }
    float glob[42]; for (int i=0;i<42;++i) glob[i]=(i-20)*.125f;
    const int dk[96][3] = {{1,0,5},{42,1,2},{100,0,1}};
    const int rl[64][2] = {{1,1},{23,4}};
    const int pt[8][2] = {{2,1},{7,2}};
    const auto fixturePrepared = g_oocStrategicTokNet.prepareState(glob,3,dk,2,rl,2,pt);
    const auto fixturePolicyPrefix = g_oocStrategicTokNet.preparePolicyPrefix(fixturePrepared);
    for (auto f : v4PolicyFixtures) {
        const float et[4] = {float(f.entityType==0),float(f.entityType==1),float(f.entityType==2),float(f.entityType==3)};
        double logit = g_oocStrategicTokNet.predictPolicyLogit(glob,3,dk,2,rl,2,pt,f.bits,f.cats,
            f.type,f.screen,et,f.entityId,f.price);
        double q = g_oocStrategicTokNet.predictActionValue(glob,3,dk,2,rl,2,pt,f.bits,f.cats,
            f.type,f.screen,et,f.entityId,f.price);
        require(logit == g_oocStrategicTokNet.predictPolicyLogit(fixturePrepared,f.bits,f.cats,
                    f.type,f.screen,et,f.entityId,f.price)
            && logit == g_oocStrategicTokNet.predictPolicyLogit(fixturePrepared,fixturePolicyPrefix,
                    f.bits,f.cats,f.type,f.screen,et,f.entityId,f.price)
            && q == g_oocStrategicTokNet.predictActionValue(fixturePrepared,f.bits,f.cats,
                    f.type,f.screen,et,f.entityId,f.price),
            "prepared V4 policy/Q and shared-prefix policy exactly match legacy entry points");
        require(std::abs(logit-f.logit)<1e-4, "V4 policy parity");
        require(std::abs(q-f.q)<2e-4, "V4 Q regression parity");
        std::cout << "parity bits="<<f.bits<<" logit="<<logit<<" expected="<<f.logit
                  <<" error="<<std::abs(logit-f.logit)<<" q_error="<<std::abs(q-f.q)<<'\n';
    }
    const auto cold = oocPolicyWeights({0, 2}, .5), hot = oocPolicyWeights({0, 2}, 2);
    require(cold[0] < hot[0] && cold[1] == 1 && hot[1] == 1, "temperature changes policy concentration");
    auto extreme = oocPolicyWeights({-10000,0,10000});
    require(extreme == std::vector<double>({0,0,1}), "stable extreme softmax");
    auto rejects = [](auto fn) { bool rejected=false; try { fn(); } catch(const std::exception &) { rejected=true; }
        require(rejected,"invalid adapter input accepted"); };
    rejects([] { oocPolicyWeights({0},0); });
    rejects([] { oocPolicyWeights({NAN}); });
    rejects([] { oocPolicyWeights({0},INFINITY); });
    rejects([] { oocPolicyWeights({0},NAN); });
    // One-unit internal bound exposes the final-transition edge without a live
    // configuration knob or hundreds of artificial native decisions.
    for (double finalValue : {0.0,0.5,1.0}) {
        int transitions=0, checkpointChecks=0;
        const auto value=boundedContinuation(1,[&]() -> std::optional<double> {
            ++checkpointChecks;
            return transitions ? std::optional<double>(finalValue) : std::nullopt;
        },[&] { ++transitions; });
        require(value==finalValue && transitions==1 && checkpointChecks==2,
            "last permitted transition accepts exact terminal or resolved checkpoint value");
    }
    {
        int transitions=0;
        bool aborted=false;
        try { boundedContinuation(1,[] { return std::optional<double>{}; },[&] { ++transitions; }); }
        catch (const OocSearchUnsupported &error) { aborted=std::string(error.what())=="continuation_step_limit_1"; }
        require(aborted && transitions==1,"unresolved continuation still aborts exactly at step limit");
    }
    GameContext gc(CharacterClass::IRONCLAD,42,0);
    gc.screenState=ScreenState::MAP_SCREEN;
    gc.curEvent=Event::INVALID;
    gc.regainControlAction=[](GameContext &g) { g.screenState=ScreenState::MAP_SCREEN; };
    require(gc.map != nullptr, "real map fixture");
    PathHistory path; path.update(gc);
    OocGameContextModel model(gc,path);
    auto sourceId = [](const OocGameContextModel &provider, std::uint32_t bits) {
        for (const auto &action : provider.legalActions(0))
            if (provider.candidate(0,action.id).primitive.bits==bits) return action.id;
        throw std::runtime_error("required source primitive absent from adapter candidates");
    };
    // Prior visit counts are external to GameContext and must survive root construction.
    PathHistory nonemptyHistory;
    nonemptyHistory.roomVisits[int(Room::SHOP)]=2;
    nonemptyHistory.roomVisits[int(Room::REST)]=1;
    nonemptyHistory.roomVisits[int(Room::EVENT)]=3;
    nonemptyHistory.roomVisits[int(Room::ELITE)]=4;
    nonemptyHistory.roomVisits[int(Room::MONSTER)]=5;
    nonemptyHistory.roomVisits[int(Room::TREASURE)]=6;
    OocGameContextModel historyModel(gc,nonemptyHistory);
    const auto historyLogits=historyModel.policyLogits(0);
    const auto cachedHistoryActions=historyModel.legalActions(0);
    for (int repeat=0;repeat<3;++repeat) {
        require(historyModel.policyLogits(0)==historyLogits,"cached logits remain bit-exact");
        const auto again=historyModel.legalActions(0);
        require(again.size()==cachedHistoryActions.size(),"cached legal action count");
        for (std::size_t i=0;i<again.size();++i)
            require(again[i].id==cachedHistoryActions[i].id && again[i].prior==cachedHistoryActions[i].prior,
                "cached legal IDs/order/raw priors exact");
    }
    require(historyModel.continuationMetrics().metadataBuilds==1
        && historyModel.continuationMetrics().priorBuilds==1
        && !historyModel.searchGuaranteedNonAborting(),
        "immutable metadata/token/prior build once; live model remains abort-capable");
    const auto historyActions=v4CandidateActions(gc);
    const TokState historyTokens=buildTokState(gc,nonemptyHistory);
    double maxHistoryPolicyError=0;
    for(std::size_t i=0;i<historyActions.size();++i) {
        const auto a=historyActions[i];
        int type,c1,c2,c3,d1,d2,d3,et,ei; float price;
        strategicCands(gc,a,type,c1,c2,c3,d1,d2,d3);
        tokEntity(gc,a,et,ei,price);
        const int cats[6]={c1,c2,c3,d1,d2,d3};
        const float entity[4]={float(et==0),float(et==1),float(et==2),float(et==3)};
        const double direct=g_oocStrategicTokNet.predictPolicyLogit(historyTokens.glob,
            historyTokens.nDk,historyTokens.dk,historyTokens.nRl,historyTokens.rl,
            historyTokens.nPt,historyTokens.pt,a.bits,cats,type,int(gc.screenState),entity,ei,price);
        maxHistoryPolicyError=std::max(maxHistoryPolicyError,std::abs(direct-historyLogits[i]));
        require(std::abs(direct-historyLogits[i])<1e-12,"nonempty history V4 policy parity");
    }
    const auto previousHistory=t_curPath;
    t_curPath=&nonemptyHistory;
    const double directHistoryLeaf=vStateWinNative(gc);
    const double adapterHistoryLeaf=historyModel.leafValue(0);
    require(t_curPath==&nonemptyHistory,"leaf restores caller history");
    t_curPath=previousHistory;
    require(std::abs(directHistoryLeaf-adapterHistoryLeaf)<1e-12,"nonempty history native win parity");
    // The fixture must expose lost-history bugs, not merely exercise nonzero inputs.
    const auto emptyHistoryLogits=model.policyLogits(0);
    bool policyChanged=false;
    for(std::size_t i=0;i<historyLogits.size();++i)
        policyChanged=policyChanged || std::abs(historyLogits[i]-emptyHistoryLogits[i])>1e-6;
    require(policyChanged && std::abs(adapterHistoryLeaf-model.leafValue(0))>1e-6,
            "nonempty history fixture must affect both models");
    std::cout<<"nonempty_history_parity actions="<<historyActions.size()
        <<" policy_max_error="<<maxHistoryPolicyError
        <<" leaf_error="<<std::abs(directHistoryLeaf-adapterHistoryLeaf)
        <<" leaf_value="<<adapterHistoryLeaf<<'\n';
    auto candidates=v4CandidateActions(gc);
    auto legal=model.legalActions(0);
    auto logits=model.policyLogits(0);
    require(!legal.empty() && legal.size()==candidates.size(),"candidate parity");
    std::set<std::uint32_t> ids;
    for (std::size_t i=0;i<legal.size();++i) {
        require(legal[i].id==candidates[i].bits && ids.insert(legal[i].id).second,"primitive action identity");
    }
    std::mt19937_64 rng(42);
    rejects([&] { model.sampleSuccessor(0,0xFFFFFFFFu,rng); });
    GameContext expected=detachedCopy(gc);
    candidates.front().execute(expected);
    auto child=model.sampleSuccessor(0,legal.front().id,rng);
    require(model.state(child).screenState==expected.screenState
        && model.state(child).curMapNodeX==expected.curMapNodeX
        && model.state(child).floorNum==expected.floorNum
        && model.state(child).curHp==expected.curHp,"native copied successor");
    require(model.state(0).curMapNodeX==gc.curMapNodeX && model.state(0).floorNum==gc.floorNum
        && model.state(0).screenState==gc.screenState,"parent unchanged");
    require(model.state(child).map.get()!=model.state(0).map.get()
        && model.state(0).map.get()!=gc.map.get(),"map detached at root and successor");
    auto repeated=model.sampleSuccessor(0,legal.front().id,rng);
    require(model.state(repeated).curMapNodeX==model.state(child).curMapNodeX
        && model.state(repeated).info.encounter==model.state(child).info.encounter,"concrete RNG replay");
    // Mutate caller's map: materialized root must retain its own content.
    auto room=model.state(0).map->nodes[0][0].room;
    gc.map->nodes[0][0].room=Room::SHOP;
    require(model.state(0).map->nodes[0][0].room==room,"external map independence");
    gc.map->nodes[0][0].room=room;
    model.state(child).map->nodes[0][0].room=Room::SHOP;
    require(model.state(0).map->nodes[0][0].room==room
        && gc.map->nodes[0][0].room==room,"child map mutation cannot affect ancestors");
    model.state(child).map->nodes[0][0].room=room;
    // Compare the adapter against the complete semantic surface, independently
    // execute each semantic edge, and audit the source-level prior bridge.
    bool directTraceChecked = false, compoundTraceChecked = false;
    std::uint64_t traceFileSuffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto newTraceFile = [&]() {
        return "/tmp/ooc_mcts_prior_selftest_" + std::to_string(traceFileSuffix++) + ".jsonl";
    };
    auto checkCandidates = [&](GameContext fixture, bool execute=true) {
        auto canonical = detachedCopy(fixture);
        collectForcedRewardGold(canonical);
        const auto before=test::oocStateFingerprint(canonical);
        const auto bindings=enumerateOocSemanticPrimitiveBindings(canonical);
        std::vector<sts::search::OocSemanticPrimitiveBinding> representatives;
        std::set<std::string> choiceKeys;
        for (const auto &binding : bindings.bindings)
            if (choiceKeys.insert(canonicalOocMctsChoiceKey(binding.semantic, &canonical)).second)
                representatives.push_back(binding);
        const bool map=canonical.screenState==ScreenState::MAP_SCREEN;
        const auto primitive=v4CandidateActions(canonical);
        const TokState tokens=buildTokState(canonical,path);
        const auto prepared=g_oocStrategicTokNet.prepareState(tokens.glob,tokens.nDk,tokens.dk,
            tokens.nRl,tokens.rl,tokens.nPt,tokens.pt);
        const auto policyPrefix=g_oocStrategicTokNet.preparePolicyPrefix(prepared);
        std::map<std::uint32_t,double> sourceLogits;
        for(const auto action:primitive) {
            int type,c1,c2,c3,d1,d2,d3,et,ei; float price;
            strategicCands(canonical,action,type,c1,c2,c3,d1,d2,d3);
            tokEntity(canonical,action,et,ei,price);
            const int cats[6]={c1,c2,c3,d1,d2,d3};
            const float entity[4]={float(et==0),float(et==1),float(et==2),float(et==3)};
            const auto reference=g_oocStrategicTokNet.predictPolicyLogit(prepared,action.bits,cats,
                type,int(canonical.screenState),entity,ei,price);
            const auto optimized=g_oocStrategicTokNet.predictPolicyLogit(prepared,policyPrefix,
                action.bits,cats,type,int(canonical.screenState),entity,ei,price);
            require(reference==optimized,"shared-prefix V4 logits are bit-identical for every source primitive");
            sourceLogits.emplace(action.bits,reference);
        }
        require(map || (bindings.supported && bindings.complete && !bindings.bindings.empty()),
            "semantic coverage fixture must be complete");
        OocGameContextModel provider(canonical,path);
        const auto actual=provider.legalActions(0);
        require(actual.size()==(map?primitive.size():representatives.size()),
            "adapter exposes one representative per equivalent card choice");
        std::set<std::string> keys;
        std::map<std::uint32_t,double> mass;
        std::map<std::uint32_t,unsigned> counts;
        for(std::size_t i=0;i<actual.size();++i) {
            const auto &candidate=provider.candidate(0,actual[i].id);
            require(keys.insert(candidate.key).second,"unique immutable semantic identities");
            require(map ? actual[i].id==primitive[i].bits : actual[i].id==i,
                "MAP preserves primitive IDs; semantic IDs are local ordinals");
            if (!map) require(candidate.semantic
                && candidate.key==canonicalOocSemanticActionKey(representatives[i].semantic)
                && candidate.primitive.bits==representatives[i].primitiveBits,
                "semantic keys and source projection match complete enumeration");
            mass[candidate.primitive.bits]+=actual[i].prior;
            ++counts[candidate.primitive.bits];
            if (execute && !map) {
                auto expected=detachedCopy(canonical);
                const auto result=executeOocSemanticAction(expected,*candidate.semantic);
                require(result.ok,"fixture semantic execution succeeds");
                collectForcedRewardGold(expected);
                const auto child=provider.sampleSuccessor(0,actual[i].id,rng);
                require(test::oocStateFingerprint(provider.state(child))==test::oocStateFingerprint(expected),
                    "adapter semantic edge reaches complete transactional successor");
                if(candidate.compoundSelector!=CardSelectScreenType::INVALID)
                    require(result.executedPrimitiveBits.size()==2 && expected.screenState!=ScreenState::CARD_SELECT,
                        "compound edge consumes both source and physical card target");
            }
        }
        bool qualified=v4DecisionSupported(canonical);
        std::set<std::uint32_t> established;
        for(auto a:primitive) qualified=established.insert(a.bits).second && qualified;
        std::set<std::uint32_t> completeSources;
        for(const auto &binding:bindings.bindings)
            if(GameAction(binding.primitiveBits).isValidAction(canonical))
                completeSources.insert(binding.primitiveBits);
        if(map) for(const auto &[bits,count]:counts) completeSources.insert(bits);
        qualified=qualified && established==completeSources;
        if(qualified) {
            std::map<std::string,std::vector<double>> grouped;
            for(const auto &binding:bindings.bindings)
                if(GameAction(binding.primitiveBits).isValidAction(canonical))
                    grouped[canonicalOocMctsChoiceKey(binding.semantic, &canonical)].push_back(sourceLogits.at(binding.primitiveBits));
            std::vector<double> classLogits;
            if(map) for(auto action:primitive) classLogits.push_back(sourceLogits.at(action.bits));
            else for(const auto &binding:representatives) {
                const auto &values=grouped.at(canonicalOocMctsChoiceKey(binding.semantic, &canonical));
                classLogits.push_back(std::accumulate(values.begin(),values.end(),0.0)/values.size());
            }
            const auto weights=oocPolicyWeights(classLogits);
            for(std::size_t i=0;i<actual.size();++i)
                require(actual[i].prior==weights[i]/counts.at(
                    provider.candidate(0,actual[i].id).primitive.bits),
                    "semantic prior preserves exact averaged V4 class logits and source split");
            for(auto action:actual) {
                const auto bits=provider.candidate(0,action.id).primitive.bits;
                require(std::abs(action.prior-mass.at(bits)/counts.at(bits))<1e-12,
                    "compound target weights split equally");
            }
        } else for(auto action:actual) require(action.prior==1,"unqualified V4 semantic roots are wholly uniform");
        const bool traceMapCase = map && !directTraceChecked;
        const bool traceCompoundCase = !map && !compoundTraceChecked
            && canonical.screenState==ScreenState::CARD_SELECT
            && canonical.info.selectScreenType==CardSelectScreenType::UPGRADE;
        if(traceMapCase || traceCompoundCase) {
            require(qualified,"trace fidelity fixture must be prior-covered");
            const auto tracePath = newTraceFile();
            OocAdapterOptions traceOptions;
            traceOptions.priorTracePath=tracePath;
            traceOptions.priorTraceRunSeed=44;
            traceOptions.priorTraceDecisionIndex=5;
            traceOptions.priorTraceSearchSeed=1234567;
            OocGameContextModel traced(canonical,path,{},traceOptions);
            const auto tracedActions=traced.legalActions(0);
            const auto tracedAgain=traced.legalActions(0);
            require(tracedActions.size()==actual.size() && tracedAgain.size()==actual.size(),
                "trace keeps production candidate count");
            for(std::size_t i=0;i<actual.size();++i)
                require(tracedActions[i].id==actual[i].id && tracedActions[i].prior==actual[i].prior
                    && tracedAgain[i].id==actual[i].id && tracedAgain[i].prior==actual[i].prior,
                    "tracing preserves candidate order and raw planner weights");
            std::ifstream traceInput(tracePath);
            std::string traceLine, extraLine;
            require(std::getline(traceInput,traceLine) && !std::getline(traceInput,extraLine),
                "first prior build writes exactly one trace row");
            const auto row=nlohmann::json::parse(traceLine);
            require(row.at("schemaVersion")==1 && row.at("runSeed")==44
                && row.at("decisionIndex")==5 && row.at("searchSeed")==1234567
                && row.at("modelStateId")==0 && row.at("stateRole")=="root"
                && row.at("floor")==canonical.floorNum && row.at("screenId")==int(canonical.screenState)
                && row.at("candidateCount")==actual.size() && row.at("sourcePriorCovered")==true
                && row.at("singleton")==false && row.at("uniformPrior")==false,
                "trace identifies the root prior context and population class");
            const auto tracedLogits=traced.policyLogits(0);
            require(row.at("teacherCandidateLogits").size()==actual.size()
                && row.at("teacherRawPriorWeights").size()==actual.size()
                && row.at("teacherNormalizedPrior").size()==actual.size(),
                "trace contains one candidate logit and prior per production candidate");
            double totalWeight=0;
            for(const auto &action:actual) totalWeight+=action.prior;
            require(std::isfinite(totalWeight) && totalWeight>0,"fixture prior mass is finite");
            for(std::size_t i=0;i<actual.size();++i) {
                const auto &candidate=provider.candidate(0,actual[i].id);
                const auto &tracedCandidate=row.at("candidates").at(i);
                require(tracedCandidate.at("candidateId")==candidate.id
                    && tracedCandidate.at("semanticKey")==candidate.key
                    && tracedCandidate.at("primitiveBits")==candidate.primitive.bits
                    && tracedCandidate.at("hasSemantic")==candidate.semantic.has_value()
                    && tracedCandidate.at("compoundSelector")==int(candidate.compoundSelector),
                    "trace candidate IDs, order and semantic metadata match production");
                std::vector<std::uint32_t> expectedGroup;
                if(!map) {
                    const auto choiceKey=canonicalOocMctsChoiceKey(*candidate.semantic, &canonical);
                    for(const auto &binding:bindings.bindings)
                        if(GameAction(binding.primitiveBits).isValidAction(canonical)
                            && canonicalOocMctsChoiceKey(binding.semantic, &canonical)==choiceKey)
                            expectedGroup.push_back(binding.primitiveBits);
                }
                require(tracedCandidate.at("priorSourceGroup").get<std::vector<std::uint32_t>>()
                    ==expectedGroup,"trace preserves current semantic source groups, including direct MAP empties");
                require(tracedLogits[i]==row.at("teacherCandidateLogits").at(i).get<double>()
                    && tracedLogits[i]==tracedCandidate.at("teacherCandidateLogit").get<double>()
                    && actual[i].prior==tracedCandidate.at("teacherRawPriorWeight").get<double>()
                    && std::abs(actual[i].prior/totalWeight
                        -tracedCandidate.at("teacherNormalizedPrior").get<double>())<1e-12,
                    "trace logits and normalized priors reproduce legalActions exactly");
            }
            std::vector<std::uint32_t> expectedSources;
            std::set<std::uint32_t> seenSources;
            if(map) {
                for(const auto action:primitive)
                    if(seenSources.insert(action.bits).second) expectedSources.push_back(action.bits);
            } else {
                for(const auto &representative:representatives) {
                    const auto choiceKey=canonicalOocMctsChoiceKey(representative.semantic, &canonical);
                    for(const auto &binding:bindings.bindings)
                        if(GameAction(binding.primitiveBits).isValidAction(canonical)
                            && canonicalOocMctsChoiceKey(binding.semantic, &canonical)==choiceKey
                            && seenSources.insert(binding.primitiveBits).second)
                            expectedSources.push_back(binding.primitiveBits);
                }
            }
            const auto &serializedSources=row.at("sourcePrimitives");
            require(serializedSources.size()==expectedSources.size()
                && sourceLogits.size()==expectedSources.size(),
                "one native source logit is captured per distinct source primitive");
            for(std::size_t i=0;i<expectedSources.size();++i) {
                const auto bits=expectedSources[i];
                const auto &source=serializedSources.at(i);
                require(source.at("primitiveBits")==bits
                    && source.at("teacherSourceLogit").get<double>()==sourceLogits.at(bits),
                    "trace source primitive order and native logits match current V4 inputs");
                int type,c1,c2,c3,d1,d2,d3,entityType,entityId; float price;
                const GameAction action(bits);
                strategicCands(canonical,action,type,c1,c2,c3,d1,d2,d3);
                tokEntity(canonical,action,entityType,entityId,price);
                require(source.at("actionType")==type
                    && source.at("cats")==nlohmann::json({c1,c2,c3,d1,d2,d3})
                    && source.at("screen")==int(canonical.screenState)
                    && source.at("entityType")==entityType && source.at("entityId")==entityId
                    && source.at("goldGePrice").get<float>()==price,
                    "trace source features match strategicCands and tokEntity");
            }
            const auto expectedTokens=buildTokState(canonical,path);
            const auto &serializedTokens=row.at("tokenState");
            require(serializedTokens.at("glob").size()==TOK_NGLOB,
                "trace captures all 42 exact state globals");
            for(int i=0;i<TOK_NGLOB;++i)
                require(serializedTokens.at("glob").at(i).get<float>()==expectedTokens.glob[i],
                    "trace globals equal buildTokState");
            for(const auto &[key,count,values,width] : std::array<std::tuple<const char *,int,const int *,int>,3>{
                    std::tuple{"deck",expectedTokens.nDk,&expectedTokens.dk[0][0],3},
                    std::tuple{"relic",expectedTokens.nRl,&expectedTokens.rl[0][0],2},
                    std::tuple{"potion",expectedTokens.nPt,&expectedTokens.pt[0][0],2}}) {
                const std::string block=key;
                const std::string countKey=block=="deck"?"nDk":block=="relic"?"nRl":"nPt";
                const auto &serialized=serializedTokens.at(block);
                require(serialized.at(countKey)==count && serialized.at("tokens").size()==count,
                    "trace token arrays use their exact valid lengths");
                for(int i=0;i<count;++i) for(int j=0;j<width;++j)
                    require(serialized.at("tokens").at(i).at(j)==values[i*width+j],
                        "trace valid token values equal buildTokState");
            }
            std::remove(tracePath.c_str());
            if(map) directTraceChecked=true; else compoundTraceChecked=true;

            if(traceCompoundCase) {
                const auto uniformTracePath=newTraceFile();
                std::size_t inferenceCalls=0;
                auto dependencies=defaultOocMctsDependencies();
                dependencies.policyLogits=[&](const GameContext &,const PathHistory &,
                                               const std::vector<GameAction> &actions) {
                    ++inferenceCalls; return std::vector<double>(actions.size(),0.0);
                };
                OocAdapterOptions uniformOptions;
                uniformOptions.uniformPrior=true;
                uniformOptions.priorTracePath=uniformTracePath;
                OocGameContextModel uniformProvider(canonical,path,{},uniformOptions,dependencies);
                const auto uniformActions=uniformProvider.legalActions(0);
                std::ifstream uniformInput(uniformTracePath);
                require(static_cast<bool>(std::getline(uniformInput,traceLine)),"uniform prior trace row exists");
                const auto uniformRow=nlohmann::json::parse(traceLine);
                require(!inferenceCalls && uniformRow.at("sourcePriorCovered")==true
                    && uniformRow.at("uniformPrior")==true
                    && !uniformRow.contains("tokenState") && !uniformRow.contains("sourcePrimitives")
                    && uniformActions.size()==actual.size(),
                    "explicit uniform trace stays compact and does not force policy inference");
                std::remove(uniformTracePath.c_str());
            }
            if(traceMapCase) {
                const auto singletonTracePath=newTraceFile();
                std::size_t inferenceCalls=0;
                auto dependencies=defaultOocMctsDependencies();
                dependencies.policyLogits=[&](const GameContext &,const PathHistory &,
                                               const std::vector<GameAction> &actions) {
                    ++inferenceCalls; return std::vector<double>(actions.size(),0.0);
                };
                OocAdapterOptions singletonOptions;
                singletonOptions.priorTracePath=singletonTracePath;
                singletonOptions.priorTraceRunSeed=44;
                singletonOptions.priorTraceDecisionIndex=5;
                singletonOptions.priorTraceSearchSeed=1234567;
                singletonOptions.rootPrimitiveBits=std::set<std::uint32_t>{primitive.front().bits};
                OocGameContextModel singletonProvider(canonical,path,{},singletonOptions,dependencies);
                const auto singletonAction=singletonProvider.soleLegalAction(0);
                sts::search::OocMctsConfig singletonConfig;
                singletonConfig.maxDepth=1;
                const auto singletonBypass=searchWithSoleRootShortcut(singletonProvider,
                    singletonConfig,singletonAction,1);
                std::ifstream singletonInput(singletonTracePath);
                require(static_cast<bool>(std::getline(singletonInput,traceLine)),
                    "singleton shortcut writes its prior trace row");
                std::string singletonExtraLine;
                const auto singletonRow=nlohmann::json::parse(traceLine);
                require(singletonAction && singletonBypass.selectedAction==singletonAction
                    && singletonBypass.metrics.trivialRootBypasses==1
                    && inferenceCalls==0 && singletonRow.at("singleton")==true
                    && singletonRow.at("candidateCount")==1
                    && singletonRow.at("runSeed")==44 && singletonRow.at("decisionIndex")==5
                    && singletonRow.at("searchSeed")==1234567
                    && singletonRow.at("candidates").at(0).at("candidateId")==*singletonAction
                    && singletonRow.at("candidates").at(0).at("searchPriorWeight")==1.0
                    && !singletonRow.contains("tokenState") && !singletonRow.contains("sourcePrimitives"),
                    "production singleton root shortcut emits exactly one compact unit-prior trace row");
                require(!std::getline(singletonInput,singletonExtraLine),
                    "singleton shortcut writes only one prior trace row");
                singletonInput.close();
                const auto singletonActions=singletonProvider.legalActions(0);
                require(singletonActions.size()==1 && singletonActions.front().id==*singletonAction
                    && singletonActions.front().prior==1.0,
                    "legalActions reuses the singleton shortcut prior");
                std::ifstream singletonPostInput(singletonTracePath);
                std::string singletonPostLine;
                singletonExtraLine.clear();
                require(static_cast<bool>(std::getline(singletonPostInput,singletonPostLine))
                    && nlohmann::json::parse(singletonPostLine)==singletonRow
                    && !std::getline(singletonPostInput,singletonExtraLine),
                    "singleton legalActions lookup does not duplicate its shortcut trace");
                std::remove(singletonTracePath.c_str());
            }
        }
        OocAdapterOptions uniform; uniform.uniformPrior=true;
        OocGameContextModel uniformProvider(canonical,path,{},uniform);
        for(auto action:uniformProvider.legalActions(0)) require(action.prior==1,"explicit uniform semantic siblings");
        require(test::oocStateFingerprint(canonical)==before
            && test::oocStateFingerprint(provider.state(0))==before,"semantic testing preserves immutable root");
        std::cout<<"semantic_adapter_coverage screen="<<int(canonical.screenState)
            <<" event="<<int(canonical.curEvent)<<" selector="<<int(canonical.info.selectScreenType)
            <<" count="<<actual.size()<<" v4_qualified="<<qualified<<'\n';
    };
    {
        auto cardsOnly = detachedCopy(gc);
        CardReward cards;
        for (auto id : {CardId::SEVER_SOUL, CardId::ANGER, CardId::FLEX}) cards.push_back(Card(id));
        cardsOnly.openCombatRewardScreen(Rewards(cards));
        checkCandidates(cardsOnly);
        cardsOnly.relics.add({RelicId::SINGING_BOWL, 0});
        checkCandidates(cardsOnly);
    }
    auto fixture=detachedCopy(gc);
    fixture.screenState=ScreenState::REST_ROOM;
    fixture.relics.add({RelicId::PEACE_PIPE,0});
    fixture.relics.add({RelicId::GIRYA,0});
    fixture.relics.add({RelicId::SHOVEL,0});
    checkCandidates(fixture);
    fixture=detachedCopy(gc); fixture.screenState=ScreenState::REST_ROOM;
    fixture.relics.add({RelicId::COFFEE_DRIPPER,0});
    fixture.relics.add({RelicId::FUSION_HAMMER,0}); fixture.obtainKey(Key::RUBY_KEY);
    checkCandidates(fixture);
    for(auto selector : {CardSelectScreenType::UPGRADE,CardSelectScreenType::REMOVE,
        CardSelectScreenType::TRANSFORM,CardSelectScreenType::TRANSFORM_UPGRADE,
        CardSelectScreenType::DUPLICATE,CardSelectScreenType::BONFIRE_SPIRITS}) {
        fixture=detachedCopy(gc); fixture.openCardSelectScreen(selector,1); checkCandidates(fixture);
        if (selector==CardSelectScreenType::UPGRADE || selector==CardSelectScreenType::REMOVE
                || selector==CardSelectScreenType::TRANSFORM
                || selector==CardSelectScreenType::TRANSFORM_UPGRADE) {
            OocGameContextModel provider(fixture,path);
            unsigned strikes=0;
            for(auto action:provider.legalActions(0)) {
                const auto &target=std::get<OocSelectorTarget>(provider.candidate(0,action.id).semantic->target);
                const auto *card=std::get_if<OocCardTarget>(&target.card);
                if(card && card->id==CardId::STRIKE_RED && !card->upgraded) {
                    ++strikes;
                    require(card->occurrence==0,"single-pick chooses first Strike occurrence");
                }
            }
            require(strikes==1 && provider.legalActions(0).size()<fixture.info.toSelectCards.size(),
                "single-pick remove/upgrade/transform collapses equivalent Strikes");
        }
    }
    {
        auto duplicates=detachedCopy(gc);
        duplicates.deck=Deck{};
        for(int i=0;i<3;++i) duplicates.deck.obtainRaw(Card(CardId::STRIKE_RED));
        for(int i=0;i<2;++i) duplicates.deck.obtainRaw(Card(CardId::DEFEND_RED));
        duplicates.deck.obtainRaw(Card(CardId::BASH));
        duplicates.openCardSelectScreen(CardSelectScreenType::UPGRADE,1);
        checkCandidates(duplicates);
        auto deps=defaultOocMctsDependencies();
        std::size_t scored=0;
        deps.policyLogits=[&](const GameContext &, const PathHistory &,
                               const std::vector<GameAction> &actions) {
            scored=actions.size();
            std::vector<double> logits;
            for(auto action:actions) {
                const auto &card=duplicates.info.toSelectCards[action.getIdx1()].card;
                const auto idx=action.getIdx1();
                logits.push_back(card.id==CardId::STRIKE_RED ? double(idx)
                    : card.id==CardId::DEFEND_RED ? double(2*idx-3) : 6.0);
            }
            return logits;
        };
        OocGameContextModel grouped(duplicates,path,{}, {},deps);
        const auto actions=grouped.legalActions(0);
        require(actions.size()==3 && scored==6,"six physical upgrades project to three scored classes");
        const auto expected=oocPolicyWeights({1.0,4.0,6.0});
        for(const auto action:actions) {
            const auto &target=std::get<OocSelectorTarget>(grouped.candidate(0,action.id).semantic->target);
            const auto &card=std::get<OocCardTarget>(target.card);
            const auto index=card.id==CardId::STRIKE_RED ? 0 : card.id==CardId::DEFEND_RED ? 1 : 2;
            require(std::abs(action.prior-expected[index])<1e-12,
                "duplicate multiplicity does not alter nonuniform upgrade priors");
        }
        OocAdapterOptions restricted;
        restricted.rootPrimitiveBits=std::set<std::uint32_t>{v4CandidateActions(duplicates)[1].bits};
        OocGameContextModel secondCopy(duplicates,path,{},restricted,deps);
        const auto restrictedActions=secondCopy.legalActions(0);
        require(restrictedActions.size()==1 && scored==6 && restrictedActions.front().prior==1.0
            && secondCopy.candidate(0,restrictedActions.front().id).primitive.bits
                ==*restricted.rootPrimitiveBits->begin(),
            "singleton root keeps its action identity and exact prior without another V4 score");
        // STS_OOC_MCTS_PRIOR=heart1: heart1's logits replace V4's where it scores every
        // source primitive (same grouping); a nullopt node keeps V4 and counts a fallback.
        bool heart1Scores=true;
        deps.heart1PolicyLogits=[&](const GameContext &state, const std::vector<GameAction> &actions,
                std::map<std::string,std::uint64_t> *) -> std::optional<std::vector<double>> {
            if(!heart1Scores) return std::nullopt;
            auto logits=deps.policyLogits(state,PathHistory{},actions);
            for(auto &l:logits) l=-l;
            return logits;
        };
        OocAdapterOptions heart1Options; heart1Options.heart1Prior=true;
        const auto priorsOf=[&](const OocGameContextModel &m) {
            std::vector<double> out(3);
            for(const auto action:m.legalActions(0)) {
                const auto &target=std::get<OocSelectorTarget>(m.candidate(0,action.id).semantic->target);
                const auto &card=std::get<OocCardTarget>(target.card);
                out[card.id==CardId::STRIKE_RED ? 0 : card.id==CardId::DEFEND_RED ? 1 : 2]=action.prior;
            }
            return out;
        };
        OocGameContextModel heart1Model(duplicates,path,{},heart1Options,deps);
        const auto heart1Priors=priorsOf(heart1Model);
        const auto heart1Expected=oocPolicyWeights({-1.0,-4.0,-6.0});
        for(int i=0;i<3;++i)
            require(std::abs(heart1Priors[i]-heart1Expected[i])<1e-12,"heart1 prior uses heart1 logits");
        require(heart1Model.continuationMetrics().heart1PriorNodes==1
            && heart1Model.continuationMetrics().heart1PriorFallbacks==0,"heart1 prior node counted");
        heart1Scores=false;
        OocGameContextModel fallbackModel(duplicates,path,{},heart1Options,deps);
        const auto fallbackPriors=priorsOf(fallbackModel);
        for(int i=0;i<3;++i)
            require(std::abs(fallbackPriors[i]-expected[i])<1e-12,"heart1 prior falls back to V4");
        require(fallbackModel.continuationMetrics().heart1PriorNodes==0
            && fallbackModel.continuationMetrics().heart1PriorFallbacks==1,"heart1 prior fallback counted");
        auto noHeart1=deps; noHeart1.heart1PolicyLogits=nullptr;
        bool threw=false;
        try { OocGameContextModel bad(duplicates,path,{},heart1Options,noHeart1); } catch(const std::runtime_error &) { threw=true; }
        require(threw,"heart1 prior without STS_OOC_HEART1 is fatal");
        one_combat::heart1::priorMappingSelfTest();
        one_combat::heart1::fixedVecMemoSelfTest();
        one_combat::heart1::linearSelfTest();
        {
            // STS_OOC_MCTS_PRIOR=heart1full: a full-belt shop adds discard sources V4 lacks,
            // so plain heart1 stays uniform there; heart1full scores it with heart1.
            auto shop=detachedCopy(gc);
            shop.screenState=ScreenState::SHOP_ROOM; shop.gold=200;
            std::fill(std::begin(shop.info.shop.prices),std::end(shop.info.shop.prices),-1);
            shop.info.shop.potions[0]=Potion::FIRE_POTION; shop.info.shop.potionPrice(0)=50;
            shop.potionCount=0;
            for(int slot=0;slot<shop.potionCapacity;++slot) { shop.potions[slot]=Potion::BLOCK_POTION; ++shop.potionCount; }
            auto shopDeps=deps; bool shopScores=true;
            shopDeps.heart1PolicyLogits=[&](const GameContext &, const std::vector<GameAction> &actions,
                    std::map<std::string,std::uint64_t> *) -> std::optional<std::vector<double>> {
                if(!shopScores) return std::nullopt;
                std::vector<double> logits;
                for(std::size_t i=0;i<actions.size();++i) logits.push_back(-double(i));
                return logits;
            };
            const auto flat=[](const std::vector<sts::search::OocPlannerAction> &actions) {
                for(const auto &a:actions) if(a.prior!=actions.front().prior) return false;
                return true;
            };
            OocGameContextModel plain(shop,path,{},heart1Options,shopDeps);
            const auto plainActions=plain.legalActions(0);
            require(plainActions.size()>2 && flat(plainActions),"heart1 keeps the uniform full-belt shop prior");
            auto fullOptions=heart1Options; fullOptions.heart1Coverage=true;
            OocGameContextModel full(shop,path,{},fullOptions,shopDeps);
            require(!flat(full.legalActions(0)) && full.continuationMetrics().heart1PriorNodes==1,
                "heart1full scores the full-belt shop with heart1");
            shopScores=false;
            OocGameContextModel unscored(shop,path,{},fullOptions,shopDeps);
            require(flat(unscored.legalActions(0)) && unscored.continuationMetrics().heart1PriorFallbacks==1,
                "heart1full without a heart1 score stays uniform");
            shopScores=true;
            auto remove=detachedCopy(duplicates);
            remove.openCardSelectScreen(CardSelectScreenType::REMOVE,1);
            OocGameContextModel removeFull(remove,path,{},fullOptions,shopDeps);
            const auto removeActions=removeFull.legalActions(0);
            require(removeActions.size()>2 && flat(removeActions)
                && removeFull.continuationMetrics().heart1PriorNodes==0,
                "heart1full keeps a REMOVE select uniform (student C has no CARD_SELECT training)");
            {
                // STS_OOC_MCTS_TARGET_PRIOR: smith targets share the smith prior by heart1's
                // logits on the UPGRADE select the smith opens, not equally.
                auto campfire=detachedCopy(duplicates); campfire.screenState=ScreenState::REST_ROOM;
                auto targetDeps=deps;
                targetDeps.heart1PolicyLogits=[](const GameContext &state, const std::vector<GameAction> &actions,
                        std::map<std::string,std::uint64_t> *) -> std::optional<std::vector<double>> {
                    std::vector<double> logits;
                    for(auto a:actions) logits.push_back(state.screenState==ScreenState::CARD_SELECT
                        && state.info.toSelectCards[a.getIdx1()].card.id==CardId::BASH ? 3.0 : 0.0);
                    return logits;
                };
                const auto smithPriors=[&](const OocAdapterOptions &o, double &smithMass, double &other) {
                    OocGameContextModel m(campfire,path,{},o,targetDeps);
                    std::map<CardId,double> out; smithMass=0; other=0;
                    for(const auto action:m.legalActions(0)) {
                        const auto &c=m.candidate(0,action.id);
                        if(c.compoundSelector!=CardSelectScreenType::UPGRADE) { other+=action.prior; continue; }
                        out[std::get<OocCardTarget>(c.semantic->target).id]=action.prior; smithMass+=action.prior;
                    }
                    const auto &reasons=m.continuationMetrics().heart1PriorReasons;
                    const auto it=reasons.find("target:scored");
                    return std::make_pair(out,it==reasons.end() ? 0ull : it->second);
                };
                double equalMass=0,equalOther=0,targetMass=0,targetOther=0;
                const auto [equal,equalScored]=smithPriors(heart1Options,equalMass,equalOther);
                auto targetOptions=heart1Options; targetOptions.targetPrior=true;
                const auto [weighted,targetScored]=smithPriors(targetOptions,targetMass,targetOther);
                require(equal.size()==3 && weighted.size()==3 && equalScored==0 && targetScored==1
                    && std::abs(equal.at(CardId::BASH)-equal.at(CardId::STRIKE_RED))<1e-12,
                    "plain heart1 splits the smith prior equally; target prior scores the group once");
                // Physical selects: 3 Strikes, 2 Defends, Bash; each card class is one candidate.
                const double z=3*1.0+2*1.0+std::exp(3.0);
                require(std::abs(targetMass-equalMass)<1e-12 && std::abs(targetOther-equalOther)<1e-12
                    && std::abs(weighted.at(CardId::BASH)-equalMass*std::exp(3.0)/z/(std::exp(3.0)/z+2.0/z))<1e-9
                    && std::abs(weighted.at(CardId::STRIKE_RED)-weighted.at(CardId::DEFEND_RED))<1e-12,
                    "target prior keeps the smith mass and splits it by heart1's select probabilities");
                OocAdapterOptions targetOnly; targetOnly.targetPrior=true;
                bool targetRejected=false;
                try { OocGameContextModel bad(campfire,path,{},targetOnly,targetDeps); }
                catch(const std::invalid_argument &) { targetRejected=true; }
                require(targetRejected,"target prior without the heart1 prior is rejected");
            }
            OocAdapterOptions coverageOnly; coverageOnly.heart1Coverage=true;
            bool rejected=false;
            try { OocGameContextModel bad(shop,path,{},coverageOnly,shopDeps); } catch(const std::invalid_argument &) { rejected=true; }
            require(rejected,"heart1 coverage without the heart1 prior is rejected");
        }
    }
    {
        // Keys off: a sapphire key must not compete with its paired relic.
        auto chest=detachedCopy(gc); chest.screenState=ScreenState::REWARDS;
        chest.info.rewardsContainer.clear();
        chest.info.rewardsContainer.addRelic(RelicId::ANCHOR);
        chest.info.rewardsContainer.sapphireKey=true;
        CardReward cards; cards.push_back(Card(CardId::ANGER)); cards.push_back(Card(CardId::BASH));
        chest.info.rewardsContainer.addCardReward(cards); // V4 scores only screens with cards
        const auto effects=[&](const OocGameContextModel &m) {
            std::vector<OocSemanticEffect> out;
            for(auto a:m.legalActions(0)) out.push_back(m.candidate(0,a.id).semantic->effect);
            return out;
        };
        const auto has=[](const std::vector<OocSemanticEffect> &v,OocSemanticEffect e) {
            return std::find(v.begin(),v.end(),e)!=v.end();
        };
        OocGameContextModel withKeys(chest,path,{},{},defaultOocMctsDependencies());
        require(has(effects(withKeys),OocSemanticEffect::TAKE_KEY),"keys-on chest offers the sapphire key");
        OocAdapterOptions noKeys; noKeys.collectKeys=false;
        auto deps=defaultOocMctsDependencies();
        bool scoredKey=false;
        deps.policyLogits=[&](const GameContext &, const PathHistory &, const std::vector<GameAction> &actions) {
            std::vector<double> logits;
            for(auto a:actions) {
                scoredKey=scoredKey || a.getRewardsActionType()==GameAction::RewardsActionType::KEY;
                logits.push_back(double(logits.size()));
            }
            return logits;
        };
        OocGameContextModel withoutKeys(chest,path,{},noKeys,deps);
        const auto filtered=effects(withoutKeys);
        const auto priors=withoutKeys.legalActions(0);
        require(!has(filtered,OocSemanticEffect::TAKE_KEY) && has(filtered,OocSemanticEffect::TAKE_RELIC)
            && has(filtered,OocSemanticEffect::LEAVE_REWARDS) && !scoredKey
            && std::any_of(priors.begin(),priors.end(),[&](auto a){return a.prior!=priors.front().prior;}),
            "keys-off chest drops only the key and keeps the policy prior");
    }
    fixture=detachedCopy(gc); fixture.screenState=ScreenState::SHOP_ROOM;
    fixture.gold=500; fixture.info.shop.setup(fixture);
    std::fill(std::begin(fixture.info.shop.prices), std::end(fixture.info.shop.prices), -1);
    fixture.info.shop.relics[0]=RelicId::PRISMATIC_SHARD; fixture.info.shop.relicPrice(0)=50;
    fixture.info.shop.relics[1]=RelicId::ANCHOR; fixture.info.shop.relicPrice(1)=50;
    checkCandidates(fixture);
    {
        const auto all = GameAction::getAllActionsInState(fixture);
        const auto v4 = v4CandidateActions(fixture);
        const auto semantic = enumerateOocSemanticPrimitiveBindings(fixture);
        const auto isShardPrimitive = [&](const GameAction primitive) {
            return primitive.getRewardsActionType() == GameAction::RewardsActionType::RELIC
                && primitive.getIdx1() >= 0 && primitive.getIdx1() < 3
                && fixture.info.shop.relics[primitive.getIdx1()] == RelicId::PRISMATIC_SHARD;
        };
        const auto hasShardPrimitive = [&](const std::vector<GameAction> &actions) {
            return std::any_of(actions.begin(), actions.end(), isShardPrimitive);
        };
        const auto hasRelicBinding = [&](RelicId relic) {
            return std::any_of(semantic.bindings.begin(), semantic.bindings.end(), [&](const auto &binding) {
                if (binding.semantic.effect != OocSemanticEffect::BUY_RELIC) return false;
                const auto &target = std::get<OocShopTarget>(binding.semantic.target);
                return std::get<RelicId>(target.entity) == relic;
            });
        };
        require(hasShardPrimitive(all), "shop fixture did not retain displayed Prismatic Shard");
        require(!hasShardPrimitive(v4), "V4 shop candidates retained Prismatic Shard");
        require(semantic.supported && semantic.complete, "semantic shop enumeration unsupported");
        require(!hasRelicBinding(RelicId::PRISMATIC_SHARD),
            "semantic shop bindings retained Prismatic Shard");
        require(hasRelicBinding(RelicId::ANCHOR), "semantic shop bindings lost ordinary relic");
        require(std::any_of(semantic.bindings.begin(), semantic.bindings.end(), [](const auto &binding) {
                    return binding.semantic.effect == OocSemanticEffect::LEAVE_SHOP;
                }), "semantic shop bindings lost Leave");

        OocGameContextModel shop(fixture,path);
        const auto legal = shop.legalActions(0);
        require(!shop.isLeafBoundary(0) && !legal.empty(),
            "Prismatic Shard made semantic shop root unsupported");
        bool mctsAnchor = false, mctsLeave = false;
        for (const auto action : legal) {
            const auto &candidate = shop.candidate(0, action.id);
            require(candidate.semantic.has_value(), "shop MCTS candidate lost semantic identity");
            if (candidate.semantic->effect == OocSemanticEffect::BUY_RELIC) {
                const auto &target = std::get<OocShopTarget>(candidate.semantic->target);
                const auto relic = std::get<RelicId>(target.entity);
                require(relic != RelicId::PRISMATIC_SHARD,
                    "semantic OOC MCTS retained Prismatic Shard");
                mctsAnchor |= relic == RelicId::ANCHOR;
            }
            mctsLeave |= candidate.semantic->effect == OocSemanticEffect::LEAVE_SHOP;
        }
        require(mctsAnchor && mctsLeave,
            "semantic OOC MCTS lost ordinary relic or Leave candidate");

        auto fallbackShop = detachedCopy(fixture);
        search::ScumSearchAgent2 fallbackAgent;
        runFullRunOocPolicyStep(fallbackShop, fallbackAgent, false, true);
        require(!fallbackShop.relics.has(RelicId::PRISMATIC_SHARD),
            "full-run OOC shop fallback bought Prismatic Shard");
    }
    {
        OocGameContextModel shop(fixture,path);
        std::set<unsigned> strikeOccurrences;
        unsigned removals=0;
        for(auto a:shop.legalActions(0)) {
            const auto &c=shop.candidate(0,a.id);
            if(c.semantic->effect!=OocSemanticEffect::REMOVE_CARD) continue;
            ++removals;
            const auto &target=std::get<OocTransactionTarget>(c.semantic->target).card;
            if(target.id==CardId::STRIKE_RED) strikeOccurrences.insert(target.occurrence);
        }
        auto selector=detachedCopy(fixture); GameAction(GameAction::RewardsActionType::CARD_REMOVE).execute(selector);
        require(removals<selector.info.toSelectCards.size() && strikeOccurrences==std::set<unsigned>{0},
            "shop removal searches one first Strike occurrence");
    }
    for(auto event : {Event::BIG_FISH,Event::THE_CLERIC,Event::LIVING_WALL,
        Event::TRANSMORGRIFIER,Event::UPGRADE_SHRINE,Event::DUPLICATOR,
        Event::OMINOUS_FORGE,Event::ANCIENT_WRITING,Event::OLD_BEGGAR,
        Event::DESIGNER_IN_SPIRE,Event::PURIFIER,Event::WING_STATUE}) {
        fixture=detachedCopy(gc); fixture.screenState=ScreenState::EVENT_SCREEN;
        fixture.curEvent=event; fixture.gold=500; fixture.info.hpAmount0=20;
        fixture.info.hpAmount1=5; fixture.info.upgradeOne=true;
        fixture.info.cleanUpIsRemoveCard=true; checkCandidates(fixture);
    }
    fixture=detachedCopy(gc); fixture.setupTreasureRoom(); checkCandidates(fixture);
    {
        OocGameContextModel chest(fixture,path);
        const auto open=sourceId(chest,0);
        const auto child=chest.sampleSuccessor(0,open,rng);
        require(chest.candidate(0,open).semantic->effect==OocSemanticEffect::OPEN_CHEST
            && chest.state(child).screenState==ScreenState::REWARDS,
            "chest opening stops at newly revealed rewards");
    }
    fixture=detachedCopy(gc); fixture.screenState=ScreenState::BOSS_RELIC_REWARDS;
    fixture.info.bossRelics[0]=RelicId::ASTROLABE;
    fixture.info.bossRelics[1]=RelicId::COFFEE_DRIPPER;
    fixture.info.bossRelics[2]=RelicId::FUSION_HAMMER; checkCandidates(fixture);
    checkCandidates(gc,false);
    {
        // Compare a fixed-work search using the original full policy head with
        // the shared-prefix path, including all root statistics, successor
        // fingerprints and the caller-owned search RNG state after each draw.
        auto legacyDependencies=defaultOocMctsDependencies();
        legacyDependencies.policyLogits=[](const GameContext &source,const PathHistory &history,
                                            const std::vector<GameAction> &actions) {
            const TokState tokens=buildTokState(source,history);
            const auto state=g_oocStrategicTokNet.prepareState(tokens.glob,tokens.nDk,tokens.dk,
                tokens.nRl,tokens.rl,tokens.nPt,tokens.pt);
            std::vector<double> logits; logits.reserve(actions.size());
            for(const auto action:actions) {
                int type,c1,c2,c3,d1,d2,d3,et,ei; float price;
                strategicCands(source,action,type,c1,c2,c3,d1,d2,d3);
                tokEntity(source,action,et,ei,price);
                const int cats[6]={c1,c2,c3,d1,d2,d3};
                const float entity[4]={float(et==0),float(et==1),float(et==2),float(et==3)};
                logits.push_back(g_oocStrategicTokNet.predictPolicyLogit(state,action.bits,cats,
                    type,int(source.screenState),entity,ei,price));
            }
            return logits;
        };
        struct PrimitiveMapRoot final : OocGenerativeModel {
            OocGameContextModel adapter;
            std::vector<OocPlannerAction> primitiveActions;
            std::vector<std::string> successorFingerprints;
            std::vector<std::uint64_t> rngAfterDraw;
            PrimitiveMapRoot(const GameContext &g,const PathHistory &p,const OocMctsDependencies &deps)
                :adapter(g,p,{}, {},deps) {
                const auto actions=v4CandidateActions(g);
                const auto weights=oocPolicyWeights(adapter.policyLogits(0));
                for(std::size_t i=0;i<actions.size();++i) primitiveActions.push_back({actions[i].bits,weights[i]});
            }
            std::optional<double> terminalValue(OocStateId id) const override { return adapter.terminalValue(id); }
            bool isLeafBoundary(OocStateId id) const override { return id != 0 || adapter.isLeafBoundary(id); }
            std::vector<OocPlannerAction> legalActions(OocStateId id) const override {
                require(id==0,"bounded MAP comparison never expands a child"); return primitiveActions;
            }
            OocStateId sampleSuccessor(OocStateId id,OocActionId a,std::mt19937_64 &r) override {
                const auto child=adapter.sampleSuccessor(id,a,r);
                auto copy=r; rngAfterDraw.push_back(copy());
                successorFingerprints.push_back(test::oocStateFingerprint(adapter.state(child)));
                return child;
            }
            double leafValue(OocStateId id) const override { return adapter.leafValue(id); }
            double evaluateLeaf(OocStateId id,std::mt19937_64 &r) override { return adapter.evaluateLeaf(id,r); }
            bool isDeterministicTransition(OocStateId id,OocActionId a) const override {
                return adapter.isDeterministicTransition(id,a);
            }
        } baseline(gc,path,legacyDependencies);
        struct CurrentPrefixRoot final : OocGenerativeModel {
            OocGameContextModel adapter;
            std::vector<std::string> successorFingerprints;
            std::vector<std::uint64_t> rngAfterDraw;
            CurrentPrefixRoot(const GameContext &g,const PathHistory &p):adapter(g,p) {}
            std::optional<double> terminalValue(OocStateId id) const override { return adapter.terminalValue(id); }
            bool isLeafBoundary(OocStateId id) const override { return id != 0 || adapter.isLeafBoundary(id); }
            std::vector<OocPlannerAction> legalActions(OocStateId id) const override { return adapter.legalActions(id); }
            OocStateId sampleSuccessor(OocStateId id,OocActionId a,std::mt19937_64 &r) override {
                const auto child=adapter.sampleSuccessor(id,a,r);
                auto copy=r; rngAfterDraw.push_back(copy());
                successorFingerprints.push_back(test::oocStateFingerprint(adapter.state(child)));
                return child;
            }
            double leafValue(OocStateId id) const override { return adapter.leafValue(id); }
            double evaluateLeaf(OocStateId id,std::mt19937_64 &r) override { return adapter.evaluateLeaf(id,r); }
            bool isDeterministicTransition(OocStateId id,OocActionId a) const override {
                return adapter.isDeterministicTransition(id,a);
            }
        } current(gc,path);
        OocMctsConfig config;
        const auto expected=OocMctsPlanner(config).search(baseline,0,32);
        const auto actual=OocMctsPlanner(config).search(current,0,32);
        require(actual.selectedAction==expected.selectedAction && actual.rootActions.size()==expected.rootActions.size()
            && actual.metrics.simulations==expected.metrics.simulations
            && actual.metrics.transitionSamples==expected.metrics.transitionSamples
            && actual.metrics.decisionNodes==expected.metrics.decisionNodes
            && actual.metrics.chanceNodes==expected.metrics.chanceNodes
            && actual.metrics.leafEvaluations==expected.metrics.leafEvaluations
            && actual.metrics.expandedNodes0Actions==expected.metrics.expandedNodes0Actions
            && actual.metrics.expandedNodes1Action==expected.metrics.expandedNodes1Action
            && actual.metrics.expandedNodes2Actions==expected.metrics.expandedNodes2Actions
            && actual.metrics.expandedNodes3PlusActions==expected.metrics.expandedNodes3PlusActions,
            "fixed-work MAP search action and expansion metrics remain exactly equivalent");
        for(std::size_t i=0;i<actual.rootActions.size();++i) {
            const auto &a=actual.rootActions[i], &b=expected.rootActions[i];
            require(a.id==b.id && a.prior==b.prior && a.visits==b.visits && a.q==b.q,
                "MAP planner statistics remain exactly equivalent");
        }
        require(current.successorFingerprints==baseline.successorFingerprints
            && current.rngAfterDraw==baseline.rngAfterDraw,
            "fixed-work successors and search RNG draw sequence remain exactly equivalent");
    }
    auto checkSequential=[&](GameContext source, std::uint32_t sourceBits,int picks) {
        checkCandidates(source);
        OocGameContextModel provider(source,path);
        const auto id=sourceId(provider,sourceBits);
        require(provider.candidate(0,id).compoundSelector==CardSelectScreenType::INVALID,
            "multi-select/random-reveal source remains a separate edge");
        auto child=provider.sampleSuccessor(0,id,rng);
        for(int pick=0;pick<picks;++pick) {
            const auto &state=provider.state(child);
            require(state.screenState==ScreenState::CARD_SELECT,"source/pick retains selector boundary");
            const auto actions=provider.legalActions(child);
            require(!actions.empty() && actions.size()<=state.info.toSelectCards.size(),
                "one current pick per equivalent card without subset cross-product");
            for(auto a:actions) {
                const auto &target=std::get<OocSelectorTarget>(provider.candidate(child,a.id).semantic->target);
                require(target.completedPicks==pick && target.requiredPicks==picks,"selector progress re-enumerated");
            }
            checkCandidates(detachedCopy(state));
            child=provider.sampleSuccessor(child,actions.front().id,rng);
        }
        require(provider.state(child).screenState!=ScreenState::CARD_SELECT,"last sequential pick completes");
    };
    checkSequential(fixture,0,3);
    {
        auto repeated=detachedCopy(gc);
        repeated.openCardSelectScreen(CardSelectScreenType::TRANSFORM_UPGRADE,3);
        OocGameContextModel provider(repeated,path);
        OocStateId current=0;
        for(unsigned pick=0;pick<3;++pick) {
            unsigned strikes=0;
            std::optional<OocActionId> selected;
            for(auto action:provider.legalActions(current)) {
                const auto &target=std::get<OocSelectorTarget>(provider.candidate(current,action.id).semantic->target);
                const auto *card=std::get_if<OocCardTarget>(&target.card);
                if(card && card->id==CardId::STRIKE_RED && !card->upgraded) {
                    ++strikes;
                    require(card->occurrence==pick,"multi-pick resolves first remaining Strike");
                    selected=action.id;
                }
            }
            require(strikes==1 && selected,"multi-pick searches one equivalent Strike");
            current=provider.sampleSuccessor(current,*selected,rng);
        }
        require(provider.state(current).screenState!=ScreenState::CARD_SELECT,
            "three equivalent picks complete the selector");
    }
    fixture=detachedCopy(gc); fixture.screenState=ScreenState::EVENT_SCREEN; fixture.curEvent=Event::AUGMENTER;
    checkSequential(fixture,1,2);
    fixture.curEvent=Event::THE_LIBRARY; checkSequential(fixture,0,1);
    fixture=detachedCopy(gc); fixture.screenState=ScreenState::REWARDS;
    Rewards visibleRewards; visibleRewards.addGold(25); visibleRewards.addRelic(RelicId::ANCHOR);
    visibleRewards.addPotion(Potion::FIRE_POTION);
    CardReward visibleCards; visibleCards.push_back(Card(CardId::INFLAME));
    visibleCards.push_back(Card(CardId::BASH)); visibleRewards.addCardReward(visibleCards);
    fixture.info.rewardsContainer=visibleRewards; checkCandidates(fixture);
    fixture.relics.add({RelicId::SINGING_BOWL,0}); checkCandidates(fixture);
    for (auto bottle : {RelicId::BOTTLED_FLAME, RelicId::BOTTLED_LIGHTNING,
                        RelicId::BOTTLED_TORNADO}) {
        fixture.info.rewardsContainer.relics[0]=bottle;
        checkCandidates(fixture);
        OocGameContextModel bottleChoices(fixture,path);
        bool canTake=false, canSkip=false;
        for (const auto &action : bottleChoices.legalActions(0)) {
            const auto &candidate=bottleChoices.candidate(0,action.id);
            if (!candidate.semantic) continue;
            canTake |= candidate.semantic->effect==OocSemanticEffect::TAKE_RELIC;
            canSkip |= candidate.semantic->effect==OocSemanticEffect::LEAVE_REWARDS;
        }
        require(canTake && canSkip && bottleChoices.state(0).info.rewardsContainer.relicCount==1,
            "Bottled relic remains optional after forced gold collection");
    }
    fixture.info.rewardsContainer.relics[0]=RelicId::BOTTLED_FLAME;
    GameAction(GameAction::RewardsActionType::RELIC).execute(fixture);
    require(fixture.info.selectScreenType==CardSelectScreenType::BOTTLE,"bottle fixture opens selector");
    checkCandidates(fixture);
    {
        auto fresh=detachedCopy(gc); fresh.openCardSelectScreen(CardSelectScreenType::REMOVE,1);
        OocGameContextModel provider(fresh,path);
        const auto chosen=provider.candidate(0,provider.legalActions(0).front().id);
        std::reverse(fresh.info.toSelectCards.begin(),fresh.info.toSelectCards.end());
        auto expected=detachedCopy(fresh);
        require(executeOocSemanticAction(expected,*chosen.semantic).ok,"fresh resolution oracle");
        std::string error;
        require(executeOocMctsRoot(fresh,chosen,error)
            && test::oocStateFingerprint(fresh)==test::oocStateFingerprint(expected),
            "fresh root resolves physical identity after selector order changes");
        const auto before=test::oocStateFingerprint(fresh);
        require(!executeOocMctsRoot(fresh,chosen,error)
            && test::oocStateFingerprint(fresh)==before,"stale root identity executes nothing");
        fresh=detachedCopy(gc); fresh.openCardSelectScreen(CardSelectScreenType::REMOVE,1);
        const auto observerBefore=test::oocStateFingerprint(fresh);
        auto savedObserver=std::move(g_onGameActionExecute); int callbacks=0;
        g_onGameActionExecute=[&](std::uint32_t,const GameContext *) { ++callbacks; };
        const bool executed=executeOocMctsRoot(fresh,chosen,error);
        g_onGameActionExecute=std::move(savedObserver);
        require(!executed && callbacks==0 && test::oocStateFingerprint(fresh)==observerBefore,
            "active observer rejects semantic live execution before mutation");
        fresh.info.toSelectCards.push_back(fresh.info.toSelectCards.front());
        const auto ambiguousBefore=test::oocStateFingerprint(fresh);
        require(!executeOocMctsRoot(fresh,chosen,error)
            && test::oocStateFingerprint(fresh)==ambiguousBefore,
            "ambiguous semantic enumeration rejects live root without mutation");
    }
    fixture=detachedCopy(gc); fixture.screenState=ScreenState::CARD_SELECT;
    fixture.info.selectScreenType=CardSelectScreenType::INVALID;
    OocGameContextModel unsupportedSelector(fixture,path);
    require(unsupportedSelector.isLeafBoundary(0),"invalid selector remains boundary");
    fixture=detachedCopy(gc); fixture.curMapNodeY=14;
    OocGameContextModel lastRow(fixture,path); require(lastRow.isLeafBoundary(0),"map row 14 boundary");
    fixture=detachedCopy(gc); fixture.map=nullptr;
    OocGameContextModel noMap(fixture,path); require(noMap.isLeafBoundary(0),"missing map boundary");
    fixture=detachedCopy(gc); fixture.screenState=ScreenState::EVENT_SCREEN; fixture.curEvent=Event::MATCH_AND_KEEP;
    OocGameContextModel match(fixture,path); require(match.isLeafBoundary(0),"match and keep boundary");
    {
        // Match and Keep valuation: a lone-card offer on a detached copy; the
        // caller's step decides, and the source state is never touched.
        const auto sourceBefore=test::oocStateFingerprint(gc);
        const auto take=[](GameContext &offer){ GameAction(GameAction::RewardsActionType::CARD,0,0).execute(offer); };
        const auto skip=[](GameContext &offer){ offer.regainControl(); };
        require(oocHypotheticalCardTaken(gc,path,sts::Card(CardId::ANGER),take),"hypothetical offer take");
        require(!oocHypotheticalCardTaken(gc,path,sts::Card(CardId::ANGER),skip),"hypothetical offer skip");
        require(test::oocStateFingerprint(gc)==sourceBefore,"hypothetical offer leaves source untouched");
    }
    // Live outcome sampling must not optimize against copied future streams or
    // freeze random successors in the deterministic-edge cache.
    {
        OocAdapterOptions sampled; sampled.sampleNoncombat=true;
        const auto visible = [](const GameContext &g) {
            std::string result=std::to_string(int(g.screenState))+":"+std::to_string(g.curHp)+":"+std::to_string(g.gold);
            for(const auto &c:g.deck.cards) result += ":"+std::to_string(int(c.id))+"/"+std::to_string(c.isUpgraded());
            for(const auto &r:g.relics.relics) result += ":r"+std::to_string(int(r.id));
            if(g.screenState==ScreenState::BATTLE) result += ":fight"+std::to_string(int(g.info.encounter));
            const auto actions=enumerateOocSemanticActions(g);
            for(const auto &a:actions.actions) result += ":"+canonicalOocSemanticActionKey(a);
            return result;
        };
        const auto varied = [&](GameContext source,OocSemanticEffect effect,OocSemanticSource origin) {
            OocGameContextModel adapter(source,path,{},sampled);
            std::optional<OocActionId> selected;
            for(auto a:adapter.legalActions(0)) {
                const auto &c=adapter.candidate(0,a.id);
                if(c.semantic && c.semantic->effect==effect && c.semantic->source==origin) { selected=a.id; break; }
            }
            require(selected.has_value(),"stochastic fixture has requested semantic edge");
            const auto before=test::oocStateFingerprint(source);
            std::set<std::string> outcomes;
            std::mt19937_64 draws(91234);
            for(int n=0;n<32;++n) {
                auto child=adapter.sampleSuccessor(0,*selected,draws);
                outcomes.insert(visible(adapter.state(child)));
                require(!adapter.isDeterministicTransition(0,*selected),"random outcome never cached as deterministic");
            }
            require(outcomes.size()>1,"unknown noncombat effect produces multiple sampled outcomes");
            require(test::oocStateFingerprint(source)==before && test::oocStateFingerprint(adapter.state(0))==before,
                "sampled outcomes preserve live and immutable parent state");
            std::cout<<"sampled_ooc effect="<<int(effect)<<" source="<<int(origin)<<" outcomes="<<outcomes.size()<<'\n';
        };
        for(auto event:{Event::LIVING_WALL,Event::TRANSMORGRIFIER}) {
            auto source=detachedCopy(gc); source.screenState=ScreenState::EVENT_SCREEN; source.curEvent=event;
            varied(source,OocSemanticEffect::TRANSFORM_CARD,OocSemanticSource::EVENT);
        }
        for(auto stream:{CARD_RNG,MISC_RNG,NEOW_RNG}) {
            auto source=detachedCopy(gc); source.openCardSelectScreen(CardSelectScreenType::TRANSFORM,1);
            source.info.transformRng=stream;
            varied(source,OocSemanticEffect::TRANSFORM_CARD,OocSemanticSource::SELECTOR);
        }
        auto source=detachedCopy(gc); source.openCardSelectScreen(CardSelectScreenType::TRANSFORM_UPGRADE,1);
        varied(source,OocSemanticEffect::TRANSFORM_UPGRADE_CARD,OocSemanticSource::SELECTOR);
        source=detachedCopy(gc); source.screenState=ScreenState::EVENT_SCREEN; source.curEvent=Event::THE_LIBRARY;
        varied(source,OocSemanticEffect::EVENT_CHOICE,OocSemanticSource::EVENT);
        source=detachedCopy(gc); source.setupTreasureRoom();
        varied(source,OocSemanticEffect::OPEN_CHEST,OocSemanticSource::TREASURE);
        source=detachedCopy(gc); source.screenState=ScreenState::EVENT_SCREEN; source.curEvent=Event::DEAD_ADVENTURER;
        source.setupEvent(); varied(source,OocSemanticEffect::EVENT_CHOICE,OocSemanticSource::EVENT);
        source=detachedCopy(gc); source.screenState=ScreenState::BOSS_RELIC_REWARDS;
        source.info.bossRelics[0]=RelicId::PANDORAS_BOX;
        source.info.bossRelics[1]=RelicId::COFFEE_DRIPPER; source.info.bossRelics[2]=RelicId::FUSION_HAMMER;
        // Select Pandora explicitly; canonical relic ordering need not put it first.
        OocGameContextModel pandora(source,path,{},sampled); std::set<std::string> pandoraOutcomes;
        std::set<std::uint64_t> pandoraKeys;
        std::mt19937_64 pandoraDraws(819);
        for(auto action:pandora.legalActions(0)) {
            const auto &c=pandora.candidate(0,action.id);
            if(c.semantic->effect!=OocSemanticEffect::TAKE_BOSS_RELIC
                || std::get<OocRelicTarget>(c.semantic->target).relic!=RelicId::PANDORAS_BOX) continue;
            for(int n=0;n<16;++n) {
                const auto child=pandora.sampleSuccessor(0,action.id,pandoraDraws);
                pandoraOutcomes.insert(visible(pandora.state(child)));
                pandoraKeys.insert(*pandora.outcomeEquivalenceKey(child));
            }
        }
        require(pandoraOutcomes.size()>1,"Pandora random transformations resampled");
        require(pandoraKeys.size()==pandoraOutcomes.size(),"distinct visible outcomes never share an equivalence key");
        source=detachedCopy(gc); source.screenState=ScreenState::REST_ROOM; source.relics.add({RelicId::SHOVEL,0});
        varied(source,OocSemanticEffect::DIG,OocSemanticSource::CAMPFIRE);
        source=detachedCopy(gc); source.screenState=ScreenState::SHOP_ROOM; source.gold=999;
        source.relics.add({RelicId::THE_COURIER,0}); source.info.shop.setup(source);
        varied(source,OocSemanticEffect::BUY_CARD,OocSemanticSource::SHOP);
        // A deterministic upgrade remains the same public effect, even though
        // its unobserved future receives a fresh particle on every draw.
        source=detachedCopy(gc); source.openCardSelectScreen(CardSelectScreenType::UPGRADE,1);
        OocGameContextModel upgrades(source,path,{},sampled);
        const auto upgrade=upgrades.legalActions(0).front().id;
        std::mt19937_64 draws(712);
        const auto first=upgrades.sampleSuccessor(0,upgrade,draws);
        const auto second=upgrades.sampleSuccessor(0,upgrade,draws);
        require(visible(upgrades.state(first))==visible(upgrades.state(second)),"deterministic public upgrade preserved");
        require(upgrades.outcomeEquivalenceKey(first) && upgrades.outcomeEquivalenceKey(first)==upgrades.outcomeEquivalenceKey(second),
            "re-sampled futures of one public upgrade are search-equivalent");
        OocGameContextModel exactUpgrades(source,path);
        require(!exactUpgrades.outcomeEquivalenceKey(0),"exact-replay futures are never merged");
        // Same planner draws, different true seed/stream states/hidden order:
        // both hypothetical futures must be exactly the same.
        source=detachedCopy(gc); source.setupTreasureRoom();
        auto altered=detachedCopy(source);
        altered.seed ^= 0xCAFEBABE;
        for(auto stream:{&altered.aiRng,&altered.cardRandomRng,&altered.cardRng,&altered.eventRng,
                &altered.mathUtilRng,&altered.merchantRng,&altered.miscRng,&altered.monsterHpRng,
                &altered.monsterRng,&altered.neowRng,&altered.potionRng,&altered.relicRng,
                &altered.shuffleRng,&altered.treasureRng}) { stream->seed0 ^= 123; stream->seed1 ^= 456; }
        for(auto pool:{&altered.commonRelicPool,&altered.uncommonRelicPool,&altered.rareRelicPool,
                &altered.shopRelicPool,&altered.bossRelicPool}) std::reverse(pool->begin(),pool->end());
        std::reverse(altered.monsterList.begin(),altered.monsterList.end());
        std::reverse(altered.eliteMonsterList.begin(),altered.eliteMonsterList.end());
        std::reverse(altered.colorlessCardPool.begin(),altered.colorlessCardPool.end());
        altered.info.haveGold=!altered.info.haveGold; altered.info.tier=RelicTier::RARE;
        require(outcomeEquivalenceKeyOf(source,path)==outcomeEquivalenceKeyOf(altered,path),
            "equivalence key omits everything the future sampler re-draws");
        {
            auto richer=detachedCopy(source); ++richer.gold;
            auto counters=detachedCopy(source); counters.potionChance+=10;
            require(outcomeEquivalenceKeyOf(source,path)!=outcomeEquivalenceKeyOf(richer,path)
                && outcomeEquivalenceKeyOf(source,path)!=outcomeEquivalenceKeyOf(counters,path),
                "equivalence key keeps visible state and copied hidden counters");
        }
        std::mt19937_64 left(19),right(19);
        sampleNoncombatFuture(source,left); sampleNoncombatFuture(altered,right);
        require(test::oocStateFingerprint(source)==test::oocStateFingerprint(altered),
            "hypothetical future independent of copied hidden seeds and queue ordering");
        require(left==right,"sampling consumes reproducible planner draws");
        // The shared simulator sampler must preserve native counters. Only
        // the live advisor injects a public-belief prior at a root particle.
        source.monsterChance=.7f; source.shopChance=.12f;
        source.treasureChance=.08f; source.potionChance=20;
        source.cardRarityFactor=-11;
        sampleNoncombatFuture(source,left);
        require(source.monsterChance==.7f && source.shopChance==.12f
                && source.treasureChance==.08f && source.potionChance==20
                && source.cardRarityFactor==-11,
            "simulator hypothetical sampling changed native counters");
        // Revealed offers/selector progress, current map and visible boss survive.
        source=detachedCopy(gc); source.openCardSelectScreen(CardSelectScreenType::TRANSFORM_UPGRADE,3);
        GameAction(0).execute(source);
        auto before=visible(source); auto map=source.map; auto boss=source.boss;
        const auto progress=source.info.haveSelectedCards.size();
        sampleNoncombatFuture(source,left);
        require(visible(source)==before && source.map==map && source.boss==boss
            && source.info.haveSelectedCards.size()==progress,"public state and sequential selector progress preserved");
        {
            // A20 Act 3: after a sampled first-boss win the leaf is the second boss
            // fight, so the revealed second boss must survive resampling.
            auto fight=detachedCopy(gc); fight.act=3; fight.ascension=20;
            fight.monsterList.clear(); fight.monsterListOffset=0;
            fight.eliteMonsterList.clear(); fight.eliteMonsterListOffset=0;
            fight.boss=MonsterEncounter::AWAKENED_ONE; fight.secondBoss=MonsterEncounter::TIME_EATER;
            fight.curRoom=Room::BOSS; fight.screenState=ScreenState::BATTLE;
            fight.info.encounter=MonsterEncounter::TIME_EATER;
            auto hidden=detachedCopy(fight); hidden.screenState=ScreenState::MAP_SCREEN;
            std::set<int> hiddenDraws;
            for(int n=0;n<16;++n) {
                auto f=detachedCopy(fight); sampleNoncombatFuture(f,left);
                require(f.secondBoss==MonsterEncounter::TIME_EATER,"revealed A20 second boss resampled");
                auto h=detachedCopy(hidden); sampleNoncombatFuture(h,left);
                hiddenDraws.insert(int(h.secondBoss));
            }
            require(hiddenDraws.size()==2 && !hiddenDraws.count(int(MonsterEncounter::AWAKENED_ONE)),
                "hidden A20 second boss is drawn from the two other bosses");
        }
        source=detachedCopy(gc); source.screenState=ScreenState::MAP_SCREEN;
        OocGameContextModel mapModel(source,path,{},sampled);
        std::set<int> encounters;
        const auto mapAction=mapModel.legalActions(0).front().id;
        for(int n=0;n<32;++n) {
            const auto child=mapModel.sampleSuccessor(0,mapAction,left);
            encounters.insert(int(mapModel.state(child).info.encounter));
        }
        require(encounters.size()>1,"MAP samples hidden encounter queue rather than copied future");
        struct CaptureSampler final : CombatTransitionSampler {
            mutable std::set<std::uint64_t> seeds;
            CombatRuntimeSupport support(const GameContext &g,const CombatPredictorInputV1 &) const override {
                seeds.insert(g.seed); return {true,"sampled fixture"};
            }
            CombatRuntimeSample sample(const GameContext &,const CombatPredictorInputV1 &,std::mt19937_64 &) const override {
                return {CombatRuntimeSample::Outcome::DEATH,{}};
            }
        };
        auto capture=std::make_shared<CaptureSampler>(); sampled.checkpointLeaves=true;
        OocGameContextModel prepared(source,path,capture,sampled);
        for(int n=0;n<8;++n) prepared.sampleSuccessor(0,mapAction,left);
        require(prepared.continuationMetrics().preparedCombats==8 && capture->seeds.size()==8,
            "each sampled combat successor prepares its own predictor context");
        auto alternate=detachedCopy(source);
        std::reverse(alternate.monsterList.begin(),alternate.monsterList.end()); alternate.seed^=812;
        OocGameContextModel leafA(source,path,{},sampled),leafB(alternate,path,{},sampled);
        std::mt19937_64 aRng(198),bRng(198);
        require(leafA.evaluateLeaf(0,aRng)==leafB.evaluateLeaf(0,bRng),
            "native leaf uses sampled future features rather than actual hidden queue");
    }
    OocAdapterOptions uniformOptions{true}; uniformOptions.uniformPrior = true;
    OocGameContextModel uniformPrior(gc,path,{},uniformOptions);
    const auto uniformActions = uniformPrior.legalActions(0);
    require(!uniformActions.empty(), "uniform prior retains legal actions");
    for (const auto &action : uniformActions) require(action.prior == 1, "uniform prior equal positive weights");
    OocAdapterOptions constantOptions{true}; constantOptions.constantLeaf = true;
    OocGameContextModel constantCheckpoint(gc,path,{},constantOptions);
    std::mt19937_64 constantRng(777);
    require(constantCheckpoint.evaluateLeaf(0,constantRng) == .5, "constant value only at resolved checkpoint");
    for (auto outcome : {GameOutcome::PLAYER_LOSS,GameOutcome::PLAYER_VICTORY}) {
        auto terminal = detachedCopy(gc); terminal.outcome = outcome; terminal.act = 4;
        OocGameContextModel exactTerminal(terminal,path,{},constantOptions);
        require(exactTerminal.evaluateLeaf(0,constantRng) == (outcome == GameOutcome::PLAYER_VICTORY ? 1 : 0),
                "constant ablation preserves terminal values");
    }
    struct BossExpectationSampler final : CombatTransitionSampler {
        mutable int expectationCalls=0;
        mutable std::vector<MonsterEncounter> encounters;
        CombatRuntimeSupport support(const GameContext &,const CombatPredictorInputV1 &) const override {
            return {true,"supported"};
        }
        CombatTransitionExpectation expectation(const GameContext &probe,
            const CombatPredictorInputV1 &) const override {
            ++expectationCalls;
            encounters.push_back(probe.info.encounter);
            return {true,0.2f,0.5f};
        }
        CombatRuntimeSample sample(const GameContext &,const CombatPredictorInputV1 &,
            std::mt19937_64 &) const override { return {}; }
    };
    auto bossSampler=std::make_shared<BossExpectationSampler>();
    OocAdapterOptions bossCheckpointOptions{true}; bossCheckpointOptions.bossLeaf=true;
    OocGameContextModel bossCheckpoint(gc,path,bossSampler,bossCheckpointOptions);
    const double nativeCheckpointValue=vStateWinNative(gc);
    const double bossCheckpointValue=bossCheckpoint.evaluateLeaf(0,constantRng);
    require(bossSampler->expectationCalls==10 && bossSampler->encounters.size()==10,
        "checkpoint boss leaf calls every all-act boss expectation");
    require(std::set<MonsterEncounter>(bossSampler->encounters.begin(),bossSampler->encounters.end()).size()==10,
        "checkpoint boss leaf probes ten distinct bosses");
    require(std::abs(bossCheckpointValue-0.7)<1e-7
        && std::abs(bossCheckpointValue-nativeCheckpointValue)>1e-6,
        "checkpoint boss leaf returns combat expectation instead of native v_win");
    {
        // Direct probe leaf: a pending non-combat screen is valued by v_win in
        // place, with no policy-chain projection step.
        auto pending=detachedCopy(gc); pending.screenState=ScreenState::REST_ROOM;
        OocAdapterOptions directOptions{true}; directOptions.directLeaf=true;
        OocGameContextModel direct(pending,path,bossSampler,directOptions);
        OocGameContextModel playout(pending,path,bossSampler,OocAdapterOptions{true});
        std::mt19937_64 directRng(20261006);
        const double expected=vStateWinNative(pending);
        require(direct.evaluateLeaf(0,directRng)==expected
            && direct.continuationMetrics().projectionSteps==0
            && direct.continuationMetrics().pendingLeaves==1,
            "direct leaf values a pending screen without projection");
        std::mt19937_64 playoutRng(20261006);
        (void)playout.evaluateLeaf(0,playoutRng);
        require(playout.continuationMetrics().projectionSteps>0,"native leaf still projects a pending screen");
        require(playout.continuationMetrics().priorLeafSteps==0,"chain leaf takes no V4 rollout step");
        // STS_OOC_MCTS_LEAF_POLICY=prior: V4's policy head decides the pending campfire in the rollout.
        OocAdapterOptions priorOptions{true}; priorOptions.priorLeafPolicy=true; priorOptions.treeRules=true;
        OocGameContextModel priorPlayout(pending,path,bossSampler,priorOptions);
        std::mt19937_64 priorRng(20261006);
        (void)priorPlayout.evaluateLeaf(0,priorRng);
        require(priorPlayout.continuationMetrics().priorLeafSteps>=1,"prior leaf policy decides the campfire");
        OocAdapterOptions heartOptions = priorOptions;
        heartOptions.priorLeafPolicy = false; heartOptions.heart1LeafPolicy = true;
        auto deps = defaultOocMctsDependencies();
        unsigned calls = 0;
        deps.heart1PolicyLogits = [&](const GameContext &, const std::vector<GameAction> &actions,
                                     std::map<std::string,std::uint64_t> *) {
            ++calls;
            std::vector<double> logits(actions.size(), -1.0);
            logits.back() = 1.0;
            return std::optional<std::vector<double>>(logits);
        };
        deps.policyLogits = [](const GameContext &, const PathHistory &, const std::vector<GameAction> &)
                -> std::vector<double> { throw std::runtime_error("unexpected V4 rollout scoring"); };
        OocGameContextModel heartPlayout(pending,path,bossSampler,heartOptions,deps);
        std::mt19937_64 heartRng(20261006);
        (void)heartPlayout.evaluateLeaf(0,heartRng);
        require(calls && heartPlayout.continuationMetrics().heart1LeafSteps == calls
            && heartPlayout.continuationMetrics().heart1LeafFallbacks == 0
            && heartPlayout.continuationMetrics().priorLeafSteps == 0,
            "heart1 rollout uses its own logits and counters, never V4 policy head");
        {
            // STS_OOC_MCTS_LEAF_SELECTS=heart1: a pending REMOVE select in the rollout goes to heart1,
            // not the chain; without it heart1full leaves it to the chain.
            auto remove=detachedCopy(pending); remove.openCardSelectScreen(CardSelectScreenType::REMOVE,1);
            auto selectOptions=heartOptions; selectOptions.heart1Coverage=true; selectOptions.heart1Prior=true;
            const auto removeSteps=[&](const OocAdapterOptions &o) {
                calls=0;
                OocGameContextModel m(remove,path,bossSampler,o,deps);
                std::mt19937_64 rng(20261006); (void)m.evaluateLeaf(0,rng);
                const auto &reasons=m.continuationMetrics().heart1LeafReasons;
                return std::make_pair(calls,reasons.count("chain:screen"+std::to_string(int(ScreenState::CARD_SELECT))));
            };
            const auto [chainCalls,chainFallback]=removeSteps(selectOptions);
            selectOptions.heart1LeafSelects=true;
            const auto [selectCalls,selectFallback]=removeSteps(selectOptions);
            require(chainFallback==1 && selectFallback==0 && selectCalls>chainCalls,
                "heart1 leaf selects hand the rollout's REMOVE select to heart1");
            auto noFull=heartOptions; noFull.heart1LeafSelects=true;
            bool rejected=false;
            try { OocGameContextModel bad(remove,path,bossSampler,noFull,deps); }
            catch(const std::invalid_argument &) { rejected=true; }
            require(rejected,"heart1 leaf selects without heart1full is rejected");
        }
        deps.heart1PolicyLogits = [](const GameContext &, const std::vector<GameAction> &,
                                   std::map<std::string,std::uint64_t> *)
                -> std::optional<std::vector<double>> { return std::nullopt; };
        OocGameContextModel fallback(pending,path,bossSampler,heartOptions,deps);
        auto chainOptions = heartOptions; chainOptions.heart1LeafPolicy = false;
        OocGameContextModel chain(pending,path,bossSampler,chainOptions,deps);
        std::mt19937_64 fallbackRng(20261006), chainRng(20261006);
        require(fallback.evaluateLeaf(0,fallbackRng) == chain.evaluateLeaf(0,chainRng)
            && fallbackRng == chainRng && fallback.continuationMetrics().heart1LeafFallbacks > 0
            && fallback.continuationMetrics().heart1LeafSteps == 0,
            "unscored heart1 rollout preserves continuation-chain result and RNG");
        for (const bool wrongSize : {false,true}) {
            deps.heart1PolicyLogits = [wrongSize](const GameContext &, const std::vector<GameAction> &actions,
                                               std::map<std::string,std::uint64_t> *) {
                return std::optional<std::vector<double>>(std::vector<double>(wrongSize ? 0 : actions.size(),
                    std::numeric_limits<double>::quiet_NaN()));
            };
            bool rejected = false;
            try {
                OocGameContextModel invalid(pending,path,bossSampler,heartOptions,deps);
                std::mt19937_64 invalidRng(20261006); (void)invalid.evaluateLeaf(0,invalidRng);
            } catch (const std::runtime_error &) { rejected = true; }
            require(rejected,"heart1 rollout rejects malformed or nonfinite scored output");
        }
        deps.heart1PolicyLogits = {};
        bool rejected = false;
        try { OocGameContextModel missing(pending,path,bossSampler,heartOptions,deps); }
        catch (const std::runtime_error &) { rejected = true; }
        require(rejected,"explicit heart1 rollout fails closed without model seam");
    }
    {
        OocMctsResult capped; capped.aborted=true;
        capped.abortReason="ooc_depth_safety_cap_512_state_513";
        OocContinuationMetrics capCounters;
        recordSearchAbort(capped,capCounters);
        require(capCounters.continuationLimitAborts==1
            && capCounters.continuationReasons.at(capped.abortReason)==1
            && capCounters.imaginedCombats==0 && capCounters.unsupportedCombats==0
            && capCounters.supportReasons.empty(),
            "tree safety cap is a continuation abort, never a combat support failure");
        OocMctsConfig parsed; OocAdapterOptions opts{true};
        applyLiveControl("STS_OOC_MCTS_EARLY_STOP","1",parsed,opts);
        require(parsed.allowUnqualifiedRootStop,"explicit early-stop enable parsed");
        for (const auto *cap : {"1", "32", "256", "512"}) {
            applyLiveControl("STS_OOC_MCTS_MAX_DEPTH",cap,parsed,opts);
            require(parsed.maxDepth == std::stoul(cap),"safety cap override parsed");
        }
        applyLiveControl("STS_OOC_MCTS_EARLY_STOP","0",parsed,opts);
        require(!parsed.allowUnqualifiedRootStop,"early-stop rollback parsed");
        applyLiveControl("STS_OOC_MCTS_ROOT_SELECTION","q",parsed,opts);
        applyLiveControl("STS_OOC_MCTS_LEAF_POLICY","prior",parsed,opts);
        require(opts.priorLeafPolicy && !opts.uniformLeafPolicy,"prior leaf policy parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_POLICY","heart1",parsed,opts);
        require(opts.heart1LeafPolicy && !opts.priorLeafPolicy && !opts.uniformLeafPolicy,"heart1 leaf parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_POLICY","uniform",parsed,opts);
        require(!opts.priorLeafPolicy && !opts.heart1LeafPolicy && opts.uniformLeafPolicy,"uniform leaf clears model policy");
        applyLiveControl("STS_OOC_MCTS_TARGET_PRIOR","1",parsed,opts);
        applyLiveControl("STS_OOC_MCTS_LEAF_SELECTS","heart1",parsed,opts);
        require(opts.targetPrior && opts.heart1LeafSelects,"target prior and heart1 leaf selects parsed");
        applyLiveControl("STS_OOC_MCTS_TARGET_PRIOR","0",parsed,opts);
        applyLiveControl("STS_OOC_MCTS_POTION_KEEP_PRIOR","1",parsed,opts);
        require(opts.potionKeepPrior,"potion keep prior parsed");
        applyLiveControl("STS_OOC_MCTS_POTION_KEEP_PRIOR","0",parsed,opts);
        require(!opts.potionKeepPrior,"potion keep prior rollback parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_SELECTS","chain",parsed,opts);
        require(!opts.targetPrior && !opts.heart1LeafSelects,"target prior and leaf selects rollback parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_POLICY","v4",parsed,opts);
        require(!opts.priorLeafPolicy && !opts.uniformLeafPolicy,"chain leaf policy parsed");
        applyLiveControl("STS_OOC_MCTS_CPU_SECONDS","0.25",parsed,opts);
        require(opts.cpuBudgetSeconds == .25,"CPU allowance parsed");
        applyLiveControl("STS_OOC_MCTS_CPU_SECONDS","0",parsed,opts);
        require(opts.cpuBudgetSeconds == 0,"CPU allowance rollback parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_COMBATS","5",parsed,opts);
        require(opts.leafCombats == 5,"five-combat rollout parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_COMBATS","3",parsed,opts);
        applyLiveControl("STS_OOC_MCTS_LEAF_VALUE","direct",parsed,opts);
        require(opts.directLeaf && !opts.bossLeaf && !opts.constantLeaf,"direct leaf parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_VALUE","screen",parsed,opts);
        require(opts.screenLeaf && !opts.directLeaf && !opts.bossLeaf,"screen leaf parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_VALUE","boss",parsed,opts);
        require(!opts.directLeaf,"boss leaf clears direct leaf");
        applyLiveControl("STS_OOC_MCTS_CPUCT","0",parsed,opts);
        require(parsed.selectByMeanQ && parsed.cPuct == 0 && opts.leafCombats == 3 && opts.bossLeaf,
            "accepted bounded knobs");
        require(std::abs(bossLeafUtility({true,0.2f,0.5f})-0.7)<1e-7
            && bossLeafUtility({true,1,1})==0 && bossLeafUtility({true,0,1})==1,
            "boss leaf survival/HP utility");
        for (const auto &invalid : std::vector<std::pair<std::string,std::string>>{
            {"STS_OOC_MCTS_CPU_SECONDS","-1"},{"STS_OOC_MCTS_CPU_SECONDS","nan"},{"STS_OOC_MCTS_CPU_SECONDS","11"},
            {"STS_OOC_MCTS_EARLY_STOP","true"},{"STS_OOC_MCTS_EARLY_STOP","2"},{"STS_OOC_MCTS_PRIOR","none"},{"STS_OOC_MCTS_TEMPERATURE","0"},
            {"STS_OOC_MCTS_CPUCT","-1"},{"STS_OOC_MCTS_WIDEN_K","nan"},
            {"STS_OOC_MCTS_WIDEN_ALPHA","1"},{"STS_OOC_MCTS_MAX_DEPTH","513"},{"STS_OOC_MCTS_MAX_DEPTH","0"},
            {"STS_OOC_MCTS_MAX_DEPTH","2.5"},{"STS_OOC_MCTS_LEAF_COMBATS","2"},{"STS_OOC_MCTS_LEAF_COMBATS","4"},
            {"STS_OOC_MCTS_LEAF_POLICY","random"},{"STS_OOC_MCTS_LEAF_POLICY","Prior"},{"STS_OOC_MCTS_LEAF_VALUE","0"},
            {"STS_OOC_MCTS_ROOT_SELECTION"," q"},{"STS_OOC_MCTS_TARGET_PRIOR","on"},{"STS_OOC_MCTS_POTION_KEEP_PRIOR","yes"},{"STS_OOC_MCTS_LEAF_SELECTS","v4"},{"STS_OOC_MCTS_TEMPERATURE","1junk"}})
            rejects([&] { applyLiveControl(invalid.first,invalid.second,parsed,opts); });
    }
    const PathHistory *saved=t_curPath; t_curPath=&path;
    for (int i=0;i<3;++i) {
        auto probe=detachedCopy(gc); probe.curHp=10+i*30; probe.gold=50+i*150;
        OocGameContextModel leaf(probe,path);
        double direct=vStateWin(probe), adapted=leaf.leafValue(0);
        require(std::abs(direct-adapted)<1e-12,"native v_win leaf parity");
        std::cout<<"leaf_parity hp="<<probe.curHp<<" gold="<<probe.gold<<" value="<<adapted<<'\n';
    }
    {
        // STS_OOC_MCTS_LEAF_WIN_MODEL replaces the process v_win at the leaf.
        auto alt=std::make_shared<CompactTreeNet>();
        require(alt->load(kScreenGbmAnchor,richIdxMap()),"leaf win model fixture loads");
        OocAdapterOptions opts{true}; opts.leafWinNet=alt;
        OocGameContextModel leaf(gc,path,{},opts);
        require(std::abs(leaf.leafValue(0)-alt->predict(richFeatureVec(gc,path)))<1e-12,"leaf win model parity");
    }
    t_curPath=saved;
    auto battle=detachedCopy(gc); battle.screenState=ScreenState::BATTLE;
    OocGameContextModel boundary(battle,path);
    require(!boundary.terminalValue(0) && boundary.isLeafBoundary(0),"battle is nonterminal boundary");
    rejects([&] { boundary.legalActions(0); });
    auto br=OocMctsPlanner().search(boundary,0,4);
    require(br.metrics.leafEvaluations==4 && br.rootActions.empty()
        && br.metrics.transitionSamples==0,"battle MCTS boundary");
    for(auto outcome : {GameOutcome::PLAYER_LOSS,GameOutcome::PLAYER_VICTORY}) {
        battle.outcome=outcome; battle.act=4;
        OocGameContextModel terminal(battle,path);
        require(terminal.terminalValue(0)==(outcome==GameOutcome::PLAYER_VICTORY?1.:0.),"exact terminal value");
        auto tr=OocMctsPlanner().search(terminal,0,3);
        require(tr.metrics.leafEvaluations==0 && tr.rootActions.empty(),"terminal precedence");
    }
    {
        // STS_OOC_MCTS_LEAF_CALIBRATION (M0): a native leaf becomes sigmoid(a_act + b logit x); terminals keep 0 and 1.
        OocAdapterOptions opts; opts.leafCalibration={-2.5,-2.9,-3.6,-3.7,1.05};
        for (int act : {1,2,3,4}) {
            auto probe=detachedCopy(gc); probe.act=act;
            const PathHistory *savedPath=t_curPath; t_curPath=&path;
            OocGameContextModel raw(probe,path), calibrated(probe,path,{},opts);
            const double x=raw.leafValue(0);
            const double expected=1/(1+std::exp(-(opts.leafCalibration[act-1]+1.05*std::log(x/(1-x)))));
            require(x>0 && x<1 && std::abs(calibrated.leafValue(0)-expected)<1e-12,"leaf calibration by act");
            // ADR-0057's default applies from ascension 20 only.
            auto a20=opts; a20.leafCalibrationMinAscension=20;
            for (int ascension : {19,20}) {
                auto scoped=detachedCopy(probe); scoped.ascension=ascension;
                OocGameContextModel rawScoped(scoped,path), m0(scoped,path,{},a20);
                const double y=rawScoped.leafValue(0);
                const double want=ascension<20 ? y : 1/(1+std::exp(-(opts.leafCalibration[act-1]+1.05*std::log(y/(1-y)))));
                require(y>0 && y<1 && std::abs(m0.leafValue(0)-want)<1e-12,"leaf calibration minimum ascension");
            }
            t_curPath=savedPath;
        }
        for(auto outcome : {GameOutcome::PLAYER_LOSS,GameOutcome::PLAYER_VICTORY}) {
            auto terminalState=detachedCopy(battle); terminalState.outcome=outcome; terminalState.act=4;
            OocGameContextModel terminal(terminalState,path,{},opts);
            require(terminal.terminalValue(0)==(outcome==GameOutcome::PLAYER_VICTORY?1.:0.),"calibration keeps terminal values");
        }
    }
    for (const bool keys : {false, true}) {
        auto act3 = detachedCopy(gc); act3.outcome = GameOutcome::PLAYER_VICTORY; act3.act = 3;
        OocAdapterOptions opts{true}; opts.collectKeys = keys;
        auto deps = defaultOocMctsDependencies(); deps.stopAfterAct = [] { return 0; };
        OocGameContextModel model(act3,path,{},opts,deps);
        std::mt19937_64 rng(123);
        require(model.terminalValue(0) == (keys ? 0.0 : 1.0)
            && model.evaluateLeafWithOutcome(0,rng).value == (keys ? 0.0 : 1.0),
            "Act-3 terminal is not a Heart victory, keys-off retains historical value");
    }
    for (auto screen : {ScreenState::INVALID,ScreenState::CARD_SELECT}) {
        auto unsupported=detachedCopy(gc); unsupported.screenState=screen;
        OocGameContextModel leaf(unsupported,path);
        require(leaf.isLeafBoundary(0),"unsupported state boundary");
    }
    auto reward=detachedCopy(gc); reward.openCombatRewardScreen(reward.createCombatReward());
    require(reward.info.rewardsContainer.cardRewardCount>0,"reward fixture");
    auto rewardActions=v4CandidateActions(reward);
    GameAction skip(GameAction::RewardsActionType::CARD,reward.info.rewardsContainer.cardRewardCount-1,5);
    require(std::count_if(rewardActions.begin(),rewardActions.end(),[&](auto a){return a.bits==skip.bits;})==1,
        "reward skip included exactly once");
    OocGameContextModel rewards(reward,path);
    auto rewardChild=rewards.sampleSuccessor(0,sourceId(rewards,skip.bits),rng);
    require(rewards.state(rewardChild).info.rewardsContainer.cardRewardCount
        ==reward.info.rewardsContainer.cardRewardCount-1,"reward skip execution");
    // Inject an equivalent RAW result from a deterministic native exit. The
    // callback dispatches the same native reward code in both branches.
    struct FakeSampler final : CombatTransitionSampler {
        bool enabled=true, death=false, stochastic=false, escape=false;
        mutable int supportCalls=0, sampleCalls=0;
        mutable std::vector<std::uint64_t> draws;
        CombatTransitionPersistentState raw;
        CombatPredictorInputV1 expectedInput;
        CombatRuntimeSupport support(const GameContext &g, const CombatPredictorInputV1 &input) const override {
            ++supportCalls;
            require(g.screenState==ScreenState::BATTLE,"sampler prebattle screen");
            require(combatPredictorInputJson(input)==combatPredictorInputJson(expectedInput),
                    "predictor must precede battle initialization");
            return {enabled, enabled?"supported":"fake unsupported"};
        }
        CombatRuntimeSample sample(const GameContext &,const CombatPredictorInputV1 &,
                                   std::mt19937_64 &r) const override {
            ++sampleCalls;
            bool loss=death;
            if(stochastic) { const auto draw=r(); draws.push_back(draw); loss=draw&1; }
            return {loss?CombatRuntimeSample::Outcome::DEATH:
                (escape?CombatRuntimeSample::Outcome::ESCAPE:CombatRuntimeSample::Outcome::VICTORY),raw};
        }
    };
    auto combatRoot=detachedCopy(gc);
    combatRoot.screenState=ScreenState::REST_ROOM;
    combatRoot.curRoom=Room::MONSTER;
    int regainCalls=0;
    combatRoot.regainControlAction=[&](GameContext &g) {
        ++regainCalls;
        if(g.screenState==ScreenState::REST_ROOM) g.enterBattle(MonsterEncounter::CULTIST);
        else g.afterBattle();
    };
    const auto restActions=v4CandidateActions(combatRoot);
    require(!restActions.empty(),"combat entry rest fixture");
    const auto restAction=restActions.front();
    auto real=detachedCopy(combatRoot);
    PathHistory realPath=path; realPath.update(real);
    restAction.execute(real); realPath.update(real);
    auto fake=std::make_shared<FakeSampler>();
    // An injected sampler is never consulted for ordinary nonbattle actions.
    auto ordinary=detachedCopy(gc); ordinary.screenState=ScreenState::REST_ROOM;
    auto ordinaryExpected=detachedCopy(ordinary);
    const auto ordinaryAction=v4CandidateActions(ordinary).front();
    ordinaryAction.execute(ordinaryExpected);
    OocGameContextModel ordinaryModel(ordinary,path,fake);
    const auto ordinaryId=ordinaryModel.sampleSuccessor(0,sourceId(ordinaryModel,ordinaryAction.bits),rng);
    require(fake->supportCalls==0 && fake->sampleCalls==0
        && test::oocStateFingerprint(ordinaryModel.state(ordinaryId))==test::oocStateFingerprint(ordinaryExpected),
        "ordinary injected successor unchanged");
    fake->expectedInput=captureCombatPredictorInput(real,real.info.encounter,potionKeepValue(real));
    const auto preFingerprint=test::oocStateFingerprint(real);
    BattleContext deterministic;
    deterministic.init(real,MonsterEncounter::CULTIST);
    deterministic.player.curHp=37;
    deterministic.outcome=Outcome::PLAYER_VICTORY;
    int rawCalls=0;
    {
        CombatTransitionRawObserverScope scope([&](const BattleContext &,GameContext &raw) {
            ++rawCalls; fake->raw=captureCombatTransitionState(raw);
        });
        deterministic.exitBattle(real);
    }
    realPath.update(real);
    require(rawCalls==1 && regainCalls==2,"native oracle continuation once");
    regainCalls=0;
    OocGameContextModel crossed(combatRoot,path,fake);
    const auto rootFingerprint=test::oocStateFingerprint(crossed.state(0));
    const auto crossedId=crossed.sampleSuccessor(0,sourceId(crossed,restAction.bits),rng);
    sts::search::OocTreeSnapshot annotated;
    annotated.nodes.push_back({0,1,0,false,0,0,0,0});
    annotated.nodes.push_back({1,1,0,true,0,sourceId(crossed,restAction.bits),1,0});
    annotated.nodes.push_back({2,1,1,false,crossedId,0,0,0});
    annotated.edges.push_back({0,1,1,false});
    annotated.edges.push_back({1,2,1,true});
    annotateOocTree(crossed,annotated);
    require(!annotated.nodes[1].label.empty()
        && annotated.nodes[1].label!=annotated.nodes[1].key
        && annotated.nodes[2].label.find("HP ")!=std::string::npos
        && annotated.edges[1].combatModelUsed
        && annotated.edges[1].combatEncounter=="CULTIST"
        && annotated.edges[1].combatOutcome=="victory"
        && !annotated.edges[0].combatModelUsed,
        "graph annotates game action/state and only CTM-sampled edge");
    require(regainCalls==2 && fake->sampleCalls==1 && fake->supportCalls==1,
            "injected reward continuation exactly once");
    require(test::oocStateFingerprint(crossed.state(crossedId))==test::oocStateFingerprint(real),
            "injected continuation OOC/reward/RNG fingerprint");
    require(combatTransitionFingerprint(crossed.state(crossedId))==combatTransitionFingerprint(real),
            "injected persistent continuation fingerprint");
    require(crossed.pathHistory(crossedId).roomVisits==realPath.roomVisits
        && crossed.pathHistory(crossedId).lastNodeKey==realPath.lastNodeKey,"native PathHistory parity");
    require(test::oocStateFingerprint(crossed.state(0))==rootFingerprint,"combat parent unchanged");
    // A custom host may omit the callback. Its CTM input must use the same
    // neutral keep value as the native simulator, not the old zero fallback.
    auto fallbackSampler=std::make_shared<FakeSampler>();
    fallbackSampler->death=true;
    auto fallbackPre=detachedCopy(combatRoot);
    restAction.execute(fallbackPre);
    fallbackSampler->expectedInput=captureCombatPredictorInput(
        fallbackPre,fallbackPre.info.encounter,4.0);
    auto fallbackDeps=defaultOocMctsDependencies();
    fallbackDeps.potionKeepValue={};
    OocGameContextModel fallback(combatRoot,path,fallbackSampler,{},std::move(fallbackDeps));
    const auto fallbackId=fallback.sampleSuccessor(0,sourceId(fallback,restAction.bits),rng);
    require(fallbackSampler->expectedInput.globals.potionKeepValue==4.0
        && fallbackSampler->supportCalls==1 && fallbackSampler->sampleCalls==1
        && fallback.state(fallbackId).outcome==GameOutcome::PLAYER_LOSS,
        "omitted potion keep callback supplies neutral CTM input");
    // Compare an actual Smoke Bomb exit with explicit ESCAPE injection from
    // the identical prebattle origin. Includes Cleric's pre-reward maxHP gain.
    for (bool cleric : {false, true}) {
        const int savedRegainCalls = regainCalls;
        auto escapeRoot=detachedCopy(combatRoot);
        escapeRoot.potions[0]=Potion::SMOKE_BOMB;
        escapeRoot.potionCount=1;
        escapeRoot.smokeBombUsed=true; // Native battle initialization resets it.
        if (cleric) escapeRoot.relics.add({RelicId::FACE_OF_CLERIC,0});
        auto oracle=detachedCopy(escapeRoot);
        PathHistory oraclePath=path; oraclePath.update(oracle);
        restAction.execute(oracle); oraclePath.update(oracle);
        auto escapeSampler=std::make_shared<FakeSampler>();
        escapeSampler->escape=true;
        escapeSampler->expectedInput=captureCombatPredictorInput(oracle,oracle.info.encounter,potionKeepValue(oracle));
        BattleContext smoke;
        smoke.init(oracle,MonsterEncounter::CULTIST);
        require(!smoke.smokeBombUsed,"native pre-used Smoke flag reset");
        smoke.player.curHp=37;
        smoke.drinkPotion(0);
        require(smoke.smokeBombUsed && smoke.outcome==Outcome::PLAYER_VICTORY
            && smoke.potionCount==0,"native Smoke Bomb consumes and exits");
        int escapeRawCalls=0;
        {
            CombatTransitionRawObserverScope scope([&](const BattleContext &,GameContext &raw) {
                ++escapeRawCalls; escapeSampler->raw=captureCombatTransitionState(raw);
            });
            smoke.exitBattle(oracle);
        }
        oraclePath.update(oracle);
        OocGameContextModel imagined(escapeRoot,path,escapeSampler);
        const auto parent=test::oocStateFingerprint(imagined.state(0));
        const auto escaped=imagined.sampleSuccessor(0,sourceId(imagined,restAction.bits),rng);
        require(escapeRawCalls==1 && escapeSampler->sampleCalls==1
            && test::oocStateFingerprint(imagined.state(escaped))==test::oocStateFingerprint(oracle)
            && combatTransitionFingerprint(imagined.state(escaped))==combatTransitionFingerprint(oracle),
            "ESCAPE exact native OOC/persistent/all-RNG continuation parity");
        require(oracle.screenState==ScreenState::MAP_SCREEN && !oracle.smokeBombUsed
            && imagined.pathHistory(escaped).roomVisits==oraclePath.roomVisits
            && imagined.pathHistory(escaped).lastNodeKey==oraclePath.lastNodeKey
            && test::oocStateFingerprint(imagined.state(0))==parent,
            "ESCAPE no rewards, native PathHistory, unchanged parent");
        escapeSampler->escape=false;
        OocGameContextModel mislabeled(escapeRoot,path,escapeSampler);
        rejects([&] { mislabeled.sampleSuccessor(0,sourceId(mislabeled,restAction.bits),rng); });
        auto boss=detachedCopy(escapeRoot);
        boss.info.encounter=MonsterEncounter::SLIME_BOSS;
        rejects([&] { applySampledCombatExit(boss,{CombatRuntimeSample::Outcome::ESCAPE,escapeSampler->raw}); });
        BattleContext blocked;
        blocked.init(boss,MonsterEncounter::SLIME_BOSS);
        blocked.drinkPotion(0);
        require(blocked.outcome==Outcome::UNDECIDED && !blocked.smokeBombUsed
            && blocked.potions[0]==Potion::SMOKE_BOMB && blocked.potionCount==1,
            "boss blocks Smoke Bomb without consuming it or accepting ESCAPE");
        blocked.init(escapeRoot,MonsterEncounter::CULTIST);
        blocked.player.buff<PS::SURROUNDED>();
        blocked.drinkPotion(0);
        require(blocked.outcome==Outcome::UNDECIDED && blocked.potionCount==1,
            "Surrounded blocks Smoke Bomb without consumption");
        blocked.player.removeStatus<PS::SURROUNDED>();
        blocked.drinkPotion(0);
        require(blocked.smokeBombUsed && blocked.potionCount==0,
            "removing Surrounded allows escape later in the same combat");
        regainCalls=savedRegainCalls;
    }
    std::cout<<"smoke_escape_oracle native_origin=identical cleric=both raw_outcome=ESCAPE parity=exact\n";
    {
        // Phase-0 Smoke Bomb masking (#370): the CTM sees an empty slot, the
        // Smoke Bomb returns unused, and a potion generated into its slot is
        // dropped. States without a Smoke Bomb pass through unchanged.
        struct RecordingSampler final : CombatTransitionSampler {
            mutable std::vector<std::array<int,5>> seenPotions;
            mutable std::vector<int> seenInputCounts;
            CombatRuntimeSupport support(const GameContext &g,const CombatPredictorInputV1 &p) const override {
                record(g,p);
                for (auto potion : g.potions)
                    if (potion==Potion::SMOKE_BOMB) return {false,"smoke_bomb"};
                return {true,"supported"};
            }
            CombatRuntimeSample sample(const GameContext &g,const CombatPredictorInputV1 &p,
                    std::mt19937_64 &) const override {
                record(g,p);
                CombatRuntimeSample result{CombatRuntimeSample::Outcome::VICTORY,
                    captureCombatTransitionState(g)};
                result.rawPost.potions[1]=static_cast<int>(Potion::FIRE_POTION); // generated
                return result;
            }
            void record(const GameContext &g,const CombatPredictorInputV1 &p) const {
                std::array<int,5> potions{};
                for (int i=0;i<5;++i) potions[i]=static_cast<int>(g.potions[i]);
                seenPotions.push_back(potions);
                seenInputCounts.push_back(p.globals.potionCount);
            }
        };
        auto recording=std::make_shared<RecordingSampler>();
        const auto wrapped=maskInitialSmokeBomb(recording);
        auto withSmoke=detachedCopy(gc);
        withSmoke.potionCapacity=3;
        withSmoke.potions={Potion::BLOCK_POTION,Potion::SMOKE_BOMB,Potion::EMPTY_POTION_SLOT,
            Potion::EMPTY_POTION_SLOT,Potion::EMPTY_POTION_SLOT};
        withSmoke.potionCount=2;
        withSmoke.info.encounter=MonsterEncounter::CULTIST;
        const auto input=captureCombatPredictorInput(withSmoke,MonsterEncounter::CULTIST,4.0);
        require(wrapped->support(withSmoke,input).supported,"masked Smoke Bomb combat is supported");
        std::mt19937_64 maskRng(5);
        const auto sampled=wrapped->sample(withSmoke,input,maskRng);
        require(recording->seenPotions.back()[1]==static_cast<int>(Potion::EMPTY_POTION_SLOT)
            && recording->seenInputCounts.back()==1,"CTM sees the Smoke Bomb slot as empty");
        require(sampled.outcome==CombatRuntimeSample::Outcome::VICTORY
            && sampled.rawPost.potions[1]==static_cast<int>(Potion::SMOKE_BOMB)
            && sampled.rawPost.potions[0]==static_cast<int>(Potion::BLOCK_POTION)
            && sampled.rawPost.potionCount==2 && !sampled.rawPost.smokeBombUsed,
            "Smoke Bomb returns unused and displaces a generated potion");
        const auto prepared=wrapped->prepare(withSmoke,input);
        require(prepared->support().supported
            && prepared->sample(maskRng).rawPost.potions[1]==static_cast<int>(Potion::SMOKE_BOMB),
            "prepared path masks and restores the Smoke Bomb");
        auto noSmoke=detachedCopy(withSmoke);
        noSmoke.potions[1]=Potion::EMPTY_POTION_SLOT; noSmoke.potionCount=1;
        const auto plain=captureCombatPredictorInput(noSmoke,MonsterEncounter::CULTIST,4.0);
        const auto passed=wrapped->sample(noSmoke,plain,maskRng);
        require(passed.rawPost.potions[1]==static_cast<int>(Potion::FIRE_POTION),
            "states without a Smoke Bomb pass through unchanged");
        std::cout<<"smoke_bomb_mask masked=empty_slot restored=unused generated=dropped\n";
        struct EscapeSampler final : CombatTransitionSampler {
            CombatRuntimeSupport support(const GameContext &,const CombatPredictorInputV1 &) const override { return {true,"supported"}; }
            CombatRuntimeSample sample(const GameContext &,const CombatPredictorInputV1 &,std::mt19937_64 &) const override { return {}; }
            bool modelsSmokeBombEscape() const override { return true; }
        };
        const std::shared_ptr<const CombatTransitionSampler> escapeCapable=std::make_shared<EscapeSampler>();
        require(maskInitialSmokeBomb(escapeCapable)==escapeCapable,"an escape-capable CTM keeps its Smoke Bomb");
        std::cout<<"smoke_bomb_mask escape_capable=unmasked\n";
    }
    {
        // Phase-0 masking (#370): the CTM sees an empty slot for an initial
        // Smoke Bomb, and the Smoke Bomb returns unused after the combat.
        struct RecordingSampler final : CombatTransitionSampler {
            mutable std::vector<int> seenPotions;
            mutable int seenCount = -1, calls = 0;
            CombatRuntimeSupport support(const GameContext &g,const CombatPredictorInputV1 &) const override {
                const bool smoke=std::any_of(g.potions.begin(),g.potions.end(),[](auto p){return p==Potion::SMOKE_BOMB;});
                return {!smoke, smoke ? "smoke_bomb" : "supported"};
            }
            CombatRuntimeSample sample(const GameContext &g,const CombatPredictorInputV1 &in,
                    std::mt19937_64 &) const override {
                ++calls; seenCount=in.globals.potionCount; seenPotions.clear();
                for (const auto &token : in.potions) seenPotions.push_back(token.potionId);
                CombatRuntimeSample result;
                result.outcome=CombatRuntimeSample::Outcome::VICTORY;
                result.rawPost=captureCombatTransitionState(g);
                result.rawPost.potions[1]=int(Potion::FIRE_POTION); // generated into the masked slot
                result.rawPost.potionCount=2;
                return result;
            }
        };
        auto recorder=std::make_shared<RecordingSampler>();
        const auto masked=maskInitialSmokeBomb(recorder);
        auto held=detachedCopy(gc);
        held.potions.fill(Potion::EMPTY_POTION_SLOT);
        held.potions[0]=Potion::BLOCK_POTION; held.potions[1]=Potion::SMOKE_BOMB; held.potionCount=2;
        held.info.encounter=MonsterEncounter::CULTIST;
        const auto input=captureCombatPredictorInput(held,MonsterEncounter::CULTIST,4.0);
        require(!recorder->support(held,input).supported && masked->support(held,input).supported,
            "Smoke Bomb masking makes the combat supported");
        std::mt19937_64 maskRng(5);
        for (const auto &draw : {masked->sample(held,input,maskRng), masked->prepare(held,input)->sample(maskRng)}) {
            require(recorder->seenCount==1 && recorder->seenPotions.at(1)==int(Potion::EMPTY_POTION_SLOT)
                && recorder->seenPotions.at(0)==int(Potion::BLOCK_POTION),
                "CTM sees the Smoke Bomb slot as empty");
            require(draw.outcome==CombatRuntimeSample::Outcome::VICTORY
                && draw.rawPost.potions[1]==int(Potion::SMOKE_BOMB) && draw.rawPost.potionCount==2
                && !draw.rawPost.smokeBombUsed,
                "Smoke Bomb returns unused and replaces a potion generated into its slot");
        }
        auto plain=detachedCopy(held); plain.potions[1]=Potion::EMPTY_POTION_SLOT; plain.potionCount=1;
        const auto plainInput=captureCombatPredictorInput(plain,MonsterEncounter::CULTIST,4.0);
        const auto passed=masked->sample(plain,plainInput,maskRng);
        require(recorder->seenCount==1 && passed.rawPost.potions[1]==int(Potion::FIRE_POTION),
            "states without a Smoke Bomb pass through unchanged");
        auto used=detachedCopy(held); used.smokeBombUsed=true;
        require(!masked->support(used,captureCombatPredictorInput(used,MonsterEncounter::CULTIST,4.0)).supported,
            "pre-used Smoke Bomb state stays unsupported");
    }
    fake->enabled=false; regainCalls=0;
    OocGameContextModel unsupportedCombat(combatRoot,path,fake);
    const auto unsupportedId=unsupportedCombat.sampleSuccessor(0,sourceId(unsupportedCombat,restAction.bits),rng);
    require(fake->sampleCalls==1 && regainCalls==1 && unsupportedCombat.isLeafBoundary(unsupportedId)
        && test::oocStateFingerprint(unsupportedCombat.state(unsupportedId))==preFingerprint,
        "unsupported combat retains exact battle leaf");
    OocGameContextModel disabledCombat(combatRoot,path);
    const auto disabledId=disabledCombat.sampleSuccessor(0,sourceId(disabledCombat,restAction.bits),rng);
    require(test::oocStateFingerprint(disabledCombat.state(disabledId))==preFingerprint
        && disabledCombat.pathHistory(disabledId).roomVisits==unsupportedCombat.pathHistory(unsupportedId).roomVisits,
        "no sampler combat behavior unchanged");
    fake->enabled=true; fake->death=true; regainCalls=0;
    OocGameContextModel deathCombat(combatRoot,path,fake);
    const auto deathId=deathCombat.sampleSuccessor(0,sourceId(deathCombat,restAction.bits),rng);
    require(regainCalls==1 && deathCombat.terminalValue(deathId)==0
        && deathCombat.state(deathId).screenState==ScreenState::BATTLE,
        "death terminal without reward continuation");
    fake->death=false; fake->stochastic=true;
    std::mt19937_64 plannerRng(991), expectedRng(991);
    OocGameContextModel chanceCombat(combatRoot,path,fake);
    for(int i=0;i<8;++i) {
        const auto expectedDraw=expectedRng();
        const auto sampleId=chanceCombat.sampleSuccessor(0,sourceId(chanceCombat,restAction.bits),plannerRng);
        require(fake->draws.back()==expectedDraw,"independent supplied planner RNG draw");
        require(bool(chanceCombat.terminalValue(sampleId))==bool(expectedDraw&1),
                "chance outcome not value selected");
    }
    // Restrict the test root to the entry action so every planner chance
    // expansion exercises combat without unrelated rest/select decisions.
    struct SingleEntryModel final : OocGenerativeModel {
        OocGameContextModel &adapter;
        OocActionId entry;
        SingleEntryModel(OocGameContextModel &a,OocActionId e):adapter(a),entry(e) {}
        std::optional<double> terminalValue(OocStateId id) const override { return adapter.terminalValue(id); }
        bool isLeafBoundary(OocStateId id) const override { return id != 0 || adapter.isLeafBoundary(id); }
        std::vector<OocPlannerAction> legalActions(OocStateId id) const override {
            require(id==0,"single-entry planner must stop at depth one"); return {{entry,1.0}};
        }
        OocStateId sampleSuccessor(OocStateId id,OocActionId a,std::mt19937_64 &r) override {
            return adapter.sampleSuccessor(id,a,r);
        }
        double leafValue(OocStateId id) const override { return adapter.leafValue(id); }
    };
    fake->draws.clear();
    const auto samplesBefore=fake->sampleCalls;
    OocGameContextModel plannerCombat(combatRoot,path,fake);
    SingleEntryModel entryModel(plannerCombat,sourceId(plannerCombat,restAction.bits));
    OocMctsConfig chanceConfig; chanceConfig.seed=12345;
    OocMctsPlanner chancePlanner(chanceConfig);
    const auto chanceResult=chancePlanner.search(entryModel,0,32);
    std::mt19937_64 expectedChanceRng(chanceConfig.seed);
    std::vector<std::uint64_t> expectedChanceDraws;
    for(std::uint64_t visit=1;visit<=32;++visit) {
        if(expectedChanceDraws.size()<chancePlanner.chanceWideningLimit(visit))
            expectedChanceDraws.push_back(expectedChanceRng());
        else {
            std::uniform_int_distribution<std::size_t> choose(0,expectedChanceDraws.size()-1);
            (void)choose(expectedChanceRng);
        }
    }
    require(fake->draws==expectedChanceDraws && std::set<std::uint64_t>(fake->draws.begin(),fake->draws.end()).size()==fake->draws.size(),
            "planner expansions receive independent RNG draws with unbiased particle reuse");
    const auto &chanceMetrics=chanceResult.metrics;
    require(chanceMetrics.simulations==32 && chanceMetrics.chanceNodes==1
        && chanceMetrics.transitionSamples==expectedChanceDraws.size()
        && chanceMetrics.outcomeParticles==chanceMetrics.transitionSamples
        && chanceMetrics.decisionNodes==chanceMetrics.outcomeParticles+1
        && chanceMetrics.maxDepthReached==1
        && fake->sampleCalls-samplesBefore==int(chanceMetrics.transitionSamples)
        && chanceResult.rootActions.size()==1 && chanceResult.rootActions.front().visits==32,
        "combat planner progressive widening particle metrics preserved");
    // Native continuation may enter another battle (e.g. chained battles).
    // The adapter crosses one combat boundary per primitive transition.
    fake->stochastic=false;
    auto chainedRoot=detachedCopy(combatRoot);
    int chainContinuations=0;
    chainedRoot.regainControlAction=[&](GameContext &g) {
        if(g.screenState==ScreenState::REST_ROOM) g.enterBattle(MonsterEncounter::CULTIST);
        else { ++chainContinuations; g.enterBattle(MonsterEncounter::CULTIST); }
    };
    const auto chainSamplesBefore=fake->sampleCalls;
    OocGameContextModel chainedCombat(chainedRoot,path,fake);
    const auto chainedId=chainedCombat.sampleSuccessor(0,sourceId(chainedCombat,restAction.bits),rng);
    require(chainContinuations==1 && fake->sampleCalls==chainSamplesBefore+1
        && chainedCombat.state(chainedId).screenState==ScreenState::BATTLE
        && chainedCombat.isLeafBoundary(chainedId) && !chainedCombat.terminalValue(chainedId),
        "second battle continuation remains leaf without recursive sampling");
    const auto chainedResult=OocMctsPlanner().search(chainedCombat,chainedId,4);
    require(chainedResult.metrics.transitionSamples==0 && chainedResult.metrics.leafEvaluations==4
        && fake->sampleCalls==chainSamplesBefore+1,"chained battle planner retains leaf seam");
    std::cout<<"combat_planner_chance simulations="<<chanceMetrics.simulations
        <<" particles="<<chanceMetrics.outcomeParticles<<" samples="<<chanceMetrics.transitionSamples
        <<" depth="<<chanceMetrics.maxDepthReached<<" chained_battle=leaf"<<'\n';
    std::cout<<"combat_adapter_oracle raw_calls="<<rawCalls
        <<" fingerprint=exact path_history=exact stochastic_draws="<<fake->draws.size()<<'\n';
    auto result=OocMctsPlanner().search(model,0,32);
    double sum=0; for(auto a:result.rootActions) sum+=a.prior;
    require(std::abs(sum-1)<1e-12,"normalized priors");
    auto best=std::max_element(logits.begin(),logits.end());
    auto priorBest=std::max_element(result.rootActions.begin(),result.rootActions.end(),[](auto a,auto b){return a.prior<b.prior;});
    require(priorBest->id==legal[best-logits.begin()].id,"policy prior ordering");
    for(auto a:result.rootActions) {
        auto it=std::find_if(legal.begin(),legal.end(),[&](auto l){return l.id==a.id;});
        require(std::isfinite(a.prior) && a.prior>=0,"finite nonnegative priors");
        std::cout << "MAP(x=" << GameAction(a.id).getIdx1() << ")";
        std::cout<<" bits="<<a.id<<" logit="<<logits[it-legal.begin()]<<" prior="<<a.prior
            <<" visits="<<a.visits<<" Q="<<a.q<<'\n';
    }
    auto m=result.metrics;
    std::cout<<"selected="<<result.selectedAction.value_or(0xFFFFFFFFu)<<" simulations="<<m.simulations
        <<" decision_nodes="<<m.decisionNodes<<" chance_nodes="<<m.chanceNodes
        <<" particles="<<m.outcomeParticles<<" samples="<<m.transitionSamples
        <<" leaf_evaluations="<<m.leafEvaluations<<" max_depth="<<m.maxDepthReached<<'\n';
    // Rich features cannot see pending gold. Checkpoint projection must collect
    // it on a detached copy, and match the existing policy's completed oracle.
    std::vector<float> pendingFeatures;
    for (int amount : {1}) {
        auto pendingGold=detachedCopy(reward);
        auto &container=pendingGold.info.rewardsContainer;
        container.goldRewardCount=1; container.gold[0]=amount;
        container.cardRewardCount=container.relicCount=container.potionCount=0;
        container.emeraldKey=container.sapphireKey=false;
        collectForcedRewardGold(pendingGold);
        const auto fingerprint=test::oocStateFingerprint(pendingGold);
        const auto features=richFeatureVec(pendingGold);
        if (pendingFeatures.empty()) pendingFeatures=features;
        else require(features==pendingFeatures,"rich model cannot see pending reward contents fixture");
        auto completed=detachedCopy(pendingGold);
        ScumSearchAgent2 oracleAgent;
        for (int step=0;step<16 && completed.screenState!=ScreenState::MAP_SCREEN;++step)
            runFullRunOocPolicyStep(completed,oracleAgent,false,true);
        require(completed.screenState==ScreenState::MAP_SCREEN && completed.gold==pendingGold.gold,
            "pending gold oracle reaches checkpoint after collection");
        OocGameContextModel projected(pendingGold,path,{}, {true});
        rejects([&] { projected.leafValue(0); });
        std::mt19937_64 projectionRng(543);
        const auto savedPath=t_curPath;
        t_curPath=&projected.pathHistory(0);
        const auto oracleValue=vStateWinNative(completed);
        t_curPath=savedPath;
        const auto projectedValue=projected.evaluateLeaf(0,projectionRng);
        require(projectedValue==oracleValue,
            "pending reward projection value differs from resolved oracle");
        require(projected.continuationMetrics().pendingLeaves==1
            && projected.continuationMetrics().projectionSteps>=1,
            "pending reward projection did not retain continuation accounting");
        require(test::oocStateFingerprint(projected.state(0))==fingerprint
            && test::oocStateFingerprint(pendingGold)==fingerprint && t_curPath==savedPath,
            "pending reward projection mutated canonical root or caller path");
    }
    // All pending screen families are evaluated only after the same policy
    // continuation. This also covers selectors outside MCTS-owned decisions.
    for (int family=0;family<5;++family) {
        auto pending=detachedCopy(gc);
        if (family==0) { pending.screenState=ScreenState::SHOP_ROOM; pending.info.shop.setup(pending); }
        if (family==1) { pending.screenState=ScreenState::EVENT_SCREEN; pending.curEvent=Event::BIG_FISH;
            pending.info.hpAmount0=20; pending.info.hpAmount1=5; }
        if (family==2) pending.openCardSelectScreen(CardSelectScreenType::UPGRADE,1);
        if (family==3) pending.openCardSelectScreen(CardSelectScreenType::REMOVE,1);
        if (family==4) pending=detachedCopy(reward);
        const auto beforePending=test::oocStateFingerprint(pending);
        auto completed=detachedCopy(pending);
        PathHistory completedPath=path; completedPath.update(completed);
        const auto previousPath=t_curPath; t_curPath=&completedPath;
        ScumSearchAgent2 oracleAgent;
        for (int step=0;step<64 && completed.screenState!=ScreenState::MAP_SCREEN;++step) {
            runFullRunOocPolicyStep(completed,oracleAgent,false,true); completedPath.update(completed);
        }
        require(completed.screenState==ScreenState::MAP_SCREEN,"pending screen oracle reaches checkpoint");
        const double expectedValue=vStateWinNative(completed); t_curPath=previousPath;
        OocGameContextModel projected(pending,path,{}, {true});
        int observerCalls=0;
        auto savedObserver=std::move(sts::search::g_onGameActionExecute);
        sts::search::g_onGameActionExecute=[&](std::uint32_t,const GameContext *) { ++observerCalls; };
        t_oocStrategicTraceRows="live trace sentinel";
        const auto savedRows=t_oocStrategicTraceRows;
        std::mt19937_64 projectionRng(543);
        require(projected.evaluateLeaf(0,projectionRng)==expectedValue
            && test::oocStateFingerprint(pending)==beforePending && observerCalls==0
            && t_oocStrategicTraceRows==savedRows && t_curPath==previousPath,
            "pending screen projection matches oracle without live observer or bookkeeping mutation");
        sts::search::g_onGameActionExecute=std::move(savedObserver);
        t_oocStrategicTraceRows.clear();
    }
    // Controlled map fixtures prove horizon counting without native combat/search.
    struct HorizonSampler final : CombatTransitionSampler {
        mutable unsigned calls = 0;
        CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override { return {true,"supported"}; }
        CombatRuntimeSample sample(const GameContext &g,const CombatPredictorInputV1 &,std::mt19937_64 &) const override {
            ++calls;
            return {CombatRuntimeSample::Outcome::VICTORY,captureCombatTransitionState(g)};
        }
    };
    for (unsigned horizon : {1u,3u,5u}) {
        auto horizonRoot = detachedCopy(gc);
        for (auto &row : horizonRoot.map->nodes) for (auto &node : row) node.room = Room::MONSTER;
        auto sampler = std::make_shared<HorizonSampler>();
        OocAdapterOptions opts{true}; opts.leafCombats = horizon; opts.constantLeaf = true; opts.uniformLeafPolicy = true;
        OocGameContextModel projected(horizonRoot,path,sampler,opts);
        std::mt19937_64 projectionRng(912);
        const auto before = test::oocStateFingerprint(horizonRoot);
        require(projected.evaluateLeaf(0,projectionRng) == .5 && sampler->calls == horizon
            && projected.continuationMetrics().imaginedCombats == horizon
            && projected.continuationMetrics().projectionSteps >= horizon*2
            && test::oocStateFingerprint(horizonRoot) == before,
            "uniform continuation completes exact additional combat horizon and preserves root");
        require(projected.leafCalls() == 0 && projected.leafObservationCount() == 0,
            "unset leaf observer does not retain diagnostic counters");
        auto observedSampler = std::make_shared<HorizonSampler>();
        std::vector<std::uint64_t> ordinals;
        opts.leafCaptureStride = 2;
        opts.leafCaptureLimit = 2;
        opts.leafObserver = [&](const OocLeafObservation &observation) {
            ordinals.push_back(observation.ordinal);
            require(observation.value == .5 && !observation.terminal && observation.error.empty()
                && observation.actualCombats == horizon && observation.projectionSteps >= horizon*2
                && observation.stateId == 0
                && test::oocStateFingerprint(observation.initialState) == before
                && observation.initialPath.roomVisits == projected.pathHistory(0).roomVisits
                && observation.initialPath.lastNodeKey == projected.pathHistory(0).lastNodeKey,
                "leaf observation records original input and exact rollout target/counters");
            if (observation.ordinal == 1)
                require(observation.rngBefore == std::mt19937_64(912)
                    && observation.rngAfter == projectionRng,
                    "leaf observation preserves exact before/after planner RNG");
        };
        OocGameContextModel observed(horizonRoot,path,observedSampler,opts);
        std::mt19937_64 observedRng(912), controlRng(912);
        auto controlSampler = std::make_shared<HorizonSampler>();
        auto controlOpts = opts; controlOpts.leafObserver = {};
        OocGameContextModel control(horizonRoot,path,controlSampler,controlOpts);
        for (int repeat = 0; repeat < 5; ++repeat) {
            const auto expected = control.evaluateLeafWithOutcome(0,controlRng);
            const auto actual = observed.evaluateLeafWithOutcome(0,observedRng);
            require(actual.value == expected.value && actual.terminal == expected.terminal
                && actual.endpoint->hp == expected.endpoint->hp
                && actual.endpoint->floor == expected.endpoint->floor && observedRng == controlRng,
                "bounded leaf capture leaves evaluations and RNG identical");
        }
        require(observed.observationError().empty() && ordinals == std::vector<std::uint64_t>{1,3}
            && observed.leafCalls() == 5 && observed.leafObservationCount() == 2
            && observedSampler->calls == controlSampler->calls
            && observedSampler->calls == 5*horizon
            && observed.continuationMetrics().projectionSteps == control.continuationMetrics().projectionSteps,
            "leaf capture stride and cap never skip or repeat teacher evaluation");

        opts.leafObserver = [](const OocLeafObservation &) { throw std::runtime_error("observer sentinel"); };
        auto throwingSampler = std::make_shared<HorizonSampler>();
        OocGameContextModel throwing(horizonRoot,path,throwingSampler,opts);
        std::mt19937_64 throwingRng(912);
        require(throwing.evaluateLeaf(0,throwingRng) == .5 && throwingRng == projectionRng
            && throwingSampler->calls == horizon && throwing.observationError() == "observer sentinel",
            "observer exception is retained without changing the leaf or planner RNG");
    }
    {
        // STS_OOC_SIBLING_REFEREE: a referee rollout ignores the combat horizon and never reads a leaf value
        // (constantLeaf would return 0.5). A sampled death ends it at 0; with every combat won it plays past five
        // combats to a terminal.
        struct DeathSampler final : CombatTransitionSampler {
            mutable unsigned calls = 0;
            CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override { return {true,"supported"}; }
            CombatRuntimeSample sample(const GameContext &g,const CombatPredictorInputV1 &,std::mt19937_64 &) const override {
                ++calls;
                return {CombatRuntimeSample::Outcome::DEATH,captureCombatTransitionState(g)};
            }
        };
        auto refereeRoot = detachedCopy(gc);
        for (auto &row : refereeRoot.map->nodes) for (auto &node : row) node.room = Room::MONSTER;
        OocAdapterOptions opts{true}; opts.leafCombats = 3; opts.constantLeaf = true; opts.uniformLeafPolicy = true;
        opts.refereeRollout = true;
        auto dying = std::make_shared<DeathSampler>();
        OocGameContextModel dies(refereeRoot,path,dying,opts);
        std::mt19937_64 refereeRng(77);
        const auto death = dies.evaluateLeafWithOutcome(0,refereeRng);
        require(death.value == 0 && death.terminal && dying->calls == 1, "referee rollout ends at a death with 0");
        auto winning = std::make_shared<HorizonSampler>();
        OocGameContextModel wins(refereeRoot,path,winning,opts);
        const auto won = wins.evaluateLeafWithOutcome(0,refereeRng);
        std::cout<<"referee_rollout combats="<<winning->calls<<" value="<<won.value<<" terminal="<<won.terminal
                 <<" floor="<<(won.endpoint ? won.endpoint->floor : -1)<<'\n';
        require(won.terminal && (won.value == 0 || won.value == 1) && winning->calls > 5,
            "referee rollout plays past the combat horizon to a terminal");
        // The root referee (forked, so the model keeps its states and the parent's sampler is never called; a plain
        // model's horizon and constant leaf are ignored).
        OocAdapterOptions plain{true}; plain.leafCombats = 3; plain.constantLeaf = true; plain.uniformLeafPolicy = true;
        auto rootDeaths = std::make_shared<DeathSampler>();
        OocGameContextModel deathRoot(refereeRoot,path,rootDeaths,plain);
        const auto rootActions = deathRoot.legalActions(0);
        require(rootActions.size() >= 2, "referee fixture root has two actions");
        const auto storedBefore = deathRoot.storedStates();
        const auto refereed = deathRoot.refereeRootActions({rootActions[0].id, rootActions[1].id}, 2, 99);
        require(refereed.at("n") == 2 && refereed.at("actions").size() == 2 && deathRoot.storedStates() == storedBefore
            && rootDeaths->calls == 0, "root referee runs in a forked child");
        for (const auto &entry : refereed.at("actions").items())
            for (const auto &e : entry.value())
                require(e.at("value") == 0 && e.at("terminal") == true, "root referee ends at the sampled death");
        auto rootWins = std::make_shared<HorizonSampler>();
        OocGameContextModel winRoot(refereeRoot,path,rootWins,plain);
        const auto wonRoot = winRoot.refereeRootActions({winRoot.legalActions(0)[0].id}, 1, 99);
        for (const auto &entry : wonRoot.at("actions").items())
            for (const auto &e : entry.value())
                require(e.at("terminal") == true && (e.at("value") == 0 || e.at("value") == 1)
                    && !e.contains("actEnd"), "root referee ignores the horizon and the constant leaf");
        // STS_OOC_REFEREE_ACT_END: with intercepts of +-30 the act-end value is about 1 or 0 whatever the rollout's own
        // end; it reads X2-B at the act end and leaves the rollout (same streams, same values) unchanged.
        const auto actEndValues = [&](double intercept) {
            auto o = plain; o.refereeActEndCalibration = {intercept, intercept, intercept, intercept, 1};
            OocGameContextModel m(refereeRoot,path,std::make_shared<HorizonSampler>(),o);
            return m.refereeRootActions({m.legalActions(0)[0].id}, 2, 99).at("actions");
        };
        const auto high = actEndValues(30), low = actEndValues(-30);
        const auto &plainEntries = wonRoot.at("actions").begin().value();
        const auto &highEntries = high.begin().value(), &lowEntries = low.begin().value();
        require(highEntries.size() == 2 && lowEntries.size() == 2 && highEntries[0].at("value") == plainEntries[0].at("value")
            && highEntries[0].at("endFloor") == plainEntries[0].at("endFloor")
            && highEntries[1].at("value") == lowEntries[1].at("value"), "referee act-end note leaves the rollout unchanged");
        for (unsigned r = 0; r < 2; ++r)
            require(highEntries[r].at("actEnd").get<double>() > 0.999 && lowEntries[r].at("actEnd").get<double>() < 0.001,
                "referee act-end value is the calibrated X2-B at the act end");
        auto deathCal = plain; deathCal.refereeActEndCalibration = {30, 30, 30, 30, 1};
        OocGameContextModel deathActEnd(refereeRoot,path,std::make_shared<DeathSampler>(),deathCal);
        for (const auto &entry : deathActEnd.refereeRootActions({rootActions[0].id}, 2, 99).at("actions").items())
            for (const auto &e : entry.value())
                require(e.at("value") == 0 && e.at("actEnd") == 0, "a death before the act end is the act-end value");
        // STS_OOC_CAMPFIRE_PRICE: every legal root action gets n leaf values (here the constant leaf) and n act-end
        // values; the act-end rollout stops there (not terminal, HP noted), and a death before it scores 0.
        rejects([&] { OocGameContextModel m(refereeRoot,path,std::make_shared<HorizonSampler>(),plain); (void)m.priceRootActions(1, 99); });
        const auto price = [&](double intercept, std::shared_ptr<const CombatTransitionSampler> sampler) {
            auto o = plain; o.refereeActEndCalibration = {intercept, intercept, intercept, intercept, 1};
            OocGameContextModel m(refereeRoot,path,std::move(sampler),o);
            return m.priceRootActions(2, 99);
        };
        const auto priced = price(30, std::make_shared<HorizonSampler>());
        require(priced.at("n") == 2 && priced.at("actions").size() == rootActions.size(), "campfire price covers every root action");
        for (const auto &a : priced.at("actions")) {
            require(a.at("leaf").size() == 2 && a.at("actEnd").size() == 2 && a.contains("label") && a.contains("prior"),
                "campfire price rows");
            for (const auto &e : a.at("leaf")) require(e.at("value") == 0.5, "campfire price leaf is the search's leaf");
            for (const auto &e : a.at("actEnd"))
                require(e.at("value").get<double>() > 0.999 && e.at("terminal") == false && e.at("hp").size() == 2,
                    "campfire act-end price stops at the act end");
        }
        for (const auto &a : price(-30, std::make_shared<HorizonSampler>()).at("actions"))
            for (const auto &e : a.at("actEnd")) require(e.at("value").get<double>() < 0.001, "campfire act-end calibration");
        for (const auto &a : price(30, std::make_shared<DeathSampler>()).at("actions"))
            for (const auto &e : a.at("actEnd"))
                require(e.at("value") == 0 && e.at("terminal") == true, "campfire price: a death before the act end is 0");
        // STS_OOC_CAMPFIRE_PRICE_RECORDS / _ACT_END_ONLY: the act-end entries keep their values and add the start and
        // act-end public records; act-end-only drops the leaf rollouts and keeps the act-end streams.
        {
            auto o = plain; o.refereeActEndCalibration = {30, 30, 30, 30, 1}; o.refereeActEndRecords = true;
            OocGameContextModel m(refereeRoot,path,std::make_shared<HorizonSampler>(),o);
            const auto recorded = m.priceRootActions(2, 99, 0, true);
            require(recorded.at("actions").size() == priced.at("actions").size(), "price records cover the same actions");
            for (std::size_t i = 0; i < recorded.at("actions").size(); ++i) {
                const auto &a = recorded.at("actions")[i], &b = priced.at("actions")[i];
                require(!a.contains("leaf") && a.at("actEnd").size() == b.at("actEnd").size()
                    && a.contains("starts") && !a.at("starts").empty(), "act-end-only price rows with records");
                for (std::size_t r = 0; r < a.at("actEnd").size(); ++r) {
                    const auto &e = a.at("actEnd")[r];
                    require(e.at("value") == b.at("actEnd")[r].at("value") && e.at("endFloor") == b.at("actEnd")[r].at("endFloor"),
                        "price records leave the act-end values unchanged");
                    require(e.at("start").is_number_integer() && e.at("start").get<std::size_t>() < a.at("starts").size()
                        && e.at("endRecord").is_object()
                        && e.at("endRecord").at("obs.act").get<int>() > refereeRoot.act, "price records name start and act end");
                }
            }
            auto d = deathCal; d.refereeActEndRecords = true;
            OocGameContextModel dm(refereeRoot,path,std::make_shared<DeathSampler>(),d);
            for (const auto &a : dm.priceRootActions(2, 99, 0, true).at("actions"))
                for (const auto &e : a.at("actEnd"))
                    require(e.at("value") == 0 && !e.contains("endRecord"), "price records: a death has no act-end record");
        }
        // STS_OOC_CAMPFIRE_PRICE_TOP: only the top-K prior actions are priced, with the same streams as a full price.
        {
            auto o = plain; o.refereeActEndCalibration = {30, 30, 30, 30, 1};
            OocGameContextModel m(refereeRoot,path,std::make_shared<HorizonSampler>(),o);
            const auto top = m.priceRootActions(2, 99, 1);
            double best = -1;
            for (const auto &a : rootActions) best = std::max(best, a.prior);
            require(top.at("actions").size() == 1 && top.at("top") == 1 && top.at("legalActions") == rootActions.size()
                && top.at("actions")[0].at("prior").get<double>() == best, "campfire price top-K keeps the highest prior");
            for (const auto &a : priced.at("actions"))
                if (a.at("id") == top.at("actions")[0].at("id"))
                    require(a.at("leaf") == top.at("actions")[0].at("leaf"), "campfire price top-K keeps the streams");
        }
    }
    {
        // Observe RNG after every transition/evaluation without changing the
        // model contract, so full-search parity also covers the final stream.
        struct ObservedSearch final : OocGenerativeModel {
            OocGameContextModel adapter;
            std::vector<std::mt19937_64> rngStates;
            ObservedSearch(const GameContext &g, const PathHistory &p,
                    std::shared_ptr<const CombatTransitionSampler> sampler, OocAdapterOptions opts)
                : adapter(g,p,std::move(sampler),std::move(opts)) {}
            std::optional<double> terminalValue(OocStateId id) const override { return adapter.terminalValue(id); }
            bool isLeafBoundary(OocStateId id) const override { return adapter.isLeafBoundary(id); }
            std::vector<OocPlannerAction> legalActions(OocStateId id) const override { return adapter.legalActions(id); }
            OocStateId sampleSuccessor(OocStateId id,OocActionId action,std::mt19937_64 &rng) override {
                const auto child=adapter.sampleSuccessor(id,action,rng); rngStates.push_back(rng); return child;
            }
            double leafValue(OocStateId id) const override { return adapter.leafValue(id); }
            double evaluateLeaf(OocStateId id,std::mt19937_64 &rng) override {
                const auto value=adapter.evaluateLeaf(id,rng); rngStates.push_back(rng); return value;
            }
            OocLeafEvaluation evaluateLeafWithOutcome(OocStateId id,std::mt19937_64 &rng) override {
                const auto value=adapter.evaluateLeafWithOutcome(id,rng); rngStates.push_back(rng); return value;
            }
        };
        auto root=detachedCopy(gc);
        for (auto &row:root.map->nodes) for(auto &node:row) node.room=Room::MONSTER;
        OocAdapterOptions opts{true}; opts.leafCombats=3; opts.constantLeaf=true;
        opts.uniformLeafPolicy=true; opts.uniformPrior=true; opts.sampleNoncombat=true;
        auto plainSampler=std::make_shared<HorizonSampler>();
        auto capturedSampler=std::make_shared<HorizonSampler>();
        ObservedSearch plain(root,path,plainSampler,opts);
        std::uint64_t observations=0;
        opts.leafCaptureLimit=2;
        opts.leafObserver=[&](const OocLeafObservation &o) {
            ++observations;
            require(o.value == .5 && o.error.empty(),"controlled search leaf target");
        };
        ObservedSearch captured(root,path,capturedSampler,opts);
        OocMctsConfig config; config.seed=912;
        const auto control=OocMctsPlanner(config).search(plain,0,16);
        const auto treatment=OocMctsPlanner(config).search(captured,0,16);
        require(!control.aborted && !treatment.aborted && control.selectedAction == treatment.selectedAction
            && control.rootActions.size() == treatment.rootActions.size()
            && control.metrics.simulations == treatment.metrics.simulations
            && control.metrics.leafEvaluations == treatment.metrics.leafEvaluations
            && control.metrics.transitionSamples == treatment.metrics.transitionSamples
            && plain.rngStates == captured.rngStates && !plain.rngStates.empty()
            && plainSampler->calls == capturedSampler->calls
            && plain.adapter.combatSamples() == captured.adapter.combatSamples()
            && plain.adapter.continuationMetrics().imaginedCombats == captured.adapter.continuationMetrics().imaginedCombats
            && plain.adapter.continuationMetrics().projectionSteps == captured.adapter.continuationMetrics().projectionSteps
            && captured.adapter.observationError().empty() && observations == 2,
            "leaf observation preserves full search decisions, metrics, combat work and RNG");
        for(std::size_t i=0;i<control.rootActions.size();++i) {
            const auto &a=control.rootActions[i], &b=treatment.rootActions[i];
            require(a.id==b.id && a.prior==b.prior && a.visits==b.visits && a.q==b.q,
                "leaf observation preserves every root prior, visit count and Q exactly");
        }
        {
            // Exercise production selection and sink wiring together, using
            // the same bounded synthetic teacher as the model parity fixture.
            char directory[]="/tmp/sts-leaf-select-XXXXXX";
            require(mkdtemp(directory)!=nullptr,"leaf selection temp directory");
            const std::string capturePath=std::string(directory)+"/capture.jsonl";
            struct RestoreCapture {
                OocAdapterOptions options=liveOptions;
                OocMctsConfig config=liveConfig;
                std::unique_ptr<OocLeafCaptureSink> sink=std::move(liveLeafCapture);
                std::string path, directory;
                ~RestoreCapture() {
                    liveLeafCapture=std::move(sink);
                    liveOptions=std::move(options); liveConfig=std::move(config);
                    std::remove(path.c_str()); rmdir(directory.c_str());
                }
            } restore{liveOptions,liveConfig,std::move(liveLeafCapture),capturePath,directory};
            liveOptions=opts; liveOptions.leafObserver={}; liveConfig={};
            std::uint64_t plainSamples=0,capturedSamples=0;
            OocContinuationMetrics plainContinuation,capturedContinuation;
            auto plainTeacher=std::make_shared<HorizonSampler>();
            auto capturedTeacher=std::make_shared<HorizonSampler>();
            const auto plainResult=selectOocMctsAction(root,path,42,7,16,plainTeacher,
                plainSamples,&plainContinuation,nullptr);
            liveLeafCapture=std::make_unique<OocLeafCaptureSink>(capturePath,
                nlohmann::json{{"fixture","synthetic_horizon_sampler"}});
            const auto capturedResult=selectOocMctsAction(root,path,42,7,16,capturedTeacher,
                capturedSamples,&capturedContinuation,nullptr);
            require(!plainResult.aborted && !capturedResult.aborted
                && capturedResult.selectedAction.has_value()
                && plainResult.selectedAction==capturedResult.selectedAction
                && plainResult.metrics.simulations==capturedResult.metrics.simulations
                && plainSamples==capturedSamples && plainTeacher->calls==capturedTeacher->calls
                && plainContinuation.projectionSteps==capturedContinuation.projectionSteps,
                "production selection capture preserves result and teacher work");
            std::ifstream input(capturePath);
            std::string line;
            require(bool(std::getline(input,line)) && nlohmann::json::parse(line).at("type")=="header",
                "production selection capture header");
            require(bool(std::getline(input,line)),"production selection capture root row");
            const auto saved=nlohmann::json::parse(line);
            const auto &leaves=saved.at("leaves");
            const auto stride=saved.at("stride").get<std::uint64_t>();
            const auto calls=saved.at("leafCalls").get<std::uint64_t>();
            require(saved.at("runSeed")==42 && saved.at("decisionIndex")==7
                && saved.at("searchSeed")==oocMctsSearchSeed(42,7)
                && saved.at("aborted")==false && saved.at("observationError")==""
                && saved.at("selectedAction")==*capturedResult.selectedAction
                && saved.at("completedSimulations")==capturedResult.metrics.simulations
                && saved.at("requestedLeafCombats")==3 && stride==2 && calls>0
                && !leaves.empty() && leaves.size()==std::min<std::uint64_t>(8,1+(calls-1)/stride)
                && saved.at("sampledCalls")==leaves.size() && saved.at("validSamples")==leaves.size(),
                "production selection binds bounded sampled leaves to final successful root");
            for(std::size_t i=0;i<leaves.size();++i) {
                const auto &leaf=leaves[i];
                require(leaf.at("ordinal")==1+i*stride && leaf.at("target")==.5
                    && leaf.at("actualCombats")==3 && leaf.at("structurallyValidSample")==true
                    && leaf.at("inputError")=="" && leaf.at("evaluationError")==""
                    && leaf.at("input").at("schema")=="candidate-public-leaf-v1"
                    && leaf.at("input").at("ascension")==root.ascension
                    && !leaf.at("diagnostics").at("plannerRngBefore").get<std::string>().empty(),
                    "production selection captures exact target, candidate input and ordinal schedule");
            }
            require(!std::getline(input,line),"production selection emits one root row");
        }
        for(const auto outcome:{GameOutcome::PLAYER_LOSS,GameOutcome::PLAYER_VICTORY}) {
            auto terminalRoot=detachedCopy(root); terminalRoot.outcome=outcome; terminalRoot.act=4;
            bool seen=false;
            opts.leafObserver=[&](const OocLeafObservation &o) {
                seen=true;
                require(o.terminal && o.value == (outcome==GameOutcome::PLAYER_VICTORY ? 1.0 : 0.0)
                    && o.actualCombats==0 && o.projectionSteps==0 && o.error.empty(),
                    "terminal leaf has exact target without a fabricated continuation");
            };
            OocGameContextModel terminal(terminalRoot,path,{},opts);
            std::mt19937_64 terminalRng(912);
            terminal.evaluateLeafWithOutcome(0,terminalRng);
            require(seen && terminal.observationError().empty(),"terminal leaf observation succeeds");
        }
        bool sawUnsupported=false;
        opts.leafObserver=[&](const OocLeafObservation &o) {
            sawUnsupported=true;
            require(!o.value && o.error=="missing_sampler" && o.actualCombats==0,
                "unsupported leaf records a reason without a scalar target");
            throw std::runtime_error("abort observer sentinel");
        };
        OocGameContextModel unsupported(root,path,{},opts);
        std::mt19937_64 unsupportedRng(912);
        bool rethrown=false;
        try { unsupported.evaluateLeaf(0,unsupportedRng); }
        catch(const OocSearchUnsupported &error) { rethrown=std::string(error.what())=="missing_sampler"; }
        require(sawUnsupported && rethrown && unsupported.observationError()=="abort observer sentinel",
            "observer failure does not replace the original unsupported exception");
    }
    // Boss rollout: continue past map checkpoints to the act boss; win 1, death 0.
    struct BossOutcomeSampler final : CombatTransitionSampler {
        bool bossDies = false;
        mutable unsigned calls = 0, bossCalls = 0;
        CombatRuntimeSupport support(const GameContext &g, const CombatPredictorInputV1 &) const override {
            if (g.relics.has(RelicId::LIZARD_TAIL) && g.relics.getRelicValue(RelicId::LIZARD_TAIL) == 1)
                return {false,"active_unqualified_lizard"};
            return {true,"supported"};
        }
        CombatRuntimeSample sample(const GameContext &g,const CombatPredictorInputV1 &,std::mt19937_64 &) const override {
            ++calls;
            if (g.curRoom != Room::BOSS) return {CombatRuntimeSample::Outcome::VICTORY,captureCombatTransitionState(g)};
            ++bossCalls;
            return {bossDies ? CombatRuntimeSample::Outcome::DEATH : CombatRuntimeSample::Outcome::VICTORY,
                captureCombatTransitionState(g)};
        }
    };
    // Controlled A20 horizon: never stop at boss one, regardless of boss two's outcome.
    struct DoubleBossSampler final : CombatTransitionSampler {
        bool secondDies = false;
        mutable unsigned calls = 0;
        CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override {
            return {true,"supported"};
        }
        CombatRuntimeSample sample(const GameContext &g,const CombatPredictorInputV1 &,std::mt19937_64 &) const override {
            ++calls;
            return {secondDies && calls == 2 ? CombatRuntimeSample::Outcome::DEATH
                : CombatRuntimeSample::Outcome::VICTORY, captureCombatTransitionState(g)};
        }
    };
    for (const bool secondDies : {false,true}) {
        auto root = detachedCopy(gc);
        root.act = 3; root.ascension = 20; root.curRoom = Room::BOSS;
        root.screenState = ScreenState::BATTLE;
        root.boss = MonsterEncounter::TIME_EATER; root.secondBoss = MonsterEncounter::AWAKENED_ONE;
        root.info.encounter = root.boss;
        auto sampler = std::make_shared<DoubleBossSampler>(); sampler->secondDies = secondDies;
        root.regainControlAction = [sampler](GameContext &state) {
            if (sampler->calls == 1) {
                state.info.encounter = state.secondBoss; state.screenState = ScreenState::BATTLE;
            } else state.outcome = GameOutcome::PLAYER_VICTORY;
        };
        auto deps = defaultOocMctsDependencies(); deps.stopAfterAct = [] { return 3; };
        OocAdapterOptions opts{true}; opts.leafCombats = 3;
        OocGameContextModel projected(root,path,sampler,opts,deps);
        std::mt19937_64 rng(913);
        const auto result = projected.evaluateLeafWithOutcome(0,rng);
        require(result.terminal && result.value == (secondDies ? 0.0 : 1.0) && sampler->calls == 2,
            "A20 Act-3 horizon waits through the second boss death or victory");
    }
    for (int variant : {0,1,2}) {
        const bool bossDies = variant == 1, activeTail = variant == 2;
        auto bossRoot = detachedCopy(gc);
        for (auto &row : bossRoot.map->nodes) for (auto &node : row) node.room = Room::MONSTER;
        if (activeTail) { bossRoot.relics.remove(RelicId::LIZARD_TAIL); bossRoot.relics.add({RelicId::LIZARD_TAIL,1}); }
        auto sampler = std::make_shared<BossOutcomeSampler>(); sampler->bossDies = bossDies;
        OocAdapterOptions opts{true}; opts.bossRollout = true; opts.uniformLeafPolicy = true;
        OocGameContextModel projected(bossRoot,path,sampler,opts);
        std::mt19937_64 projectionRng(913);
        const auto before = test::oocStateFingerprint(bossRoot);
        const auto leaf = projected.evaluateLeafWithOutcome(0,projectionRng);
        require(leaf.value == (bossDies ? 0.0 : 1.0) && (!bossDies || leaf.terminal)
            && sampler->bossCalls == 1 && sampler->calls > 3
            && projected.continuationMetrics().imaginedCombats == sampler->calls + activeTail
            && test::oocStateFingerprint(bossRoot) == before
            && projected.continuationMetrics().supportReasons.count("bossrollout_lizard_spent") == activeTail,
            "boss rollout continues to the act boss and scores its outcome");
    }
    {
        // Boss-rollout target: a boss counts as beaten only after its fight.
        auto probe = detachedCopy(gc);
        const auto cleared = [&](int act, Room room, ScreenState screen, int y = 15) {
            probe.act = act; probe.curRoom = room; probe.screenState = screen; probe.curMapNodeY = y;
            return bossesCleared(probe);
        };
        require(cleared(1,Room::MONSTER,ScreenState::MAP_SCREEN) == 0
            && cleared(1,Room::BOSS,ScreenState::BATTLE) == 0
            && cleared(1,Room::BOSS,ScreenState::REWARDS) == 1
            && cleared(1,Room::BOSS_TREASURE,ScreenState::BOSS_RELIC_REWARDS) == 1
            && cleared(1,Room::BOSS_TREASURE,ScreenState::CARD_SELECT) == 1
            && cleared(2,Room::BOSS_TREASURE,ScreenState::MAP_SCREEN,-1) == 1
            && cleared(3,Room::BOSS_TREASURE,ScreenState::MAP_SCREEN,-1) == 2
            && cleared(2,Room::MONSTER,ScreenState::MAP_SCREEN) == 1
            && cleared(2,Room::BOSS,ScreenState::BATTLE) == 1
            && cleared(3,Room::BOSS,ScreenState::REWARDS) == 3,
            "boss rollout counts bosses beaten");
        auto nextAct = detachedCopy(gc);
        nextAct.curRoom = Room::BOSS_TREASURE; nextAct.curMapNodeY = 15; nextAct.transitionToAct(2);
        require(bossesCleared(nextAct) == 1 && nextAct.curRoom == Room::BOSS_TREASURE,
            "act start after a real transition counts only the previous boss");
    }
    {
        OocMctsConfig parsed; OocAdapterOptions opts{true};
        applyLiveControl("STS_OOC_MCTS_LEAF_VALUE","bossrollout",parsed,opts);
        require(opts.bossRollout && !opts.bossLeaf && !opts.screenLeaf,"boss rollout leaf parsed");
        applyLiveControl("STS_OOC_MCTS_LEAF_VALUE","native",parsed,opts);
        require(!opts.bossRollout,"native leaf clears boss rollout");
    }
    {
        // Inject the bounded-continuation exception after a genuine successful
        // adapter surrogate draw; isolate root-abort accounting from native exits.
        auto root=detachedCopy(gc);
        for (auto &row : root.map->nodes) for (auto &node : row) node.room=Room::MONSTER;
        auto sampler=std::make_shared<HorizonSampler>();
        OocGameContextModel adapter(root,path,sampler,{true});
        struct BoundModel final : OocGenerativeModel {
            OocGameContextModel &adapter;
            explicit BoundModel(OocGameContextModel &a):adapter(a) {}
            std::optional<double> terminalValue(OocStateId id) const override { return adapter.terminalValue(id); }
            bool isLeafBoundary(OocStateId id) const override { return id != 0 || adapter.isLeafBoundary(id); }
            std::vector<OocPlannerAction> legalActions(OocStateId id) const override { return adapter.legalActions(id); }
            OocStateId sampleSuccessor(OocStateId id,OocActionId a,std::mt19937_64 &r) override { return adapter.sampleSuccessor(id,a,r); }
            double leafValue(OocStateId) const override { throw OocSearchUnsupported("continuation_step_limit_1024"); }
        } bounded(adapter);
        OocMctsConfig config;
        const auto result=OocMctsPlanner(config).search(bounded,0,1);
        auto counters=adapter.continuationMetrics();
        recordSearchAbort(result,counters);
        const auto samples=adapter.combatSamples();
        require(result.aborted && !result.selectedAction && result.rootActions.empty()
            && result.abortReason=="continuation_step_limit_1024"
            && counters.continuationLimitAborts==1
            && counters.continuationReasons.at(result.abortReason)==1
            && counters.unsupportedCombats==0 && counters.supportReasons.empty()
            && counters.imaginedCombats==samples && samples==1 && sampler->calls==1,
            "continuation limit abort preserves honest successful combat and separate reason accounting");
    }
    {
        auto pending = detachedCopy(gc); pending.screenState = ScreenState::EVENT_SCREEN;
        pending.curEvent = Event::BIG_FISH; pending.info.hpAmount0 = 20; pending.info.hpAmount1 = 5;
        auto oracle = detachedCopy(pending);
        std::mt19937_64 oracleRng(919), projectionRng(919);
        oracleRng(); // Existing continuation agent seeding consumes one search draw.
        const auto actions = v4CandidateActions(oracle);
        require(v4DecisionSupported(oracle) && actions.size() > 1, "uniform event fixture legal alternatives");
        actions[std::uniform_int_distribution<std::size_t>(0,actions.size()-1)(oracleRng)].execute(oracle);
        ScumSearchAgent2 oracleAgent;
        for (int step=0; step<64 && oracle.screenState != ScreenState::MAP_SCREEN; ++step)
            runFullRunOocPolicyStep(oracle,oracleAgent,false,true);
        PathHistory oraclePath=path; oraclePath.update(oracle);
        const auto previousPath=t_curPath; t_curPath=&oraclePath;
        const double expected=vStateWinNative(oracle); t_curPath=previousPath;
        OocAdapterOptions opts{true}; opts.uniformLeafPolicy=true;
        OocGameContextModel projected(pending,path,{},opts);
        require(projected.evaluateLeaf(0,projectionRng)==expected,
            "uniform supported decision executes correct primitive and resolves checkpoint");
    }
    // A single unsupported combat invalidates the entire root; never choose
    // from partial Q, assign a scalar penalty, or call a real combat backend.
    fake->enabled=false;
    OocGameContextModel unsupportedRoot(combatRoot,path,fake,{true});
    const auto unsupportedBefore=test::oocStateFingerprint(unsupportedRoot.state(0));
    const auto samplesBeforeAbort=fake->sampleCalls;
    std::mt19937_64 adapterRng(77), untouchedRng(77);
    rejects([&] { unsupportedRoot.sampleSuccessor(0,sourceId(unsupportedRoot,restAction.bits),adapterRng); });
    require(unsupportedRoot.continuationMetrics().imaginedCombats==1
        && unsupportedRoot.continuationMetrics().unsupportedCombats==1
        && unsupportedRoot.continuationMetrics().supportReasons.at("fake unsupported")==1
        && fake->sampleCalls==samplesBeforeAbort && adapterRng==untouchedRng
        && test::oocStateFingerprint(unsupportedRoot.state(0))==unsupportedBefore,
        "unsupported input aborts before any draw/combat/value and preserves root");
    OocGameContextModel unsupportedPlanner(combatRoot,path,fake,{true});
    SingleEntryModel unsupportedEntry(unsupportedPlanner,sourceId(unsupportedPlanner,restAction.bits));
    const auto aborted=OocMctsPlanner().search(unsupportedEntry,0,128);
    require(aborted.aborted && !aborted.selectedAction && aborted.rootActions.empty()
        && aborted.metrics.simulations==0 && aborted.metrics.simulationAttempts==1
        && aborted.abortReason=="fake unsupported","unsupported root returns no partial action with counted attempt");
    // A surprise UNSUPPORTED sample uses the same whole-root contract.
    struct UnsupportedDraw final : CombatTransitionSampler {
        CombatRuntimeSupport support(const GameContext &,const CombatPredictorInputV1 &) const override { return {true,"supported"}; }
        CombatRuntimeSample sample(const GameContext &,const CombatPredictorInputV1 &,std::mt19937_64 &) const override { return {}; }
    };
    OocGameContextModel unsupportedDraw(combatRoot,path,std::make_shared<UnsupportedDraw>(),{true});
    SingleEntryModel unsupportedDrawEntry(unsupportedDraw,sourceId(unsupportedDraw,restAction.bits));
    const auto abortedDraw=OocMctsPlanner().search(unsupportedDrawEntry,0,128);
    require(abortedDraw.aborted && !abortedDraw.selectedAction
        && unsupportedDraw.continuationMetrics().supportReasons.at("sample_returned_unsupported")==1,
        "unsupported sample cannot escape into a BATTLE scalar leaf");
    // Even an optional configured leaf policy cannot bypass the surrogate.
    const bool beforeDisallow=sts::search::g_disallowImaginedCombat;
    {
        ImaginedScope scope;
        ScumSearchAgent2 forbiddenAgent; BattleContext forbiddenBattle;
        auto detachedBattle=detachedCopy(battle);
        rejects([&] { forbiddenAgent.playoutBattle(detachedBattle,forbiddenBattle); });
    }
    require(sts::search::g_disallowImaginedCombat==beforeDisallow,"surrogate-only guard restores real combat permission");
    OocGameContextModel deterministicOoc(ordinary,path,{}, {true});
    const auto deterministicId=deterministicOoc.sampleSuccessor(0,sourceId(deterministicOoc,ordinaryAction.bits),adapterRng);
    const auto rngBeforeCache=adapterRng;
    require(deterministicOoc.isDeterministicTransition(0,sourceId(deterministicOoc,ordinaryAction.bits))
        && deterministicOoc.sampleSuccessor(0,sourceId(deterministicOoc,ordinaryAction.bits),adapterRng)==deterministicId
        && adapterRng==rngBeforeCache,"deterministic OOC child reused without RNG draw");
    std::cout << "corrected_continuations reward_oracle=exact unsupported_root=V4 unsupported_sample=V4 native_imagination=forbidden deterministic_reuse=exact\n";
    // No fallback even if availability changes after construction.
    bool policyOk=g_oocStrategicTokNet.ok; g_oocStrategicTokNet.ok=false;
    rejects([&] { OocGameContextModel unavailable(gc,path); });
    g_oocStrategicTokNet.ok=policyOk;
    // Exercise the same live dispatch seam with a stateless lethal imagined
    // sampler. Every selected first-row map action must leave live combat pending.
    struct ImaginedDeath final : CombatTransitionSampler {
        CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override {
            return {true, "test supported"};
        }
        CombatRuntimeSample sample(const GameContext &, const CombatPredictorInputV1 &,
                                   std::mt19937_64 &) const override {
            return {CombatRuntimeSample::Outcome::DEATH, {}};
        }
    };
    struct LiveConfigScope {
        bool enabled = liveEnabled;
        std::uint64_t simulations = liveSimulations;
        std::shared_ptr<const CombatTransitionSampler> sampler = liveSampler;
        std::shared_ptr<const CombatTransitionSampler> samplerA20 = liveSamplerA20;
        sts::search::OocMctsConfig config = liveConfig;
        OocAdapterOptions options = liveOptions;
        ~LiveConfigScope() { liveEnabled=enabled; liveSimulations=simulations; liveSampler=sampler;
            liveSamplerA20=samplerA20; liveConfig=config; liveOptions=options; }
    } liveScope;
    liveSamplerA20.reset();
    auto live=GameContext(CharacterClass::IRONCLAD, 42, 0);
    live.screenState=ScreenState::MAP_SCREEN;
    live.curEvent=Event::INVALID;
    live.regainControlAction=[](GameContext &g) { g.screenState=ScreenState::MAP_SCREEN; };
    for (auto &node : live.map->nodes[0]) node.room=Room::MONSTER;
    PathHistory livePath; livePath.update(live);
    const auto before=test::oocStateFingerprint(live);
    const auto beforePath=livePath;
    LiveOocMctsMetrics offMetrics;
    liveEnabled=false; liveSampler.reset();
    require(!oocMctsPolicyStep(live,livePath,42,7,offMetrics)
        && offMetrics.decisions==1 && offMetrics.search.simulations==0
        && test::oocStateFingerprint(live)==before, "OFF dispatch has no search/model/RNG use");
    struct AlwaysUnsupported final : CombatTransitionSampler {
        CombatRuntimeSupport support(const GameContext &,const CombatPredictorInputV1 &) const override { return {false,"test unsupported"}; }
        CombatRuntimeSample sample(const GameContext &,const CombatPredictorInputV1 &,std::mt19937_64 &) const override {
            throw std::runtime_error("unsupported sampler must not draw");
        }
    };
    liveEnabled=true; liveSimulations=128; liveSampler=std::make_shared<AlwaysUnsupported>();
    LiveOocMctsMetrics unsupportedMetrics;
    require(!oocMctsPolicyStep(live,livePath,42,7,unsupportedMetrics)
        && unsupportedMetrics.fallback==1 && unsupportedMetrics.supportAborts==1
        && unsupportedMetrics.owned==0 && unsupportedMetrics.search.trivialRootBypasses==0
        && unsupportedMetrics.search.simulationAttempts==1
        && unsupportedMetrics.search.simulations==0 && unsupportedMetrics.continuation.unsupportedCombats==1
        && unsupportedMetrics.continuation.supportReasons.at("test unsupported")==1
        && test::oocStateFingerprint(live)==before && !sts::search::g_disallowImaginedCombat,
        "unsupported live search returns untouched decision to existing V4 with reconciled abort metrics");
    {
        // STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS: a refused combat is played by Silver, counted by reason,
        // on a redrawn future; the source state is untouched.
        auto fight=detachedCopy(live);
        fight.curRoom=Room::MONSTER;
        fight.enterBattle(MonsterEncounter::CULTIST);
        const auto fightBefore=test::oocStateFingerprint(fight);
        const auto input=captureCombatPredictorInput(fight,MonsterEncounter::CULTIST,0.0);
        const SilverFallbackCombatTransitionSampler fallback(std::make_shared<AlwaysUnsupported>(),64);
        const auto prepared=fallback.prepare(fight,input);
        std::mt19937_64 first(1),second(1);
        const auto a=prepared->sample(first), b=fallback.sample(fight,input,second);
        const auto reasons=fallback.takeReasons();
        require(prepared->support().supported && fallback.support(fight,input).supported
            && a.outcome!=CombatRuntimeSample::Outcome::UNSUPPORTED && a.outcome==b.outcome
            && a.rawPost.curHp==b.rawPost.curHp && reasons.size()==1 && reasons.at("test unsupported")==2
            && fallback.takeReasons().empty() && test::oocStateFingerprint(fight)==fightBefore
            && !sts::search::g_disallowImaginedCombat,
            "Silver fallback resolves refused combats deterministically per planner RNG and counts them");
        // STS_OOC_MCTS_ACT4_SILVER_SIMS alone: other refusals still abort; Act-4 combats skip the CTM.
        const SilverFallbackCombatTransitionSampler act4Only(std::make_shared<AlwaysUnsupported>(),0,16);
        require(!act4Only.support(fight,input).supported && !act4Only.prepare(fight,input)->support().supported
            && act4Only.sample(fight,input,first).outcome==CombatRuntimeSample::Outcome::UNSUPPORTED
            && act4Only.takeReasons().empty(), "Act-4 route leaves other refused combats to the abort path");
        auto heart=detachedCopy(live);
        heart.act=4; heart.floorNum=55;
        heart.curRoom=Room::BOSS;
        heart.enterBattle(MonsterEncounter::THE_HEART);
        const auto heartBefore=test::oocStateFingerprint(heart);
        const auto heartInput=captureCombatPredictorInput(heart,MonsterEncounter::THE_HEART,0.0);
        std::mt19937_64 third(2),fourth(2);
        const auto preparedHeart=act4Only.prepare(heart,heartInput);
        const auto h1=preparedHeart->sample(third), h2=act4Only.sample(heart,heartInput,fourth);
        const auto heartReasons=act4Only.takeReasons();
        require(preparedHeart->support().supported && act4Only.support(heart,heartInput).supported
            && h1.outcome!=CombatRuntimeSample::Outcome::UNSUPPORTED && h1.outcome==h2.outcome
            && h1.rawPost.curHp==h2.rawPost.curHp && heartReasons.size()==1 && heartReasons.at("act4_silver")==2
            && test::oocStateFingerprint(heart)==heartBefore && !sts::search::g_disallowImaginedCombat,
            "Act-4 route plays the Heart with Silver and never asks the CTM");
    }
    auto sole=detachedCopy(live);
    int firstNode=-1;
    for (auto &node : sole.map->nodes[0]) {
        if (firstNode < 0 && node.edgeCount > 0) firstNode=node.x;
        else node.edgeCount=0;
    }
    PathHistory solePath; solePath.update(sole);
    const auto soleCandidates=v4CandidateActions(sole);
    require(soleCandidates.size()==1,"sole map candidate fixture");
    OocGameContextModel soleModel(sole,solePath,liveSampler,liveOptions);
    const auto soleAction=soleModel.soleLegalAction(0);
    const auto soleBypass=searchWithSoleRootShortcut(soleModel,liveConfig,soleAction,128);
    require(soleAction && soleBypass.selectedAction==soleAction && !soleBypass.aborted
        && soleBypass.metrics.trivialRootBypasses==1 && soleBypass.metrics.simulations==0
        && soleBypass.metrics.simulationAttempts==0 && soleBypass.metrics.transitionSamples==0
        && soleBypass.metrics.leafEvaluations==0 && soleModel.combatSamples()==0
        && soleBypass.rootActions.size()==1 && soleBypass.rootActions[0].prior==1.0
        && soleBypass.rootActions[0].visits==0,
        "sole map root bypasses unsupported hypothetical continuation");
    auto profileConfig = liveConfig;
    profileConfig.profileSearch = true;
    const auto profiledSole = searchWithSoleRootShortcut(soleModel, profileConfig, soleAction, 128);
    require(profiledSole.selectedAction == soleBypass.selectedAction
        && profiledSole.metrics.trivialRootBypasses == 1
        && profiledSole.metrics.simulationAttempts == 0
        && profiledSole.metrics.expandedActionHistogram.empty(),
        "branch profiling preserves sole-root bypass and zero work");
    auto soleWithPotions=detachedCopy(sole);
    soleWithPotions.potions[0]=Potion::FIRE_POTION;
    soleWithPotions.potionCount=1;
    OocGameContextModel potionModel(soleWithPotions,solePath,liveSampler,liveOptions);
    const auto potionAction=potionModel.soleLegalAction(0);
    const auto potionBypass=searchWithSoleRootShortcut(potionModel,liveConfig,potionAction,128);
    require(potionAction && potionBypass.selectedAction==potionAction
        && potionBypass.metrics.trivialRootBypasses==1
        && potionBypass.metrics.simulationAttempts==0 && potionModel.combatSamples()==0,
        "held potion does not create a competing standalone discard action");
    auto observedConfig=liveConfig;
    observedConfig.observeRootLock=true;
    OocGameContextModel observedSole(sole,solePath,liveSampler,liveOptions);
    const auto observedSearch=searchWithSoleRootShortcut(observedSole,observedConfig,
        observedSole.soleLegalAction(0),128);
    require(observedSearch.metrics.trivialRootBypasses==0
        && observedSearch.metrics.simulationAttempts>0,
        "root-lock observer searches a forced root");
    auto checkpointConfig=liveConfig;
    checkpointConfig.rootCheckpointSimulations={1};
    OocGameContextModel checkpointSole(sole,solePath,liveSampler,liveOptions);
    const auto checkpointSearch=searchWithSoleRootShortcut(checkpointSole,checkpointConfig,
        checkpointSole.soleLegalAction(0),128);
    require(checkpointSearch.metrics.trivialRootBypasses==0
        && checkpointSearch.metrics.simulationAttempts>0,
        "explicit root checkpoint searches a forced root");
    const auto soleSearch=OocMctsPlanner(liveConfig).search(soleModel,0,128);
    require(soleSearch.aborted && soleSearch.metrics.simulationAttempts==1,
        "normal sole-action search aborts after entering unsupported combat");
    auto solePrimitive=detachedCopy(sole), soleFallback=detachedCopy(sole);
    soleCandidates.front().execute(solePrimitive);
    ScumSearchAgent2 soleAgent;
    runFullRunOocPolicyStep(soleFallback,soleAgent,false,true);
    require(test::oocStateFingerprint(soleFallback)==test::oocStateFingerprint(solePrimitive),
        "sole candidate equals original whole-root fallback primitive including live RNG");
    LiveOocMctsMetrics soleMetrics;
    const auto soleBefore=test::oocStateFingerprint(sole);
    require(oocMctsPolicyStep(sole,solePath,42,7,soleMetrics)
        && soleMetrics.search.trivialRootBypasses==1 && soleMetrics.search.simulations==0
        && soleMetrics.search.simulationAttempts==0 && soleMetrics.search.transitionSamples==0
        && soleMetrics.search.leafEvaluations==0 && soleMetrics.combatSamples==0
        && soleMetrics.supportAborts==0 && soleMetrics.fallback==0 && soleMetrics.owned==1
        && test::oocStateFingerprint(sole)==test::oocStateFingerprint(solePrimitive)
        && test::oocStateFingerprint(sole)!=soleBefore,
        "sole map root executes its exact primitive without search or fallback");

    auto makeRewardRoot = [] {
        auto root = GameContext(CharacterClass::IRONCLAD, 84321, 0);
        root.screenState = ScreenState::REWARDS;
        root.info.rewardsContainer.clear();
        root.info.rewardsContainer.addGold(25);
        root.regainControlAction = [](GameContext &g) {
            g.screenState = ScreenState::MAP_SCREEN;
            g.regainControlAction = nullptr;
        };
        return root;
    };
    liveEnabled = true;
    liveSimulations = 128;
    liveSampler = std::make_shared<AlwaysUnsupported>();
    const auto optionsBeforeGoldRoots = liveOptions;
    liveOptions = {};
    auto goldOnly = makeRewardRoot();
    const int goldOnlyBefore = goldOnly.gold;
    PathHistory goldOnlyPath;
    goldOnlyPath.update(goldOnly);
    LiveOocMctsMetrics goldOnlyMetrics;
    const bool goldOnlyHandled = oocMctsPolicyStep(goldOnly, goldOnlyPath, 42, 9, goldOnlyMetrics);
    if (!(goldOnlyHandled && goldOnly.gold == goldOnlyBefore + 25
            && goldOnly.info.rewardsContainer.goldRewardCount == 0
            && goldOnly.screenState == ScreenState::MAP_SCREEN
            && goldOnlyMetrics.search.trivialRootBypasses == 1
            && goldOnlyMetrics.search.simulations == 0
            && goldOnlyMetrics.search.simulationAttempts == 0))
        throw std::runtime_error("live native gold-only root: handled=" + std::to_string(goldOnlyHandled)
            + " gold=" + std::to_string(goldOnly.gold)
            + " remaining=" + std::to_string(goldOnly.info.rewardsContainer.goldRewardCount)
            + " screen=" + std::to_string(int(goldOnly.screenState))
            + " bypass=" + std::to_string(goldOnlyMetrics.search.trivialRootBypasses)
            + " simulations=" + std::to_string(goldOnlyMetrics.search.simulations)
            + " fallback=" + std::to_string(goldOnlyMetrics.fallback));

    auto goldAndCard = makeRewardRoot();
    const int goldAndCardBefore = goldAndCard.gold;
    const int goldAndCardDeckBefore = goldAndCard.deck.size();
    CardReward meaningful;
    meaningful.push_back(Card(CardId::BASH));
    goldAndCard.info.rewardsContainer.addCardReward(meaningful);
    const auto goldAndCardActions = enumerateOocSemanticPrimitiveBindings(goldAndCard);
    const auto cardAction = std::find_if(goldAndCardActions.bindings.begin(), goldAndCardActions.bindings.end(),
        [](const auto &binding) {
            return binding.semantic.effect == OocSemanticEffect::TAKE_CARD;
        });
    require(cardAction != goldAndCardActions.bindings.end(), "gold plus card fixture lacks card action");
    liveOptions.rootPrimitiveBits = std::set<std::uint32_t>{cardAction->primitiveBits};
    PathHistory goldAndCardPath;
    goldAndCardPath.update(goldAndCard);
    LiveOocMctsMetrics goldAndCardMetrics;
    const bool goldAndCardHandled = oocMctsPolicyStep(goldAndCard, goldAndCardPath, 42, 10, goldAndCardMetrics);
    const bool cardAdded = goldAndCard.deck.size() == goldAndCardDeckBefore + 1;
    const auto remainingSemantic = enumerateOocSemanticActions(goldAndCard);
    const bool goldCandidateRemains = std::any_of(remainingSemantic.actions.begin(),
        remainingSemantic.actions.end(), [](const auto &action) {
            return action.effect == OocSemanticEffect::TAKE_GOLD;
        });
    if (!(goldAndCardHandled && goldAndCard.gold == goldAndCardBefore + 25
            && goldAndCard.info.rewardsContainer.goldRewardCount == 0
            && goldAndCard.screenState == ScreenState::MAP_SCREEN && cardAdded
            && goldAndCard.info.rewardsContainer.cardRewardCount == 0 && !goldCandidateRemains
            && goldAndCardMetrics.search.trivialRootBypasses == 1
            && goldAndCardMetrics.search.simulations == 0))
        throw std::runtime_error("live native gold plus card root: handled=" + std::to_string(goldAndCardHandled)
            + " gold=" + std::to_string(goldAndCard.gold)
            + " before=" + std::to_string(goldAndCardBefore)
            + " goldLeft=" + std::to_string(goldAndCard.info.rewardsContainer.goldRewardCount)
            + " screen=" + std::to_string(int(goldAndCard.screenState))
            + " cardAdded=" + std::to_string(cardAdded)
            + " bypass=" + std::to_string(goldAndCardMetrics.search.trivialRootBypasses)
            + " sims=" + std::to_string(goldAndCardMetrics.search.simulations)
            + " fallback=" + std::to_string(goldAndCardMetrics.fallback));

    // STS_OOC_MCTS_TREE_RULES: gold and a potion with belt space are taken
    // before the root, so only the card choice remains; off keeps both.
    for (const bool rules : {false, true}) {
        auto rewardRoot = makeRewardRoot();
        rewardRoot.info.rewardsContainer.addPotion(Potion::FIRE_POTION);
        CardReward cards;
        cards.push_back(Card(CardId::BASH));
        cards.push_back(Card(CardId::CLEAVE));
        rewardRoot.info.rewardsContainer.addCardReward(cards);
        PathHistory rewardPath;
        rewardPath.update(rewardRoot);
        OocAdapterOptions ruleOptions;
        ruleOptions.treeRules = rules;
        OocGameContextModel rewardModel(rewardRoot, rewardPath, {}, ruleOptions);
        bool goldOrPotion = false;
        for (const auto &a : rewardModel.legalActions(0)) {
            const auto effect = rewardModel.candidate(0, a.id).semantic->effect;
            goldOrPotion |= effect == OocSemanticEffect::TAKE_GOLD || effect == OocSemanticEffect::TAKE_POTION;
        }
        require(goldOrPotion != rules && (rewardModel.state(0).potionCount == (rules ? 1 : 0)),
            "tree rules take gold and a potion with belt space before the root");
    }
    // STS_OOC_MCTS_POTION_KEEP_PRIOR: a full belt whose potions all outrank the reward (the rule
    // declines) gives the uniform root discard candidates; the option ranks them by keep value,
    // all below "Leave rewards", and leaves other candidates flat.
    for (const bool keepPrior : {false, true}) {
        auto rewardRoot = makeRewardRoot();
        rewardRoot.info.rewardsContainer.addPotion(Potion::ELIXIR_POTION);
        const Potion held[] = {Potion::BLOOD_POTION, Potion::HEART_OF_IRON, Potion::FRUIT_JUICE};
        rewardRoot.potionCount = 0;
        for (int slot = 0; slot < rewardRoot.potionCapacity; ++slot) {
            rewardRoot.potions[slot] = held[slot % 3]; ++rewardRoot.potionCount;
        }
        PathHistory rewardPath;
        rewardPath.update(rewardRoot);
        OocAdapterOptions keepOptions;
        keepOptions.potionKeepPrior = keepPrior;
        OocGameContextModel rewardModel(rewardRoot, rewardPath, {}, keepOptions);
        std::map<Potion, double> discard;
        double leave = -1, other = -1;
        bool otherFlat = true;
        for (const auto &a : rewardModel.legalActions(0)) {
            const auto &c = rewardModel.candidate(0, a.id);
            if (c.semantic->effect == OocSemanticEffect::DISCARD_POTION)
                discard[rewardRoot.potions[c.primitive.getIdx1()]] = a.prior;
            else if (c.semantic->effect == OocSemanticEffect::LEAVE_REWARDS) leave = a.prior;
            else { otherFlat &= other < 0 || std::abs(other - a.prior) < 1e-12; other = a.prior; }
        }
        require(discard.size() == 3 && leave > 0 && otherFlat, "potion keep prior fixture");
        const double ratio = discard.at(Potion::HEART_OF_IRON) / leave;
        if (!keepPrior)
            require(std::abs(ratio - 1) < 1e-12 && std::abs(discard.at(Potion::BLOOD_POTION) - leave) < 1e-12,
                "without the potion keep prior the discard root stays uniform");
        else
            require(std::abs(ratio - std::exp((47.0 - 666.0) / 100.0)) < 1e-9
                // A higher keep rank gets a lower discard prior (Blood's rank
                // depends on STS_POTION_KEEP_BLOOD_REFIT).
                && std::all_of(std::begin(held), std::end(held), [&](Potion a) {
                       return std::all_of(std::begin(held), std::end(held), [&](Potion b) {
                           return sts::search::potionKeepRank(a) <= sts::search::potionKeepRank(b)
                               || discard.at(a) < discard.at(b);
                       });
                   })
                && (other < 0 || std::abs(other - leave) < 1e-12),
                "potion keep prior ranks discards by keep value below leave");
    }
    {
        OocSemanticAction first{OocSemanticEffect::BOTTLE_CARD, OocSemanticSource::SELECTOR,
            OocSelectorTarget{CardSelectScreenType::BOTTLE, 1, 0, OocCardTarget{CardId::DEFEND_RED, 0, false, -1, 0}}};
        auto second = first;
        std::get<OocCardTarget>(std::get<OocSelectorTarget>(second.target).card).occurrence = 1;
        const auto probe = makeRewardRoot();
        require(mctsChoiceKey(first, probe, false) != mctsChoiceKey(second, probe, false)
            && mctsChoiceKey(first, probe, true) == mctsChoiceKey(second, probe, true),
            "tree rules make copies of one card a single bottle choice");
    }
    // A reward screen holding only a key is left by the rule step unless keys
    // are collected; then the key stays for the chain's free-reward step.
    for (const bool keys : {false, true}) {
        auto keyRoot = makeRewardRoot();
        keyRoot.info.rewardsContainer.clear();
        keyRoot.info.rewardsContainer.emeraldKey = true;
        const bool savedKeys = g_collectKeys;
        g_collectKeys = keys;
        const bool stepped = oocTreeRuleStep(keyRoot);
        g_collectKeys = savedKeys;
        require(stepped && (!keys || keyRoot.greenKey),
            "tree rules collect a required key, or leave it when keys are off");
    }
    liveOptions = optionsBeforeGoldRoots;

    // Wheel has one legal primitive, but its existing fallback calls stepRandom:
    // choosing from a singleton still advances ScumSearchAgent2::rng.
    auto wheel=detachedCopy(sole);
    wheel.screenState=ScreenState::EVENT_SCREEN; wheel.curEvent=Event::WHEEL_OF_CHANGE;
    for (unsigned wheelSeed=0;wheelSeed<128;++wheelSeed) {
        wheel.miscRng=Random(wheelSeed);
        auto probe=wheel.miscRng;
        if (probe.random(5)==0) break; // gold, then the normal map callback
    }
    auto wheelRoll=wheel.miscRng;
    require(wheelRoll.random(5)==0,"wheel fixture deterministic gold outcome");
    PathHistory wheelPath; wheelPath.update(wheel);
    const auto wheelCandidates=v4CandidateActions(wheel);
    require(wheelCandidates.size()==1,"sole wheel candidate fixture");
    const auto savedEarlyStop=liveConfig.allowUnqualifiedRootStop;
    liveConfig.allowUnqualifiedRootStop=false;
    OocGameContextModel wheelModel(wheel,wheelPath,liveSampler,liveOptions);
    const auto wheelAction=wheelModel.soleLegalAction(0);
    const auto wheelBypass=searchWithSoleRootShortcut(wheelModel,liveConfig,wheelAction,128);
    require(wheelAction && wheelBypass.selectedAction==wheelAction
        && wheelBypass.metrics.trivialRootBypasses==1
        && wheelBypass.metrics.simulations==0 && wheelBypass.metrics.simulationAttempts==0
        && wheelBypass.metrics.transitionSamples==0 && wheelBypass.metrics.leafEvaluations==0
        && wheelModel.combatSamples()==0,
        "sole wheel semantic action bypasses unsupported hypothetical continuation");
    const auto wheelSearch=OocMctsPlanner(liveConfig).search(wheelModel,0,128);
    require(!wheelModel.searchGuaranteedNonAborting() && wheelSearch.aborted
        && wheelSearch.metrics.simulationAttempts>0,
        "old sole wheel search reaches unsupported combat and aborts");
    auto wheelPrimitive=detachedCopy(wheel), wheelOracle=detachedCopy(wheel);
    wheelCandidates.front().execute(wheelPrimitive);
    ScumSearchAgent2 wheelAgent, wheelOracleAgent;
    wheelAgent.rng.seed(20260914); wheelOracleAgent.rng=wheelAgent.rng;
    const auto agentBefore=wheelAgent.rng;
    runFullRunOocPolicyStep(wheelOracle,wheelOracleAgent,false,true);
    require(wheelOracleAgent.rng!=agentBefore
        && test::oocStateFingerprint(wheelOracle)==test::oocStateFingerprint(wheelPrimitive),
        "same sole wheel primitive hides a fallback agent RNG draw");
    const auto wheelBefore=test::oocStateFingerprint(wheel);
    LiveOocMctsMetrics wheelMetrics;
    require(oocMctsPolicyStep(wheel,wheelPath,42,7,wheelMetrics)
        && wheelMetrics.search.trivialRootBypasses==1 && wheelMetrics.supportAborts==0
        && wheelMetrics.fallback==0 && wheelMetrics.owned==1
        && wheelMetrics.search.simulations==0 && wheelMetrics.search.simulationAttempts==0
        && wheelMetrics.search.transitionSamples==0 && wheelMetrics.search.leafEvaluations==0
        && wheelMetrics.combatSamples==0 && wheelAgent.rng==agentBefore
        && test::oocStateFingerprint(wheel)==test::oocStateFingerprint(wheelPrimitive)
        && test::oocStateFingerprint(wheel)!=wheelBefore,
        "sole wheel root executes its exact action without hypothetical fallback");
    liveConfig.allowUnqualifiedRootStop=savedEarlyStop;
    struct QualifiedSoleRoot final : OocGenerativeModel {
        bool searchGuaranteedNonAborting() const override { return true; }
        std::optional<double> terminalValue(OocStateId) const override { return {}; }
        std::vector<OocPlannerAction> legalActions(OocStateId) const override { return {{7,1}}; }
        OocStateId sampleSuccessor(OocStateId,OocActionId,std::mt19937_64 &) override { ++draws; return 1; }
        double leafValue(OocStateId) const override { return .5; }
        unsigned draws=0;
    } qualifiedSole;
    const auto qualifiedBypass=searchWithSoleRootShortcut(qualifiedSole,liveConfig,7,128);
    require(qualifiedSole.searchGuaranteedNonAborting() && qualifiedBypass.selectedAction==7
        && qualifiedBypass.metrics.trivialRootBypasses==1 && qualifiedBypass.metrics.simulations==0
        && qualifiedBypass.metrics.simulationAttempts==0 && qualifiedSole.draws==0,
        "explicitly non-aborting sole model remains eligible for zero-simulation bypass");
    auto fallbackLive=detachedCopy(live), fallbackOracle=detachedCopy(live);
    ScumSearchAgent2 fallbackLiveAgent,fallbackOracleAgent;
    runFullRunOocPolicyStep(fallbackLive,fallbackLiveAgent,false,true);
    runFullRunOocPolicyStep(fallbackOracle,fallbackOracleAgent,false,true);
    require(test::oocStateFingerprint(fallbackLive)==test::oocStateFingerprint(fallbackOracle),
        "unsupported combat root uses unchanged V4 fallback primitive");
    auto lethal=std::make_shared<ImaginedDeath>();
    std::uint64_t firstSamples=0, repeatedSamples=0;
    const auto first=selectOocMctsAction(live,livePath,42,7,128,lethal,firstSamples);
    const auto second=selectOocMctsAction(live,livePath,42,7,128,lethal,repeatedSamples);
    require(test::oocStateFingerprint(live)==before
        && livePath.roomVisits==beforePath.roomVisits && livePath.lastNodeKey==beforePath.lastNodeKey,
        "live search isolates whole GameContext/map/RNG/PathHistory");
    require(first.selectedAction && first.selectedAction==second.selectedAction
        && firstSamples>0 && firstSamples==repeatedSamples
        && first.rootActions.size()==second.rootActions.size(), "deterministic live selection/samples");
    for (std::size_t i=0;i<first.rootActions.size();++i) {
        const auto &a=first.rootActions[i], &b=second.rootActions[i];
        require(a.id==b.id && a.prior==b.prior && a.visits==b.visits && a.q==b.q,
            "deterministic live root statistics");
    }
    require(oocMctsSearchSeed(42,7)==oocMctsSearchSeed(42,7)
        && oocMctsSearchSeed(42,7)!=oocMctsSearchSeed(42,8), "stable indexed search RNG");
    std::uint64_t fullBudgetHits=0;
    bool fullBudgetNested=true;
    for (std::uint64_t i=0;i<20000;++i) {
        const bool quarter=oocMctsFullBudgetRoot(42,i,.25);
        fullBudgetHits+=quarter;
        fullBudgetNested=fullBudgetNested && (!quarter || oocMctsFullBudgetRoot(42,i,.5))
            && oocMctsFullBudgetRoot(42,i,1.0) && quarter==oocMctsFullBudgetRoot(42,i,.25);
    }
    require(fullBudgetHits>4700 && fullBudgetHits<5300 && fullBudgetNested,
        "full-budget roots: stable, nested, about the requested fraction");
    std::uint64_t stopSamples=0, fullSamples=0;
    const auto savedRootStop=liveConfig.allowUnqualifiedRootStop;
    liveConfig.allowUnqualifiedRootStop=true;   // the live default
    const auto stopped=selectOocMctsAction(live,livePath,42,7,512,lethal,stopSamples);
    const auto full=selectOocMctsAction(live,livePath,42,7,512,lethal,fullSamples,nullptr,nullptr,nullptr,true);
    liveConfig.allowUnqualifiedRootStop=savedRootStop;
    require(stopped.metrics.earlyStopLockedRoot && stopped.metrics.simulations<512
        && !full.aborted && full.metrics.simulations==512 && !full.metrics.earlyStopLockedRoot
        && full.selectedAction==stopped.selectedAction
        && test::oocStateFingerprint(live)==before,
        "full-budget root disables the early stop the default search takes");
    {   // Exploration options: deterministic per (run seed, decision), clean reported priors, legal plays.
        liveRootNoiseFraction=.25; liveRootNoiseAlpha=.3;
        std::uint64_t n1=0, n2=0;
        const auto noised=selectOocMctsAction(live,livePath,42,7,128,lethal,n1,nullptr,nullptr,nullptr,false,true);
        const auto noisedAgain=selectOocMctsAction(live,livePath,42,7,128,lethal,n2,nullptr,nullptr,nullptr,false,true);
        liveRootNoiseFraction=0;
        bool same=noised.rootActions.size()==first.rootActions.size()
            && noised.selectedAction==noisedAgain.selectedAction && n1==n2, moved=false;
        for (std::size_t i=0;same && i<noised.rootActions.size();++i) {
            same=noised.rootActions[i].prior==first.rootActions[i].prior
                && noised.rootActions[i].visits==noisedAgain.rootActions[i].visits;
            moved=moved || noised.rootActions[i].visits!=first.rootActions[i].visits;
        }
        require(same && moved && test::oocStateFingerprint(live)==before,
            "root noise: deterministic, reported priors stay clean, visits change");
        livePlaySampleFloor=100; livePlaySampleTemperature=1;
        std::uint64_t s1=0, s2=0;
        const auto sampled=selectOocMctsAction(live,livePath,42,7,128,lethal,s1,nullptr,nullptr,nullptr,false,true);
        const auto sampledAgain=selectOocMctsAction(live,livePath,42,7,128,lethal,s2,nullptr,nullptr,nullptr,false,true);
        livePlaySampleFloor=-1;
        const auto played=std::find_if(sampled.rootActions.begin(),sampled.rootActions.end(),
            [&](const auto &a) { return sampled.selectedAction && a.id==*sampled.selectedAction; });
        require(sampled.selectedAction==sampledAgain.selectedAction && played!=sampled.rootActions.end()
            && played->visits>0 && !played->pruned && test::oocStateFingerprint(live)==before,
            "play sampling: deterministic, plays a visited unpruned root action");
    }
    auto liveExpected=detachedCopy(live);
    const auto liveCandidates=v4CandidateActions(liveExpected);
    const auto selected=std::find_if(liveCandidates.begin(),liveCandidates.end(),
        [&](auto a) { return a.bits==*first.selectedAction; });
    require(selected!=liveCandidates.end(), "selected live candidate exists");
    selected->execute(liveExpected);
    liveEnabled=true; liveSimulations=128; liveSampler=lethal;
    LiveOocMctsMetrics liveMetrics;
    require(oocMctsPolicyStep(live,livePath,42,7,liveMetrics)
        && test::oocStateFingerprint(live)==test::oocStateFingerprint(liveExpected),
        "live execution exactly one primitive, no imagined successor transfer");
    require(live.screenState==ScreenState::BATTLE && live.outcome==GameOutcome::UNDECIDED
        && liveMetrics.combatSamples>0 && liveMetrics.owned==1
        && liveMetrics.decisions==1 && liveMetrics.fallback==0
        && liveMetrics.search.simulations>0
        && liveMetrics.search.simulations+liveMetrics.search.savedSimulations==128,
        "real combat remains pending despite imagined death and visit-lock stopping");
    // Real battle entry dispatches ordinary BattleContext initialization.
    BattleContext pending; pending.init(live);
    require(pending.outcome==Outcome::UNDECIDED && pending.player.curHp==live.curHp,
        "ordinary real battle initializes after selected action");
    auto uncovered=GameContext(CharacterClass::IRONCLAD,42,0);
    uncovered.regainControlAction=[](GameContext &g) { g.screenState=ScreenState::MAP_SCREEN; };
    uncovered.openCardSelectScreen(CardSelectScreenType::REMOVE,1);
    uncovered.info.toSelectCount=0; // Deliberately incomplete semantic enumeration.
    const auto uncoveredBefore=test::oocStateFingerprint(uncovered);
    auto fallbackExpected=detachedCopy(uncovered);
    LiveOocMctsMetrics fallbackMetrics;
    require(!oocMctsPolicyStep(uncovered,livePath,42,8,fallbackMetrics)
        && fallbackMetrics.fallback==1 && fallbackMetrics.owned==0
        && fallbackMetrics.search.simulations==0
        && test::oocStateFingerprint(uncovered)==uncoveredBefore, "unsupported live root falls back unchanged");
    ScumSearchAgent2 fallbackAgent, expectedAgent;
    runFullRunOocPolicyStep(uncovered,fallbackAgent,false,true);
    runFullRunOocPolicyStep(fallbackExpected,expectedAgent,false,true);
    require(test::oocStateFingerprint(uncovered)==test::oocStateFingerprint(fallbackExpected),
        "unsupported root uses identical existing policy chain");
    auto multipleGold=detachedCopy(reward);
    multipleGold.info.rewardsContainer.goldRewardCount=2;
    multipleGold.info.rewardsContainer.gold[0]=12;
    multipleGold.info.rewardsContainer.gold[1]=13;
    OocGameContextModel duplicateRoot(multipleGold,livePath,lethal);
    require(!duplicateRoot.isLeafBoundary(0), "multiple-gold normalization must retain reward continuation");
    const auto duplicateActions=duplicateRoot.legalActions(0);
    for (const auto action : duplicateActions) {
        const auto &candidate=duplicateRoot.candidate(0,action.id);
        require(!candidate.semantic || candidate.semantic->effect!=OocSemanticEffect::TAKE_GOLD,
            "multiple-gold normalization left TAKE_GOLD in the candidate set");
    }
    auto goldOnlyFixture=multipleGold;
    goldOnlyFixture.info.rewardsContainer.cardRewardCount=0;
    goldOnlyFixture.info.rewardsContainer.relicCount=0;
    goldOnlyFixture.info.rewardsContainer.potionCount=0;
    OocGameContextModel goldOnlyRoot(goldOnlyFixture,livePath,lethal);
    const auto goldOnlyActions=goldOnlyRoot.legalActions(0);
    require(goldOnlyActions.size()==1 && goldOnlyActions.front().prior==1,
        "gold-only normalization must expose one leave-rewards action");
    const auto &goldOnlyCandidate=goldOnlyRoot.candidate(0,goldOnlyActions.front().id);
    require(goldOnlyCandidate.semantic
            && goldOnlyCandidate.semantic->effect==OocSemanticEffect::LEAVE_REWARDS,
        "gold-only normalization exposed a non-leave reward action");
    std::cout<<"PASS live OOC MCTS OFF/isolation/execution/real-combat/fallback/determinism\n";
    // Opt-in captured-model microbenchmark. Runs only detached search states;
    // this is not a gameplay cohort or a decision-quality experiment.
    if (const char *modelPath=std::getenv("STS_OOC_MCTS_MICROBENCH_MODEL")) {
        auto native=std::make_shared<NativeCombatTransitionSampler>(modelPath);
        struct ReferenceSampler final : CombatTransitionSampler {
            std::shared_ptr<const NativeCombatTransitionSampler> native;
            mutable std::uint64_t encoderCalls=0;
            explicit ReferenceSampler(std::shared_ptr<const NativeCombatTransitionSampler> n):native(std::move(n)) {}
            CombatRuntimeSupport support(const GameContext &g,const CombatPredictorInputV1 &p) const override {
                return native->support(g,p);
            }
            CombatRuntimeSample sample(const GameContext &g,const CombatPredictorInputV1 &p,std::mt19937_64 &r) const override {
                auto result=native->sample(g,p,r);
                if (result.outcome!=CombatRuntimeSample::Outcome::UNSUPPORTED)
                    encoderCalls+=result.outcome==CombatRuntimeSample::Outcome::VICTORY ? 4 : 1;
                return result;
            }
        };
        auto reference=std::make_shared<ReferenceSampler>(native);
        GameContext fixed(CharacterClass::IRONCLAD,42,0);
        fixed.screenState=ScreenState::MAP_SCREEN; fixed.curEvent=Event::INVALID;
        for (auto &node : fixed.map->nodes[0]) node.room=Room::MONSTER;
        // Isolate one searched combat edge from native reward/projection work.
        fixed.regainControlAction=[](GameContext &g) { g.screenState=ScreenState::MAP_SCREEN; };
        PathHistory fixedPath;fixedPath.update(fixed);
        OocAdapterOptions opts; opts.checkpointLeaves=true; opts.stopAtMapCheckpoint=true;
        OocGameContextModel before(fixed,fixedPath,reference,opts),after(fixed,fixedPath,native,opts);
        auto cfg=OocMctsConfig{}; cfg.seed=20260914;
        const auto start=std::chrono::steady_clock::now();
        const auto oldResult=OocMctsPlanner(cfg).search(before,0,512);
        const double oldSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        const auto next=std::chrono::steady_clock::now();
        const auto newResult=OocMctsPlanner(cfg).search(after,0,512);
        const double newSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-next).count();
        require(!oldResult.aborted && !newResult.aborted,"fixed native microbenchmark support");
        require(oldResult.selectedAction==newResult.selectedAction && before.storedStates()==after.storedStates()
            && before.combatSamples()==after.combatSamples(),"prepared search action/state/sample parity");
        const auto &a=oldResult.metrics,&b=newResult.metrics;
        require(a.simulations==b.simulations && a.simulationAttempts==b.simulationAttempts
            && a.decisionNodes==b.decisionNodes && a.chanceNodes==b.chanceNodes
            && a.outcomeParticles==b.outcomeParticles && a.transitionSamples==b.transitionSamples
            && a.leafEvaluations==b.leafEvaluations && a.particleRevisits==b.particleRevisits
            && a.deterministicRevisits==b.deterministicRevisits && a.depthSum==b.depthSum
            && a.maxDepthReached==b.maxDepthReached,"prepared complete tree metrics parity");
        for (std::size_t i=0;i<oldResult.rootActions.size();++i) {
            const auto &x=oldResult.rootActions[i],&y=newResult.rootActions.at(i);
            require(x.id==y.id && x.prior==y.prior && x.visits==y.visits && x.q==y.q,
                "prepared root IDs/order/priors/visits/Q parity");
        }
        for (std::size_t i=0;i<before.storedStates();++i)
            require(test::oocStateFingerprint(before.state(i))==test::oocStateFingerprint(after.state(i))
                && before.pathHistory(i).roomVisits==after.pathHistory(i).roomVisits
                && before.pathHistory(i).lastNodeKey==after.pathHistory(i).lastNodeKey,
                "every prepared search snapshot and PathHistory exact");
        nlohmann::json exact={{"selectedAction",*newResult.selectedAction},
            {"simulations",b.simulations},{"simulationAttempts",b.simulationAttempts},
            {"decisionNodes",b.decisionNodes},{"chanceNodes",b.chanceNodes},
            {"outcomeParticles",b.outcomeParticles},{"transitionSamples",b.transitionSamples},
            {"leafEvaluations",b.leafEvaluations},{"particleRevisits",b.particleRevisits},
            {"deterministicRevisits",b.deterministicRevisits},{"depthSum",b.depthSum},
            {"maxDepthReached",b.maxDepthReached}};
        for (auto action:newResult.rootActions)
            exact["rootActions"].push_back({action.id,action.prior,action.visits,action.q});
        for (std::size_t i=0;i<after.storedStates();++i)
            exact["states"].push_back({test::oocStateFingerprint(after.state(i)),
                after.pathHistory(i).roomVisits,after.pathHistory(i).lastNodeKey});
        std::cout<<"MICROBENCH_PARITY "<<exact.dump()<<'\n';
        std::cout<<"MICROBENCH "<<nlohmann::json{{"simulations",512},{"referenceSeconds",oldSeconds},
            {"preparedSeconds",newSeconds},{"referenceSimulationsPerSecond",512/oldSeconds},
            {"preparedSimulationsPerSecond",512/newSeconds},{"combatSamples",after.combatSamples()},
            {"referenceCombatSamplesPerSecond",before.combatSamples()/oldSeconds},
            {"preparedCombatSamplesPerSecond",after.combatSamples()/newSeconds},
            {"referenceEncoderCalls",reference->encoderCalls},
            {"preparedEncoderCalls",4*after.continuationMetrics().preparedCombats},
            {"uniqueCombatEdges",after.continuationMetrics().preparedCombats},
            {"generatedStates",after.storedStates()},{"decisionNodes",b.decisionNodes},
            {"metadataBuilds",after.continuationMetrics().metadataBuilds},
            {"priorBuilds",after.continuationMetrics().priorBuilds},{"parity",true}}.dump()<<'\n';
    }
    // Opt-in mechanism gate for experimental leaf evaluators. This compares
    // identical detached states and identical planner seeds before gameplay.
    if (const char *modelPath=std::getenv("STS_OOC_MCTS_BOSS_MECHANISM_MODEL")) {
        auto sampler=std::make_shared<NativeCombatTransitionSampler>(modelPath);
        OocAdapterOptions nativeOptions{true};
        OocAdapterOptions bossOptions{true}; bossOptions.bossLeaf=true;
        nlohmann::json mechanism;
        bool everyLeafDiffers=true;
        for (int hp : {20,40,60}) {
            auto probe=detachedCopy(gc); probe.curHp=hp; probe.maxHp=80;
            OocGameContextModel nativeLeaf(probe,path,sampler,nativeOptions);
            OocGameContextModel bossLeaf(probe,path,sampler,bossOptions);
            std::mt19937_64 nativeRng(20260915),bossRng(20260915);
            const double nativeValue=nativeLeaf.evaluateLeaf(0,nativeRng);
            const double bossValue=bossLeaf.evaluateLeaf(0,bossRng);
            everyLeafDiffers=everyLeafDiffers && std::abs(nativeValue-bossValue)>1e-6;
            mechanism["leaves"].push_back({{"hp",hp},{"native",nativeValue},{"boss",bossValue},
                {"bossExpectationCalls",10}});
        }
        require(everyLeafDiffers,"real boss mechanism leaf values must differ from native v_win");
        auto root=detachedCopy(gc);
        PathHistory rootPath; rootPath.update(root);
        OocGameContextModel nativeSearch(root,rootPath,sampler,nativeOptions);
        OocGameContextModel bossSearch(root,rootPath,sampler,bossOptions);
        OocMctsConfig cfg; cfg.seed=20260915;
        const auto nativeResult=OocMctsPlanner(cfg).search(nativeSearch,0,64);
        const auto bossResult=OocMctsPlanner(cfg).search(bossSearch,0,64);
        require(!nativeResult.aborted && !bossResult.aborted
            && nativeResult.rootActions.size()==bossResult.rootActions.size(),
            "real boss mechanism searches must complete on identical roots");
        bool qChanged=false;
        for (std::size_t i=0;i<nativeResult.rootActions.size();++i) {
            const auto &nativeAction=nativeResult.rootActions[i];
            const auto &bossAction=bossResult.rootActions[i];
            require(nativeAction.id==bossAction.id,"real boss mechanism root action identity");
            qChanged=qChanged || std::abs(nativeAction.q-bossAction.q)>1e-6;
            mechanism["rootActions"].push_back({{"id",nativeAction.id},
                {"nativeQ",nativeAction.q},{"bossQ",bossAction.q},
                {"nativeVisits",nativeAction.visits},{"bossVisits",bossAction.visits}});
        }
        require(qChanged,"real boss mechanism must change at least one MCTS root Q");
        mechanism["nativeSelectedAction"]=*nativeResult.selectedAction;
        mechanism["bossSelectedAction"]=*bossResult.selectedAction;
        mechanism["simulations"]=64;
        mechanism["leafValuesDiffer"]=everyLeafDiffers;
        mechanism["rootQChanged"]=qChanged;
        std::cout<<"BOSS_LEAF_MECHANISM "<<mechanism.dump()<<'\n';
    }
    std::cout<<"PASS OOC MCTS adapter (offline native integration only)\n";
}
int oocSelectiveSilverHorizonSelfTest() {
    try {
        const auto require = [](bool ok, const char *why) {
            if (!ok) throw std::runtime_error(std::string("selective Silver horizon selftest: ") + why);
        };
        struct Sampler final : CombatTransitionSampler {
            mutable unsigned calls = 0;
            bool dieOnSecond = false;
            CombatRuntimeSupport support(const GameContext &, const CombatPredictorInputV1 &) const override {
                return {true, "supported"};
            }
            CombatRuntimeSample sample(const GameContext &gc, const CombatPredictorInputV1 &,
                    std::mt19937_64 &) const override {
                ++calls;
                auto post = captureCombatTransitionState(gc);
                --post.curHp;
                return {dieOnSecond && calls == 2 ? CombatRuntimeSample::Outcome::DEATH
                    : CombatRuntimeSample::Outcome::VICTORY, std::move(post)};
            }
        };
        // BATTLE is the audit's boundary after executing the retained MAP
        // candidate; MAP also checks the ordinary continuation entry point.
        for (const auto initialScreen : {sts::ScreenState::BATTLE, sts::ScreenState::MAP_SCREEN}) {
            for (int terminalCase : {0, 1, 2}) {
                auto sampler = std::make_shared<Sampler>();
                sampler->dieOnSecond = terminalCase == 1;
                GameContext gc{};
                gc.cc = sts::CharacterClass::IRONCLAD; gc.ascension = 20;
                gc.act = 1; gc.floorNum = 3; gc.curHp = 70; gc.maxHp = 80;
                gc.screenState = initialScreen;
                gc.curRoom = sts::Room::MONSTER; gc.info.encounter = sts::MonsterEncounter::CULTIST;
                gc.curMapNodeX = 0; gc.curMapNodeY = -1;
                unsigned callbacks = 0, pendingSteps = 0, anchors = 0;
                gc.regainControlAction = [&](GameContext &state) {
                    ++callbacks; ++state.floorNum;
                    if (terminalCase == 2 && sampler->calls == 2) {
                        state.act = 4; state.outcome = sts::GameOutcome::PLAYER_VICTORY;
                    }
                    // A chained fight may leave a pending native decision
                    // after the requested third combat, before any MAP.
                    state.screenState = sampler->calls == 3
                        ? sts::ScreenState::EVENT_SCREEN : sts::ScreenState::MAP_SCREEN;
                    if (sampler->calls == 3) state.curEvent = sts::Event::COLOSSEUM;
                };
                OocMctsDependencies dependencies;
                dependencies.policyAvailable = [] { return true; };
                dependencies.policyLogits = [](const GameContext &, const PathHistory &,
                        const std::vector<GameAction> &actions) { return std::vector<double>(actions.size(), 0); };
                dependencies.leafValue = [&](const GameContext &state, const PathHistory &) {
                    ++anchors;
                    require(state.screenState == sts::ScreenState::MAP_SCREEN && sampler->calls == 4,
                        "anchor runs only at the first MAP after the mandatory fourth fight");
                    return state.curHp / 100.0;
                };
                dependencies.continuationStep = [&](GameContext &state, PathHistory &, std::mt19937_64 &) {
                    require(state.screenState == sts::ScreenState::MAP_SCREEN
                        || state.screenState == sts::ScreenState::EVENT_SCREEN, "expected synthetic pending screen");
                    if (state.screenState == sts::ScreenState::EVENT_SCREEN) {
                        require(sampler->calls == 3, "pending event follows the third combat");
                        ++pendingSteps;
                    }
                    state.screenState = sts::ScreenState::BATTLE;
                };
                OocAdapterOptions options;
                options.checkpointLeaves = true; options.leafCombats = 3;
                const PathHistory path;
                OocGameContextModel model(gc, path, sampler, options, dependencies);
                const auto before = sts::test::oocStateFingerprint(model.state(0));
                const auto *previousPath = t_curPath;
                std::mt19937_64 rng(17);
                const auto result = model.evaluateLeafWithOutcome(0, rng);
                const unsigned expectedCombats = terminalCase ? 2 : 4;
                require(sampler->calls == expectedCombats && model.combatSamples() == expectedCombats
                    && model.continuationMetrics().imaginedCombats == expectedCombats,
                    "all fights, including an entered BATTLE and mandatory chain, are counted");
                require(sts::test::oocStateFingerprint(model.state(0)) == before
                    && sts::test::oocStateFingerprint(gc) == before && t_curPath == previousPath
                    && rng == std::mt19937_64(17), "synthetic rollout preserves source, path binding and unused RNG");
                if (!terminalCase) {
                    require(!result.terminal && result.value == .66 && result.endpoint
                        && result.endpoint->hp == 66 && result.endpoint->floor == 7
                        && callbacks == 4 && pendingSteps == 1 && anchors == 1,
                        "third combat -> pending event -> fourth combat -> MAP completes before scoring");
                } else {
                    require(result.terminal && result.value == (terminalCase == 1 ? 0.0 : 1.0)
                        && callbacks == (terminalCase == 1 ? 1u : 2u) && pendingSteps == 0 && anchors == 0,
                        "death or victory before three combats returns its exact terminal value");
                }
            }
        }
        std::cout << "PASS selective Silver checkpoint horizon (synthetic only)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
}
#endif
