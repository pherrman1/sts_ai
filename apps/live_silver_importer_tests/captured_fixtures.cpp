// Card-select overlay labels and the captured live fixtures read from argv[1..9]
// (Slime Boss split, Guardian phases, Runic Dome turn 1 and Writhing Mass, Shield and Spear, Byrd, Automaton).
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runCapturedFixtureChecks(int argc, char **argv) {
    {
        // Overlay labels name the card a selection picks.
        using namespace silver_bridge;
        BattleStateWire state;
        SemanticAction select;
        select.type = SemanticActionType::SINGLE_CARD_SELECT;
        select.source = CardSource::HAND;
        select.card.id = static_cast<std::int16_t>(sts::CardId::STRIKE_RED);
        select.card.upgraded = true;
        SemanticAction multi;
        multi.type = SemanticActionType::MULTI_CARD_SELECT;
        multi.selectedCards = {select.card, select.card};
        multi.selectedCards[1].id = static_cast<std::int16_t>(sts::CardId::BASH);
        multi.selectedCards[1].upgraded = false;
        const auto single = one_combat::advisor::silverActionLabel(select, state);
        const auto many = one_combat::advisor::silverActionLabel(multi, state);
        if (single != "Select Strike+" || many != "Select Strike+, Bash")
            throw std::runtime_error("card-select labels: " + single + " / " + many);
    }
    {
        const std::string path = argc > 2 ? argv[2] : "tests/fixtures/live_guardian_a20_phases.json";
        std::ifstream input(path);
        if (!input) throw std::runtime_error("cannot read captured Guardian phases: " + path);
        json fixture; input >> fixture;
        if (fixture.at("schema") != "live_guardian_a20_phases_v1" || fixture.at("phases").size() != 3)
            throw std::runtime_error("captured Guardian phase fixture schema");
        int previousSequence = -1;
        for (const auto &phase : fixture.at("phases")) {
            auto observation = phase.at("observation");
            const auto &source = phase.at("source");
            for (const auto *key : {"session", "sequence", "observationHash"})
                observation[key] = source.at(key);
            if (source.at("sequence").get<int>() <= previousSequence)
                throw std::runtime_error("captured Guardian phase order");
            previousSequence = source.at("sequence").get<int>();
            one_combat::advisor::SilverImportContext context;
            const auto imported = one_combat::advisor::importSilverRoot(observation, context);
            if (!imported.ok) throw std::runtime_error("captured Guardian import: " + imported.reason);
            const auto &expected = phase.at("expected");
            const auto battle = battleContextFromWire(imported.wire);
            const auto &guardian = battle.monsters.arr[0];
            if (imported.wire.ascension != 20 || battle.turn + 1 != expected.at("turn")
                || guardian.id != MonsterId::THE_GUARDIAN || guardian.curHp != expected.at("guardianHp")
                || guardian.curHp != phase.at("mcpGuardian").at("current_hp")
                || guardian.miscInfo != expected.at("miscInfo")
                || guardian.getStatus<MonsterStatus::MODE_SHIFT>() != expected.at("modeShift")
                || guardian.getStatus<MonsterStatus::SHARP_HIDE>() != expected.at("sharpHide"))
                throw std::runtime_error("captured Guardian threshold/power parity");
            SilverSearchSession session;
            const auto decision = session.decide(imported.wire, 1);
            if (!decision.accepted || one_combat::advisor::selectedLiveAction(
                    decision.action, context, observation).is_null())
                throw std::runtime_error("captured Guardian search/lowering refused");
        }
        std::cout << "captured A20 Guardian offense/defense/return search parity passed\n";
    }
    // Overnight live seeds 111194466 (TWO_THIEVES) and 111194467 (THREE_BYRDS on a Gambling Chip selection),
    // problem 26: the first Runic Dome fight was refused at turn 1 before the fix.
    for(const auto &[index,fallback]:std::vector<std::pair<int,std::string>>{
            {3,"tests/fixtures/live_runic_dome_two_thieves_turn1.json"},{4,"tests/fixtures/live_runic_dome_three_byrds_turn1.json"}}) {
        const std::string path=argc>index?argv[index]:fallback;
        std::ifstream input(path);
        if(!input)throw std::runtime_error("cannot read captured Runic Dome fixture: "+path);
        json observation; input >> observation;
        setenv("STS_IMPORTER_RUNIC_DOME_WIRE_FIX","0",1);
        const auto legacy=one_combat::advisor::importSilverRoot(observation);
        unsetenv("STS_IMPORTER_RUNIC_DOME_WIRE_FIX");
        if(legacy.ok || legacy.reason!="silver_runic_dome_occupant_schema")
            throw std::runtime_error("captured Runic Dome legacy refusal changed: "+path+": "+legacy.reason);
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("captured Runic Dome import: "+path+": "+imported.reason);
        for(int slot=0;slot<imported.wire.monsterCount;++slot)if(imported.wire.monsters[slot].pendingMoveRolls!=1
                || imported.wire.monsters[slot].pendingRollInputs.monsterTurnNumber!=1)
            throw std::runtime_error("captured Runic Dome occupants must keep their hidden combat-start roll: "+path);
        SilverSearchSession session;
        const auto decision=session.decide(imported.wire,1000);
        if(!decision.accepted)throw std::runtime_error("captured Runic Dome search: "+path+": "+decision.failureReason);
        std::cout << "captured Runic Dome turn-1 import and search passed: " << path << "\n";
    }
    // Overnight live seed 111200416, problem 34: under Runic Dome, Headbutt's GRID after hitting Writhing Mass
    // (turn 2; Orange Pellets, Headbutt cleanup, Malleable block and the Reactive reroll still queued).
    {
        const std::string path=argc>5?argv[5]:"tests/fixtures/live_runic_dome_writhing_mass_headbutt_turn2.json";
        std::ifstream input(path);
        if(!input)throw std::runtime_error("cannot read captured Runic Dome Writhing Mass fixture: "+path);
        json observation; input >> observation;
        setenv("STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX","0",1);
        const auto legacy=one_combat::advisor::importSilverRoot(observation);
        unsetenv("STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX");
        if(legacy.ok || legacy.reason!="silver_runic_dome_monster_power_domain")
            throw std::runtime_error("captured Runic Dome Writhing Mass legacy refusal changed: "+legacy.reason);
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("captured Runic Dome Writhing Mass import: "+imported.reason);
        const auto &queue=imported.wire.pendingActionQueue;
        if(imported.wire.monsters[0].uniquePower1!=1 || imported.wire.monsters[0].pendingMoveRolls!=1 || queue.size()!=4
                || queue[0].kind!=silver_bridge::PendingActionKind::REMOVE_PLAYER_DEBUFFS
                || queue[2].kind!=silver_bridge::PendingActionKind::MONSTER_GAIN_BLOCK || queue[2].amount!=3
                || queue[3].kind!=silver_bridge::PendingActionKind::REACTIVE_ROLL_MOVE)
            throw std::runtime_error("captured Runic Dome Writhing Mass root lost its queued reactions");
        SilverSearchSession session;
        const auto decision=session.decide(imported.wire,1000);
        if(!decision.accepted)throw std::runtime_error("captured Runic Dome Writhing Mass search: "+decision.failureReason);
        auto root=battleContextFromWire(imported.wire);
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT,0).execute(root);
        const auto &mass=root.monsters.arr[0];
        if(root.inputState!=InputState::PLAYER_NORMAL || mass.getStatus<MonsterStatus::REACTIVE>()!=0
                || mass.pendingMoveRolls!=2 || mass.pendingRollInputHistory.size()!=2
                || mass.pendingRollInputHistory[1].curHp!=mass.curHp || mass.pendingRollInputHistory[0].curHp!=175)
            throw std::runtime_error("captured Runic Dome Writhing Mass reroll was not deferred after the selection");
        std::cout << "captured Runic Dome Writhing Mass Headbutt import and search passed: " << path << "\n";
    }
    // Overnight live seed 111200490, problem 80: under Runic Dome, Headbutt's GRID after a non-lethal hit took
    // the last Byrd from Flight 1 to 0. Java still queues the reduction (and the grounding behind it); the
    // Byrd's turn-4 roll is deferred. Native grounds at the hit: Flight removed, roll cancelled, Stunned next.
    {
        const std::string path=argc>7?argv[7]:"tests/fixtures/live_runic_dome_byrd_headbutt_grounded.json";
        std::ifstream input(path);
        if(!input)throw std::runtime_error("cannot read captured Runic Dome Byrd grounding fixture: "+path);
        json observation; input >> observation;
        setenv("STS_SILVER_BYRD_GROUNDING_QUEUE","0",1);
        const auto legacy=one_combat::advisor::importSilverRoot(observation);
        unsetenv("STS_SILVER_BYRD_GROUNDING_QUEUE");
        if(legacy.ok || legacy.reason!="silver_selection_pending_actions")
            throw std::runtime_error("captured Runic Dome Byrd grounding legacy refusal changed: "+legacy.reason);
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("captured Runic Dome Byrd grounding import: "+imported.reason);
        const auto &byrd=imported.wire.monsters[2];
        if(byrd.curHp!=8 || byrd.pendingMoveRolls!=0 || !byrd.pendingAttackPredicates.empty()
                || byrd.moveHistory[0]!=static_cast<std::int16_t>(MonsterMoveId::BYRD_STUNNED)
                || (byrd.statusBits & (1ULL<<static_cast<int>(MonsterStatus::FLIGHT))) || byrd.uniquePower0!=0
                || imported.wire.pendingActionQueue.size()!=1
                || imported.wire.pendingActionQueue[0].kind!=silver_bridge::PendingActionKind::USE_CARD)
            throw std::runtime_error("captured Runic Dome Byrd was not grounded like native");
        SilverSearchSession session;
        const auto decision=session.decide(imported.wire,1000);
        if(!decision.accepted)throw std::runtime_error("captured Runic Dome Byrd grounding search: "+decision.failureReason);
        auto root=battleContextFromWire(imported.wire);
        sts::search::Action(sts::search::ActionType::SINGLE_CARD_SELECT,0).execute(root);
        const auto &grounded=root.monsters.arr[2];
        if(root.inputState!=InputState::PLAYER_NORMAL || grounded.moveHistory[0]!=MonsterMoveId::BYRD_STUNNED
                || grounded.pendingMoveRolls!=0 || grounded.hasStatus<MonsterStatus::FLIGHT>())
            throw std::runtime_error("captured Runic Dome Byrd grounding did not survive the selection");
        std::cout << "captured Runic Dome Byrd grounding import and search passed: " << path << "\n";
    }
    // Overnight live seed 111200539, problem 88: Headbutt+ killed the Bronze Orb in slot 0 holding Dark Embrace
    // (Stasis); StasisPower.onDeath's MakeTempCardInHandAction was queued behind the grid. The capture predates
    // the producer's STASIS_RETURN, so the grid and the queue are restored in the producer's form.
    {
        const std::string path=argc>8?argv[8]:"tests/fixtures/live_automaton_stasis_headbutt_return.json";
        std::ifstream input(path);
        if(!input)throw std::runtime_error("cannot read captured Stasis Headbutt fixture: "+path);
        json observation; input >> observation;
        auto &combat=observation["silverRoot"]["combat"];
        combat["cardSelect"]={{"task","HEADBUTT"},{"origin","GRID"},{"pickCount",1},
            {"canPickZero",false},{"canPickAnyNumber",false},{"selectedBits",0},{"continuation","source_card_actions"},
            {"cards",json::array()},{"liveChoices",json::array()}};
        for(const auto &card:combat["discard"])
            combat["cardSelect"]["liveChoices"].push_back(json{{"uuid",card.at("uuid")},
                {"choiceIndex",combat["cardSelect"]["liveChoices"].size()+1}});
        combat["pendingActionQueue"]=json::array({producerCleanupJson(combat["curCardQueueItem"]),
            json{{"kind","STASIS_RETURN"},{"slot",0}}});
        setenv("STS_SILVER_STASIS_RETURN_QUEUE","0",1);
        const auto legacy=one_combat::advisor::importSilverRoot(observation);
        unsetenv("STS_SILVER_STASIS_RETURN_QUEUE");
        if(legacy.ok || legacy.reason!="silver_unmapped_stasis")
            throw std::runtime_error("captured Stasis Headbutt legacy refusal changed: "+legacy.reason);
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("captured Stasis Headbutt import: "+imported.reason);
        const auto &hand=imported.wire.hand;
        if(hand.size()!=4 || hand.back().id!=static_cast<std::int16_t>(CardId::DARK_EMBRACE)
                || hand.back().cost!=2 || hand.back().costForTurn!=2
                || imported.wire.stasisCards[0].id!=static_cast<std::int16_t>(CardId::INVALID)
                || imported.wire.stasisCards[1].id!=static_cast<std::int16_t>(CardId::BARRICADE)
                || imported.wire.pendingActionQueue.size()!=1)
            throw std::runtime_error("captured Stasis Headbutt: Dark Embrace did not return to hand like native");
        SilverSearchSession session;
        const auto decision=session.decide(imported.wire,1000);
        if(!decision.accepted)throw std::runtime_error("captured Stasis Headbutt search: "+decision.failureReason);
        std::cout << "captured Stasis Headbutt import and search passed: " << path << "\n";
    }
    // Live seed 111200433, problem 40: the first Act 4 elite (SHIELD_AND_SPEAR turn 1). Spire Shield carries
    // Java's BackAttack marker: the Surrounded player faces Spire Spear (slot 1).
    {
        const std::string path=argc>6?argv[6]:"tests/fixtures/live_shield_spear_back_attack_turn1.json";
        std::ifstream input(path);
        if(!input)throw std::runtime_error("cannot read captured Shield and Spear fixture: "+path);
        json observation; input >> observation;
        setenv("STS_IMPORTER_BACK_ATTACK_FIX","0",1);
        const auto legacy=one_combat::advisor::importSilverRoot(observation);
        unsetenv("STS_IMPORTER_BACK_ATTACK_FIX");
        if(legacy.ok || legacy.reason!="silver_unmapped_monster_power")
            throw std::runtime_error("captured Shield and Spear legacy refusal changed: "+legacy.reason);
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("captured Shield and Spear import: "+imported.reason);
        if(imported.wire.player.lastTargetedMonster!=1)
            throw std::runtime_error("captured Shield and Spear: the player must face Spire Spear");
        const auto root=battleContextFromWire(imported.wire);
        // Java intents: Shield Bash 14 -> 21 from behind; Spear Burn Strike 6 faced.
        if(!root.player.hasStatus<PlayerStatus::SURROUNDED>()
                || root.monsters.arr[0].calculateDamageToPlayer(root,14)!=21
                || root.monsters.arr[1].calculateDamageToPlayer(root,6)!=6)
            throw std::runtime_error("captured Shield and Spear back attack damage differs from the Java intents");
        SilverSearchSession session;
        const auto decision=session.decide(imported.wire,1000);
        if(!decision.accepted)throw std::runtime_error("captured Shield and Spear search: "+decision.failureReason);
        auto flipped=observation;
        auto &monsters=flipped["silverRoot"]["combat"]["monsters"];
        monsters[1]["powers"].push_back(monsters[0]["powers"][0]);
        monsters[0]["powers"].erase(0);
        const auto behindShield=one_combat::advisor::importSilverRoot(flipped);
        if(!behindShield.ok || behindShield.wire.player.lastTargetedMonster!=0)
            throw std::runtime_error("captured Shield and Spear: BackAttack on Spear must face Shield: "+behindShield.reason);
        monsters[1]["powers"].erase(1);
        const auto unmarked=one_combat::advisor::importSilverRoot(flipped);
        if(unmarked.ok || unmarked.reason!="silver_back_attack_facing")
            throw std::runtime_error("captured Shield and Spear: Surrounded without BackAttack must fail closed: "+unmarked.reason);
        // SpireShield/SpireSpear.die() remove Surrounded while the partner lives.
        for(const char *flag:{"1","0"}) {
            setenv("STS_SPIRE_SURROUNDED_DEATH_FIX",flag,1);
            auto killed=battleContextFromWire(imported.wire);
            killed.monsters.arr[1].curHp=0;
            killed.monsters.arr[1].die(killed);
            if(killed.player.hasStatus<PlayerStatus::SURROUNDED>()!=(flag[0]=='0'))
                throw std::runtime_error(std::string("Spire Spear death Surrounded removal, flag ")+flag);
        }
        unsetenv("STS_SPIRE_SURROUNDED_DEATH_FIX");
        // Runic Dome Act 4: Shield's opener is random, Spear's is Burn Strike; then Bash/Fortify pair and Skewer.
        const auto spire=[&](int turn,const std::vector<int> &shield,int shieldKnown,const std::vector<int> &spear,int spearKnown) {
            auto obs=observation;
            const auto &ms=obs["silverRoot"]["combat"]["monsters"];
            const int firstHp=ms[0]["hp"],firstMaxHp=ms[0]["maxHp"];
            makeAct4Dome(obs,turn,json::array({act4DomeRow(ms[0],0,"SpireShield",turn,shield,shieldKnown,firstHp,firstMaxHp,2),
                act4DomeRow(ms[1],1,"SpireSpear",turn,spear,spearKnown,firstHp,firstMaxHp,2)}));
            return obs;
        };
        for(const auto &[turn,shield,shieldKnown,spear,spearKnown]:std::vector<std::tuple<int,std::vector<int>,int,std::vector<int>,int>>{
                {1,{},0,{},1},{2,{2},1,{1},3},{3,{2,1},3,{1,3},0},{4,{2,1,3},0,{1,3,1},2}}) {
            const auto dome=one_combat::advisor::importSilverRoot(spire(turn,shield,shieldKnown,spear,spearKnown));
            if(!dome.ok)throw std::runtime_error("Dome Shield and Spear turn "+std::to_string(turn)+": "+dome.reason);
            const auto domeRoot=battleContextFromWire(dome.wire);
            if(!domeRoot.intentsHidden || domeRoot.monsters.arr[0].pendingMoveRolls!=(shieldKnown?0:1)
                    || domeRoot.monsters.arr[1].pendingMoveRolls!=(spearKnown?0:1))
                throw std::runtime_error("Dome Shield and Spear turn "+std::to_string(turn)+" cycle state");
            if(turn==1) {
                SilverSearchSession domeSession;
                const auto domeDecision=domeSession.decide(dome.wire,1000);
                if(!domeDecision.accepted)throw std::runtime_error("Dome Shield and Spear search: "+domeDecision.failureReason);
            }
        }
        if(one_combat::advisor::importSilverRoot(spire(2,{2},2,{1},3)).ok)
            throw std::runtime_error("Dome Shield accepted Fortify twice");
        if(one_combat::advisor::importSilverRoot(spire(1,{},1,{},1)).ok)
            throw std::runtime_error("Dome Shield accepted a proof for its random opener");
        std::cout << "Runic Dome Act 4 Shield and Spear cycle import passed\n";
        std::cout << "captured Shield and Spear BackAttack import and search passed: " << path << "\n";
    }
    {
        const std::string path=argc>1?argv[1]:"tests/fixtures/live_slime_boss_split.json";
        std::ifstream input(path);
        if(!input)throw std::runtime_error("cannot read captured Slime Boss fixture: "+path);
        json observation; input >> observation;
        one_combat::advisor::SilverImportContext context;
        const auto imported=one_combat::advisor::importSilverRoot(observation,context);
        if(!imported.ok)throw std::runtime_error("captured Slime Boss split import: "+imported.reason);
        SilverSearchSession session;
        const auto decision=session.decide(imported.wire,1000);
        if(!decision.accepted)throw std::runtime_error("captured Slime Boss split search: "+decision.failureReason);
        for(const auto &action:decision.legalActions) {
            const auto live=one_combat::advisor::selectedLiveAction(action,context,observation);
            if(live.is_null() || (action.target>=0 && live.value("targetIndex",-1)!=(action.target==0?1:2)))
                throw std::runtime_error("captured Slime Boss sparse target lowering failed");
        }
        auto targeted=decision.action;
        targeted.type=silver_bridge::SemanticActionType::CARD;
        targeted.card.uniqueId=imported.wire.hand.back().uniqueId;
        targeted.target=2;
        for(bool potion:{false,true}) {
            targeted.type=potion?silver_bridge::SemanticActionType::POTION:silver_bridge::SemanticActionType::CARD;
            targeted.potionSlot=0;targeted.discardPotion=false;
            auto reordered=observation;
            auto &monsters=reordered["silverRoot"]["combat"]["monsters"];
            std::swap(monsters[0],monsters[1]);
            if(one_combat::advisor::selectedLiveAction(targeted,context,reordered).value("targetIndex",-1)!=1)
                throw std::runtime_error("sparse reordered target did not follow MCP list order");
            monsters[0]["dead"]=true;
            if(!one_combat::advisor::selectedLiveAction(targeted,context,reordered).is_null())
                throw std::runtime_error("dead sparse target was lowered");
            for(int target:{1,4}) {
                targeted.target=target;
                if(!one_combat::advisor::selectedLiveAction(targeted,context,observation).is_null())
                    throw std::runtime_error("missing sparse target was lowered");
            }
            targeted.target=2;
            monsters[0]["dead"]=false;monsters[1]["slot"]=2;monsters[1]["idx"]=2;
            if(!one_combat::advisor::selectedLiveAction(targeted,context,reordered).is_null())
                throw std::runtime_error("duplicate sparse slot was lowered");
        }
        std::cout << "captured Slime Boss split search and target lowering passed\n";
    }
    {
        GameContext game(CharacterClass::IRONCLAD, 0x71517u, 0);
        game.act = 1;
        game.floorNum = 1;
        BattleContext live;
        live.init(game, MonsterEncounter::CULTIST);
        CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(live);
        live.potions[0] = Potion::GAMBLERS_BREW;
        live.potionCount = 1;
        sts::search::Action(sts::search::ActionType::POTION, 0, 0).execute(live);
        if (live.inputState != InputState::CARD_SELECT
            || live.cardSelectInfo.cardSelectTask != CardSelectTask::GAMBLE
            || live.actionQueue.size != 0 || live.cardQueue.size != 0)
            throw std::runtime_error("live Gambler's Brew did not settle at quiescent selection");
        auto wire = makeSilverBattleStateWire(live, knowledge,
            makeSilverRunContext(game), 0x71517u);
        if (!wire.valid || !wire.historicalQueueItemAtSource
            || battleContextFromWire(wire).actionQueue.size != 0)
            throw std::runtime_error("quiescent live GAMBLE lost queue-item provenance");
        // A selection interrupting a card play: the playing card is in no
        // pile and its OnAfterCardUsed is queued. The search root restores it.
        live.cardSelectInfo.cardSelectTask = CardSelectTask::HEADBUTT;
        live.curCardQueueItem.card = CardInstance(CardId::HEADBUTT);
        live.curCardQueueItem.card.uniqueId = 999;
        live.actionQueue.pushBack(Actions::OnAfterCardUsed());
        wire = makeSilverBattleStateWire(live, knowledge,
            makeSilverRunContext(game), 0x71517u);
        if (!wire.valid || wire.historicalQueueItemAtSource
            || battleContextFromWire(wire).actionQueue.size != 1)
            throw std::runtime_error("pending live Headbutt lost its OnAfterCardUsed in the search root");
        live.actionQueue.clear();
        wire = makeSilverBattleStateWire(live, knowledge,
            makeSilverRunContext(game), 0x71517u);
        if (!wire.valid || !wire.historicalQueueItemAtSource)
            throw std::runtime_error("settled live selection did not preserve provenance");
        const auto serialized = json(wire).get<BattleStateWire>();
        if (serialized.historicalQueueItemAtSource)
            throw std::runtime_error("legacy JSON manufactured queue-item provenance");
    }
}
