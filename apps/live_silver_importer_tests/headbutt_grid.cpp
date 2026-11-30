// Double Tap interruption and Headbutt GRIDs with queued monster reactions (live problems).
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runHeadbuttGridChecks() {
    {
        // Real native Double Tap interruption, translated through the
        // same queue/card JSON shape emitted by the Java observer.
        GameContext game(CharacterClass::IRONCLAD, 11, 0);
        game.act=1; game.floorNum=1;
        BattleContext live; live.init(game, MonsterEncounter::JAW_WORM);
        for (int played=0;played<2;++played) {
            int idx=0;
            while (idx<live.cards.cardsInHand && live.cards.hand[idx].id!=CardId::DEFEND_RED
                    && live.cards.hand[idx].id!=CardId::STRIKE_RED) ++idx;
            if (idx==live.cards.cardsInHand) throw std::runtime_error("pending-copy fixture lacks starter card");
            sts::search::Action(sts::search::ActionType::CARD,idx,0).execute(live);
        }
        CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=900;
        live.cards.moveToHand(headbutt); live.player.buff<PlayerStatus::DOUBLE_TAP>(1);
        sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        if(live.inputState!=InputState::CARD_SELECT || live.cardQueue.size!=1)
            throw std::runtime_error("pending-copy fixture did not interrupt Headbutt");
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
        auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71517u);
        auto observation=nativeObservation(expected,"MonsterRoom","observed-headbutt-copy");
        setProducerV4CardObservation(observation,expected);
        auto &combat=observation["silverRoot"]["combat"];
        combat["cardSelect"]={{"task","HEADBUTT"},{"cards",pileJson(expected.discardPile.unknown)},
            {"pickCount",1},{"canPickZero",false},{"canPickAnyNumber",false}};
        combat["pendingCardQueue"]=json::array();
        for(const auto &item:expected.pendingCardQueue) combat["pendingCardQueue"].push_back(producerQueueJson(item));
        combat["cardSelect"]["origin"]="GRID";combat["cardSelect"]["selectedBits"]=0;
        combat["cardSelect"]["continuation"]="source_card_actions";
        combat["cardSelect"]["liveChoices"]=json::array();
        for(const auto &card:combat["discard"])
            combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
        combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"])});
        const auto imported=one_combat::advisor::importSilverRoot(observation);
        if(!imported.ok) throw std::runtime_error("producer Headbutt copy import: "+imported.reason);
        normalizeDynamicObservationIdentity(expected);
        expected.curCardQueueItem.card.uniqueId=imported.wire.curCardQueueItem.card.uniqueId;
        expected.pendingCardQueue[0].card.uniqueId=expected.curCardQueueItem.card.uniqueId;
        expected.nextUniqueCardId=imported.wire.nextUniqueCardId;
        expected.isolatedSearchSeed=imported.wire.isolatedSearchSeed;
        // HEADBUTT indexes the discard pile, not this Discovery-only
        // cache. Java's offered-card IDs populate it in the wire, while
        // the native fixture leaves it stale; align that inert metadata.
        expected.cardSelect.cards=imported.wire.cardSelect.cards;
        auto actual=battleContextFromWire(imported.wire);
        auto reference=battleContextFromWire(expected);
        if(actual.cardQueue!=reference.cardQueue || actual.actionQueue.size!=reference.actionQueue.size)
            throw std::runtime_error("producer Headbutt pending queue reconstruction mismatch");
        // First selection resumes the pending copy, opening Headbutt's
        // second selection; both physical continuations must agree.
        const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
        pick.execute(actual); pick.execute(reference);
        if(!actual.equalForSearch(reference)) {
            const auto context=searchContextFromWire(imported.wire);
            std::cerr << json::diff(json(wireFromSearchState(reference,context)),
                                    json(wireFromSearchState(actual,context))).dump(2) << '\n';
            throw std::runtime_error("producer Headbutt copied-play continuation parity failed");
        }
        // Reimport the copied selector itself: Java's purge copy shares
        // the original UUID, which has already reached the discard pile.
        const auto copiedWire=wireFromSearchState(actual,searchContextFromWire(imported.wire));
        auto second=nativeObservation(copiedWire,"MonsterRoom","copied-headbutt-selector");
        setProducerV4CardObservation(second,copiedWire);
        auto &secondCombat=second["silverRoot"]["combat"];
        secondCombat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
            {"liveChoices",json::array()}};
        for(const auto &card:secondCombat["discard"])
            secondCombat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                {"choiceIndex",secondCombat["cardSelect"]["liveChoices"].size()+1}});
        secondCombat["pendingCardQueue"]=json::array();
        secondCombat["pendingActionQueue"]=json::array({producerCleanupJson(secondCombat["curCardQueueItem"])});
        const auto secondImported=one_combat::advisor::importSilverRoot(second);
        if(!secondImported.ok)throw std::runtime_error("copied source selector reimport: "+secondImported.reason);
        auto resumed=battleContextFromWire(secondImported.wire);
        if(!resumed.curCardQueueItem.purgeOnUse || !resumed.curCardQueueItem.autoplay)
            throw std::runtime_error("copied cleanup lost purge/autoplay owner flags");
        pick.execute(resumed);
        if(resumed.inputState!=InputState::PLAYER_NORMAL)
            throw std::runtime_error("copied source selection did not finish");
        int originals=0;
        for(const auto &card:resumed.cards.discardPile)originals+=card.id==CardId::HEADBUTT;
        for(const auto &card:resumed.cards.drawPile)originals+=card.id==CardId::HEADBUTT;
        if(originals!=1)throw std::runtime_error("copied source cleanup duplicated or removed original Headbutt");
    }
    // Headbutt's discard GRID opens while the hit's monster reactions
    // are still queued behind it (Java addToBot): Malleable self-block
    // and Reactive reroll (Writhing Mass), Plated Armor loss (Shelled
    // Parasite), Flight loss (Byrd), and the defensive Guardian's Sharp
    // Hide thorns hit, the offensive Guardian's Mode Shift crossing and a
    // louse's Curl Up. Live runs 111194455/111194451/111200382/111200385/
    // 111200388/111200389 stopped here.
    // A Headbutt that kills a Darkling leaves its half-death Regrow
    // SetMoveAction queued (live seed 111200400).
    // A lethal Headbutt into a Byrd still queues Flight's reduction (live seed 111200421), also at
    // Flight 1, where native stuns the Byrd before its death (live seed 111200460).
    // Plated Armor 1 on Donu/Deca reaches 0 and is removed (live seed 111200422).
    // A non-lethal Headbutt at Flight 1 grounds a living Byrd (live problem 80).
    for (int variant=0;variant<11;++variant) {
        const auto encounter=std::array{MonsterEncounter::WRITHING_MASS, MonsterEncounter::SHELL_PARASITE,
            MonsterEncounter::THE_GUARDIAN, MonsterEncounter::THREE_BYRDS, MonsterEncounter::THE_GUARDIAN,
            MonsterEncounter::TWO_LOUSE, MonsterEncounter::THREE_DARKLINGS, MonsterEncounter::THREE_BYRDS,
            MonsterEncounter::DONU_AND_DECA, MonsterEncounter::THREE_BYRDS, MonsterEncounter::THREE_BYRDS}[variant];
        const bool mass=variant==0, guardian=variant==2, byrd=variant==3 || variant==7 || variant==9 || variant==10, shift=variant==4, louse=variant==5;
        const bool darkling=variant==6, lethal=variant==7 || variant==9, plateRemoved=variant==8, lastFlight=variant==9 || variant==10;
        const bool grounded=variant==10;
        GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
        game.act=plateRemoved?4:mass||darkling?3:guardian||shift||louse?1:2;
        game.floorNum=plateRemoved?54:mass?38:darkling?35:guardian||shift?16:louse?5:29;
        BattleContext live; live.init(game, encounter);
        auto &target=live.monsters.arr[0];
        target.block=0;
        if(shift) target.setStatus<MonsterStatus::MODE_SHIFT>(1);
        if(plateRemoved) target.buff<MonsterStatus::PLATED_ARMOR>(1);
        if(guardian) {
            // Defensive Mode after Close Up: Sharp Hide on, Roll Attack next.
            target.enterGuardianDefensiveMode();
            target.buff<MonsterStatus::SHARP_HIDE>(4);
            target.setMove(MonsterMoveId::THE_GUARDIAN_ROLL_ATTACK);
        }
        // Two skills fill the discard pile without hitting the monster.
        for (int played=0;played<2;++played) {
            CardInstance defend(CardId::DEFEND_RED); defend.uniqueId=static_cast<std::int16_t>(910+played);
            live.cards.moveToHand(defend); live.player.energy=3;
            sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        }
        const int platedBefore=target.getStatus<MonsterStatus::PLATED_ARMOR>();
        if(plateRemoved && platedBefore!=1) throw std::runtime_error("Donu/Deca fixture needs Plated Armor 1");
        if(lastFlight) target.setStatus<MonsterStatus::FLIGHT>(1);
        const int flightBefore=byrd?target.getStatus<MonsterStatus::FLIGHT>():0;
        if(byrd && flightBefore<(lastFlight?1:2)) throw std::runtime_error("Byrd fixture needs Flight above 1");
        // Flight halves Headbutt's 9 to 4 (lethal); Java FlightPower still queues its reduction because
        // calculateDamageTakenAmount halves again (2 < 3), so 3 HP is a reachable lethal hit.
        if(lethal) target.curHp=3;
        const int curlBefore=louse?target.getStatus<MonsterStatus::CURL_UP>():0;
        if(louse && (curlBefore<1 || target.curHp<=12)) throw std::runtime_error("louse fixture needs Curl Up and HP above 12");
        if(darkling) {
            // Ink Bottle's 10th card queues its draw ahead of the cleanup, as live.
            target.curHp=5;
            live.player.setHasRelic<RelicId::INK_BOTTLE>(true); live.player.inkBottleCounter=9;
        }
        const int hpBefore=target.curHp;
        const std::array<MonsterMoveId,2> preHitMoves{target.moveHistory[0],target.moveHistory[1]};
        CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=920;
        live.cards.moveToHand(headbutt); live.player.energy=3;
        sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::HEADBUTT)
            throw std::runtime_error("monster-reaction fixture did not open Headbutt's selection");
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
        auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71519u);
        if(darkling) {
            setenv("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE","0",1);
            const auto legacy=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71519u);
            unsetenv("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE");
            if(legacy.pendingActionQueueObserved)
                throw std::runtime_error("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE=0 did not restore the legacy tail");
        }
        if(mass) {
            // STS_SILVER_MONSTER_REACTION_QUEUE=0 restores the unobserved
            // (card-replay) tail for native conversions.
            setenv("STS_SILVER_MONSTER_REACTION_QUEUE","0",1);
            const auto legacy=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71519u);
            unsetenv("STS_SILVER_MONSTER_REACTION_QUEUE");
            if(legacy.pendingActionQueueObserved || !legacy.pendingActionQueue.empty())
                throw std::runtime_error("STS_SILVER_MONSTER_REACTION_QUEUE=0 did not restore the legacy tail");
        }
        const auto nativeQueue=expected.pendingActionQueue;
        const std::size_t wantQueue=mass||darkling?3:guardian||shift||louse?2:1;
        if(!expected.pendingActionQueueObserved || nativeQueue.size()!=wantQueue
                || (mass && (nativeQueue[1].kind!=silver_bridge::PendingActionKind::MONSTER_GAIN_BLOCK
                    || nativeQueue[2].kind!=silver_bridge::PendingActionKind::REACTIVE_ROLL_MOVE))
                || (guardian && (nativeQueue[0].kind!=silver_bridge::PendingActionKind::MONSTER_THORNS
                    || nativeQueue[0].amount!=4 || nativeQueue[1].kind!=silver_bridge::PendingActionKind::USE_CARD))
                || ((shift || louse) && (nativeQueue[1].kind!=silver_bridge::PendingActionKind::MONSTER_GAIN_BLOCK
                    || nativeQueue[1].amount!=(shift?20:curlBefore) || nativeQueue[1].monster!=0))
                || (shift && (target.hasStatus<MonsterStatus::MODE_SHIFT>()
                    || target.moveHistory[0]!=MonsterMoveId::THE_GUARDIAN_DEFENSIVE_MODE))
                || (louse && target.hasStatus<MonsterStatus::CURL_UP>())
                || (darkling && (nativeQueue[0].kind!=silver_bridge::PendingActionKind::DRAW
                    || nativeQueue[2].kind!=silver_bridge::PendingActionKind::MONSTER_SET_MOVE
                    || nativeQueue[2].monster!=0 || !target.isHalfDead()
                    || target.moveHistory[0]!=MonsterMoveId::DARKLING_REGROW))
                || (byrd && target.getStatus<MonsterStatus::FLIGHT>()!=flightBefore-1)
                || (variant==1 && target.getStatus<MonsterStatus::PLATED_ARMOR>()!=platedBefore-1)
                || (plateRemoved && target.hasStatus<MonsterStatus::PLATED_ARMOR>()))
            throw std::runtime_error("native Headbutt monster-reaction queue is not the expected shape");
        auto observation=javaLikeDynamicObservation(expected,"MonsterRoom","headbutt-monster-reactions");
        setProducerV4CardObservation(observation,expected);
        auto &combat=observation["silverRoot"]["combat"];
        combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
            {"cards",json::array()},{"liveChoices",json::array()}};
        for(const auto &card:combat["discard"])
            combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
        combat["pendingCardQueue"]=json::array();
        // Java form: ReactivePower is a -1 marker and Plated Armor keeps
        // its amount until the queued ReducePowerAction runs.
        for(auto &power:combat["monsters"][0]["powers"]) {
            if(power.at("id")=="Reactive") power={{"id","Compulsive"},{"amount",-1}};
            if(power.at("id")=="Plated Armor") power["amount"]=platedBefore;
            if(power.at("id")=="Flight") power["amount"]=flightBefore;
        }
        auto &javaTarget=combat["monsters"][0];
        // Java form: Plated Armor 1 stays until its queued ReducePowerAction.
        if(plateRemoved) javaTarget["powers"].push_back({{"id","Plated Armor"},{"amount",1}});
        // Java form: Curl Up stays until its queued RemoveSpecificPowerAction.
        if(louse) javaTarget["powers"].push_back({{"id","Curl Up"},{"amount",curlBefore}});
        if(lastFlight) {
            // Java form: Flight 1 stays until its queued ReducePowerAction
            // (native removed it at the hit, STS_BYRD_GROUNDED_FLIGHT_FIX).
            auto &powers=javaTarget["powers"];
            if(std::none_of(powers.begin(),powers.end(),[](const json &power){return power.at("id")=="Flight";}))
                powers.push_back({{"id","Flight"},{"amount",1}});
            // Java grounds the Byrd only when the queued reduction removes
            // Flight, so the pre-hit move is still showing.
            const auto current=javaMoveByte("Byrd",preHitMoves[0]);
            const auto previous=javaMoveByte("Byrd",preHitMoves[1]);
            javaTarget["nextMove"]=current;
            javaTarget["moveHistory"]=previous>=0?json::array({previous,current}):json::array({current});
        }
        if(shift) {
            // TheGuardian.damage lowers Mode Shift at the hit but queues the
            // state change, so the offensive move is still showing.
            javaTarget["powers"].push_back({{"id","Mode Shift"},{"amount",1-(hpBefore-target.curHp)}});
            const auto current=javaMoveByte("TheGuardian",preHitMoves[0]);
            const auto previous=javaMoveByte("TheGuardian",preHitMoves[1]);
            javaTarget["nextMove"]=current;
            javaTarget["moveHistory"]=previous>=0?json::array({previous,current}):json::array({current});
        }
        // Java order: Sharp Hide's onUseCard thorns precede UseCardAction.
        json pending=guardian?json::array({json{{"kind","MONSTER_THORNS"},{"amount",4},{"slot",0}}}):json::array();
        if(darkling) {
            pending.push_back(json{{"kind","DRAW"},{"amount",1}});
            combat["relics"].push_back({{"id","InkBottle"},{"counter",0},{"usedUp",false}});
        }
        pending.push_back(producerCleanupJson(combat["curCardQueueItem"]));
        if(mass) {
            pending.push_back(json{{"kind","MONSTER_GAIN_BLOCK"},{"amount",nativeQueue[1].amount},{"slot",0}});
            pending.push_back(json{{"kind","REACTIVE_ROLL_MOVE"},{"slot",0}});
        } else if(byrd) pending.push_back(json{{"kind","MONSTER_REDUCE_FLIGHT"},{"amount",1},{"slot",0}});
        else if(shift) pending.push_back(json{{"kind","GUARDIAN_DEFENSIVE_SHIFT"},{"slot",0}});
        else if(louse) pending.push_back(json{{"kind","MONSTER_CURL_UP"},{"amount",curlBefore},{"slot",0}});
        else if(darkling) pending.push_back(json{{"kind","MONSTER_SET_MOVE"},{"move",4},{"slot",0}});
        else if(!guardian) pending.push_back(json{{"kind","MONSTER_REDUCE_PLATED_ARMOR"},{"amount",1},{"slot",0}});
        combat["pendingActionQueue"]=pending;
        if(plateRemoved) {
            setenv("STS_SILVER_PLATED_ARMOR_REMOVAL_QUEUE","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_SILVER_PLATED_ARMOR_REMOVAL_QUEUE");
            if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_PLATED_ARMOR_REMOVAL_QUEUE=0 accepted Plated Armor removal");
        }
        if(lethal) {
            if(target.curHp!=0 || !target.isDeadOrEscaped())
                throw std::runtime_error("lethal Byrd fixture did not kill the Byrd");
            setenv("STS_SILVER_LETHAL_REACTION_QUEUE","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_SILVER_LETHAL_REACTION_QUEUE");
            if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_LETHAL_REACTION_QUEUE=0 accepted the dead Byrd's Flight reduction");
        }
        if(grounded) {
            if(target.curHp<=0 || target.hasStatus<MonsterStatus::FLIGHT>() || target.moveHistory[0]!=MonsterMoveId::BYRD_STUNNED)
                throw std::runtime_error("living Byrd fixture was not grounded at the hit");
            setenv("STS_SILVER_BYRD_GROUNDING_QUEUE","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_SILVER_BYRD_GROUNDING_QUEUE");
            if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_BYRD_GROUNDING_QUEUE=0 accepted the living Byrd's grounding");
        }
        const auto imported=one_combat::advisor::importSilverRoot(observation);
        if(!imported.ok) throw std::runtime_error("Headbutt monster-reaction import: "+imported.reason);
        // The wire itself settles the Guardian's shift and its 20 block.
        auto wantImported=nativeQueue;
        if(shift) wantImported.pop_back();
        if(json(imported.wire.pendingActionQueue)!=json(wantImported))
            throw std::runtime_error("Headbutt monster-reaction pending queue differs from native");
        normalizeDynamicObservationIdentity(expected);
        // Card identities are observation-assigned; adopt them only where
        // the same physical card occupies the same pile position.
        const auto adoptIds=[](auto &mine,const auto &theirs) {
            if(mine.size()!=theirs.size()) throw std::runtime_error("Headbutt monster-reaction pile size differs");
            for(std::size_t i=0;i<mine.size();++i) {
                if(mine[i].id!=theirs[i].id || mine[i].upgraded!=theirs[i].upgraded)
                    throw std::runtime_error("Headbutt monster-reaction pile order differs");
                mine[i].uniqueId=theirs[i].uniqueId;
            }
        };
        adoptIds(expected.drawPile.unknown,imported.wire.drawPile.unknown);
        adoptIds(expected.discardPile.unknown,imported.wire.discardPile.unknown);
        adoptIds(expected.exhaustPile.unknown,imported.wire.exhaustPile.unknown);
        adoptIds(expected.hand,imported.wire.hand);
        expected.curCardQueueItem.card.uniqueId=imported.wire.curCardQueueItem.card.uniqueId;
        expected.nextUniqueCardId=imported.wire.nextUniqueCardId;
        expected.isolatedSearchSeed=imported.wire.isolatedSearchSeed;
        expected.cardSelect.cards=imported.wire.cardSelect.cards;
        auto actual=battleContextFromWire(imported.wire);
        auto reference=battleContextFromWire(expected);
        if(!actual.equalForSearch(reference)) {
            const auto context=searchContextFromWire(imported.wire);
            std::cerr << json::diff(json(wireFromSearchState(reference,context)),
                                    json(wireFromSearchState(actual,context))).dump(2) << '\n';
            throw std::runtime_error("Headbutt monster-reaction root parity failed");
        }
        const int hpBeforePick=actual.player.curHp, blockBeforePick=actual.player.block;
        const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
        pick.execute(actual); pick.execute(reference);
        if(actual.inputState!=InputState::PLAYER_NORMAL || !actual.equalForSearch(reference))
            throw std::runtime_error("Headbutt monster-reaction continuation parity failed");
        if(guardian && actual.player.curHp+actual.player.block!=hpBeforePick+blockBeforePick-4)
            throw std::runtime_error("Sharp Hide thorns did not resolve after the selection");
        if(mass && (actual.monsters.arr[0].block!=nativeQueue[1].amount
                || actual.monsters.arr[0].getStatus<MonsterStatus::REACTIVE>()!=0))
            throw std::runtime_error("Writhing Mass reactions did not resolve after the selection");
        if(darkling && (actual.monsters.arr[0].moveHistory[0]!=MonsterMoveId::DARKLING_REGROW
                || actual.monsters.arr[0].moveHistory[1]!=MonsterMoveId::DARKLING_REGROW))
            throw std::runtime_error("Darkling Regrow SetMoveAction did not resolve after the selection");
        if((shift || louse) && actual.monsters.arr[0].block!=(shift?20:curlBefore))
            throw std::runtime_error("Mode Shift or Curl Up block did not resolve after the selection");
        if(mass) {
            // Problem 34 (live seed 111200416): the same GRID under Runic
            // Dome. The mod's history has not counted the queued reroll; the
            // root keeps it queued and defers it with the inputs of the
            // moment it runs, after the selection.
            auto dome=observation;auto &dc=dome["silverRoot"]["combat"];
            dc["runicDome"]=true;dc["relics"].push_back({{"id","Runic Dome"},{"counter",0},{"usedUp",false}});
            auto &dm=dc["monsters"][0];dm.erase("nextMove");dm.erase("moveHistory");
            const int maxHp=dm["maxHp"].get<int>();
            json inputs={{"rollHp",maxHp},{"rollMaxHp",maxHp},{"firstHp",maxHp},{"firstMaxHp",maxHp},{"firstAlive",true},
                {"aliveCount",1},{"playerConstricted",false},{"rollGlobalTurn",0}};
            dc["runicDomeKnowledge"]={{"schemaVersion",3},{"epoch",1},{"complete",true},{"monsters",json::array({json{
                {"schemaVersion",4},{"historySchemaVersion",2},{"epoch",1},{"generation",1},{"complete",true},
                {"monsterId","WrithingMass"},{"slot",0},{"completedTurns",0},{"executedMoves",json::array()},
                {"pendingMoveRolls",1},{"totalRolls",1},{"rollHp",maxHp},{"rollMaxHp",maxHp},{"publicMisc",0},
                {"firstHp",maxHp},{"firstMaxHp",maxHp},{"firstAlive",true},{"aliveCount",1},
                {"pendingAttackPredicates",json::array()},{"pendingRollInputs",json::array({inputs})},
                {"occupantGeneration",1},{"birthGlobalTurn",0},{"birthKind","initial"},{"birthParentSlot",-1},
                {"birthParentGeneration",0},{"lastExecutionGlobalTurn",-1},{"rollGlobalTurn",0}}})}};
            const auto domeImported=one_combat::advisor::importSilverRoot(dome);
            if(!domeImported.ok) throw std::runtime_error("Runic Dome Headbutt reactive reroll import: "+domeImported.reason);
            auto domeRoot=battleContextFromWire(domeImported.wire);
            auto &domeMass=domeRoot.monsters.arr[0];
            if(!domeRoot.intentsHidden || domeMass.getStatus<MonsterStatus::REACTIVE>()!=1 || domeMass.pendingMoveRolls!=1
                    || json(domeImported.wire.pendingActionQueue)!=json(nativeQueue))
                throw std::runtime_error("Runic Dome Headbutt root lost the queued reactive reroll");
            pick.execute(domeRoot);
            if(domeRoot.inputState!=InputState::PLAYER_NORMAL || domeMass.getStatus<MonsterStatus::REACTIVE>()!=0
                    || domeMass.pendingMoveRolls!=2 || domeMass.pendingRollInputHistory.size()!=2
                    || domeMass.pendingRollInputHistory[1].curHp!=domeMass.curHp || domeMass.block!=nativeQueue[1].amount)
                throw std::runtime_error("Runic Dome reactive reroll was not deferred after the selection");
            domeMass.materializePendingMove(domeRoot);
            setenv("STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX","0",1);
            const auto legacyDome=one_combat::advisor::importSilverRoot(dome);
            unsetenv("STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX");
            if(legacyDome.reason!="silver_runic_dome_monster_power_domain")
                throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX=0 did not restore the refusal: "+legacyDome.reason);
        }
        // Fail closed: a removal (stun) or a reroll for a monster other
        // than Writhing Mass is not representable.
        auto broken=observation;
        auto &brokenQueue=broken["silverRoot"]["combat"]["pendingActionQueue"];
        if(mass) brokenQueue[2]["slot"]=1;
        else if(guardian) brokenQueue[0]["amount"]=3;
        else if(shift) std::swap(brokenQueue[0],brokenQueue[1]);
        else if(louse) brokenQueue[1]["amount"]=curlBefore+1;
        else if(darkling) brokenQueue[2]["move"]=3;
        // Flight 1 on a living Byrd is now its grounding (problem 80);
        // a two-step reduction is not representable.
        else if(byrd) brokenQueue.back()["amount"]=2;
        else if(plateRemoved) brokenQueue[1]["amount"]=2;
        else for(auto &power:broken["silverRoot"]["combat"]["monsters"][0]["powers"])
            if(power.at("id")=="Plated Armor") power["amount"]=1;
        if(one_combat::advisor::importSilverRoot(broken).ok)
            throw std::runtime_error("unrepresentable Headbutt monster reaction was accepted");
        if(darkling) {
            // A living Darkling has no queued Regrow; the flag's legacy refusal.
            auto alive=observation;
            alive["silverRoot"]["combat"]["pendingActionQueue"][2]["slot"]=1;
            if(one_combat::advisor::importSilverRoot(alive).ok)
                throw std::runtime_error("SetMoveAction for a living Darkling was accepted");
            setenv("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE");
            if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE=0 did not restore the refusal");
            // Problem 104 (live seed 111200641): the same grid under Runic
            // Dome. The tracker's row from before the duplicate setter has
            // Regrow known and one known transition; the history import
            // derives Regrow after the pending loop.
            auto dome=observation;auto &dc=dome["silverRoot"]["combat"];
            dc["runicDome"]=true;dc["relics"].push_back({{"id","Runic Dome"},{"counter",0},{"usedUp",false}});
            json rows=json::array();
            for(int i=0;i<3;++i) {
                auto &m=dc["monsters"][i];
                for(const char *hidden:{"nextMove","moveHistory","previousMove","intent","intentDamage","uniquePower0","uniquePower1"})m.erase(hidden);
                m["miscInfo"]=0; // Java hides Nip damage under the Dome.
                const int maxHp=m["maxHp"].get<int>();
                rows.push_back({{"schemaVersion",4},{"historySchemaVersion",3},{"epoch",1},{"generation",1},{"complete",true},
                    {"monsterId","Darkling"},{"slot",i},{"completedTurns",0},{"executedMoves",json::array()},
                    {"pendingMoveRolls",1},{"totalRolls",1},{"knownTransitions",0},{"rollHp",maxHp},{"rollMaxHp",maxHp},
                    {"publicMisc",0},{"firstHp",dc["monsters"][0]["maxHp"]},{"firstMaxHp",dc["monsters"][0]["maxHp"]},
                    {"firstAlive",true},{"aliveCount",3},{"pendingAttackPredicates",json::array()},
                    {"knownNextMove",nullptr},{"knownRollPredecessor",nullptr},
                    {"latentDamageMask",Monster::latentDamagePrior(MonsterId::DARKLING,0)},
                    {"latentDamageExecutions",0},{"latentDamageObservations",json::array()},
                    {"occupantGeneration",1},{"birthGlobalTurn",0},{"birthKind","initial"},{"birthParentSlot",-1},
                    {"birthParentGeneration",0},{"lastExecutionGlobalTurn",-1},{"rollGlobalTurn",0}});
            }
            rows[0].update({{"generation",2},{"knownTransitions",1},{"pendingMoveRolls",0},
                {"knownNextMove",{{"kind","darkling_public_regrow"},{"move",4}}}});
            dc["runicDomeKnowledge"]={{"schemaVersion",3},{"epoch",1},{"complete",true},{"monsters",rows}};
            const auto domeImported=one_combat::advisor::importSilverRoot(dome);
            if(!domeImported.ok) throw std::runtime_error("Runic Dome Darkling Headbutt import: "+domeImported.reason);
            auto domeRoot=battleContextFromWire(domeImported.wire);
            if(json(domeImported.wire.pendingActionQueue)!=json(nativeQueue) || !domeRoot.intentsHidden
                    || !domeRoot.monsters.arr[0].isHalfDead()
                    || domeRoot.monsters.arr[0].moveHistory[0]!=MonsterMoveId::DARKLING_REGROW)
                throw std::runtime_error("Runic Dome Darkling Headbutt lost the pending Regrow");
            pick.execute(domeRoot);
            if(domeRoot.inputState!=InputState::PLAYER_NORMAL
                    || domeRoot.monsters.arr[0].moveHistory[0]!=MonsterMoveId::DARKLING_REGROW
                    || domeRoot.monsters.arr[0].moveHistory[1]!=MonsterMoveId::DARKLING_REGROW)
                throw std::runtime_error("Runic Dome Darkling Headbutt continuation lost Regrow");
            // Fail closed: a window row without the queued setter, a queued
            // setter with an even (completed) count, and the flag at 0.
            auto unqueued=dome;unqueued["silverRoot"]["combat"]["pendingActionQueue"].erase(2);
            if(one_combat::advisor::importSilverRoot(unqueued).ok)
                throw std::runtime_error("Runic Dome Regrow window without the queued setter was accepted");
            auto claimed=dome;auto &claimedRow=claimed["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            claimedRow["knownTransitions"]=2;claimedRow["generation"]=3;
            if(one_combat::advisor::importSilverRoot(claimed).ok)
                throw std::runtime_error("Runic Dome Regrow window with a claimed duplicate was accepted");
            setenv("STS_SILVER_DARKLING_DOME_REGROW_QUEUE","0",1);
            const auto domeLegacy=one_combat::advisor::importSilverRoot(dome);
            unsetenv("STS_SILVER_DARKLING_DOME_REGROW_QUEUE");
            if(domeLegacy.ok || domeLegacy.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_DARKLING_DOME_REGROW_QUEUE=0 did not restore the refusal: "+domeLegacy.reason);
        }
    }
    {
        // Problem 90 (live seed 111200541): Headbutt kills Awakened One's
        // first form. AwakenedOne.damage sets Rebirth (3) and queues a
        // ShoutAction and the same SetMoveAction(3) behind the grid; native
        // die() sets Rebirth and queues SetMonsterMove(Rebirth).
        GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
        game.act=3; game.floorNum=50;
        BattleContext live; live.init(game, MonsterEncounter::AWAKENED_ONE);
        auto &boss=live.monsters.arr[2];
        if(boss.id!=MonsterId::AWAKENED_ONE) throw std::runtime_error("Awakened One fixture slot changed");
        for (int played=0;played<2;++played) {
            CardInstance defend(CardId::DEFEND_RED); defend.uniqueId=static_cast<std::int16_t>(970+played);
            live.cards.moveToHand(defend); live.player.energy=3;
            sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        }
        boss.block=0; boss.curHp=3;
        CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=972;
        live.cards.moveToHand(headbutt); live.player.energy=3;
        sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,2).execute(live);
        if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::HEADBUTT
                || !boss.isHalfDead() || boss.curHp!=0 || boss.moveHistory[0]!=MonsterMoveId::AWAKENED_ONE_REBIRTH)
            throw std::runtime_error("Awakened One Headbutt fixture did not half-kill the first form into the grid");
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
        auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71590u);
        if(!expected.pendingActionQueueObserved || expected.pendingActionQueue.size()!=2
                || expected.pendingActionQueue[1].kind!=silver_bridge::PendingActionKind::MONSTER_SET_MOVE
                || expected.pendingActionQueue[1].monster!=2
                || expected.pendingActionQueue[1].amount!=static_cast<int>(MonsterMoveId::AWAKENED_ONE_REBIRTH))
            throw std::runtime_error("native Awakened One Headbutt queue is not [USE_CARD, MONSTER_SET_MOVE]");
        auto observation=javaLikeDynamicObservation(expected,"MonsterRoom","headbutt-awakened-rebirth");
        setProducerV4CardObservation(observation,expected);
        auto &combat=observation["silverRoot"]["combat"];
        combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
            {"cards",json::array()},{"liveChoices",json::array()}};
        for(const auto &card:combat["discard"])
            combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
        combat["pendingCardQueue"]=json::array();
        // Java order: UseCardAction, then the ShoutAction + SetMoveAction pair.
        combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
            json{{"kind","MONSTER_SET_MOVE"},{"move",3},{"slot",2}}});
        setenv("STS_SILVER_AWAKENED_REBIRTH_QUEUE","0",1);
        const auto legacy=one_combat::advisor::importSilverRoot(observation);
        unsetenv("STS_SILVER_AWAKENED_REBIRTH_QUEUE");
        if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
            throw std::runtime_error("STS_SILVER_AWAKENED_REBIRTH_QUEUE=0 did not restore the refusal: "+legacy.reason);
        const auto imported=one_combat::advisor::importSilverRoot(observation);
        if(!imported.ok) throw std::runtime_error("Awakened One Headbutt import: "+imported.reason);
        if(json(imported.wire.pendingActionQueue)!=json(expected.pendingActionQueue))
            throw std::runtime_error("Awakened One Headbutt pending queue differs from native");
        normalizeDynamicObservationIdentity(expected);
        const auto adoptIds=[](auto &mine,const auto &theirs) {
            if(mine.size()!=theirs.size()) throw std::runtime_error("Awakened One Headbutt pile size differs");
            for(std::size_t i=0;i<mine.size();++i) {
                if(mine[i].id!=theirs[i].id || mine[i].upgraded!=theirs[i].upgraded)
                    throw std::runtime_error("Awakened One Headbutt pile order differs");
                mine[i].uniqueId=theirs[i].uniqueId;
            }
        };
        adoptIds(expected.drawPile.unknown,imported.wire.drawPile.unknown);
        adoptIds(expected.discardPile.unknown,imported.wire.discardPile.unknown);
        adoptIds(expected.exhaustPile.unknown,imported.wire.exhaustPile.unknown);
        adoptIds(expected.hand,imported.wire.hand);
        expected.curCardQueueItem.card.uniqueId=imported.wire.curCardQueueItem.card.uniqueId;
        expected.nextUniqueCardId=imported.wire.nextUniqueCardId;
        expected.isolatedSearchSeed=imported.wire.isolatedSearchSeed;
        expected.cardSelect.cards=imported.wire.cardSelect.cards;
        auto actual=battleContextFromWire(imported.wire);
        auto reference=battleContextFromWire(expected);
        if(!actual.equalForSearch(reference)) {
            const auto context=searchContextFromWire(imported.wire);
            std::cerr << json::diff(json(wireFromSearchState(reference,context)),
                                    json(wireFromSearchState(actual,context))).dump(2) << '\n';
            throw std::runtime_error("Awakened One Headbutt root parity failed");
        }
        const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
        pick.execute(actual); pick.execute(reference);
        if(actual.inputState!=InputState::PLAYER_NORMAL || !actual.equalForSearch(reference)
                || !actual.monsters.arr[2].isHalfDead()
                || actual.monsters.arr[2].moveHistory[0]!=MonsterMoveId::AWAKENED_ONE_REBIRTH
                || actual.monsters.arr[2].moveHistory[1]!=MonsterMoveId::AWAKENED_ONE_REBIRTH)
            throw std::runtime_error("Awakened One Headbutt continuation parity failed");
        // Fail closed: Rebirth for a slot that is not the half-dead first form.
        auto broken=observation;
        broken["silverRoot"]["combat"]["pendingActionQueue"][1]["slot"]=0;
        if(one_combat::advisor::importSilverRoot(broken).ok)
            throw std::runtime_error("Rebirth SetMove for a Cultist was accepted");
        // The same grid under Runic Dome: the tracker's row from before the
        // duplicate setter reports one known transition (problem 90).
        auto dome=observation;auto &dc=dome["silverRoot"]["combat"];
        dc["runicDome"]=true;dc["relics"].push_back({{"id","Runic Dome"},{"counter",0},{"usedUp",false}});
        json rows=json::array();
        const int firstHp=dc["monsters"][0]["hp"].get<int>(),firstMaxHp=dc["monsters"][0]["maxHp"].get<int>();
        for(int i=0;i<3;++i) {
            auto &m=dc["monsters"][i];m.erase("nextMove");m.erase("moveHistory");
            const int maxHp=m["maxHp"].get<int>();
            rows.push_back({{"schemaVersion",1},{"epoch",1},{"generation",1},{"complete",true},
                {"monsterId",m["id"]},{"slot",i},{"completedTurns",0},{"executedMoves",json::array()},
                {"pendingMoveRolls",1},{"rollHp",maxHp},{"rollMaxHp",maxHp},{"publicMisc",0},{"firstHp",firstHp},
                {"firstMaxHp",firstMaxHp},{"firstAlive",true},{"aliveCount",3},{"pendingAttackPredicates",json::array()}});
        }
        auto &k=rows[2];k["schemaVersion"]=3;k["totalRolls"]=1;k["knownTransitions"]=1;k["generation"]=2;
        k["pendingMoveRolls"]=0;k["knownRollPredecessor"]=nullptr;
        k["knownNextMove"]=json{{"kind","awakened_public_rebirth"},{"move",3}};
        dc["runicDomeKnowledge"]={{"schemaVersion",2},{"epoch",1},{"complete",true},{"monsters",rows}};
        const auto domeImported=one_combat::advisor::importSilverRoot(dome);
        if(!domeImported.ok) throw std::runtime_error("Runic Dome Awakened One Headbutt import: "+domeImported.reason);
        auto domeRoot=battleContextFromWire(domeImported.wire);
        if(json(domeImported.wire.pendingActionQueue)!=json(expected.pendingActionQueue)
                || !domeRoot.monsters.arr[2].isHalfDead()
                || domeRoot.monsters.arr[2].moveHistory[0]!=MonsterMoveId::AWAKENED_ONE_REBIRTH)
            throw std::runtime_error("Runic Dome Awakened One Headbutt lost the pending Rebirth");
        pick.execute(domeRoot);
        if(domeRoot.inputState!=InputState::PLAYER_NORMAL
                || domeRoot.monsters.arr[2].moveHistory[0]!=MonsterMoveId::AWAKENED_ONE_REBIRTH
                || domeRoot.monsters.arr[2].moveHistory[1]!=MonsterMoveId::AWAKENED_ONE_REBIRTH)
            throw std::runtime_error("Runic Dome Awakened One Headbutt continuation lost Rebirth");
        auto claimed=dome;claimed["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][2]["knownTransitions"]=2;
        if(one_combat::advisor::importSilverRoot(claimed).ok)
            throw std::runtime_error("Runic Dome Rebirth window with a claimed duplicate was accepted");
        auto unqueued=dome;unqueued["silverRoot"]["combat"]["pendingActionQueue"].erase(1);
        if(one_combat::advisor::importSilverRoot(unqueued).ok)
            throw std::runtime_error("Runic Dome Rebirth window without the queued setter was accepted");
        setenv("STS_SILVER_AWAKENED_REBIRTH_QUEUE","0",1);
        const auto domeLegacy=one_combat::advisor::importSilverRoot(dome);
        unsetenv("STS_SILVER_AWAKENED_REBIRTH_QUEUE");
        if(domeLegacy.ok) throw std::runtime_error("STS_SILVER_AWAKENED_REBIRTH_QUEUE=0 accepted the Dome window");
    }
    {
        // Problem 88 (live seed 111200539): Headbutt kills a Bronze Orb that
        // holds a Stasis card. Java's StasisPower.onDeath queues
        // MakeTempCardInHandAction(card, false, true) behind the grid and the
        // dead orb still lists the card; native returned it to hand at the death.
        for (const bool corruption : {false, true}) {
            GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
            game.act=2; game.floorNum=33;
            BattleContext live; live.init(game, MonsterEncounter::AUTOMATON);
            CombatKnowledgeState spawnKnowledge; spawnKnowledge.initializeFromLiveBattle(live);
            live.monsters.arr[1].moveHistory[0]=MonsterMoveId::BRONZE_AUTOMATON_SPAWN_ORBS;
            resolveMonsterTransition(live,1);
            live.monsters.arr[0].moveHistory[0]=MonsterMoveId::BRONZE_ORB_STASIS;
            resolveMonsterTransition(live,0);
            if(live.cards.stasisCards[0].id==CardId::INVALID)
                throw std::runtime_error("Stasis Headbutt fixture: the orb holds no card");
            // A stolen Skill, so the Corruption pass applies to the returned card too.
            CardInstance stolenSkill(CardId::DEFEND_RED); stolenSkill.uniqueId=990;
            live.cards.stasisCards[0]=stolenSkill;
            const auto stolen=stolenSkill;
            if(stolen.id==CardId::INVALID || !live.monsters.arr[0].hasStatus<MonsterStatus::STASIS>())
                throw std::runtime_error("Stasis Headbutt fixture: the orb holds no card");
            if(corruption) live.player.setHasStatus<PlayerStatus::CORRUPTION>(true);
            auto &orb=live.monsters.arr[0];
            orb.block=0; orb.curHp=3;
            for (int played=0;played<2;++played) {
                CardInstance strike(CardId::STRIKE_RED); strike.uniqueId=static_cast<std::int16_t>(950+played);
                live.cards.notifyAddCardToCombat(strike); live.cards.moveToHand(strike); live.player.energy=3;
                sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,2).execute(live);
            }
            CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=960;
            // Java's hand keeps its pre-death costs until the queued
            // MakeTempCardInHandAction runs the Corruption pass.
            const std::vector<CardInstance> preDeathHand(live.cards.hand.begin(),live.cards.hand.begin()+live.cards.cardsInHand);
            live.cards.moveToHand(headbutt); live.player.energy=3;
            sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
            if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::HEADBUTT
                    || orb.isAlive() || live.cards.stasisCards[0].id!=CardId::INVALID)
                throw std::runtime_error("Stasis Headbutt fixture did not kill the orb into the grid");
            int returned=-1;
            for(int i=0;i<live.cards.cardsInHand;++i) if(live.cards.hand[i].uniqueId==stolen.uniqueId) returned=i;
            if(returned!=live.cards.cardsInHand-1) throw std::runtime_error("native did not return the Stasis card to hand");
            CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
            auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71588u);
            if(!expected.pendingActionQueueObserved || expected.pendingActionQueue.size()!=1)
                throw std::runtime_error("native Stasis Headbutt queue is not the cleanup alone");
            auto observation=javaLikeDynamicObservation(expected,"MonsterRoom","headbutt-stasis-return");
            setProducerV4CardObservation(observation,expected);
            auto &combat=observation["silverRoot"]["combat"];
            combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
                {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
                {"cards",json::array()},{"liveChoices",json::array()}};
            for(const auto &card:combat["discard"])
                combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                    {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
            combat["pendingCardQueue"]=json::array();
            if(corruption) combat["playerPowers"]=json::array({json{{"id","Corruption"},{"amount",-1}}});
            // Java form: the card is still the dead orb's, at its stolen cost.
            auto &hand=combat["hand"];
            auto javaCard=hand.back();
            hand.erase(hand.size()-1);
            javaCard["cost"]=stolen.cost; javaCard["costForTurn"]=stolen.costForTurn;
            javaCard["slot"]=0;
            if(hand.size()!=preDeathHand.size()) throw std::runtime_error("Stasis Headbutt pre-death hand size differs");
            bool passChangedHand=false;
            for(std::size_t i=0;i<hand.size();++i) {
                const auto &card=preDeathHand[i];
                if(card.getType()!=CardType::SKILL && hand[i].at("costForTurn")!=card.costForTurn)
                    throw std::runtime_error("Stasis Headbutt pre-death hand order differs");
                passChangedHand|=hand[i].at("costForTurn")!=card.costForTurn || hand[i].at("cost")!=card.cost;
                hand[i]["cost"]=card.cost; hand[i]["costForTurn"]=card.costForTurn;
            }
            if(corruption!=passChangedHand) throw std::runtime_error("Stasis Headbutt fixture: the Corruption pass did not change a hand Skill");
            combat["stasis"]=json::array({javaCard});
            combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
                json{{"kind","STASIS_RETURN"},{"slot",0}}});
            setenv("STS_SILVER_STASIS_RETURN_QUEUE","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_SILVER_STASIS_RETURN_QUEUE");
            if(legacy.ok || legacy.reason!="silver_unmapped_stasis")
                throw std::runtime_error("STS_SILVER_STASIS_RETURN_QUEUE=0 did not restore the refusal: "+legacy.reason);
            const auto imported=one_combat::advisor::importSilverRoot(observation);
            if(!imported.ok) throw std::runtime_error("Stasis Headbutt import: "+imported.reason);
            if(json(imported.wire.pendingActionQueue)!=json(expected.pendingActionQueue))
                throw std::runtime_error("Stasis Headbutt pending queue differs from native");
            normalizeDynamicObservationIdentity(expected);
            const auto adoptIds=[](auto &mine,const auto &theirs) {
                if(mine.size()!=theirs.size()) throw std::runtime_error("Stasis Headbutt pile size differs");
                for(std::size_t i=0;i<mine.size();++i) {
                    if(mine[i].id!=theirs[i].id || mine[i].upgraded!=theirs[i].upgraded)
                        throw std::runtime_error("Stasis Headbutt pile order differs");
                    mine[i].uniqueId=theirs[i].uniqueId;
                }
            };
            adoptIds(expected.drawPile.unknown,imported.wire.drawPile.unknown);
            adoptIds(expected.discardPile.unknown,imported.wire.discardPile.unknown);
            adoptIds(expected.exhaustPile.unknown,imported.wire.exhaustPile.unknown);
            adoptIds(expected.hand,imported.wire.hand);
            expected.curCardQueueItem.card.uniqueId=imported.wire.curCardQueueItem.card.uniqueId;
            expected.nextUniqueCardId=imported.wire.nextUniqueCardId;
            expected.isolatedSearchSeed=imported.wire.isolatedSearchSeed;
            expected.cardSelect.cards=imported.wire.cardSelect.cards;
            auto actual=battleContextFromWire(imported.wire);
            auto reference=battleContextFromWire(expected);
            if(!actual.equalForSearch(reference)) {
                const auto context=searchContextFromWire(imported.wire);
                std::cerr << json::diff(json(wireFromSearchState(reference,context)),
                                        json(wireFromSearchState(actual,context))).dump(2) << '\n';
                throw std::runtime_error("Stasis Headbutt root parity failed");
            }
            const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
            pick.execute(actual); pick.execute(reference);
            if(actual.inputState!=InputState::PLAYER_NORMAL || !actual.equalForSearch(reference))
                throw std::runtime_error("Stasis Headbutt continuation parity failed");
            // Fail closed: a return for the living orb's slot, or a full hand
            // (Java's MakeTempCardInDiscardAction branch).
            auto broken=observation;
            broken["silverRoot"]["combat"]["pendingActionQueue"][1]["slot"]=1;
            if(one_combat::advisor::importSilverRoot(broken).ok)
                throw std::runtime_error("Stasis return for a slot without a dead orb was accepted");
            auto full=observation;
            auto &fullHand=full["silverRoot"]["combat"]["hand"];
            while(fullHand.size()<10) {
                auto filler=fullHand.back(); filler["uuid"]="stasis-filler-"+std::to_string(fullHand.size());
                fullHand.push_back(filler);
            }
            if(one_combat::advisor::importSilverRoot(full).ok)
                throw std::runtime_error("Stasis return into a full hand was accepted");
        }
    }
    {
        // Problem 61 (overnight live play 2026-10-20): Headbutt waking a
        // sleeping Lagavulin opens its GRID with ChangeStateAction("OPEN")
        // still queued; its Metallicize reduction is pending in Java and
        // already applied at the hit in native. Metallicize 12 shows the
        // reduction is -8 (#745), not a removal; 8 is removed.
        for (const int metal : {12, 8}) for (const char *wakeFix : {"1", "0"}) {
            setenv("STS_LAGAVULIN_WAKE_METALLICIZE_FIX",wakeFix,1);
            const bool reduce=std::string(wakeFix)=="1";
            GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
            game.act=1; game.floorNum=7;
            BattleContext live; live.init(game, MonsterEncounter::LAGAVULIN);
            auto &laga=live.monsters.arr[0];
            laga.setStatus<MonsterStatus::METALLICIZE>(metal); laga.block=0;
            for (int played=0;played<2;++played) {
                CardInstance defend(CardId::DEFEND_RED); defend.uniqueId=static_cast<std::int16_t>(930+played);
                live.cards.moveToHand(defend); live.player.energy=3;
                sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
            }
            if(!laga.hasStatus<MonsterStatus::ASLEEP>()) throw std::runtime_error("Lagavulin Headbutt fixture is not asleep");
            CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=940;
            live.cards.moveToHand(headbutt); live.player.energy=3;
            sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
            if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::HEADBUTT
                    || laga.hasStatus<MonsterStatus::ASLEEP>() || laga.moveHistory[0]!=MonsterMoveId::LAGAVULIN_SLEEP
                    || laga.getStatus<MonsterStatus::METALLICIZE>()!=(reduce && metal>8?metal-8:0)
                    || laga.hasStatus<MonsterStatus::METALLICIZE>()!=(reduce && metal>8))
                throw std::runtime_error("native Headbutt did not wake the Lagavulin at the hit");
            CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
            auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71519u);
            if(!expected.pendingActionQueueObserved || expected.pendingActionQueue.size()!=1)
                throw std::runtime_error("native Lagavulin Headbutt queue is not the cleanup alone");
            auto observation=javaLikeDynamicObservation(expected,"MonsterRoom","headbutt-lagavulin-open");
            setProducerV4CardObservation(observation,expected);
            auto &combat=observation["silverRoot"]["combat"];
            combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
                {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
                {"cards",json::array()},{"liveChoices",json::array()}};
            for(const auto &card:combat["discard"])
                combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                    {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
            combat["pendingCardQueue"]=json::array();
            // Java form: OPEN (4) is set, Metallicize keeps its amount until the
            // queued ReducePowerAction runs.
            auto &javaLaga=combat["monsters"][0];
            javaLaga["nextMove"]=4;
            bool sawMetallicize=false;
            for(auto &power:javaLaga["powers"])
                if(power.at("id")=="Metallicize") {power["amount"]=metal;sawMetallicize=true;}
            if(!sawMetallicize) javaLaga["powers"].push_back({{"id","Metallicize"},{"amount",metal}});
            combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
                json{{"kind","MONSTER_LAGAVULIN_OPEN"},{"amount",metal},{"slot",0}}});
            const auto imported=one_combat::advisor::importSilverRoot(observation);
            if(!imported.ok) throw std::runtime_error("Lagavulin Headbutt import: "+imported.reason);
            if(json(imported.wire.pendingActionQueue)!=json(expected.pendingActionQueue))
                throw std::runtime_error("Lagavulin Headbutt pending queue differs from native");
            normalizeDynamicObservationIdentity(expected);
            const auto adoptIds=[](auto &mine,const auto &theirs) {
                if(mine.size()!=theirs.size()) throw std::runtime_error("Lagavulin Headbutt pile size differs");
                for(std::size_t i=0;i<mine.size();++i) {
                    if(mine[i].id!=theirs[i].id || mine[i].upgraded!=theirs[i].upgraded)
                        throw std::runtime_error("Lagavulin Headbutt pile order differs");
                    mine[i].uniqueId=theirs[i].uniqueId;
                }
            };
            adoptIds(expected.drawPile.unknown,imported.wire.drawPile.unknown);
            adoptIds(expected.discardPile.unknown,imported.wire.discardPile.unknown);
            adoptIds(expected.exhaustPile.unknown,imported.wire.exhaustPile.unknown);
            adoptIds(expected.hand,imported.wire.hand);
            expected.curCardQueueItem.card.uniqueId=imported.wire.curCardQueueItem.card.uniqueId;
            expected.nextUniqueCardId=imported.wire.nextUniqueCardId;
            expected.isolatedSearchSeed=imported.wire.isolatedSearchSeed;
            expected.cardSelect.cards=imported.wire.cardSelect.cards;
            auto actual=battleContextFromWire(imported.wire);
            auto reference=battleContextFromWire(expected);
            if(!actual.equalForSearch(reference)) {
                const auto context=searchContextFromWire(imported.wire);
                std::cerr << json::diff(json(wireFromSearchState(reference,context)),
                                        json(wireFromSearchState(actual,context))).dump(2) << '\n';
                throw std::runtime_error(std::string("Lagavulin Headbutt root parity failed, wake fix=")+wakeFix);
            }
            const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
            pick.execute(actual); pick.execute(reference);
            if(actual.inputState!=InputState::PLAYER_NORMAL || !actual.equalForSearch(reference))
                throw std::runtime_error("Lagavulin Headbutt continuation parity failed");
            // Fail closed: an amount that is not the observed Metallicize,
            // a Lagavulin still asleep, and the flag's legacy refusal.
            auto broken=observation;
            broken["silverRoot"]["combat"]["pendingActionQueue"][1]["amount"]=metal+1;
            if(one_combat::advisor::importSilverRoot(broken).ok)
                throw std::runtime_error("Lagavulin OPEN with a wrong Metallicize was accepted");
            auto sleeping=observation;
            sleeping["silverRoot"]["combat"]["monsters"][0]["nextMove"]=5;
            if(one_combat::advisor::importSilverRoot(sleeping).ok)
                throw std::runtime_error("Lagavulin OPEN on a sleeping Lagavulin was accepted");
            setenv("STS_SILVER_LAGAVULIN_OPEN_QUEUE","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_SILVER_LAGAVULIN_OPEN_QUEUE");
            if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_LAGAVULIN_OPEN_QUEUE=0 did not restore the refusal");
        }
        unsetenv("STS_LAGAVULIN_WAKE_METALLICIZE_FIX");
    }
    {
        // Problem 68 (overnight live play 2026-10-21, seed 111200464): Headbutt
        // taking a large slime (or Slime Boss) to half HP opens its GRID
        // with the split's TextAboveCreatureAction and SetMoveAction(3)
        // queued; Java has set the split move, native also wrote it as the
        // previous move at the hit.
        for (const auto encounter : {MonsterEncounter::LARGE_SLIME, MonsterEncounter::SLIME_BOSS}) {
            GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
            game.act=1; game.floorNum=encounter==MonsterEncounter::SLIME_BOSS?16:8;
            BattleContext live; live.init(game, encounter);
            auto &slime=live.monsters.arr[0];
            const auto split=slime.id==MonsterId::SPIKE_SLIME_L?MonsterMoveId::SPIKE_SLIME_L_SPLIT
                :slime.id==MonsterId::ACID_SLIME_L?MonsterMoveId::ACID_SLIME_L_SPLIT:MonsterMoveId::SLIME_BOSS_SPLIT;
            if(slime.id!=MonsterId::SPIKE_SLIME_L && slime.id!=MonsterId::ACID_SLIME_L && slime.id!=MonsterId::SLIME_BOSS)
                throw std::runtime_error("slime split fixture has no large slime in slot 0");
            slime.block=0; slime.curHp=slime.maxHp/2+5;
            for (int played=0;played<2;++played) {
                CardInstance defend(CardId::DEFEND_RED); defend.uniqueId=static_cast<std::int16_t>(950+played);
                live.cards.moveToHand(defend); live.player.energy=3;
                sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
            }
            const auto preHitMove=slime.moveHistory[0];
            CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=960;
            live.cards.moveToHand(headbutt); live.player.energy=3;
            sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
            if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::HEADBUTT
                    || slime.curHp>slime.maxHp/2 || slime.curHp<=0
                    || slime.moveHistory[0]!=split || slime.moveHistory[1]!=split)
                throw std::runtime_error("native Headbutt did not split the slime at the hit");
            CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
            auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71519u);
            if(!expected.pendingActionQueueObserved || expected.pendingActionQueue.size()!=1)
                throw std::runtime_error("native slime split Headbutt queue is not the cleanup alone");
            auto observation=javaLikeDynamicObservation(expected,"MonsterRoom","headbutt-slime-split");
            setProducerV4CardObservation(observation,expected);
            auto &combat=observation["silverRoot"]["combat"];
            combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
                {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
                {"cards",json::array()},{"liveChoices",json::array()}};
            for(const auto &card:combat["discard"])
                combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                    {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
            combat["pendingCardQueue"]=json::array();
            // Java form: setMove(3) replaced the pre-hit move, which is now
            // the previous move until the queued SetMoveAction runs.
            const auto idText=nativeJavaMonsterName(slime.id);
            auto &javaSlime=combat["monsters"][0];
            const auto previous=javaMoveByte(idText,preHitMove);
            javaSlime["nextMove"]=3;
            javaSlime["moveHistory"]=previous>=0?json::array({previous,3}):json::array({3});
            combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
                json{{"kind","MONSTER_SPLIT_SET_MOVE"},{"slot",0}}});
            const auto imported=one_combat::advisor::importSilverRoot(observation);
            if(!imported.ok) throw std::runtime_error("slime split Headbutt import: "+imported.reason);
            if(json(imported.wire.pendingActionQueue)!=json(expected.pendingActionQueue))
                throw std::runtime_error("slime split Headbutt pending queue differs from native");
            normalizeDynamicObservationIdentity(expected);
            const auto adoptIds=[](auto &mine,const auto &theirs) {
                if(mine.size()!=theirs.size()) throw std::runtime_error("slime split Headbutt pile size differs");
                for(std::size_t i=0;i<mine.size();++i) {
                    if(mine[i].id!=theirs[i].id || mine[i].upgraded!=theirs[i].upgraded)
                        throw std::runtime_error("slime split Headbutt pile order differs");
                    mine[i].uniqueId=theirs[i].uniqueId;
                }
            };
            adoptIds(expected.drawPile.unknown,imported.wire.drawPile.unknown);
            adoptIds(expected.discardPile.unknown,imported.wire.discardPile.unknown);
            adoptIds(expected.exhaustPile.unknown,imported.wire.exhaustPile.unknown);
            adoptIds(expected.hand,imported.wire.hand);
            expected.curCardQueueItem.card.uniqueId=imported.wire.curCardQueueItem.card.uniqueId;
            expected.nextUniqueCardId=imported.wire.nextUniqueCardId;
            expected.isolatedSearchSeed=imported.wire.isolatedSearchSeed;
            expected.cardSelect.cards=imported.wire.cardSelect.cards;
            auto actual=battleContextFromWire(imported.wire);
            auto reference=battleContextFromWire(expected);
            if(!actual.equalForSearch(reference)) {
                const auto context=searchContextFromWire(imported.wire);
                std::cerr << json::diff(json(wireFromSearchState(reference,context)),
                                        json(wireFromSearchState(actual,context))).dump(2) << '\n';
                throw std::runtime_error("slime split Headbutt root parity failed");
            }
            const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
            pick.execute(actual); pick.execute(reference);
            if(actual.inputState!=InputState::PLAYER_NORMAL || !actual.equalForSearch(reference))
                throw std::runtime_error("slime split Headbutt continuation parity failed");
            // Fail closed: a split above half HP, a split naming an
            // empty slot, and the flag's legacy refusal.
            auto healthy=observation;
            healthy["silverRoot"]["combat"]["monsters"][0]["hp"]=slime.maxHp/2+1;
            if(one_combat::advisor::importSilverRoot(healthy).ok)
                throw std::runtime_error("slime split above half HP was accepted");
            if(encounter==MonsterEncounter::LARGE_SLIME) {
                auto other=observation;
                other["silverRoot"]["combat"]["pendingActionQueue"][1]["slot"]=1;
                if(one_combat::advisor::importSilverRoot(other).ok)
                    throw std::runtime_error("slime split for an empty slot was accepted");
            }
            setenv("STS_SILVER_SLIME_SPLIT_QUEUE","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(observation);
            unsetenv("STS_SILVER_SLIME_SPLIT_QUEUE");
            if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
                throw std::runtime_error("STS_SILVER_SLIME_SPLIT_QUEUE=0 did not restore the refusal");
        }
    }
    {
        // Problem 81 (overnight live play 2026-10-21, seed 111200492): Headbutt
        // killing Spire Shield opens its GRID with SpireShield.die()'s
        // RemoveSpecificPowerAction(player, "Surrounded") queued behind the
        // cleanup; native removes Surrounded at the death. The dead Shield
        // keeps Java's BackAttack marker.
        GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
        game.act=4; game.floorNum=54;
        BattleContext live; live.init(game, MonsterEncounter::SHIELD_AND_SPEAR);
        auto &shield=live.monsters.arr[0];
        if(shield.id!=MonsterId::SPIRE_SHIELD || !live.player.hasStatus<PlayerStatus::SURROUNDED>())
            throw std::runtime_error("Shield and Spear fixture has no Shield in slot 0 or no Surrounded");
        for (int played=0;played<2;++played) {
            CardInstance defend(CardId::DEFEND_RED); defend.uniqueId=static_cast<std::int16_t>(990+played);
            live.cards.moveToHand(defend); live.player.energy=3;
            sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        }
        shield.block=0; shield.curHp=3;
        CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=995;
        live.cards.moveToHand(headbutt); live.player.energy=3;
        sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::HEADBUTT
                || shield.curHp>0 || live.player.hasStatus<PlayerStatus::SURROUNDED>())
            throw std::runtime_error("native Headbutt did not kill Spire Shield and remove Surrounded");
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
        auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x81581u);
        if(!expected.pendingActionQueueObserved || expected.pendingActionQueue.size()!=1)
            throw std::runtime_error("native Spire Shield Headbutt queue is not the cleanup alone");
        auto observation=javaLikeDynamicObservation(expected,"MonsterRoomElite","headbutt-spire-shield");
        setProducerV4CardObservation(observation,expected);
        auto &combat=observation["silverRoot"]["combat"];
        combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
            {"cards",json::array()},{"liveChoices",json::array()}};
        for(const auto &card:combat["discard"])
            combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
        combat["pendingCardQueue"]=json::array();
        combat["playerPowers"].push_back({{"id","Surrounded"},{"amount",-1}});
        combat["monsters"][0]["powers"].push_back({{"id","BackAttack"},{"amount",-1}});
        combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
            json{{"kind","PLAYER_REMOVE_SURROUNDED"}}});
        const auto imported=one_combat::advisor::importSilverRoot(observation);
        if(!imported.ok) throw std::runtime_error("Spire Shield Headbutt import: "+imported.reason);
        if(json(imported.wire.pendingActionQueue)!=json(expected.pendingActionQueue))
            throw std::runtime_error("Spire Shield Headbutt pending queue differs from native");
        normalizeDynamicObservationIdentity(expected);
        const auto adoptIds=[](auto &mine,const auto &theirs) {
            if(mine.size()!=theirs.size()) throw std::runtime_error("Spire Shield Headbutt pile size differs");
            for(std::size_t i=0;i<mine.size();++i) {
                if(mine[i].id!=theirs[i].id || mine[i].upgraded!=theirs[i].upgraded)
                    throw std::runtime_error("Spire Shield Headbutt pile order differs");
                mine[i].uniqueId=theirs[i].uniqueId;
            }
        };
        adoptIds(expected.drawPile.unknown,imported.wire.drawPile.unknown);
        adoptIds(expected.discardPile.unknown,imported.wire.discardPile.unknown);
        adoptIds(expected.exhaustPile.unknown,imported.wire.exhaustPile.unknown);
        adoptIds(expected.hand,imported.wire.hand);
        expected.curCardQueueItem.card.uniqueId=imported.wire.curCardQueueItem.card.uniqueId;
        expected.nextUniqueCardId=imported.wire.nextUniqueCardId;
        expected.isolatedSearchSeed=imported.wire.isolatedSearchSeed;
        expected.cardSelect.cards=imported.wire.cardSelect.cards;
        auto actual=battleContextFromWire(imported.wire);
        auto reference=battleContextFromWire(expected);
        if(!actual.equalForSearch(reference)) {
            const auto context=searchContextFromWire(imported.wire);
            std::cerr << json::diff(json(wireFromSearchState(reference,context)),
                                    json(wireFromSearchState(actual,context))).dump(2) << '\n';
            throw std::runtime_error("Spire Shield Headbutt root parity failed");
        }
        const sts::search::Action pick(sts::search::ActionType::SINGLE_CARD_SELECT,0);
        pick.execute(actual); pick.execute(reference);
        if(actual.inputState!=InputState::PLAYER_NORMAL || !actual.equalForSearch(reference))
            throw std::runtime_error("Spire Shield Headbutt continuation parity failed");
        // The surviving Spear's BackAttack removal follows the Surrounded one.
        auto spearMarked=observation;
        spearMarked["silverRoot"]["combat"]["monsters"][1]["powers"].push_back({{"id","BackAttack"},{"amount",-1}});
        spearMarked["silverRoot"]["combat"]["pendingActionQueue"].push_back(json{{"kind","MONSTER_REMOVE_BACK_ATTACK"},{"slot",1}});
        const auto withSpear=one_combat::advisor::importSilverRoot(spearMarked);
        if(!withSpear.ok || battleContextFromWire(withSpear.wire).player.hasStatus<PlayerStatus::SURROUNDED>())
            throw std::runtime_error("Spire Shield Headbutt with the Spear's BackAttack removal: "+withSpear.reason);
        // Fail closed: a removal naming the dead Shield, a removal without
        // Surrounded, both Spire monsters alive, and the flag's legacy refusal.
        auto wrongSlot=spearMarked;
        wrongSlot["silverRoot"]["combat"]["pendingActionQueue"].back()["slot"]=0;
        if(one_combat::advisor::importSilverRoot(wrongSlot).ok)
            throw std::runtime_error("BackAttack removal on the dead Shield was accepted");
        auto unsurrounded=observation;
        unsurrounded["silverRoot"]["combat"]["playerPowers"].erase(unsurrounded["silverRoot"]["combat"]["playerPowers"].size()-1);
        if(one_combat::advisor::importSilverRoot(unsurrounded).ok)
            throw std::runtime_error("Surrounded removal without Surrounded was accepted");
        auto alive=observation;
        alive["silverRoot"]["combat"]["monsters"][0]["hp"]=5;
        alive["silverRoot"]["combat"]["monsters"][0]["dead"]=false;
        if(one_combat::advisor::importSilverRoot(alive).ok)
            throw std::runtime_error("Surrounded removal with both Spire monsters alive was accepted");
        setenv("STS_SILVER_SPIRE_DEATH_QUEUE","0",1);
        const auto legacy=one_combat::advisor::importSilverRoot(observation);
        unsetenv("STS_SILVER_SPIRE_DEATH_QUEUE");
        if(legacy.ok || (legacy.reason!="silver_selection_pending_actions" && legacy.reason!="silver_back_attack_facing"))
            throw std::runtime_error("STS_SILVER_SPIRE_DEATH_QUEUE=0 did not restore the refusal: "+legacy.reason);
    }
    {
        // Problem 72 (overnight live play 2026-10-21, seed 111200472): Headbutt
        // killing the Gremlin Leader opens its GRID with GremlinLeader.die()'s
        // Shout and EscapeAction for every surviving minion queued; native's
        // MINION_LEADER ends the combat at the hit, so the grid is passed
        // through (every pick ends the combat alike).
        GameContext game(CharacterClass::IRONCLAD, 111200071, 0);
        game.act=2; game.floorNum=30;
        BattleContext live; live.init(game, MonsterEncounter::GREMLIN_LEADER);
        auto &leader=live.monsters.arr[3];
        if(leader.id!=MonsterId::GREMLIN_LEADER) throw std::runtime_error("Gremlin Leader fixture has no leader in slot 3");
        leader.block=0; leader.curHp=leader.maxHp;
        for (int played=0;played<2;++played) {
            CardInstance defend(CardId::DEFEND_RED); defend.uniqueId=static_cast<std::int16_t>(970+played);
            live.cards.moveToHand(defend); live.player.energy=3;
            sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,0).execute(live);
        }
        CardInstance headbutt(CardId::HEADBUTT); headbutt.uniqueId=980;
        live.cards.moveToHand(headbutt); live.player.energy=3;
        sts::search::Action(sts::search::ActionType::CARD,live.cards.cardsInHand-1,3).execute(live);
        if(live.inputState!=InputState::CARD_SELECT || live.cardSelectInfo.cardSelectTask!=CardSelectTask::HEADBUTT)
            throw std::runtime_error("Gremlin Leader Headbutt fixture did not open the grid");
        CombatKnowledgeState knowledge; knowledge.initializeFromLiveBattle(live);
        auto expected=makeSilverBattleStateWire(live,knowledge,makeSilverRunContext(game),0x71519u);
        auto observation=javaLikeDynamicObservation(expected,"MonsterRoom","headbutt-leader-death");
        setProducerV4CardObservation(observation,expected);
        auto &combat=observation["silverRoot"]["combat"];
        combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
            {"cards",json::array()},{"liveChoices",json::array()}};
        for(const auto &card:combat["discard"])
            combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
        combat["pendingCardQueue"]=json::array();
        // Java form: the Leader is dying; both minions still stand and
        // escape once the grid resolves.
        std::vector<int> minions;
        for(auto &m:combat["monsters"]) {
            const int slot=m.value("slot",m.value("idx",-1));
            if(slot==3) {m["hp"]=0;m["dead"]=true;}
            else if(m.value("hp",0)>0 && !m.value("dead",false)) minions.push_back(slot);
        }
        if(minions.size()!=2) throw std::runtime_error("Gremlin Leader fixture needs two minions");
        combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
            json{{"kind","MINION_LEADER_ESCAPE"},{"slots",minions}}});
        if(one_combat::advisor::importSilverRoot(observation).ok)
            throw std::runtime_error("Gremlin Leader death grid imported as a searchable root");
        if(one_combat::advisor::minionLeaderEscapeChoice(observation)!=1)
            throw std::runtime_error("Gremlin Leader death grid was not passed through");
        // Fail closed: a minion left out, a slot that is not alive, the
        // Leader still alive, another queued action, and the flag at 0.
        auto partial=observation;
        partial["silverRoot"]["combat"]["pendingActionQueue"][1]["slots"]=json::array({minions[0]});
        auto extra=observation;
        extra["silverRoot"]["combat"]["pendingActionQueue"][1]["slots"]=json::array({minions[0],minions[1],3});
        auto alive=observation;
        for(auto &m:alive["silverRoot"]["combat"]["monsters"])
            if(m.value("slot",m.value("idx",-1))==3) {m["hp"]=10;m["dead"]=false;}
        auto more=observation;
        more["silverRoot"]["combat"]["pendingActionQueue"].push_back(json{{"kind","GAIN_ENERGY"},{"amount",1}});
        // Malformed shapes fall through without throwing (live problem 77:
        // outside a selection the mod sends cardSelect as false).
        auto selectFalse=observation; selectFalse["silverRoot"]["combat"]["cardSelect"]=false;
        auto selectMissing=observation; selectMissing["silverRoot"]["combat"].erase("cardSelect");
        auto choicesFalse=observation; choicesFalse["silverRoot"]["combat"]["cardSelect"]["liveChoices"]=false;
        auto taskNull=observation; taskNull["silverRoot"]["combat"]["cardSelect"]["task"]=nullptr;
        auto pendingFalse=observation; pendingFalse["silverRoot"]["combat"]["pendingActionQueue"]=false;
        auto pendingItemFalse=observation; pendingItemFalse["silverRoot"]["combat"]["pendingActionQueue"][1]=false;
        auto slotsNull=observation; slotsNull["silverRoot"]["combat"]["pendingActionQueue"][1]["slots"]=nullptr;
        auto monstersFalse=observation; monstersFalse["silverRoot"]["combat"]["monsters"]=false;
        auto hpText=observation;
        for(auto &m:hpText["silverRoot"]["combat"]["monsters"]) {m["hp"]="x";m["dead"]="no";m["slot"]="a";}
        auto combatFalse=observation; combatFalse["silverRoot"]["combat"]=false;
        auto rootFalse=observation; rootFalse["silverRoot"]=false;
        json notObject=false;
        for(const auto *broken:{&partial,&extra,&alive,&more,&selectFalse,&selectMissing,&choicesFalse,&taskNull,
                &pendingFalse,&pendingItemFalse,&slotsNull,&monstersFalse,&hpText,&combatFalse,&rootFalse,&notObject})
            if(one_combat::advisor::minionLeaderEscapeChoice(*broken)!=0)
                throw std::runtime_error("unqualified Gremlin Leader death grid was passed through");
        setenv("STS_SILVER_LEADER_ESCAPE_PASS_THROUGH","0",1);
        const int legacy=one_combat::advisor::minionLeaderEscapeChoice(observation);
        unsetenv("STS_SILVER_LEADER_ESCAPE_PASS_THROUGH");
        if(legacy!=0) throw std::runtime_error("STS_SILVER_LEADER_ESCAPE_PASS_THROUGH=0 did not restore the refusal");
    }
}
