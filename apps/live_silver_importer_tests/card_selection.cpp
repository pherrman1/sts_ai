// Card-selection screens (native selection entry, offers, unknown selections).
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runCardSelectionChecks(const std::vector<Fixture> &fixtures) {

    auto nativeSelection = genericObservation(fixtures[0], "native-selection-entry");
    nativeSelection["silverRoot"]["combat"]["cardSelect"] = json{
        {"task", "EXHAUST_ONE"}, {"cards", json::array({"Strike_R"})},
        {"pickCount", 1}, {"canPickZero", false}, {"canPickAnyNumber", false},
        {"data0", 0}, {"setCostToZero", true}, {"selectedBits", 0}};
    auto nativeSelectionImported = one_combat::advisor::importSilverRoot(nativeSelection);
    if (!nativeSelectionImported.ok)
        throw std::runtime_error("native selection import failed: " + nativeSelectionImported.reason);
    auto nativeSelectionExpected = fixtures[0].wire;
    normalizeFirstObservationIdentity(nativeSelectionExpected);
    nativeSelectionExpected.inputState = static_cast<int>(InputState::CARD_SELECT);
    nativeSelectionExpected.cardSelect.task = static_cast<std::int16_t>(CardSelectTask::EXHAUST_ONE);
    nativeSelectionExpected.cardSelect.cards[0] = static_cast<std::int16_t>(CardId::STRIKE_RED);
    nativeSelectionExpected.cardSelect.pickCount = 1;
    nativeSelectionExpected.isolatedSearchSeed = nativeSelectionImported.wire.isolatedSearchSeed;
    if (!convertedStatesEqualForSearch(nativeSelectionExpected, nativeSelectionImported.wire))
        throw std::runtime_error("native selection parity failed");
    nativeSelection["silverRoot"]["combat"]["cardSelect"]["canPickZero"] = true;
    nativeSelectionImported = one_combat::advisor::importSilverRoot(nativeSelection);
    nativeSelectionExpected.cardSelect.canPickZero = true;
    if (!nativeSelectionImported.ok
        || !convertedStatesEqualForSearch(nativeSelectionExpected, nativeSelectionImported.wire))
        throw std::runtime_error("optional native selection parity failed");
    for (const auto &task : {"WARCRY", "FORETHOUGHT", "EXHAUST_ONE", "HEADBUTT", "ARMAMENTS", "DUAL_WIELD", "EXHUME", "SECRET_TECHNIQUE", "SECRET_WEAPON"}) {
        auto selection = genericObservation(fixtures[0], "single-live-selection");
        auto &combat = selection["silverRoot"]["combat"];
        const bool handSource = std::string(task) == "WARCRY" || std::string(task) == "FORETHOUGHT" || std::string(task) == "EXHAUST_ONE" || std::string(task) == "ARMAMENTS" || std::string(task) == "DUAL_WIELD";
        auto prototype = combat["hand"][0];
        json candidates = json::array();
        for (int i = 0; i < 3; ++i) {
            auto card = prototype;
            card["id"] = std::string(task) == "SECRET_TECHNIQUE" ? "Defend_R" : "Strike_R";
            card["uuid"] = "single-choice-" + std::to_string(i);
            candidates.push_back(card);
        }
        if (handSource) combat["hand"] = candidates;
        else if (std::string(task) == "EXHUME") combat["exhaust"] = json{{"unknown", candidates}};
        else if (std::string(task) == "HEADBUTT") combat["discard"] = json{{"unknown", candidates}};
        else combat["draw"] = json{{"unknown", candidates}};
        json choices = json::array();
        // Duplicate names remain distinct physical occurrences. Display
        // order deliberately differs from the native canonical pile order.
        for (int i : {2, 0, 1}) choices.push_back(json{{"uuid", candidates[i]["uuid"]},
            {"choiceIndex", static_cast<int>(choices.size()) + 1}});
        combat["cardSelect"] = json{{"task", task}, {"origin", handSource ? "HAND_SELECT" : "GRID"},
            {"cards", json::array()}, {"pickCount", 1}, {"canPickZero", false},
            {"canPickAnyNumber", false}, {"selectedBits", 0}, {"liveChoices", choices}};
        if(std::string(task)=="ARMAMENTS" || std::string(task)=="EXHUME" || std::string(task)=="DUAL_WIELD") {
            const bool armaments=std::string(task)=="ARMAMENTS",dualWield=std::string(task)=="DUAL_WIELD";
            auto held=prototype;held["uuid"]="held-card";held["id"]=armaments || dualWield?"Defend_R":"Exhume";
            held["upgraded"]=armaments;
            combat["cardSelect"]["heldCards"]=json::array({held});
            combat["cardSelect"]["upgradeVariant"]=false;
            combat["cardSelect"]["actionClass"]=armaments?"com.megacrit.cardcrawl.actions.unique.ArmamentsAction":dualWield?"com.megacrit.cardcrawl.actions.unique.DualWieldAction":"com.megacrit.cardcrawl.actions.unique.ExhumeAction";
            if(dualWield) combat["cardSelect"]["data0"]=2;
        }
        const std::map<std::string,std::string> sourceIds={{"WARCRY","Warcry"},{"FORETHOUGHT","Forethought"},
            {"EXHAUST_ONE","Burning Pact"},{"HEADBUTT","Headbutt"},{"ARMAMENTS","Armaments"},{"DUAL_WIELD","Dual Wield"},
            {"EXHUME","Exhume"},{"SECRET_TECHNIQUE","Secret Technique"},{"SECRET_WEAPON","Secret Weapon"}};
        auto source=prototype;source["id"]=sourceIds.at(task);source["uuid"]="interrupted-source";
        source["cost"]=source["costForTurn"]=1;
        CardQueueItemWire cleanup;cleanup.triggerOnUse=true;
        cleanup.exhaustOnUse=std::string(task)=="EXHUME" || std::string(task)=="WARCRY";
        combat["curCardQueueItem"]=producerQueueJson(cleanup);combat["curCardQueueItem"]["card"]=source;
        combat["pendingCardQueue"]=json::array();
        combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"])});
        combat["cardSelect"]["continuation"]="source_card_actions";
        one_combat::advisor::SilverImportContext context;
        const auto imported = one_combat::advisor::importSilverRoot(selection, context);
        if (!imported.ok) throw std::runtime_error("single selector import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        const auto actions = sts::search::Action::enumerateCardSelectActions(selected);
        if (actions.empty()) throw std::runtime_error("single selector has no legal action");
        const auto semantic = sts::search::semanticFromSearchAction(selected, actions[0]);
        const auto lowered = one_combat::advisor::selectedLiveAction(semantic, context, selection);
        const auto expected = std::find_if(choices.begin(), choices.end(), [&](const auto &choice) {
            return context.cardIds.at(choice.at("uuid").template get<std::string>()) == semantic.card.uniqueId;
        });
        if (expected == choices.end() || lowered.value("choiceIndex", 0) != expected->at("choiceIndex").get<int>())
            throw std::runtime_error("single selector guessed pile order instead of UUID occurrence");
        actions[0].execute(selected);
        if (selected.inputState != InputState::PLAYER_NORMAL)
            throw std::runtime_error("single selector failed to resume combat");
        const auto &cleanupPile=cleanup.exhaustOnUse?selected.cards.exhaustPile:selected.cards.discardPile;
        if(std::count_if(cleanupPile.begin(),cleanupPile.end(),[&](const auto &card) {
                return card.uniqueId==context.cardIds.at("interrupted-source");})!=1)
            throw std::runtime_error("typed single selector did not clean up its exact physical source once");
        if(std::string(task)=="ARMAMENTS" && (selected.cards.cardsInHand!=4
                || selected.cards.hand[3].uniqueId!=context.cardIds.at("held-card")
                || !selected.cards.hand[2].isUpgraded()))
            throw std::runtime_error("Armaments omitted held cards or changed Java return order");
        if(std::string(task)=="DUAL_WIELD" && (selected.cards.cardsInHand!=6
                || selected.cards.hand[2].uniqueId!=context.cardIds.at("held-card")
                || selected.cards.hand[3].uniqueId==semantic.card.uniqueId
                || selected.cards.hand[4].uniqueId==selected.cards.hand[3].uniqueId))
            throw std::runtime_error("Dual Wield failed vanilla held-card/copy identity semantics");
        if(std::string(task)=="EXHUME" && std::none_of(selected.cards.exhaustPile.begin(),selected.cards.exhaustPile.end(),
                [&](const auto &card){return card.uniqueId==context.cardIds.at("held-card");}))
            throw std::runtime_error("Exhume lost temporarily excluded Exhume card");
        for (int corruption = 0; corruption < 5; ++corruption) {
            auto invalid = selection;
            auto &bad = invalid["silverRoot"]["combat"]["cardSelect"];
            if (corruption == 0) bad["liveChoices"].erase(0);
            if (corruption == 1) bad["liveChoices"][1]["uuid"] = bad["liveChoices"][0]["uuid"];
            if (corruption == 2) bad["liveChoices"][0]["uuid"] = "not-in-source";
            if (corruption == 3) bad["pickCount"] = 2;
            if (corruption == 4) bad["liveChoices"][0]["choiceIndex"] = 3;
            const auto rejected = one_combat::advisor::importSilverRoot(invalid);
            if (rejected.ok || rejected.reason != "silver_selection_live_choices")
                throw std::runtime_error("invalid live selector identity set accepted");
        }
        auto absent = semantic;
        absent.card.uniqueId = -1;
        if (!one_combat::advisor::selectedLiveAction(absent, context, selection).is_null())
            throw std::runtime_error("missing physical selection identity was lowered");
    }
    for(bool corruption:{false,true}) for(int relicTail:{0,1,2}) {
        // Vanilla Burning Pact queues ExhaustAction, DrawCardAction(2),
        // then the unstarted UseCardAction. Cleanup must follow that draw.
        auto observation=genericObservation(fixtures[0],"burning-pact-public-action-tail");
        auto &combat=observation["silverRoot"]["combat"];
        auto source=combat["hand"][0];source["id"]="Burning Pact";source["uuid"]="played-pact";
        source["cost"]=source["costForTurn"]=1;
        CardQueueItemWire queue;queue.triggerOnUse=true;queue.exhaustOnUse=corruption;
        if(corruption)combat["playerPowers"]=json::array({json{{"id","Corruption"},{"amount",1}}});
        combat["curCardQueueItem"]=producerQueueJson(queue);combat["curCardQueueItem"]["card"]=source;
        combat["pendingCardQueue"]=json::array();
        json choices=json::array();
        for(const auto &card:combat["hand"]) choices.push_back(json{{"uuid",card.at("uuid")},{"choiceIndex",choices.size()+1}});
        combat["cardSelect"]={{"task","EXHAUST_ONE"},{"origin","HAND_SELECT"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"liveChoices",choices},
            {"continuation","source_card_actions"}};
        combat["pendingActionQueue"]=json::array({json{{"kind","DRAW"},{"amount",2}}});
        if(relicTail==1) {
            // Pen Nib armed by this card: counter 9, PenNibPower still queued (problem 54).
            combat["relics"].push_back(json{{"id","Pen Nib"},{"counter",9},{"usedUp",false}});
            combat["pendingActionQueue"].push_back(json{{"kind","BUFF_PLAYER"},{"power","Pen Nib"},{"amount",1},{"sourceMonster",false}});
        }
        if(relicTail==2) {
            combat["playerPowers"].push_back(json{{"id","Pen Nib"},{"amount",1}});
            combat["playerPowers"].push_back(json{{"id","Weakened"},{"amount",2},{"justApplied",false}});
            combat["playerPowers"].push_back(json{{"id","Frail"},{"amount",2},{"justApplied",false}});
            combat["playerPowers"].push_back(json{{"id","Strength"},{"amount",-2}});
            combat["playerPowers"].push_back(json{{"id","Dexterity"},{"amount",2}});
            combat["pendingActionQueue"].push_back(json{{"kind","REMOVE_PEN_NIB"}});
            combat["pendingActionQueue"].push_back(json{{"kind","REMOVE_PLAYER_DEBUFFS"}});
        }
        combat["pendingActionQueue"].push_back(producerCleanupJson(combat["curCardQueueItem"]));
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("Burning Pact typed tail import: "+imported.reason);
        if(relicTail==1) {
            constexpr auto penNibBit=1ULL<<static_cast<int>(PlayerStatus::PEN_NIB);
            if(imported.wire.player.statusBits0 & penNibBit)
                throw std::runtime_error("queued Pen Nib imported as already applied");
            setenv("STS_IMPORTER_PEN_NIB_PENDING_FIX","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_IMPORTER_PEN_NIB_PENDING_FIX");
            if(!legacy.ok || !(legacy.wire.player.statusBits0 & penNibBit))
                throw std::runtime_error("STS_IMPORTER_PEN_NIB_PENDING_FIX=0 did not restore the counter sentinel bit");
        }
        auto selected=battleContextFromWire(json(imported.wire).get<silver_bridge::BattleStateWire>());
        if(json(wireFromSearchState(selected,searchContextFromWire(imported.wire)).pendingActionQueue)!=json(imported.wire.pendingActionQueue))
            throw std::runtime_error("source relic tail lost typed queue through JSON/native roundtrip");
        const int handBefore=selected.cards.cardsInHand,drawBefore=selected.cards.drawPile.size();
        const int cardBefore=selected.player.cardsPlayedThisTurn;
        const int exhausted=selected.cards.hand[0].uniqueId;
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT,0).execute(selected);
        if(selected.inputState!=InputState::PLAYER_NORMAL || selected.cards.cardsInHand!=handBefore+1
                || selected.cards.drawPile.size()!=drawBefore-2 || selected.player.cardsPlayedThisTurn!=cardBefore
                || std::count_if(selected.cards.exhaustPile.begin(),selected.cards.exhaustPile.end(),[&](const auto &c){return c.uniqueId==exhausted;})!=1
                || std::count_if((corruption?selected.cards.exhaustPile:selected.cards.discardPile).begin(),
                    (corruption?selected.cards.exhaustPile:selected.cards.discardPile).end(),
                    [&](const auto &c){return c.uniqueId==context.cardIds.at("played-pact");})!=1)
            throw std::runtime_error("Burning Pact tail repeated card use, lost draw, or lost cleanup");
        if(relicTail==1 && !selected.player.hasStatus<PlayerStatus::PEN_NIB>())
            throw std::runtime_error("pending Pen Nib application missing");
        if(relicTail==2 && (selected.player.hasStatus<PlayerStatus::PEN_NIB>() || selected.player.hasStatus<PlayerStatus::WEAK>()
                || selected.player.hasStatus<PlayerStatus::FRAIL>() || selected.player.strength!=0 || selected.player.dexterity!=2))
            throw std::runtime_error("pending Pen Nib removal / Pellets cleanse lost typed effects or removed buff");
        for(int defect=0;defect<8;++defect) {
            auto bad=observation;auto &c=bad["silverRoot"]["combat"];
            if(defect==0)c["pendingActionQueue"].back()["uuid"]="wrong-physical-card";
            if(defect==1)c["pendingActionQueue"].back()["unstarted"]=false;
            if(defect==2)c["pendingActionQueue"].back()["purgeOnUse"]=true;
            if(defect==3)c["pendingActionQueue"].push_back(c["pendingActionQueue"].back());
            if(defect==4)c.erase("pendingCardQueue");
            if(defect==5)c["curCardQueueItem"]["card"]["id"]="Anger";
            if(defect==6)c["cardSelect"]["origin"]="UNKNOWN";
            if(defect==7)c["pendingActionQueue"].erase(c["pendingActionQueue"].end()-1);
            if(one_combat::advisor::importSilverRoot(bad).ok)throw std::runtime_error("unqualified source cleanup accepted");
        }
    }
    for(int energy:{0,1}) {
        // Live seed 111200440 (problem 50): Warcry drew Void under
        // Evolve. VoidCard.triggerWhenDrawn queued LoseEnergyAction(1)
        // and Evolve a DrawCardAction(1), both behind Warcry's
        // UseCardAction while its put-on-top choice is open.
        auto observation=genericObservation(fixtures[0],"warcry-void-evolve-tail");
        auto &combat=observation["silverRoot"]["combat"];
        const auto prototype=combat["hand"][0];
        auto source=prototype;source["id"]="Warcry";source["uuid"]="played-warcry";
        source["cost"]=source["costForTurn"]=0;
        auto voidCard=prototype;voidCard["id"]="Void";voidCard["uuid"]="drawn-void";
        voidCard["cost"]=voidCard["costForTurn"]=-2;voidCard["upgraded"]=false;
        combat["hand"].push_back(voidCard);
        combat["energy"]=energy;
        combat["playerPowers"]=json::array({json{{"id","Corruption"},{"amount",1}},json{{"id","Evolve"},{"amount",1}}});
        CardQueueItemWire queue;queue.triggerOnUse=true;queue.exhaustOnUse=true;
        combat["curCardQueueItem"]=producerQueueJson(queue);combat["curCardQueueItem"]["card"]=source;
        combat["pendingCardQueue"]=json::array();
        json choices=json::array();
        for(const auto &card:combat["hand"]) choices.push_back(json{{"uuid",card.at("uuid")},{"choiceIndex",choices.size()+1}});
        combat["cardSelect"]={{"task","WARCRY"},{"origin","HAND_SELECT"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"liveChoices",choices},
            {"continuation","source_card_actions"}};
        combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
            json{{"kind","LOSE_ENERGY"},{"amount",1}},json{{"kind","DRAW"},{"amount",1}}});
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("Warcry Void/Evolve tail import: "+imported.reason);
        using PK=silver_bridge::PendingActionKind;
        if(imported.wire.player.energy!=std::max(0,energy-1) || imported.wire.pendingActionQueue.size()!=2
                || imported.wire.pendingActionQueue[0].kind!=PK::USE_CARD
                || imported.wire.pendingActionQueue[1].kind!=PK::DRAW || imported.wire.pendingActionQueue[1].amount!=1)
            throw std::runtime_error("Void energy loss not folded or Evolve draw lost");
        auto selected=battleContextFromWire(json(imported.wire).get<silver_bridge::BattleStateWire>());
        const int handBefore=selected.cards.cardsInHand;
        const auto putBack=selected.cards.hand[0].uniqueId;
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT,0).execute(selected);
        if(selected.inputState!=InputState::PLAYER_NORMAL || selected.cards.cardsInHand!=handBefore
                || selected.cards.hand[selected.cards.cardsInHand-1].uniqueId!=putBack
                || std::count_if(selected.cards.exhaustPile.begin(),selected.cards.exhaustPile.end(),
                    [&](const auto &c){return c.uniqueId==context.cardIds.at("played-warcry");})!=1)
            throw std::runtime_error("Warcry tail did not clean up and redraw the put-back card");
        for(int defect=0;defect<3;++defect) {
            auto bad=observation;auto &c=bad["silverRoot"]["combat"];
            if(defect==0)c["pendingActionQueue"][1]["amount"]=2;
            if(defect==1)c["pendingActionQueue"].insert(c["pendingActionQueue"].begin()+1,json{{"kind","GAIN_ENERGY"},{"amount",1}});
            if(defect==2)setenv("STS_SILVER_VOID_ENERGY_QUEUE","0",1);
            const auto rejected=one_combat::advisor::importSilverRoot(bad);
            unsetenv("STS_SILVER_VOID_ENERGY_QUEUE");
            if(rejected.ok || rejected.reason!="silver_selection_pending_actions")
                throw std::runtime_error("unqualified Void energy tail accepted");
        }
    }
    {
        // Native Warcry drawing Void under Evolve: energy is lost at the
        // draw and the tail is [USE_CARD, DRAW], as the folded import.
        GameContext game(CharacterClass::IRONCLAD, 111200440, 0);
        game.act=3; game.floorNum=50;
        BattleContext live; live.init(game, MonsterEncounter::AWAKENED_ONE);
        while(live.inputState!=InputState::PLAYER_NORMAL && live.outcome==Outcome::UNDECIDED) live.executeActions();
        live.player.buff<PlayerStatus::EVOLVE>(1);
        CardInstance voidCard(CardId::VOID); voidCard.uniqueId=940;
        live.cards.moveToDrawPileTop(voidCard);
        CardInstance warcry(CardId::WARCRY); warcry.uniqueId=941;
        live.cards.moveToHand(warcry); live.player.energy=1;
        sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::WARCRY)
            throw std::runtime_error("native Warcry fixture did not open its put-on-top choice");
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
        const auto wire=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x7150u);
        if(live.player.energy!=0 || !wire.pendingActionQueueObserved || wire.pendingActionQueue.size()!=2
                || wire.pendingActionQueue[0].kind!=silver_bridge::PendingActionKind::USE_CARD
                || wire.pendingActionQueue[1].kind!=silver_bridge::PendingActionKind::DRAW)
            throw std::runtime_error("native Warcry/Void/Evolve tail is not [USE_CARD, DRAW] with energy lost");
    }
    for (int count : {1,2}) for (int handCount : {8,9,10}) {
        auto observation=genericObservation(fixtures[0],"liquid-memories-ordered-choice");
        auto &combat=observation["silverRoot"]["combat"];
        const auto prototype=combat["hand"][0];
        combat["hand"]=json::array();
        for(int i=0;i<handCount;++i) {auto c=prototype;c["uuid"]="liquid-hand-"+std::to_string(i);combat["hand"].push_back(c);}
        json discard=json::array(), choices=json::array();
        for(int i=0;i<3;++i) {auto c=prototype;c["uuid"]="liquid-discard-"+std::to_string(i);discard.push_back(c);}
        for(int i:{2,0,1}) choices.push_back(json{{"uuid",discard[i]["uuid"]},{"choiceIndex",choices.size()+1}});
        combat["discard"]=json{{"unknown",discard}};
        combat["cardSelect"]=json{{"task","LIQUID_MEMORIES_POTION"},{"origin","GRID"},
            {"actionClass","com.megacrit.cardcrawl.actions.common.BetterDiscardPileToHandAction"},
            {"pickCount",count},{"selectedCount",0},{"selectedBits",0},{"canPickZero",false},
            {"canPickAnyNumber",false},{"optional",false},{"newCost",0},{"setCostToZero",true},
            {"continuation","none"},{"liveChoices",choices},{"cards",json::array()}};
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("Liquid Memories import: "+imported.reason);
        auto root=battleContextFromWire(imported.wire);
        const auto actions=sts::search::Action::enumerateCardSelectActions(root);
        if(actions.size()!=static_cast<std::size_t>(count==1?3:6)) throw std::runtime_error("Liquid pair enumeration lost order");
        for(const auto &action:actions) {
            if(!action.isValidAction(root)) throw std::runtime_error("invalid Liquid pair enumerated");
            const auto semantic=sts::search::semanticFromSearchAction(root,action);
            const auto lowered=one_combat::advisor::selectedLiveAction(semantic,context,observation);
            if(count==2 && (lowered.value("kind","")!="grid_card_select" || lowered.at("cardUuids").size()!=2))
                throw std::runtime_error("Liquid pair not lowered atomically");
            if(count==1 && lowered.value("kind","")!="choose") throw std::runtime_error("Liquid single not lowered");
            const auto resolved=resolveSilverSemanticAction(root,semantic);
            if(!resolved.ok || resolved.action!=action) throw std::runtime_error("Liquid pair semantic roundtrip failed");
            auto selected=root;
            resolved.action.execute(selected);
            const int moved=std::min(count,10-handCount);
            if(selected.cards.cardsInHand!=handCount+moved || selected.cards.discardPile.size()!=3-moved)
                throw std::runtime_error("Liquid capacity changed discard cards");
            if(moved>0 && (selected.cards.hand[handCount].uniqueId!=root.cards.discardPile[action.getSelectIdx()].uniqueId
                    || selected.cards.hand[handCount].costForTurn!=0)) throw std::runtime_error("Liquid first card/order/cost mismatch");
            if(moved>1 && (selected.cards.hand[handCount+1].uniqueId!=root.cards.discardPile[action.getTargetIdx()-1].uniqueId
                    || selected.cards.hand[handCount+1].costForTurn!=0)) throw std::runtime_error("Liquid second card/order/cost mismatch");
            if(handCount==10) for(const auto &card:selected.cards.discardPile)
                if(card.costForTurn!=prototype["costForTurn"].get<int>()) throw std::runtime_error("Liquid modified overflow card cost");
        }
        auto automatic=root;automatic.cards.discardPile.resize(count);automatic.cards.cardsInHand=8;
        Actions::BetterDiscardPileToHandAction(count,CardSelectTask::LIQUID_MEMORIES_POTION)(automatic);
        if(automatic.cards.cardsInHand!=8+count || !automatic.cards.discardPile.empty())
            throw std::runtime_error("Liquid all-discard branch omitted Sacred Bark second card");
        for(int bad=0;bad<5;++bad) {auto invalid=observation;auto &selection=invalid["silverRoot"]["combat"]["cardSelect"];
            if(bad==0)selection["newCost"]=1;if(bad==1)selection["optional"]=true;
            if(bad==2)selection["selectedCount"]=1;if(bad==3)selection["pickCount"]=3;
            if(bad==4) {selection["liveChoices"]=json::array({choices[0]});
                invalid["silverRoot"]["combat"]["discard"]=json{{"unknown",json::array({discard[2]})}};}
            if(one_combat::advisor::importSilverRoot(invalid).ok)throw std::runtime_error("Liquid unsupported variant accepted");}
    }
    for (const auto &task : {"GAMBLE", "EXHAUST_MANY"}) for (int mask : {0, 1, 5, 7}) {
        auto observation = genericObservation(fixtures[0], "multi-hand-transaction");
        auto &combat = observation["silverRoot"]["combat"];
        const auto prototype = combat["hand"][0];
        combat["hand"] = json::array();
        json choices = json::array();
        for (int i=0;i<3;++i) {
            auto card=prototype;card["id"]="Strike_R";card["uuid"]="multi-"+std::to_string(i);
            combat["hand"].push_back(card);
            choices.push_back(json{{"uuid",card["uuid"]},{"choiceIndex",i+1}});
        }
        const bool gamble=std::string(task)=="GAMBLE";
        combat["cardSelect"]=json{{"task",task},{"origin","HAND_SELECT"},{"pickCount",gamble?99:3},
            {"canPickZero",true},{"canPickAnyNumber",true},{"selectedBits",0},{"selectedCount",0},
            {"liveChoices",choices},{"continuation","none"},{"cards",json::array()},
            {"actionClass",gamble?"com.megacrit.cardcrawl.actions.unique.GamblingChipAction":"com.megacrit.cardcrawl.actions.common.ExhaustAction"}};
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok) throw std::runtime_error("multi hand import: "+imported.reason);
        auto selected=battleContextFromWire(imported.wire);
        const sts::search::Action action(sts::search::ActionType::MULTI_CARD_SELECT,mask);
        if(!action.isValidAction(selected)) throw std::runtime_error("multi hand subset rejected");
        const auto semantic=sts::search::semanticFromSearchAction(selected,action);
        const auto lowered=one_combat::advisor::selectedLiveAction(semantic,context,observation);
        json expected=json::array();
        for(int i=0;i<3;++i) if(mask&(1<<i)) expected.push_back("multi-"+std::to_string(i));
        if(lowered.value("kind","")!="card_select" || lowered.at("cardUuids")!=expected)
            throw std::runtime_error("multi hand physical transaction mismatch");
        const auto oldDiscardCount=selected.player.cardsDiscardedThisTurn;
        const auto oldPile=gamble?selected.cards.discardPile.size():selected.cards.exhaustPile.size();
        action.execute(selected);
        const auto &pile=gamble?selected.cards.discardPile:selected.cards.exhaustPile;
        if(pile.size()!=oldPile+expected.size() || selected.inputState!=InputState::PLAYER_NORMAL)
            throw std::runtime_error("multi hand did not resolve selected cards");
        for(std::size_t i=0;i<expected.size();++i)
            if(pile[oldPile+i].uniqueId!=context.cardIds.at(expected[i].get<std::string>()))
                throw std::runtime_error("multi hand changed selected trigger order");
        if(gamble && selected.player.cardsDiscardedThisTurn != oldDiscardCount + expected.size())
            throw std::runtime_error("Gamble did not count each manual discard");
        if(selected.cards.cardsInHand!=(gamble?3:3-static_cast<int>(expected.size())))
            throw std::runtime_error("multi hand draw/exhaust count mismatch");
        auto bad=observation;bad["silverRoot"]["combat"]["cardSelect"]["continuation"]="unknown";
        if(one_combat::advisor::importSilverRoot(bad).ok) throw std::runtime_error("multi hand ignored pending continuation");
    }
    // Problem 28: Toy Ornithopter queues its potion heal behind Gambler's
    // Brew's GamblingChipAction, so the live hand selection carries it.
    for (const char *flag : {"1", "0"}) {
        setenv("STS_SELECTION_TOY_HEAL_FIX", flag, 1);
        auto observation = genericObservation(fixtures[0], "gamble-toy-heal-tail");
        auto &combat = observation["silverRoot"]["combat"];
        combat["relics"].push_back(json{{"id","Toy Ornithopter"},{"counter",-1},{"usedUp",false}});
        const auto prototype = combat["hand"][0];
        combat["hand"] = json::array();
        json choices = json::array();
        for (int i=0;i<3;++i) {
            auto card=prototype;card["id"]="Strike_R";card["uuid"]="toy-"+std::to_string(i);
            combat["hand"].push_back(card);
            choices.push_back(json{{"uuid",card["uuid"]},{"choiceIndex",i+1}});
        }
        combat["cardSelect"]=json{{"task","GAMBLE"},{"origin","HAND_SELECT"},{"pickCount",99},
            {"canPickZero",true},{"canPickAnyNumber",true},{"selectedBits",0},{"selectedCount",0},
            {"liveChoices",choices},{"continuation","public_actions"},{"cards",json::array()},
            {"actionClass","com.megacrit.cardcrawl.actions.unique.GamblingChipAction"}};
        combat["pendingActionQueue"]=json::array({json{{"kind","HEAL_PLAYER"},{"amount",5}}});
        const auto imported=one_combat::advisor::importSilverRoot(observation);
        if(std::string(flag)=="0") {
            if(imported.ok || imported.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SELECTION_TOY_HEAL_FIX=0 accepted the Toy heal tail");
            continue;
        }
        if(!imported.ok) throw std::runtime_error("Toy heal tail import: "+imported.reason);
        if(!imported.wire.pendingActionQueueObserved || imported.wire.pendingActionQueue.size()!=1
                || imported.wire.pendingActionQueue[0].kind!=silver_bridge::PendingActionKind::HEAL_PLAYER)
            throw std::runtime_error("Toy heal tail not carried on the wire");
        auto selected=battleContextFromWire(imported.wire);
        selected.player.curHp=selected.player.maxHp-10;
        const auto before=selected.player.curHp;
        sts::search::Action(sts::search::ActionType::MULTI_CARD_SELECT,1).execute(selected);
        if(selected.inputState!=InputState::PLAYER_NORMAL || selected.player.curHp!=before+5
                || selected.cards.cardsInHand!=3)
            throw std::runtime_error("Toy heal tail did not heal after the Gamble");
        for(int amount:{4,0}) {auto bad=observation;
            bad["silverRoot"]["combat"]["pendingActionQueue"][0]["amount"]=amount;
            if(one_combat::advisor::importSilverRoot(bad).ok)throw std::runtime_error("unqualified heal tail accepted");}
    }
    unsetenv("STS_SELECTION_TOY_HEAL_FIX");
    for (int mask : {0, 1, 5, 7}) {
        auto observation = genericObservation(fixtures[0], "upgraded-forethought-transaction");
        auto &combat = observation["silverRoot"]["combat"];
        auto prototype = combat["hand"][0];
        combat["hand"] = json::array();
        json choices = json::array();
        for (int i = 0; i < 3; ++i) {
            auto card = prototype; card["uuid"] = "forethought-card-" + std::to_string(i);
            card["id"] = i == 0 ? "Strike_R" : i == 1 ? "Defend_R" : "Anger";
            card["cost"] = card["costForTurn"] = i == 2 ? 0 : 1;
            combat["hand"].push_back(card);
            choices.push_back(json{{"uuid", card["uuid"]}, {"choiceIndex", i + 1}});
        }
        auto played = prototype; played["id"] = "Forethought"; played["uuid"] = "interrupted-forethought";
        played["upgraded"] = true; played["cost"] = played["costForTurn"] = 0;
        CardQueueItemWire queue;
        combat["curCardQueueItem"] = producerQueueJson(queue);
        combat["curCardQueueItem"]["card"] = played;
        combat["cardSelect"] = json{{"task", "FORETHOUGHT"}, {"origin", "HAND_SELECT"},
            {"canPickAnyNumber", true}, {"canPickZero", true}, {"pickCount", 99}, {"selectedBits", 0},
            {"selectedCount", 0}, {"actionClass", "com.megacrit.cardcrawl.actions.unique.ForethoughtAction"},
            {"cards", json::array()}, {"liveChoices", choices}};
        one_combat::advisor::SilverImportContext context;
        const auto imported = one_combat::advisor::importSilverRoot(observation, context);
        if (!imported.ok) throw std::runtime_error("upgraded Forethought import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        const auto beforeDraw = selected.cards.drawPile.size();
        const auto actions = sts::search::Action::enumerateCardSelectActions(selected);
        if (std::any_of(actions.begin(), actions.end(), [](const auto &a) {
                return a.getActionType() != sts::search::ActionType::MULTI_CARD_SELECT;
            })) throw std::runtime_error("upgraded Forethought exposed scalar choices");
        const sts::search::Action action(sts::search::ActionType::MULTI_CARD_SELECT, mask);
        if (!action.isValidAction(selected)) throw std::runtime_error("upgraded Forethought subset rejected");
        const auto semantic = sts::search::semanticFromSearchAction(selected, action);
        const auto lowered = one_combat::advisor::selectedLiveAction(semantic, context, observation);
        json expected = json::array();
        for (int i = 0; i < 3; ++i) if (mask & (1 << i)) expected.push_back("forethought-card-" + std::to_string(i));
        if (lowered.value("kind", "") != "card_select" || lowered.at("cardUuids") != expected)
            throw std::runtime_error("Forethought atomic physical-card plan mismatch");
        const auto resolved = resolveSilverSemanticAction(selected, semantic);
        if (!resolved.ok) throw std::runtime_error("Forethought semantic subset did not resolve");
        if (mask == 5) {
            auto manual = selected;
            fixed_list<int,10> reverse; reverse.push_back(2); reverse.push_back(0);
            manual.chooseForethoughtCards(reverse);
            if (manual.cards.cardsInHand != 1
                    || manual.cards.hand[0].uniqueId != selected.cards.hand[1].uniqueId
                    || manual.cards.drawPile[0].uniqueId != selected.cards.hand[2].uniqueId
                    || manual.cards.drawPile[1].uniqueId != selected.cards.hand[0].uniqueId)
                throw std::runtime_error("unordered manual Forethought selection changed identity/order");
            for (int invalid : {-1, 0, 3}) {
                auto rejected = selected;
                fixed_list<int,10> indices; indices.push_back(0); indices.push_back(invalid);
                bool threw = false;
                try { rejected.chooseForethoughtCards(indices); }
                catch (const std::invalid_argument &) { threw = true; }
                if (!threw || rejected.cards.cardsInHand != selected.cards.cardsInHand
                        || rejected.cards.drawPile.size() != selected.cards.drawPile.size())
                    throw std::runtime_error("malformed manual Forethought mutated cards");
            }
        }
        resolved.action.execute(selected);
        if (selected.cards.cardsInHand != 3 - static_cast<int>(expected.size())
            || selected.cards.drawPile.size() != beforeDraw + expected.size()
            || selected.inputState != InputState::PLAYER_NORMAL)
            throw std::runtime_error("Forethought subset/card conservation failure");
        int bottom = 0;
        for (int i = 2; i >= 0; --i) if (mask & (1 << i)) {
            const auto &card = selected.cards.drawPile[bottom++];
            if (card.uniqueId != context.cardIds.at("forethought-card-" + std::to_string(i))
                || card.freeToPlayOnce != (i != 2))
                throw std::runtime_error("Forethought lost bottom order or cost-dependent free flag");
        }
        if (std::none_of(selected.cards.discardPile.begin(), selected.cards.discardPile.end(), [](const auto &card) {
                return card.id == CardId::FORETHOUGHT;
            })) throw std::runtime_error("Forethought interrupted-card cleanup missing");
        auto native = battleContextFromWire(fixtures[0].wire);
        native.cards.cardsInHand = 1;
        Actions::ForethoughtAction(true)(native);
        if (native.inputState != InputState::CARD_SELECT || !native.cardSelectInfo.canPickAnyNumber
            || !native.cardSelectInfo.canPickZero || native.cards.cardsInHand != 1)
            throw std::runtime_error("upgraded Forethought auto-selected the sole hand card");
    }
    const auto offerSelection = [](int copies, const char *continuation) {
        return json{{"task", "DISCOVERY"}, {"origin", "CARD_REWARD"},
            {"continuation", continuation}, {"cards", json::array({"Anger", "Shrug It Off", "Flash of Steel"})},
            {"data0", copies}, {"pickCount", 1}, {"canPickZero", false},
            {"canPickAnyNumber", false}, {"setCostToZero", true}, {"selectedBits", 0}};
    };
    for (int copies : {1, 2}) {
        auto offer = genericObservation(fixtures[0], "typed-potion-skip");
        auto &selection = offer["silverRoot"]["combat"]["cardSelect"];
        selection = offerSelection(copies, "none");
        selection["canPickZero"] = true;
        one_combat::advisor::SilverImportContext context;
        auto imported = one_combat::advisor::importSilverRoot(offer, context);
        if (!imported.ok) throw std::runtime_error("typed potion skip import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        const int nextId = selected.cards.nextUniqueCardId;
        const int handCount = selected.cards.cardsInHand;
        const auto actions = sts::search::Action::enumerateCardSelectActions(selected);
        if (actions.size() != 4) throw std::runtime_error("typed potion Skip action missing");
        const auto semantic = sts::search::semanticFromSearchAction(selected, actions[3]);
        if (!semantic.skipCardSelect || one_combat::advisor::selectedLiveAction(semantic, context, offer)
                .value("kind", "") != "skip") throw std::runtime_error("typed potion skip lowering failed");
        const auto resolved = resolveSilverSemanticAction(selected, semantic);
        if (!resolved.ok) throw std::runtime_error("typed potion Skip semantic roundtrip failed");
        resolved.action.execute(selected);
        if (selected.cards.cardsInHand != handCount || selected.cards.nextUniqueCardId != nextId
            || selected.inputState != InputState::PLAYER_NORMAL)
            throw std::runtime_error("typed potion Skip generated a card or failed to resume");
        selection["canPickZero"] = false;
        if (!one_combat::advisor::selectedLiveAction(semantic, context, offer).is_null())
            throw std::runtime_error("non-skippable reward accepted Skip");
    }
    // Problem 33 variant (live seed 111200417): Colorless Potion's offer
    // with Toy Ornithopter's heal queued behind the choice.
    for (int copies : {1, 2}) for (int flag : {1, 0}) {
        auto offer = genericObservation(fixtures[0], "potion-offer-toy-heal-tail");
        auto &combat = offer["silverRoot"]["combat"];
        combat["relics"].push_back(json{{"id","Toy Ornithopter"},{"counter",-1},{"usedUp",false}});
        combat["cardSelect"] = offerSelection(copies, "public_actions");
        combat["pendingActionQueue"] = json::array({json{{"kind","HEAL_PLAYER"},{"amount",5}}});
        if (!flag) setenv("STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS", "0", 1);
        const auto imported = one_combat::advisor::importSilverRoot(offer);
        unsetenv("STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS");
        if (!flag) {
            if (imported.ok || imported.reason != "silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS=0 accepted the potion offer tail");
            continue;
        }
        if (!imported.ok) throw std::runtime_error("potion offer heal tail import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        selected.player.curHp = selected.player.maxHp - 10;
        const int before = selected.player.curHp, handCount = selected.cards.cardsInHand;
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT, 1).execute(selected);
        if (selected.inputState != InputState::PLAYER_NORMAL || selected.player.curHp != before + 5
                || selected.cards.cardsInHand != handCount + copies
                || selected.cards.hand[handCount].id != CardId::SHRUG_IT_OFF)
            throw std::runtime_error("potion offer heal tail did not add the pick and then heal");
        for (int defect = 0; defect < 3; ++defect) {
            auto bad = offer; auto &c = bad["silverRoot"]["combat"];
            if (defect == 0) c["pendingActionQueue"][0]["amount"] = 4;
            if (defect == 1) c["pendingActionQueue"] = json::array();
            if (defect == 2) c.erase("pendingActionQueue");
            if (one_combat::advisor::importSilverRoot(bad).ok)
                throw std::runtime_error("unqualified potion offer tail accepted");
        }
    }
    {
        // Native Colorless Potion with Toy Ornithopter leaves the same tail.
        GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
        game.act = 1; game.floorNum = 1;
        BattleContext native; native.init(game, MonsterEncounter::CULTIST);
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(native);
        native.player.setHasRelic<RelicId::TOY_ORNITHOPTER>(true);
        native.potions[0] = Potion::COLORLESS_POTION; native.potionCount = 1;
        native.player.curHp = native.player.maxHp - 10;
        sts::search::Action(sts::search::ActionType::POTION, 0, 0).execute(native);
        if (native.inputState != InputState::CARD_SELECT || native.cardSelectInfo.cardSelectTask != CardSelectTask::DISCOVERY)
            throw std::runtime_error("Colorless Potion fixture did not open its offer");
        const auto wire = makeSilverBattleStateWire(native, knowledge, makeSilverRunContext(game), 0x7151cu);
        if (!wire.pendingActionQueueObserved || wire.pendingActionQueue.size() != 1
                || wire.pendingActionQueue[0].kind != silver_bridge::PendingActionKind::HEAL_PLAYER
                || wire.pendingActionQueue[0].amount != 5)
            throw std::runtime_error("native potion offer tail is not [HEAL_PLAYER 5]");
    }
    {
        auto offer = genericObservation(fixtures[0], "normal-cost-toolbox-offer");
        auto &selection = offer["silverRoot"]["combat"]["cardSelect"];
        selection = offerSelection(1, "none");
        selection["setCostToZero"] = false;
        auto imported = one_combat::advisor::importSilverRoot(offer);
        if (!imported.ok) throw std::runtime_error("normal-cost offer import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        if (wireFromSearchState(selected, searchContextFromWire(imported.wire)).cardSelect.setCostToZero)
            throw std::runtime_error("normal-cost offer flag lost in native roundtrip");
        const int originalCount = selected.cards.cardsInHand;
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT, 1).execute(selected);
        if (selected.cards.hand[originalCount].id != CardId::SHRUG_IT_OFF
                || selected.cards.hand[originalCount].costForTurn != 1)
            throw std::runtime_error("Toolbox card incorrectly made free");
    }
    {
        auto native=battleContextFromWire(fixtures[0].wire);
        native.player.buff<PlayerStatus::INTANGIBLE>(1);
        if(native.player.wasJustApplied<PlayerStatus::INTANGIBLE>())throw std::runtime_error("vanilla Intangible gained nonexistent justApplied metadata");
        native.player.applyAtEndOfRoundPowers();
        if(native.player.hasStatus<PlayerStatus::INTANGIBLE>())throw std::runtime_error("Intangible failed vanilla end-round expiration");
    }
    {
        auto offer=genericObservation(fixtures[0],"toolbox-status-and-mark-of-pain-tail");auto &combat=offer["silverRoot"]["combat"];
        combat["cardSelect"]=offerSelection(1,"toolbox_actions");combat["cardSelect"]["setCostToZero"]=false;
        combat["pendingActionQueue"]=json::array({json{{"kind","SHUFFLE_WOUNDS"},{"amount",2}},
            json{{"kind","DEBUFF_ALL_ENEMY"},{"power","Weakened"},{"amount",1},{"sourceMonster",false}},
            json{{"kind","DEBUFF_ALL_ENEMY"},{"power","Vulnerable"},{"amount",1},{"sourceMonster",false}},
            json{{"kind","DRAW"},{"amount",1}},json{{"kind","DEBUFF_PLAYER"},{"power","Weakened"},{"amount",1},{"sourceMonster",false}}});
        combat["monsters"][0]["powers"].push_back(json{{"id","Artifact"},{"amount",1}});
        const auto imported=one_combat::advisor::importSilverRoot(offer);
        if(!imported.ok)throw std::runtime_error("typed startup powers import: "+imported.reason);
        auto selected=battleContextFromWire(imported.wire);
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT,1).execute(selected);
        const auto &monster=selected.monsters.arr[0];
        if(monster.getStatus<MonsterStatus::ARTIFACT>()!=0 || monster.hasStatus<MonsterStatus::WEAK>()
                || monster.getStatus<MonsterStatus::VULNERABLE>()!=1 || selected.player.getStatus<PlayerStatus::WEAK>()!=1
                || selected.player.wasJustApplied<PlayerStatus::WEAK>())throw std::runtime_error("typed starter debuff order/artifact mismatch");
        int wounds=0;for(int n=0;n<selected.cards.cardsInHand;++n)wounds+=selected.cards.hand[n].id==CardId::WOUND;
        for(const auto &card:selected.cards.drawPile)wounds+=card.id==CardId::WOUND;
        if(wounds!=2)throw std::runtime_error("Mark of Pain did not create two fair shuffled Wounds");
        auto invalid=offer;invalid["silverRoot"]["combat"]["pendingActionQueue"][0]["amount"]=3;
        if(one_combat::advisor::importSilverRoot(invalid).ok)throw std::runtime_error("unqualified Wound count accepted");
    }
    {
        // Live problem 105 (seed 111200643): Champion Belt's Weak, from Bag
        // of Marbles' Vulnerable, queued behind Gambling Chip's choice.
        auto observation=genericObservation(fixtures[0],"champion-belt-weak-tail");
        auto &combat=observation["silverRoot"]["combat"];
        combat["relics"].push_back(json{{"id","Champion Belt"},{"counter",-1},{"usedUp",false}});
        const auto prototype=combat["hand"][0];
        combat["hand"]=json::array();
        json choices=json::array();
        for (int i=0;i<3;++i) {
            auto card=prototype;card["id"]="Strike_R";card["uuid"]="belt-"+std::to_string(i);
            combat["hand"].push_back(card);
            choices.push_back(json{{"uuid",card["uuid"]},{"choiceIndex",i+1}});
        }
        combat["cardSelect"]=json{{"task","GAMBLE"},{"origin","HAND_SELECT"},{"pickCount",99},
            {"canPickZero",true},{"canPickAnyNumber",true},{"selectedBits",0},{"selectedCount",0},
            {"liveChoices",choices},{"continuation","public_actions"},{"cards",json::array()},
            {"actionClass","com.megacrit.cardcrawl.actions.unique.GamblingChipAction"}};
        combat["pendingActionQueue"]=json::array({json{{"kind","DEBUFF_ENEMY"},{"power","Weakened"},{"amount",1},
            {"slot",0},{"sourceMonster",false}}});
        const auto imported=one_combat::advisor::importSilverRoot(observation);
        if(!imported.ok)throw std::runtime_error("Champion Belt Weak tail import: "+imported.reason);
        if(!imported.wire.pendingActionQueueObserved || imported.wire.pendingActionQueue.size()!=1
                || imported.wire.pendingActionQueue[0].kind!=silver_bridge::PendingActionKind::DEBUFF_ENEMY
                || imported.wire.pendingActionQueue[0].monster!=0)
            throw std::runtime_error("Champion Belt Weak tail is not [DEBUFF_ENEMY monster 0]");
        auto native=battleContextFromWire(json(imported.wire).get<silver_bridge::BattleStateWire>());
        const auto recaptured=wireFromSearchState(native,searchContextFromWire(imported.wire));
        if(!recaptured.pendingActionQueueObserved || recaptured.pendingActionQueue.size()!=1
                || recaptured.pendingActionQueue[0].kind!=silver_bridge::PendingActionKind::DEBUFF_ENEMY)
            throw std::runtime_error("native Champion Belt Weak tail not recaptured");
        setenv("STS_SILVER_CHAMPION_BELT_WEAK_QUEUE","0",1);
        const auto legacy=wireFromSearchState(native,searchContextFromWire(imported.wire));
        unsetenv("STS_SILVER_CHAMPION_BELT_WEAK_QUEUE");
        if(legacy.pendingActionQueueObserved)
            throw std::runtime_error("STS_SILVER_CHAMPION_BELT_WEAK_QUEUE=0 did not restore the unobserved native tail");
        const int weakBefore=native.monsters.arr[0].getStatus<MonsterStatus::WEAK>();
        sts::search::Action(sts::search::ActionType::MULTI_CARD_SELECT,1).execute(native);
        if(native.inputState!=InputState::PLAYER_NORMAL
                || native.monsters.arr[0].getStatus<MonsterStatus::WEAK>()!=weakBefore+1)
            throw std::runtime_error("Champion Belt Weak tail not applied after the Gamble");
        for(int defect=0;defect<6;++defect) {
            auto bad=observation;auto &c=bad["silverRoot"]["combat"];auto &item=c["pendingActionQueue"][0];
            if(defect==0)item["amount"]=2;
            if(defect==1)item["slot"]=4;
            if(defect==2)item["power"]="Vulnerable";
            if(defect==3)item["sourceMonster"]=true;
            if(defect==4)c["relics"].erase(c["relics"].size()-1);
            if(defect==5)setenv("STS_SILVER_CHAMPION_BELT_WEAK_QUEUE","0",1);
            const auto rejected=one_combat::advisor::importSilverRoot(bad);
            unsetenv("STS_SILVER_CHAMPION_BELT_WEAK_QUEUE");
            if(rejected.ok || rejected.reason!="silver_selection_pending_actions")
                throw std::runtime_error("unqualified Champion Belt Weak tail accepted (defect "+std::to_string(defect)+")");
        }
    }
    for(int subset:{0,1}) {
        auto offer=genericObservation(fixtures[0],"toolbox-typed-relic-tail");auto &combat=offer["silverRoot"]["combat"];
        const auto prototype=combat["hand"][0];combat["hand"]=json::array();json draw=json::array();
        for(int i=0;i<7;++i){auto c=prototype;c["uuid"]="typed-draw-"+std::to_string(i);draw.push_back(c);}
        combat["draw"]=json{{"unknown",draw}};
        combat["cardSelect"]=offerSelection(1,"toolbox_actions");combat["cardSelect"]["setCostToZero"]=false;
        combat["pendingActionQueue"]=json::array({json{{"kind","DRAW"},{"amount",5}},json{{"kind","GAMBLE"}},
            json{{"kind","DRAW"},{"amount",2}},json{{"kind","UPGRADE_RANDOM"}},json{{"kind","GAIN_BLOCK"},{"amount",10}},
            json{{"kind","GAIN_ENERGY"},{"amount",1}},json{{"kind","BUFF_PLAYER"},{"power","Strength"},{"amount",2},{"sourceMonster",false}},
            json{{"kind","BUFF_PLAYER"},{"power","Artifact"},{"amount",1},{"sourceMonster",false}},
            json{{"kind","DEBUFF_PLAYER"},{"power","Flex"},{"amount",2},{"sourceMonster",false}},
            json{{"kind","DAMAGE_ALL"},{"amount",3}},json{{"kind","DAMAGE_RANDOM"},{"amount",3}}});
        const auto imported=one_combat::advisor::importSilverRoot(offer);
        if(!imported.ok)throw std::runtime_error("typed Toolbox tail import: "+imported.reason);
        auto native=battleContextFromWire(imported.wire);const auto beforeEnergy=native.player.energy,beforeHp=native.monsters.arr[0].curHp;
        const auto beforeStrength=native.player.strength,beforeBlock=native.player.block;
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT,1).execute(native);
        if(native.inputState!=InputState::CARD_SELECT || native.cardSelectInfo.cardSelectTask!=CardSelectTask::GAMBLE
                || native.cards.cardsInHand!=6 || native.player.strength!=beforeStrength)
            throw std::runtime_error("typed tail failed to pause at Gambling Chip in queue order");
        const auto wire=wireFromSearchState(native,searchContextFromWire(imported.wire));
        if(!wire.pendingActionQueueObserved || wire.pendingActionQueue.size()!=9)
            throw std::runtime_error("typed queue lost after first selection");
        auto restored=battleContextFromWire(json(wire).get<silver_bridge::BattleStateWire>());
        sts::search::Action(sts::search::ActionType::MULTI_CARD_SELECT,subset).execute(restored);
        if(restored.inputState!=InputState::PLAYER_NORMAL || restored.cards.cardsInHand!=8
                || restored.player.energy!=beforeEnergy+1 || restored.player.strength!=beforeStrength+2
                || restored.player.block!=beforeBlock+10 || restored.player.artifact!=0
                || restored.player.hasStatus<PlayerStatus::LOSE_STRENGTH>() || restored.monsters.arr[0].curHp!=beforeHp-6)
            throw std::runtime_error("typed relic tail lost ordered effects after Gambling Chip");
        int upgraded=0;for(int n=0;n<restored.cards.cardsInHand;++n)upgraded+=restored.cards.hand[n].isUpgraded();
        if(upgraded!=1)throw std::runtime_error("Warped Tongs pending random upgrade not applied once");
        for(int defect=0;defect<4;++defect){auto bad=offer;auto &c=bad["silverRoot"]["combat"];
            if(defect==0)c["pendingActionQueue"][0]["kind"]="ROLL_PRIVATE_MOVE";
            if(defect==1)c["pendingActionQueue"][0]["amount"]=1.5;
            if(defect==2)c["pendingActionQueue"][6]["power"]="Echo Form";
            if(defect==3)c["cardSelect"]["drawsAfter"]=json::array({5});
            if(one_combat::advisor::importSilverRoot(bad).ok)throw std::runtime_error("unsupported or duplicated typed continuation accepted");}
    }
    {
        auto offer = genericObservation(fixtures[0], "toolbox-before-opening-draw");
        auto &combat = offer["silverRoot"]["combat"];
        auto prototype = combat["hand"][0];
        combat["hand"] = json::array();
        json draw = json::array();
        for (int i = 0; i < 7; ++i) {
            auto card = prototype; card["uuid"] = "opening-draw-" + std::to_string(i);
            draw.push_back(card);
        }
        combat["draw"] = json{{"unknown", draw}};
        combat["cardSelect"] = offerSelection(1, "toolbox_draw");
        combat["cardSelect"]["setCostToZero"] = false;
        combat["cardSelect"]["drawAfter"] = 5;
        auto bagOffer = offer;
        bagOffer["silverRoot"]["combat"]["cardSelect"].erase("drawAfter");
        bagOffer["silverRoot"]["combat"]["cardSelect"]["drawsAfter"] = json::array({5, 2});
        const auto bagImported = one_combat::advisor::importSilverRoot(bagOffer);
        if (!bagImported.ok) throw std::runtime_error("Toolbox Bag import: " + bagImported.reason);
        for (int defect = 0; defect < 3; ++defect) {
            auto bad = bagOffer;
            auto &selection = bad["silverRoot"]["combat"]["cardSelect"];
            if (defect == 0) selection["drawsAfter"] = json::array({5, 2.5});
            if (defect == 1) selection["drawAfter"] = 5;
            if (defect == 2) selection["origin"] = "HAND_SELECT";
            if (one_combat::advisor::importSilverRoot(bad).ok)
                throw std::runtime_error("malformed ordered Toolbox continuation accepted");
        }
        auto bag = battleContextFromWire(bagImported.wire);
        const auto bagWire = wireFromSearchState(bag, searchContextFromWire(bagImported.wire));
        if (bagWire.cardSelect.drawsAfter != std::vector<int>({5, 2}))
            throw std::runtime_error("Toolbox separate draw actions lost in wire");
        bag.cards.drawPile.assignConcrete(std::vector<CardInstance>(bag.cards.drawPile.begin(), bag.cards.drawPile.end()));
        const auto bagBytes = serializeBattleContext(bag);
        const auto bagRestored = deserializeBattleContext(bagBytes.data(), bagBytes.size());
        if (bagRestored.cardSelectInfo.drawsAfter != std::vector<int>({5, 2}))
            throw std::runtime_error("Toolbox separate draws lost in binary snapshot");
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT, 1).execute(bag);
        if (bag.cards.cardsInHand != 8 || !bag.cards.drawPile.empty()
                || bag.cards.hand[0].id != CardId::SHRUG_IT_OFF || bag.cards.hand[0].costForTurn != 1
                || !bag.cardSelectInfo.drawsAfter.empty())
            throw std::runtime_error("Toolbox Bag did not execute both ordered draws");
        const auto imported = one_combat::advisor::importSilverRoot(offer);
        if (!imported.ok) throw std::runtime_error("Toolbox opening draw import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        const auto roundtrip = wireFromSearchState(selected, searchContextFromWire(imported.wire));
        if (roundtrip.cardSelect.drawAfter != 5) throw std::runtime_error("Toolbox pending draw lost");
        json selectionWire = roundtrip.cardSelect;
        if (selectionWire.get<silver_bridge::CardSelectWire>().drawAfter != 5)
            throw std::runtime_error("Toolbox pending draw JSON roundtrip failed");
        selectionWire.erase("drawAfter");
        if (selectionWire.get<silver_bridge::CardSelectWire>().drawAfter != 0)
            throw std::runtime_error("legacy card-select wire did not default absent continuation");
        // Binary snapshots intentionally require a concrete sampled order.
        // This fixture's seven cards are identical except physical UUID;
        // fixing that order preserves the draw behavior being tested.
        selected.cards.drawPile.assignConcrete(std::vector<CardInstance>(selected.cards.drawPile.begin(), selected.cards.drawPile.end()));
        const auto binary = serializeBattleContext(selected);
        auto restored = deserializeBattleContext(binary.data(), binary.size());
        if (binary.at(8) != 4 || restored.cardSelectInfo.setCostToZero
                || restored.cardSelectInfo.drawAfter != 5)
            throw std::runtime_error("Toolbox binary continuation roundtrip failed");
        // Build the exact visible v1 layout by dropping the appended v2
        // group-6 fields and v4 group 8, then adjusting all lengths.
        auto legacy = binary;
        const auto read32 = [&](std::size_t offset) {
            std::uint32_t value = 0;
            for (int i = 0; i < 4; ++i) value |= std::uint32_t(legacy.at(offset+i)) << (8*i);
            return value;
        };
        const auto write32 = [&](std::size_t offset, std::uint32_t value) {
            for (int i = 0; i < 4; ++i) legacy.at(offset+i) = (value >> (8*i)) & 255;
        };
        std::size_t group = 16;
        while (legacy.at(group) != 6) group += 5 + read32(group+1);
        const auto oldSize = read32(group+1);
        legacy.erase(legacy.begin()+group+5+oldSize-17, legacy.begin()+group+5+oldSize);
        write32(group+1, oldSize-17);
        group = 16;
        while (group < legacy.size() && legacy.at(group) != 8) {
            if (legacy.at(group) == 7)
                throw std::runtime_error("visible legacy binary fixture unexpectedly contains hidden intents");
            group += 5 + read32(group+1);
        }
        if (group == legacy.size())
            throw std::runtime_error("current binary fixture omitted persistent monster group");
        const auto persistentSize = read32(group+1);
        legacy.erase(legacy.begin()+group, legacy.begin()+group+5+persistentSize);
        write32(8, 1); write32(12, legacy.size());
        const auto legacyRestored = deserializeBattleContext(legacy.data(), legacy.size());
        if (legacyRestored.inputState != selected.inputState
                || legacyRestored.cardSelectInfo.cards != selected.cardSelectInfo.cards
                || !legacyRestored.cardSelectInfo.setCostToZero || legacyRestored.cardSelectInfo.drawAfter != 0)
            throw std::runtime_error("legacy binary offer defaults failed");
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT, 1).execute(restored);
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT, 1).execute(selected);
        if (restored.cards.cardsInHand != selected.cards.cardsInHand
                || restored.cards.drawPile.size() != selected.cards.drawPile.size()
                || restored.cards.hand[0].id != selected.cards.hand[0].id
                || restored.cards.hand[0].costForTurn != selected.cards.hand[0].costForTurn
                || restored.inputState != selected.inputState || restored.cardSelectInfo.drawAfter != 0)
            throw std::runtime_error("Toolbox binary restore changed selection behavior");
        if (selected.cards.cardsInHand != 6 || selected.cards.drawPile.size() != 2
            || selected.cards.hand[0].id != CardId::SHRUG_IT_OFF || selected.cards.hand[0].costForTurn != 1
            || selected.cardSelectInfo.drawAfter != 0 || selected.inputState != InputState::PLAYER_NORMAL)
            throw std::runtime_error("Toolbox did not create normal-cost card before opening draw");
    }
    for (int choice : {1, 3}) {
        auto offer = genericObservation(fixtures[1], "codex-end-turn-offer");
        auto &combat = offer["silverRoot"]["combat"];
        combat["relics"].push_back(json{{"id", "Nilry's Codex"}, {"counter", -1}, {"usedUp", false}});
        combat["cardSelect"] = offerSelection(1, "codex_end_turn");
        combat["cardSelect"]["task"] = "CODEX";
        combat["cardSelect"]["canPickZero"] = true;
        combat["cardSelect"]["setCostToZero"] = false;
        combat["cardSelect"]["data0"] = 0;
        one_combat::advisor::SilverImportContext context;
        const auto imported = one_combat::advisor::importSilverRoot(offer, context);
        if (!imported.ok || !imported.wire.endTurnQueued)
            throw std::runtime_error("Codex continuation import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        const int nextId = selected.cards.nextUniqueCardId;
        auto poweredOffer = offer;
        auto &poweredCombat = poweredOffer["silverRoot"]["combat"];
        poweredCombat["relics"].push_back(json{{"id", "StoneCalendar"}, {"counter", 7}, {"usedUp", false}});
        poweredCombat["cardSelect"]["blocksAfter"] = json::array({3, 4});
        poweredCombat["cardSelect"]["damageAllBeforeBlocks"] = 52;
        const auto poweredImport = one_combat::advisor::importSilverRoot(poweredOffer);
        if (!poweredImport.ok) throw std::runtime_error("Codex block/Calendar continuation import: " + poweredImport.reason);
        auto powered = battleContextFromWire(poweredImport.wire);
        powered.monsters.arr[0].curHp = powered.monsters.arr[0].maxHp = 200;
        powered.player.block = 0;
        auto withoutBlocks = powered; withoutBlocks.cardSelectInfo.blocksAfter.clear();
        auto lethal = powered; lethal.monsters.arr[0].curHp = 30;
        const int lethalTurn = lethal.turn;
        auto oracle = powered;
        oracle.cardSelectInfo.blocksAfter.clear(); oracle.cardSelectInfo.damageAllBeforeBlocks = 0;
        oracle.addToBot(Actions::DamageAllEnemy(52));
        oracle.addToBot(Actions::GainBlock(3)); oracle.addToBot(Actions::GainBlock(4));
        const sts::search::Action action(sts::search::ActionType::SINGLE_CARD_SELECT, choice);
        action.execute(powered); action.execute(oracle); action.execute(withoutBlocks); action.execute(lethal);
        if (lethal.outcome != Outcome::PLAYER_VICTORY || lethal.turn != lethalTurn)
            throw std::runtime_error("lethal Codex Calendar continuation advanced another turn");
        if (powered.player.curHp != withoutBlocks.player.curHp + 7)
            throw std::runtime_error("Codex self blocks did not prevent the pending monster attack damage");
        if (powered.monsters.arr[0].curHp != 148 || powered.monsters.arr[0].curHp != oracle.monsters.arr[0].curHp
                || powered.player.curHp != oracle.player.curHp || powered.player.block != oracle.player.block
                || powered.turn != oracle.turn || !powered.cardSelectInfo.blocksAfter.empty()
                || powered.cardSelectInfo.damageAllBeforeBlocks != 0)
            throw std::runtime_error("Codex pending damage/block sequence duplicated or omitted");
        const auto semantic = sts::search::semanticFromSearchAction(selected, action);
        const auto lowered = one_combat::advisor::selectedLiveAction(semantic, context, offer);
        if (lowered.value("kind", "") != (choice == 3 ? "skip" : "choose"))
            throw std::runtime_error("Codex choice/Skip lowering failed");
        action.execute(selected);
        if (selected.turn != imported.wire.turn + 1 || selected.inputState != InputState::PLAYER_NORMAL
            || selected.cards.nextUniqueCardId != nextId + (choice == 3 ? 0 : 1)
            || selected.endTurnQueued || selected.turnHasEnded)
            throw std::runtime_error("Codex did not resume exactly one end-turn/monster cycle");
        auto invalid = offer;
        invalid["silverRoot"]["combat"]["cardSelect"]["canPickZero"] = false;
        if (one_combat::advisor::importSilverRoot(invalid).ok)
            throw std::runtime_error("unqualified Codex continuation accepted");
    }
    // Nilry's Codex pauses before these exact hand-owned end-turn cards.
    // Preserve pending blocks -> Burn/Decay damage -> discard -> one turn.
    for (int choice : {0,3}) for (bool upgraded : {false,true}) {
        auto offer = genericObservation(fixtures[0], "codex-status-queue");
        auto &combat=offer["silverRoot"]["combat"];
        combat["relics"].push_back({{"id","Nilry's Codex"},{"counter",-1},{"usedUp",false}});
        combat["cardSelect"]=offerSelection(1,"codex_end_turn");
        combat["cardSelect"]["task"]="CODEX";
        combat["cardSelect"]["canPickZero"]=true;
        combat["cardSelect"]["setCostToZero"]=false;
        combat["cardSelect"]["data0"]=0;
        combat["cardSelect"]["blocksAfter"]=json::array({3});
        combat["hand"]=json::array(); combat["pendingCardQueue"]=json::array();
        for(const std::string id:{"Burn","Decay"}) {
            auto card=genericObservation(fixtures[0],"card")["silverRoot"]["combat"]["hand"][0];
            card["id"]=id;card["uuid"]="end-turn-"+id;card["cost"]=card["costForTurn"]=-2;
            card["upgraded"]=id=="Burn" && upgraded;card["freeToPlayOnce"]=false;card["retain"]=false;
            combat["hand"].push_back(card);
            combat["pendingCardQueue"].push_back({{"card",card},{"target",0},{"energyOnUse",2},
                {"isEndTurn",false},{"triggerOnUse",false},{"ignoreEnergyTotal",false},{"freeToPlay",false},
                {"randomTarget",false},{"autoplay",false},{"regretCardCount",0},{"purgeOnUse",false},
                {"exhaustOnUse",false},{"endTurnAutoPlay",true},{"noTriggerOwner","codex_end_turn"}});
        }
        const auto imported=one_combat::advisor::importSilverRoot(offer);
        if(!imported.ok || imported.wire.pendingCardQueue.size()!=2)
            throw std::runtime_error("Codex Burn/Decay import: "+imported.reason);
        auto root=battleContextFromWire(imported.wire);
        root.player.block=0;root.player.curHp=root.player.maxHp=80;
        // Public deterministic nonattack isolates end-turn status damage.
        root.monsters.arr[0].id=MonsterId::CULTIST;
        root.monsters.arr[0].moveHistory[0]=MMID::CULTIST_INCANTATION;
        auto oracle=root;
        oracle.cardQueue.clear();oracle.cards.cardsInHand=0;
        oracle.cardSelectInfo.blocksAfter.clear();
        oracle.addToBot(Actions::GainBlock(3));
        oracle.addToBot(Actions::DamagePlayer(upgraded?4:2,true));
        oracle.addToBot(Actions::DamagePlayer(2,true));
        auto lethal=root;lethal.player.curHp=1;lethal.cardSelectInfo.blocksAfter.clear();
        const int oldTurn=root.turn;
        const sts::search::Action action(sts::search::ActionType::SINGLE_CARD_SELECT,choice);
        action.execute(root);action.execute(oracle);action.execute(lethal);
        if(root.player.curHp!=80-(upgraded?3:1) || root.player.curHp!=oracle.player.curHp
                || root.turn!=oldTurn+1 || root.turn!=oracle.turn || !root.cardQueue.isEmpty()
                || root.endTurnQueued || root.turnHasEnded)
            throw std::runtime_error("Codex queued status order/damage/end-turn mismatch");
        if(lethal.outcome!=Outcome::PLAYER_LOSS || lethal.turn!=oldTurn)
            throw std::runtime_error("lethal Codex Burn advanced another turn");
        const auto reject=[&](json bad) {
            if(one_combat::advisor::importSilverRoot(bad).ok)
                throw std::runtime_error("unqualified Codex no-trigger queue accepted");
        };
        auto bad=offer;bad["silverRoot"]["combat"]["pendingCardQueue"][0].erase("noTriggerOwner");reject(bad);
        bad=offer;bad["silverRoot"]["combat"]["pendingCardQueue"][0]["endTurnAutoPlay"]=false;reject(bad);
        bad=offer;bad["silverRoot"]["combat"]["pendingCardQueue"][0]["card"]["id"]="Regret";reject(bad);
        bad=offer;bad["silverRoot"]["combat"]["hand"].erase(0);reject(bad);
        bad=offer;bad["silverRoot"]["combat"]["pendingCardQueue"].push_back(combat["pendingCardQueue"][0]);reject(bad);
        bad=offer;bad["silverRoot"]["combat"]["relics"].push_back({{"id","Unceasing Top"},{"counter",0},{"usedUp",false}});
        if (!one_combat::advisor::importSilverRoot(bad).ok)
            throw std::runtime_error("Codex end-turn barrier failed to qualify Unceasing Top");
    }
    for (bool top : {false, true}) for (bool artifact : {false, true}) for (int choice : {1, 3}) {
        auto offer=genericObservation(fixtures[0],"codex-queued-curses");
        auto &combat=offer["silverRoot"]["combat"];
        combat["relics"].push_back({{"id","Nilry's Codex"},{"counter",-1},{"usedUp",false}});
        if(top)combat["relics"].push_back({{"id","Unceasing Top"},{"counter",0},{"usedUp",false}});
        combat["cardSelect"]=offerSelection(1,"codex_end_turn");
        combat["cardSelect"]["task"]="CODEX";combat["cardSelect"]["canPickZero"]=true;
        combat["cardSelect"]["setCostToZero"]=false;combat["cardSelect"]["data0"]=0;
        auto prototype=combat["hand"][0];combat["hand"]=json::array();combat["pendingCardQueue"]=json::array();
        for(const std::string id:{"Doubt","Shame","Regret"}) {
            auto card=prototype;card["id"]=id;card["uuid"]="end-"+id;
            card["cost"]=-2;card["costForTurn"]=-2;card["upgraded"]=false;
            card["freeToPlayOnce"]=false;card["retain"]=false;combat["hand"].push_back(card);
            combat["pendingCardQueue"].push_back({{"card",card},{"target",0},{"energyOnUse",0},
                {"isEndTurn",false},{"triggerOnUse",false},{"ignoreEnergyTotal",false},{"freeToPlay",false},
                {"randomTarget",false},{"autoplay",false},{"regretCardCount",id=="Regret"?7:0},
                {"purgeOnUse",false},{"exhaustOnUse",false},{"endTurnAutoPlay",true},{"noTriggerOwner","codex_end_turn"}});
        }
        const auto imported=one_combat::advisor::importSilverRoot(offer);
        if(!imported.ok)throw std::runtime_error("Codex curse/Top import: "+imported.reason);
        auto state=battleContextFromWire(imported.wire);
        state.player.curHp=state.player.maxHp=80;state.player.block=20;
        if(artifact)state.player.buff<PlayerStatus::ARTIFACT>(2);
        const int turn=state.turn;
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT,choice).execute(state);
        if(state.player.curHp!=73 || state.turn!=turn+1 || state.cards.cardsInHand!=5
            || state.player.getStatus<PlayerStatus::WEAK>()!=(artifact?0:1)
            || state.player.getStatus<PlayerStatus::FRAIL>()!=(artifact?0:1)
            || state.player.getStatus<PlayerStatus::ARTIFACT>()!=0 || !state.cardQueue.isEmpty())
            throw std::runtime_error("Codex curse debuff/Artifact/stored-Regret/Top continuation mismatch");
        auto bad=offer;bad["silverRoot"]["combat"]["pendingCardQueue"][2]["regretCardCount"]=11;
        if(one_combat::advisor::importSilverRoot(bad).ok)throw std::runtime_error("invalid captured Regret amount accepted");
    }
    for (const auto &cardName : {"Brutality", "Combust"}) {
        auto observation = genericObservation(fixtures[0], "ironclad-persistent-power-card");
        observation["silverRoot"]["combat"]["hand"][0]["id"] = cardName;
        const auto imported = one_combat::advisor::importSilverRoot(observation);
        if (!imported.ok) throw std::runtime_error("Ironclad power card rejected: " + imported.reason);
    }
    for (int copies : {1, 2}) {
        for (int handSize : {7, 9, 10}) {
            auto offer = genericObservation(fixtures[0], "colorless-potion-offer");
            auto &combat = offer["silverRoot"]["combat"];
            auto prototype = combat["hand"][0];
            combat["hand"] = json::array();
            for (int i = 0; i < handSize; ++i) {
                auto card = prototype;
                card["uuid"] = "offer-hand-" + std::to_string(i);
                combat["hand"].push_back(card);
            }
            combat["cardSelect"] = offerSelection(copies, "none");
            one_combat::advisor::SilverImportContext context;
            const auto imported = one_combat::advisor::importSilverRoot(offer, context);
            if (!imported.ok) throw std::runtime_error("Colorless Potion offer import: " + imported.reason);
            auto selected = battleContextFromWire(imported.wire);
            const auto beforeDiscard = selected.cards.discardPile.size();
            const auto actions = sts::search::Action::enumerateCardSelectActions(selected);
            if (actions.size() != 3) throw std::runtime_error("Discovery option count changed");
            auto semantic = sts::search::semanticFromSearchAction(selected, actions[1]);
            const auto lowered = one_combat::advisor::selectedLiveAction(semantic, context, offer);
            if (lowered.value("kind", "") != "choose" || lowered.value("choiceIndex", 0) != 2)
                throw std::runtime_error("Discovery option occurrence lowering failed");
            actions[1].execute(selected);
            if (selected.inputState != InputState::PLAYER_NORMAL
                || selected.cards.cardsInHand != std::min(10, handSize + copies)
                || selected.cards.discardPile.size() != beforeDiscard + std::max(0, handSize + copies - 10))
                throw std::runtime_error("Discovery copy count/full-hand destination mismatch");
            int created = 0;
            const auto checkCreated = [&](const auto &card) {
                if (card.id == CardId::SHRUG_IT_OFF) {
                    if (card.costForTurn != 0 || card.isUpgraded())
                        throw std::runtime_error("Discovery lost zero-cost/unupgraded card semantics");
                    ++created;
                }
            };
            for (int i = 0; i < selected.cards.cardsInHand; ++i) checkCreated(selected.cards.hand[i]);
            for (const auto &card : selected.cards.discardPile) checkCreated(card);
            if (created != copies) throw std::runtime_error("Discovery generated wrong number of copies");
            auto ambiguous = offer;
            ambiguous["silverRoot"]["combat"]["cardSelect"]["cards"][0] = "Shrug It Off";
            if (one_combat::advisor::importSilverRoot(ambiguous).reason != "silver_card_reward_option_state"
                || !one_combat::advisor::selectedLiveAction(semantic, context, ambiguous).is_null())
                throw std::runtime_error("ambiguous Discovery offer accepted/lowered");
            semantic.optionCardId = static_cast<std::int16_t>(CardId::BASH);
            if (!one_combat::advisor::selectedLiveAction(semantic, context, offer).is_null())
                throw std::runtime_error("absent Discovery option lowered");
        }
    }
    {
        auto afterPower = genericObservation(fixtures[0], "offer-after-completed-power");
        auto &combat = afterPower["silverRoot"]["combat"];
        auto historical = combat["hand"][0];
        historical["id"] = "Inflame"; historical["uuid"] = "completed-inflame";
        historical["cost"] = historical["costForTurn"] = 1;
        afterPower["silverRoot"]["decisionInTurn"] = 1;
        combat["cardsPlayedThisTurn"] = 1;
        combat["playerPowers"] = json::array({json{{"id", "Strength"}, {"amount", 2}}});
        CardQueueItemWire queue;
        combat["curCardQueueItem"] = producerQueueJson(queue);
        combat["curCardQueueItem"]["card"] = historical;
        combat["cardSelect"] = offerSelection(1, "none");
        const auto imported = one_combat::advisor::importSilverRoot(afterPower);
        if (!imported.ok || imported.wire.curCardQueueItem.card.id != static_cast<int>(CardId::INVALID))
            throw std::runtime_error("standalone offer retained completed power as interrupted card");
        auto selected = battleContextFromWire(imported.wire);
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT, 1).execute(selected);
        if (selected.player.strength != 2 || selected.inputState != InputState::PLAYER_NORMAL)
            throw std::runtime_error("standalone offer replayed a completed historical power");
    }
    for (bool upgraded : {false, true}) for(int tail:{0,1,2}) {
        // tail 2: Hex's Dazed queued behind the choice (live seed 111200415).
        const bool exactTail=tail>0, hexTail=tail==2;
        auto discovery = genericObservation(fixtures[0], "discovery-card-continuation");
        auto &root = discovery["silverRoot"];
        auto &combat = root["combat"];
        auto card = combat["hand"][0];
        combat["hand"].erase(combat["hand"].begin());
        card["id"] = "Discovery"; card["uuid"] = "played-discovery";
        card["cost"] = card["costForTurn"] = 1;
        card["upgraded"] = upgraded;
        root["decisionInTurn"] = 1;
        combat["cardsPlayedThisTurn"] = 1; combat["skillsPlayedThisTurn"] = 1;
        combat["energy"] = 2;
        combat["playedThisTurn"] = json::array({card});
        combat["lastCard"] = card;
        CardQueueItemWire queue;
        queue.triggerOnUse = true; queue.energyOnUse = 1; queue.exhaustOnUse = !upgraded;
        combat["curCardQueueItem"] = producerQueueJson(queue);
        combat["curCardQueueItem"]["card"] = card;
        combat["cardSelect"] = offerSelection(1, "discovery_card");
        if(exactTail) {
            combat["cardSelect"]["continuation"]="source_card_actions";
            combat["pendingCardQueue"]=json::array();
            combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"])});
        }
        if(hexTail) {
            combat["playerPowers"].push_back(json{{"id","Hex"},{"amount",1}});
            combat["pendingActionQueue"].insert(combat["pendingActionQueue"].begin(),json{{"kind","SHUFFLE_DAZED"},{"amount",1}});
            for(int defect=0;defect<3;++defect) {
                auto bad=discovery;auto &c=bad["silverRoot"]["combat"];
                if(defect==0)c["pendingActionQueue"][0]["amount"]=2;
                if(defect==1)c["playerPowers"].erase(c["playerPowers"].size()-1);
                if(defect==2)setenv("STS_SILVER_HEX_DAZED_QUEUE","0",1);
                const auto rejected=one_combat::advisor::importSilverRoot(bad);
                unsetenv("STS_SILVER_HEX_DAZED_QUEUE");
                if(rejected.ok || rejected.reason!="silver_selection_pending_actions")
                    throw std::runtime_error("unqualified Hex Dazed tail accepted");
            }
        }
        one_combat::advisor::SilverImportContext context;
        const auto imported = one_combat::advisor::importSilverRoot(discovery, context);
        if (!imported.ok) throw std::runtime_error("Discovery cleanup import: " + imported.reason);
        auto selected = battleContextFromWire(imported.wire);
        const auto discoveryId = imported.wire.curCardQueueItem.card.uniqueId;
        if (imported.wire.nextUniqueCardId <= discoveryId)
            throw std::runtime_error("resumed Discovery would reuse interrupted physical card ID");
        const int handSize = selected.cards.cardsInHand;
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT, 1).execute(selected);
        const auto &destination = upgraded ? selected.cards.discardPile : selected.cards.exhaustPile;
        if (selected.inputState != InputState::PLAYER_NORMAL || selected.cards.cardsInHand != handSize + 1
            || std::none_of(destination.begin(), destination.end(), [discoveryId](const auto &c) {
                return c.id == CardId::DISCOVERY && c.uniqueId == discoveryId;
            }))
            throw std::runtime_error("Discovery cleanup did not preserve exhaust/discard semantics");
        const auto dazed=std::count_if(selected.cards.drawPile.begin(),selected.cards.drawPile.end(),
            [](const auto &c){return c.id==CardId::DAZED;});
        if(dazed!=(hexTail?1:0))throw std::runtime_error("Hex Dazed tail not applied exactly once");
    }
    {
        // Native Discovery under Hex leaves the same tail: Dazed, then cleanup.
        GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
        game.act=2; game.floorNum=21;
        BattleContext live; live.init(game, MonsterEncounter::CHOSEN_AND_BYRDS);
        live.player.setHasStatus<PlayerStatus::HEX>(true);
        CardInstance discoveryCard(CardId::DISCOVERY); discoveryCard.uniqueId=930;
        live.cards.moveToHand(discoveryCard); live.player.energy=3;
        sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::DISCOVERY)
            throw std::runtime_error("Hex fixture did not open Discovery's choice");
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
        const auto wire=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x7151bu);
        if(!wire.pendingActionQueueObserved || wire.pendingActionQueue.size()!=2
                || wire.pendingActionQueue[0].kind!=silver_bridge::PendingActionKind::SHUFFLE_DAZED
                || wire.pendingActionQueue[0].amount!=1
                || wire.pendingActionQueue[1].kind!=silver_bridge::PendingActionKind::USE_CARD)
            throw std::runtime_error("native Discovery under Hex tail is not [SHUFFLE_DAZED, USE_CARD]");
        setenv("STS_SILVER_HEX_DAZED_QUEUE","0",1);
        const auto legacy=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x7151bu);
        unsetenv("STS_SILVER_HEX_DAZED_QUEUE");
        if(legacy.pendingActionQueueObserved)
            throw std::runtime_error("STS_SILVER_HEX_DAZED_QUEUE=0 did not restore the legacy tail");
        auto restored=battleContextFromWire(json(wire).get<silver_bridge::BattleStateWire>());
        auto reference=live;
        const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
        pick.execute(restored); pick.execute(reference);
        const auto count=[](const auto &pile){return std::count_if(pile.begin(),pile.end(),[](const auto &c){return c.id==CardId::DAZED;});};
        if(count(restored.cards.drawPile)!=1 || count(reference.cards.drawPile)!=1
                || restored.inputState!=InputState::PLAYER_NORMAL)
            throw std::runtime_error("Hex Dazed tail lost in the wire roundtrip");
    }
    for (const char *reason : {"silver_card_reward_end_turn_continuation", "silver_card_reward_toolbox_cost",
                              "silver_card_reward_skip_unrepresentable", "silver_card_reward_pending_actions"}) {
        auto blocked = genericObservation(fixtures[0], "blocked-offer");
        blocked["silverRoot"]["combat"]["cardSelect"] = json{{"task", ""}, {"origin", "CARD_REWARD"},
            {"unsupportedReason", reason}};
        if (one_combat::advisor::importSilverRoot(blocked).reason != reason)
            throw std::runtime_error("combat offer rejection lost its precise reason");
    }
    for (const auto &invalidCards : {json::array({"Anger", "Shrug It Off"}),
            json::array({"Anger", "Shrug It Off", "Flash of Steel", "Bash"}),
            json::array({"Anger", "Shrug It Off", json{{"id", "Flash of Steel"}, {"upgraded", true}}})}) {
        auto invalid = genericObservation(fixtures[0], "invalid-offer");
        invalid["silverRoot"]["combat"]["cardSelect"] = offerSelection(1, "none");
        invalid["silverRoot"]["combat"]["cardSelect"]["cards"] = invalidCards;
        if (one_combat::advisor::importSilverRoot(invalid).ok)
            throw std::runtime_error("Discovery offer was silently truncated or flattened");
    }
    auto unknownSelection = nativeSelection;
    // A timed-out hand-selection action can disappear after confirmation
    // without retrieving its selected physical card. The remaining piles
    // can otherwise look importable despite the missing card.
    auto orphanedSelection = genericObservation(fixtures[0], "orphaned-hand-selection");
    orphanedSelection["silverRoot"]["combat"]["orphanedHandSelection"] = true;
    if (one_combat::advisor::importSilverRoot(orphanedSelection).reason
            != "silver_orphaned_hand_selection")
        throw std::runtime_error("abandoned hand selection was accepted as ordinary play");
    unknownSelection["silverRoot"]["combat"]["cardSelect"]["task"] = "";
    // Unknown selectors must not become normal play or be obscured by an
    // unrelated unsupported projection field at a resumed combat boundary.
    unknownSelection["silverRoot"]["combat"]["damageTrackingExact"] = false;
    const auto unknownSelectionImported = one_combat::advisor::importSilverRoot(unknownSelection);
    if (unknownSelectionImported.ok
        || unknownSelectionImported.reason != "silver_unmapped_selection_task")
        throw std::runtime_error("unknown combat selection was not explicitly unsupported");

    for (const auto &root : fixtures) {
        for (const auto card : {CardId::STRIKE_RED, CardId::DEFEND_RED}) {
            const auto successor = successorFixture(root, card);
            auto imported = one_combat::advisor::importSilverRoot(successor.observation);
            if (!imported.ok)
                throw std::runtime_error(std::string("successor import failed: ")
                                         + root.name + ":" + cardId(card) + ":" + imported.reason);
            auto canonical = successor.wire;
            canonical.isolatedSearchSeed = imported.wire.isolatedSearchSeed;
            if (!convertedStatesEqualForSearch(canonical, imported.wire)) {
                throw std::runtime_error(std::string("successor parity failed: ") + root.name
                    + ":" + cardId(card)
                    + " energy=" + std::to_string(canonical.player.energy) + "/" + std::to_string(imported.wire.player.energy)
                    + " block=" + std::to_string(canonical.player.block) + "/" + std::to_string(imported.wire.player.block)
                    + " hp=" + std::to_string(canonical.monsters[0].curHp) + "/" + std::to_string(imported.wire.monsters[0].curHp)
                    + " loop=" + std::to_string(canonical.loopCount) + "/" + std::to_string(imported.wire.loopCount)
                    + " queue=" + std::to_string(canonical.curCardQueueItem.card.id) + "/" + std::to_string(imported.wire.curCardQueueItem.card.id)
                    + " cards=" + std::to_string(canonical.player.cardsPlayedThisTurn) + "/" + std::to_string(imported.wire.player.cardsPlayedThisTurn)
                    + " attacks=" + std::to_string(canonical.player.attacksPlayedThisTurn) + "/" + std::to_string(imported.wire.player.attacksPlayedThisTurn)
                    + " skills=" + std::to_string(canonical.player.skillsPlayedThisTurn) + "/" + std::to_string(imported.wire.player.skillsPlayedThisTurn)
                    + " target=" + std::to_string(canonical.player.lastTargetedMonster) + "/" + std::to_string(imported.wire.player.lastTargetedMonster)
                    + " damage=" + std::to_string(canonical.player.lastAttackUnblockedDamage) + "/" + std::to_string(imported.wire.player.lastAttackUnblockedDamage)
                    + " misc=" + std::to_string(canonical.miscBits) + "/" + std::to_string(imported.wire.miscBits)
                    + " qtarget=" + std::to_string(canonical.curCardQueueItem.target) + "/" + std::to_string(imported.wire.curCardQueueItem.target));
            }
            if (imported.wire.curCardQueueItem.card.uniqueId
                != successor.wire.curCardQueueItem.card.uniqueId)
                throw std::runtime_error(std::string("card identity changed: ") + cardId(card));
        }
    }
}
