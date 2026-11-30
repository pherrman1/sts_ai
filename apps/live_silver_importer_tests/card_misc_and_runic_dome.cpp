// Misc-scaled card damage, synthetic Runic Dome history import, and the block cap.
// Moved from main() in apps/live_silver_importer_test.cpp, which calls it in the original order.
#include "live_silver_importer_tests/support.h"

void runCardMiscAndRunicDomeChecks(const std::vector<Fixture> &fixtures) {
    for (const auto &[id, upgraded, misc, damage] : std::vector<std::tuple<CardId, bool, int, int>>{
            {CardId::SEARING_BLOW, false, 0, 12}, {CardId::SEARING_BLOW, true, 1, 16},
            {CardId::SEARING_BLOW, true, 2, 21}, {CardId::SEARING_BLOW, true, 4, 34},
            {CardId::RAMPAGE, false, 0, 8}, {CardId::RAMPAGE, false, 5, 13},
            {CardId::RAMPAGE, true, 16, 24}, {CardId::RITUAL_DAGGER, true, 27, 27}}) {
        auto observation = genericObservation(fixtures[0], "combat-card-growth");
        auto &combat = observation["silverRoot"]["combat"];
        auto &card = combat["hand"][0];
        card["id"] = cardStringIds[static_cast<int>(id)];
        card["upgraded"] = upgraded; card["misc"] = misc;
        card["cost"] = card["costForTurn"] = id == CardId::SEARING_BLOW ? 2 : 1;
        combat.erase("strikeCount");
        one_combat::advisor::SilverImportContext context;
        const auto imported = one_combat::advisor::importSilverRoot(observation, context);
        if (!imported.ok) throw std::runtime_error("combat card growth import: " + imported.reason);
        auto battle = battleContextFromWire(imported.wire);
        const auto physicalId = battle.cards.hand[0].uniqueId;
        const auto hp = battle.monsters.arr[0].curHp;
        sts::search::Action(sts::search::ActionType::CARD, 0, 0).execute(battle);
        if (hp - battle.monsters.arr[0].curHp != damage)
            throw std::runtime_error("combat card growth damage was not preserved");
        if (id == CardId::RAMPAGE) {
            const auto played = std::find_if(battle.cards.discardPile.begin(), battle.cards.discardPile.end(),
                [physicalId](const auto &c) { return c.uniqueId == physicalId; });
            if (played == battle.cards.discardPile.end() || played->specialData != misc + (upgraded ? 8 : 5))
                throw std::runtime_error("imported Rampage lost its next growth increment");
        }
    }
    {
        const auto domeObservation=[&](int which,int completed) {
            auto obs=genericObservation(fixtures[which],which==0?"dome-cultist":"dome-jaw");
            auto &root=obs["silverRoot"]; auto &combat=root["combat"];
            root["playerTurn"]=completed+1; combat["turn"]=completed+1; combat["runicDome"]=true;
            combat["relics"].push_back({{"id","Runic Dome"},{"counter",0},{"usedUp",false}});
            auto &monster=combat["monsters"][0];
            monster.erase("nextMove");monster.erase("moveHistory");
            monster["hp"]=monster["maxHp"].get<int>()-3; // damage after the roll
            json moves=json::array();
            if(completed>0) moves.push_back(which==0?3:1);
            if(completed>1) moves.push_back(which==0?1:2);
            combat["runicDomeKnowledge"]={{"schemaVersion",1},{"epoch",1},{"generation",2*completed+1},
                {"complete",true},{"monsterId",which==0?"Cultist":"JawWorm"},{"slot",0},
                {"completedTurns",completed},{"executedMoves",moves},{"pendingMoveRolls",1},
                {"rollHp",monster["maxHp"]},{"rollMaxHp",monster["maxHp"]}};
            return obs;
        };
        for(int which=0;which<2;++which) for(int completed=0;completed<3;++completed) {
            auto obs=domeObservation(which,completed);
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("bounded Dome import: "+imported.reason);
            auto root=battleContextFromWire(imported.wire);
            if(!root.intentsHidden || root.monsters.arr[0].pendingMoveRolls!=1
                    || root.monsters.arr[0].pendingRollInputs.curHp!=root.monsters.arr[0].maxHp
                    || root.monsters.arr[0].curHp==root.monsters.arr[0].pendingRollInputs.curHp)
                throw std::runtime_error("Dome lost deferred roll-time public state");
            auto reference=root;
            reference.monsters.arr[0].pendingMoveRolls=0;
            reference.monsters.arr[0].rollMoveFromInputs(reference,root.monsters.arr[0].pendingRollInputs);
            root.monsters.arr[0].materializePendingMove(root);
            if(!std::equal(std::begin(root.monsters.arr[0].moveHistory),std::end(root.monsters.arr[0].moveHistory),
                           std::begin(reference.monsters.arr[0].moveHistory))
                    || root.aiRng!=reference.aiRng)
                throw std::runtime_error("Dome deferred materialization differs from native public-input transition");
            if(completed==0 && root.monsters.arr[0].moveHistory[0]
                    !=(which==0?MonsterMoveId::CULTIST_INCANTATION:MonsterMoveId::JAW_WORM_CHOMP))
                throw std::runtime_error("Dome initial public rule differs from vanilla");
            const auto legal=enumerateSilverLegalActions(imported.wire);
            if(legal.empty()) throw std::runtime_error("Dome imported root has no legal actions");
        }
        // Producer schema v2: original physical slots survive a teammate
        // death, while each living monster keeps its own roll-time state.
        const auto groupDome=[&](const std::vector<std::string> &ids,const std::vector<std::vector<int>> &history) {
            const int completed=history[0].size();
            auto obs=domeObservation(1,0);auto &c=obs["silverRoot"]["combat"];
            obs["silverRoot"]["playerTurn"]=completed+1;c["turn"]=completed+1;
            obs["silverRoot"]["encounter"]="EXORDIUM_WILDLIFE";
            json monsters=json::array(), rows=json::array();
            for(std::size_t i=0;i<ids.size();++i) {
                auto m=c["monsters"][0];m["id"]=ids[i];m["slot"]=i;m["idx"]=i;m["hp"]=28;m["maxHp"]=40;
                monsters.push_back(m);
                rows.push_back({{"schemaVersion",1},{"epoch",1},{"generation",2*completed+1},
                    {"complete",true},{"monsterId",ids[i]},{"slot",i},{"completedTurns",completed},
                    {"executedMoves",history[i]},{"pendingMoveRolls",1},{"rollHp",30},{"rollMaxHp",40},
                    {"publicMisc",ids[i]=="SlaverRed" && completed==2?1:0},{"firstHp",35},
                    {"firstMaxHp",40},{"firstAlive",true},{"aliveCount",ids.size()},{"pendingAttackPredicates",json::array()}});
            }
            c["monsters"]=monsters;
            c["runicDomeKnowledge"]={{"schemaVersion",2},{"epoch",1},{"complete",true},{"monsters",rows}};
            return obs;
        };
        // Bound public occupants: every remaining family enters before its first hidden roll.
        const auto boundDome=[&](const std::string &id) {
            auto obs=groupDome({id},{{}});auto &knowledge=obs["silverRoot"]["combat"]["runicDomeKnowledge"];
            knowledge["schemaVersion"]=3;auto &row=knowledge["monsters"][0];
            row.update({{"schemaVersion",4},{"historySchemaVersion",3},{"occupantGeneration",1},
                {"birthGlobalTurn",0},{"birthKind","initial"},{"birthParentSlot",-1},{"birthParentGeneration",0},
                {"lastExecutionGlobalTurn",-1},{"rollGlobalTurn",0},{"totalRolls",1},{"knownTransitions",0},
                {"knownNextMove",nullptr},{"knownRollPredecessor",nullptr}});
            const auto nativeId=one_combat::advisor::live_silver::monsterId(id);
            const auto prior=Monster::latentDamagePrior(*nativeId,0);
            if(id=="TorchHead")row.update({{"generation",2},{"knownTransitions",1},{"knownRollPredecessor","torch_constructor_tackle"}});
            if(prior){row["latentDamageExecutions"]=0;row["latentDamageMask"]=prior;row["latentDamageObservations"]=json::array();}
            return obs;
        };
        for(const std::string id:{"AcidSlime_L","SpikeSlime_L","SlimeBoss","BronzeAutomaton","BronzeOrb","GremlinLeader",
                "Reptomancer","Dagger","TheCollector","TorchHead","FuzzyLouseNormal","FuzzyLouseDefensive","Darkling"}) {
            auto obs=boundDome(id);const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok)throw std::runtime_error("remaining Dome initial "+id+": "+imported.reason);
            auto state=battleContextFromWire(imported.wire);auto expectedRng=state.aiRng;expectedRng.random(99);state.monsters.arr[0].materializePendingMove(state);
            if(id=="TorchHead" && (state.monsters.arr[0].moveHistory[0]!=MonsterMoveId::TORCH_HEAD_TACKLE || state.monsters.arr[0].moveHistory[1]!=MonsterMoveId::TORCH_HEAD_TACKLE || state.aiRng!=expectedRng))throw std::runtime_error("Torch constructor then initial roll parity");
            if(id=="TorchHead") {
                const auto turnRng=state.aiRng;state.monsters.arr[0].takeTurn(state);
                while(!state.actionQueue.isEmpty()){auto action=state.actionQueue.popFront();action(state);}
                if(state.aiRng!=turnRng || state.monsters.arr[0].moveHistory[0]!=MonsterMoveId::TORCH_HEAD_TACKLE || state.monsters.arr[0].moveHistory[1]!=MonsterMoveId::TORCH_HEAD_TACKLE)
                    throw std::runtime_error("Torch queued turn setter or zero-roll parity");
                auto invalidTorch=obs;invalidTorch["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["knownRollPredecessor"]=nullptr;
                if(one_combat::advisor::importSilverRoot(invalidTorch).ok)throw std::runtime_error("Torch missing constructor proof accepted");
            }
            if(state.monsters.arr[0].occupantGeneration!=1 || state.monsters.arr[0].pendingMoveRolls)
                throw std::runtime_error("remaining Dome occupant materialization "+id);
            auto invalid=obs;invalid["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0].erase("occupantGeneration");
            if(one_combat::advisor::importSilverRoot(invalid).ok)throw std::runtime_error("missing occupant generation accepted");
        }
        // Problem 112 (live seed 111200666): a burning elite's combat-start
        // roll saw the max HP from before the Emerald Key buff (+round 25%).
        for(const std::string id:{"SlaverBlue","Darkling"}) {
            auto obs=boundDome(id);auto &c=obs["silverRoot"]["combat"];auto &row=c["runicDomeKnowledge"]["monsters"][0];
            if(id=="SlaverBlue") {
                row["historySchemaVersion"]=1;
                for(const char *key:{"totalRolls","knownTransitions","knownNextMove","knownRollPredecessor"})row.erase(key);
            }
            const auto base=one_combat::advisor::importSilverRoot(obs);
            if(!base.ok)throw std::runtime_error("burning elite Dome base "+id+": "+base.reason);
            obs["silverRoot"]["burningElite"]=true;
            c["monsters"][0]["maxHp"]=50;c["monsters"][0]["hp"]=38; // 40 + round(10.0)
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok)throw std::runtime_error("burning elite Dome initial roll "+id+": "+imported.reason);
            const auto &m=imported.wire.monsters[0];
            if(m.maxHp!=50 || m.pendingRollInputs.maxHp!=40 || m.pendingRollInputs.curHp!=30)
                throw std::runtime_error("burning elite Dome roll inputs lost the pre-buff max HP "+id);
            auto notBurning=obs;notBurning["silverRoot"]["burningElite"]=false;
            if(one_combat::advisor::importSilverRoot(notBurning).ok)throw std::runtime_error("buffed max HP without a burning elite accepted");
            auto wrongBuff=obs;wrongBuff["silverRoot"]["combat"]["monsters"][0]["maxHp"]=51;
            if(one_combat::advisor::importSilverRoot(wrongBuff).ok)throw std::runtime_error("burning elite max HP off the 25% buff accepted");
            setenv("STS_IMPORTER_RUNIC_DOME_BURNING_ELITE_HP","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(obs);
            unsetenv("STS_IMPORTER_RUNIC_DOME_BURNING_ELITE_HP");
            if(legacy.ok || legacy.reason!="silver_runic_dome_history_gap")
                throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_BURNING_ELITE_HP=0 did not restore the refusal: "+legacy.reason);
            // Java MathUtils.round and native std::round agree at .5: 58 -> 58+15.
            auto half=obs;half["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["rollMaxHp"]=58;
            half["silverRoot"]["combat"]["monsters"][0]["maxHp"]=73;
            const auto halfImported=one_combat::advisor::importSilverRoot(half);
            if(!halfImported.ok || halfImported.wire.monsters[0].pendingRollInputs.maxHp!=58)
                throw std::runtime_error("burning elite Dome .5 rounding "+id+": "+halfImported.reason);
        }
        {
            // Only the combat-start roll predates the buff: a roll after the
            // first turn with the pre-buff max HP stays a history gap.
            auto later=groupDome({"SlaverBlue"},{{1}});auto &c=later["silverRoot"]["combat"];auto &row=c["runicDomeKnowledge"]["monsters"][0];
            c["runicDomeKnowledge"]["schemaVersion"]=3;
            row.update({{"schemaVersion",4},{"historySchemaVersion",1},{"occupantGeneration",1},{"birthGlobalTurn",0},
                {"birthKind","initial"},{"birthParentSlot",-1},{"birthParentGeneration",0},
                {"lastExecutionGlobalTurn",1},{"rollGlobalTurn",1}});
            const auto base=one_combat::advisor::importSilverRoot(later);
            if(!base.ok)throw std::runtime_error("burning elite Dome later-roll base: "+base.reason);
            later["silverRoot"]["burningElite"]=true;c["monsters"][0]["maxHp"]=50;
            if(one_combat::advisor::importSilverRoot(later).ok)
                throw std::runtime_error("burning elite pre-buff max HP accepted for a roll after the first turn");
        }
        for(int level:{0,9,19}) {
            auto state=battleContextFromWire(one_combat::advisor::importSilverRoot(boundDome("TorchHead")).wire);
            auto actual=state.monsterHpRng,expected=actual;
            expected.random(38,40);const int hp=expected.random(level>=9?40:38,level>=9?45:40);
            Monster torch;torch.id=MonsterId::TORCH_HEAD;torch.initHp(actual,level);
            if(actual!=expected || torch.curHp!=hp || torch.maxHp!=hp)throw std::runtime_error("Torch fixed first HP draw/final ascension range parity");
        }
        for(int level:{0,19})for(int completed=1;completed<=20;++completed) {
            auto obs=boundDome("BronzeAutomaton");auto &c=obs["silverRoot"]["combat"];auto &row=c["runicDomeKnowledge"]["monsters"][0];
            obs["silverRoot"]["ascension"]=level;obs["silverRoot"]["playerTurn"]=completed+1;c["turn"]=completed+1;
            const auto move=[&](int i){const int cycle[]={1,5,1,5,2,level>=19?5:3};return i==0?4:cycle[(i-1)%6];};
            json history=json::array();for(int i=std::max(0,completed-2);i<completed;++i)history.push_back(move(i));
            row.update({{"completedTurns",completed},{"executedMoves",history},{"generation",2*completed+1},
                {"totalRolls",completed+1},{"lastExecutionGlobalTurn",completed},{"rollGlobalTurn",completed},
                {"publicMisc",(completed-1)%6==5?0:(completed-1)%6}});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok)throw std::runtime_error("Automaton bound cycle: "+imported.reason);
            auto state=battleContextFromWire(imported.wire);auto before=state.aiRng;state.monsters.arr[0].materializePendingMove(state);
            if(state.monsters.arr[0].moveHistory[0]!=*one_combat::advisor::live_silver::monsterMove("BronzeAutomaton",move(completed)) || state.aiRng==before)
                throw std::runtime_error("Automaton A0/A19 deferred cycle parity");
        }
        {
            auto obs=groupDome({"Darkling","Darkling","Darkling"},{{3},{1},{2}});auto &c=obs["silverRoot"]["combat"];auto &knowledge=c["runicDomeKnowledge"];
            knowledge["schemaVersion"]=3;
            for(int slot=0;slot<3;++slot)knowledge["monsters"][slot].update({{"schemaVersion",4},{"historySchemaVersion",3},
                {"occupantGeneration",1},{"birthGlobalTurn",0},{"birthKind","initial"},{"birthParentSlot",-1},{"birthParentGeneration",0},
                {"lastExecutionGlobalTurn",1},{"rollGlobalTurn",1},{"totalRolls",2},{"knownTransitions",0},
                {"knownNextMove",nullptr},{"knownRollPredecessor",nullptr},{"latentDamageMask",Monster::latentDamagePrior(MonsterId::DARKLING,0)},
                {"latentDamageExecutions",0},{"latentDamageObservations",json::array()}});
            auto &row=knowledge["monsters"][0];c["monsters"][0]["hp"]=0;c["monsters"][0]["halfDead"]=true;
            row.update({{"generation",5},{"knownTransitions",2},{"pendingMoveRolls",0},
                {"knownNextMove",{{"kind","darkling_public_regrow"},{"move",4}}},
                {"knownRollPredecessor","darkling_reincarnate_before_regrow"},{"latentDamageExecutions",1}});
            row["latentDamageObservations"]=json::array({{{"beforeHp",80},{"afterHp",80},{"beforeBlock",100},{"afterBlock",99},
                {"beforeBuffer",0},{"afterBuffer",0},{"maxHp",80},{"strength",0},{"reviveHp",0},
                {"weak",false},{"vulnerable",false},{"intangible",true},{"oddMushroom",false},{"paperKrane",false},
                {"torii",false},{"tungstenRod",false},{"wrath",false}}});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok)throw std::runtime_error("Darkling interleaved bridge: "+imported.reason);
            auto state=battleContextFromWire(imported.wire);
            if(state.monsters.arr[0].moveHistory[0]!=MonsterMoveId::DARKLING_REGROW || state.monsters.arr[0].moveHistory[1]!=MonsterMoveId::DARKLING_REINCARNATE)
                throw std::runtime_error("Darkling public overwritten roll predecessor lost");
            row["latentDamageObservations"]=json::array();
            if(one_combat::advisor::importSilverRoot(obs).ok)throw std::runtime_error("missing public Bite/Nip observation accepted");
        }
        {
            auto obs=boundDome("WrithingMass");auto &row=obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            row.erase("knownNextMove");row.erase("knownRollPredecessor");row.erase("knownTransitions");
            row.update({{"historySchemaVersion",2},{"generation",2},{"totalRolls",2},{"pendingMoveRolls",2},{"rollGlobalTurn",1}});
            json inputs={{"rollHp",30},{"rollMaxHp",40},{"firstHp",35},{"firstMaxHp",40},{"firstAlive",true},
                {"aliveCount",1},{"playerConstricted",false},{"rollGlobalTurn",0}};
            row["pendingRollInputs"]=json::array({inputs,inputs});row["pendingRollInputs"][1]["rollGlobalTurn"]=1;
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].pendingRollInputHistory.size()!=2)throw std::runtime_error("bound reactive current-player roll: "+imported.reason);
            row["pendingRollInputs"][1]["rollGlobalTurn"]=2;
            if(one_combat::advisor::importSilverRoot(obs).ok)throw std::runtime_error("future reactive roll accepted");
        }
        {
            auto obs=boundDome("FuzzyLouseNormal");auto &row=obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            row["latentDamageMask"]=1<<5;
            if(one_combat::advisor::importSilverRoot(obs).ok)throw std::runtime_error("unobserved latent collapse accepted");
        }
        {
            auto obs=boundDome("Dagger");auto &c=obs["silverRoot"]["combat"];auto &row=c["runicDomeKnowledge"]["monsters"][0];
            obs["silverRoot"]["playerTurn"]=8;c["turn"]=8;
            row.update({{"occupantGeneration",3},{"birthGlobalTurn",7},{"birthKind","summon"},{"birthParentSlot",2},
                {"birthParentGeneration",1},{"rollGlobalTurn",7}});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].pendingRollInputs.monsterTurnNumber!=7)
                throw std::runtime_error("newborn global clock: "+imported.reason);
            row["birthGlobalTurn"]=8;
            if(one_combat::advisor::importSilverRoot(obs).ok)throw std::runtime_error("future birth accepted");
        }
        {
            // Live seed 111200458 s546 (problem 63): a split child rolls in init() before it joins the group,
            // so the first Slime Boss child's birth roll sees only the dead boss (aliveCount 0).
            auto obs=boundDome("SpikeSlime_L");auto &c=obs["silverRoot"]["combat"];auto &row=c["runicDomeKnowledge"]["monsters"][0];
            obs["silverRoot"]["playerTurn"]=4;c["turn"]=4;c["monsters"][0]["maxHp"]=75;c["monsters"][0]["hp"]=75;
            row.update({{"occupantGeneration",2},{"birthGlobalTurn",3},{"birthKind","split"},{"birthParentSlot",0},
                {"birthParentGeneration",1},{"rollGlobalTurn",3},{"rollHp",75},{"rollMaxHp",75},
                {"aliveCount",0},{"firstAlive",false},{"firstHp",0},{"firstMaxHp",150}});
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].pendingRollInputs.aliveCount!=0
                    || imported.wire.monsters[0].pendingRollInputs.knightAlive)
                throw std::runtime_error("split child birth roll with aliveCount 0: "+imported.reason);
            setenv("STS_IMPORTER_RUNIC_DOME_NEWBORN_ALIVE_FIX","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(obs);
            unsetenv("STS_IMPORTER_RUNIC_DOME_NEWBORN_ALIVE_FIX");
            if(legacy.ok || legacy.reason!="silver_runic_dome_history_schema")
                throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_NEWBORN_ALIVE_FIX=0 must restore the legacy rejection");
            // A later roll of the same child counts the child itself, and an initial occupant always counts itself.
            auto later=obs;later["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["rollGlobalTurn"]=4;
            if(one_combat::advisor::importSilverRoot(later).ok)throw std::runtime_error("later roll with aliveCount 0 accepted");
            auto initial=boundDome("SpikeSlime_L");initial["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["aliveCount"]=0;
            if(one_combat::advisor::importSilverRoot(initial).ok)throw std::runtime_error("initial occupant with aliveCount 0 accepted");
        }
        {
            // Live seed 111194466 (A20 TWO_THIEVES, player turn 1): the mod stamps the combat-start roll with
            // the game's turn counter (1), not the native combat-start turn 0.
            auto obs=groupDome({"Looter","Mugger"},{{},{}});auto &c=obs["silverRoot"]["combat"];
            obs["silverRoot"]["act"]=2;obs["silverRoot"]["encounter"]="TWO_THIEVES";obs["silverRoot"]["ascension"]=20;
            auto &knowledge=c["runicDomeKnowledge"];knowledge["schemaVersion"]=3;
            for(int slot=0;slot<2;++slot) {
                knowledge["monsters"][slot].update({{"schemaVersion",4},{"historySchemaVersion",3},{"occupantGeneration",1},
                    {"birthGlobalTurn",0},{"birthKind","initial"},{"birthParentSlot",-1},{"birthParentGeneration",0},
                    {"lastExecutionGlobalTurn",-1},{"rollGlobalTurn",1},{"totalRolls",1},{"knownTransitions",0},
                    {"pendingDirectMoveChoice",0},{"directChoices",0},{"knownNextMove",nullptr},{"knownRollPredecessor",nullptr},
                    {"firstHp",48},{"firstMaxHp",48},{"aliveCount",2},{"rollHp",slot?53:48},{"rollMaxHp",slot?53:48}});
                c["monsters"][slot]["hp"]=slot?53:48;c["monsters"][slot]["maxHp"]=slot?53:48;
                c["monsters"][slot]["powers"]=json::array({{{"id","Thievery"},{"amount",20}},{{"id","Strength"},{"amount",1}}});
            }
            const auto stale=one_combat::advisor::importSilverRoot(obs);
            if(!stale.ok)throw std::runtime_error("Dome combat-start roll with stale game turn: "+stale.reason);
            for(int slot=0;slot<2;++slot)if(stale.wire.monsters[slot].pendingRollInputs.monsterTurnNumber!=1
                    || stale.wire.monsters[slot].occupantGeneration!=1 || stale.wire.monsters[slot].pendingMoveRolls!=1)
                throw std::runtime_error("Dome combat-start roll must import as the native first-turn roll");
            auto fresh=obs;for(auto &row:fresh["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"])row["rollGlobalTurn"]=0;
            const auto exact=one_combat::advisor::importSilverRoot(fresh);
            if(!exact.ok || !(battleContextFromWire(exact.wire)==battleContextFromWire(stale.wire)))
                throw std::runtime_error("combat-start turn 1 must import exactly like turn 0");
            auto later9=obs;for(auto &row:later9["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"])row["rollGlobalTurn"]=9;
            const auto stale9=one_combat::advisor::importSilverRoot(later9);
            if(!stale9.ok || !(battleContextFromWire(stale9.wire)==battleContextFromWire(stale.wire)))
                throw std::runtime_error("any combat-start game turn must import exactly like turn 0");
            setenv("STS_IMPORTER_RUNIC_DOME_WIRE_FIX","0",1);
            const auto legacy=one_combat::advisor::importSilverRoot(obs);
            const auto legacyFresh=one_combat::advisor::importSilverRoot(fresh);
            unsetenv("STS_IMPORTER_RUNIC_DOME_WIRE_FIX");
            if(legacy.ok || legacy.reason!="silver_runic_dome_occupant_schema" || !legacyFresh.ok)
                throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_WIRE_FIX=0 must restore the legacy rejection");
            // A roll after the first execution keeps the strict global clock.
            auto later=boundDome("Dagger");auto &laterRow=later["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            later["silverRoot"]["playerTurn"]=2;later["silverRoot"]["combat"]["turn"]=2;
            laterRow.update({{"completedTurns",1},{"executedMoves",json::array({1})},{"generation",3},{"totalRolls",2},
                {"lastExecutionGlobalTurn",1},{"rollGlobalTurn",1}});
            const auto laterOk=one_combat::advisor::importSilverRoot(later);
            if(!laterOk.ok)throw std::runtime_error("bound Dagger second turn: "+laterOk.reason);
            laterRow["rollGlobalTurn"]=9;
            if(one_combat::advisor::importSilverRoot(later).ok)throw std::runtime_error("future post-execution roll accepted");
            // Reactive: only the front pending row of an unexecuted initial occupant is the combat-start roll.
            auto mass=boundDome("WrithingMass");auto &massRow=mass["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            massRow.erase("knownNextMove");massRow.erase("knownRollPredecessor");massRow.erase("knownTransitions");
            massRow.update({{"historySchemaVersion",2},{"generation",2},{"totalRolls",2},{"pendingMoveRolls",2},{"rollGlobalTurn",1}});
            json inputs={{"rollHp",30},{"rollMaxHp",40},{"firstHp",35},{"firstMaxHp",40},{"firstAlive",true},
                {"aliveCount",1},{"playerConstricted",false},{"rollGlobalTurn",1}};
            massRow["pendingRollInputs"]=json::array({inputs,inputs});
            const auto massImported=one_combat::advisor::importSilverRoot(mass);
            if(!massImported.ok || massImported.wire.monsters[0].pendingRollInputHistory.size()!=2
                    || massImported.wire.monsters[0].pendingRollInputHistory[0].monsterTurnNumber!=1)
                throw std::runtime_error("reactive combat-start roll at game turn 1: "+massImported.reason);
            massRow["pendingRollInputs"][1]["rollGlobalTurn"]=2;
            if(one_combat::advisor::importSilverRoot(mass).ok)throw std::runtime_error("future reactive reroll accepted");
        }
        for(const auto &ids:std::vector<std::vector<std::string>>{{"FungiBeast","FungiBeast"},
                {"SlaverRed","SlaverBlue"},{"AcidSlime_M","SpikeSlime_M"}}) {
            auto obs=groupDome(ids,{{1},{1}});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome group producer: "+imported.reason);
            auto root=battleContextFromWire(imported.wire),reference=root;
            for(int slot=0;slot<2;++slot) {
                auto &m=root.monsters.arr[slot];auto &r=reference.monsters.arr[slot];
                if(m.pendingRollInputs.knightCurHp!=35 || m.pendingRollInputs.aliveCount!=2)
                    throw std::runtime_error("Dome group lost public roll inputs");
                r.pendingMoveRolls=0;r.rollMoveFromInputs(reference,m.pendingRollInputs);m.materializePendingMove(root);
                if(!std::equal(std::begin(m.moveHistory),std::end(m.moveHistory),std::begin(r.moveHistory)) || root.aiRng!=reference.aiRng)
                    throw std::runtime_error("Dome group public-input parity");
            }
            obs["silverRoot"]["combat"]["monsters"][0]["hp"]=0;
            obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["pendingMoveRolls"]=0;
            imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].pendingMoveRolls || imported.wire.monstersAlive!=1)
                throw std::runtime_error("Dome original dead slot: "+imported.reason);
        }
        {
            auto obs=groupDome({"SlaverRed"},{{1,2}});
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].miscInfo!=1 || imported.wire.monsters[0].pendingRollInputs.miscInfo!=1)
                throw std::runtime_error("Dome public Entangle history: "+imported.reason);
        }
        {
            auto obs=groupDome({"GremlinNob"},{{3}});obs["silverRoot"]["encounter"]="GREMLIN_NOB";
            obs["silverRoot"]["roomClass"]="ELITE";
            obs["silverRoot"]["combat"]["monsters"][0]["powers"].push_back({{"id","Anger"},{"amount",2}});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].uniquePower0!=2) throw std::runtime_error("Dome ordinary Nob: "+imported.reason);
            obs["silverRoot"]["encounter"]="COLOSSEUM_EVENT_NOBS";
            if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("unaudited Nob constructor variant accepted");
            obs=groupDome({"FungiBeast","FungiBeast"},{{1},{2}});
            obs["silverRoot"]["encounter"]="TWO_FUNGI_BEASTS";
            for(auto &m:obs["silverRoot"]["combat"]["monsters"]) m["powers"].push_back({{"id","Spore Cloud"},{"amount",2}});
            obs["silverRoot"]["combat"]["playerPowers"].push_back({{"id","Vulnerable"},{"amount",2},{"justApplied",false}});
            imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[1].uniquePower0!=2) throw std::runtime_error("Dome public Fungi powers: "+imported.reason);
        }
        for(int completed=0;completed<3;++completed) {
            std::vector<std::vector<int>> history(3);
            for(int slot=0;slot<3;++slot) for(int turn=0;turn<completed;++turn) history[slot].push_back((slot+turn)%2==0?3:4);
            auto obs=groupDome({"Sentry","Sentry","Sentry"},history);obs["silverRoot"]["encounter"]="THREE_SENTRIES";
            for(auto &m:obs["silverRoot"]["combat"]["monsters"]) m["powers"].push_back({{"id","Artifact"},{"amount",1}});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome Sentry public phase: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);
            for(int slot=0;slot<3;++slot) {
                bc.monsters.arr[slot].materializePendingMove(bc);
                const auto expected=(slot+completed)%2==0?MMID::SENTRY_BOLT:MMID::SENTRY_BEAM;
                if(bc.monsters.arr[slot].moveHistory[0]!=expected) throw std::runtime_error("Sentry public alternation parity");
            }
            if(completed==1) {
                obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][1]["executedMoves"]=json::array({3});
                if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("wrong Sentry physical phase accepted");
            }
        }
        {
            auto obs=groupDome({"SpikeSlime_S","AcidSlime_M"},{{1},{1}});obs["silverRoot"]["encounter"]="SMALL_SLIMES";
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome small Spike slime: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);bc.monsters.arr[0].materializePendingMove(bc);
            if(bc.monsters.arr[0].moveHistory[0]!=MMID::SPIKE_SLIME_S_TACKLE) throw std::runtime_error("small Spike deferred rule");
            bc.monsters.arr[0].moveHistory[1]=MMID::INVALID;
            bc.monsters.arr[0].takeTurn(bc);
            if(bc.monsters.arr[0].moveHistory[1]!=MMID::SPIKE_SLIME_S_TACKLE) throw std::runtime_error("small Spike repeated public history");
            obs=groupDome({"SlaverRed"},{{1}});
            auto old=obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];old.erase("pendingAttackPredicates");
            old["completedTurns"]=3;old["generation"]=7;old["executedMoves"]=json::array({3,1});
            obs["silverRoot"]["combat"]["runicDomeKnowledge"]=old;obs["silverRoot"]["playerTurn"]=4;obs["silverRoot"]["combat"]["turn"]=4;
            if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("legacy Red lost public Entangle accepted");
        }
        // Small Acid Slime: initial hidden roll, then the public direct
        // alternating override (no later RNG draw or queued-intent read).
        for(int asc:{0,17}) for(int opening:{1,2}) {
            if(asc>=17 && opening!=2) continue;
            for(int completed=0;completed<=4;++completed) {
                std::vector<int> history;
                for(int t=std::max(0,completed-2);t<completed;++t) history.push_back(t%2==0?opening:3-opening);
                auto obs=groupDome({"AcidSlime_S"},{history});
                obs["silverRoot"]["encounter"]="SMALL_SLIMES";
                obs["silverRoot"]["ascension"]=asc;
                obs["silverRoot"]["playerTurn"]=completed+1;
                auto &c=obs["silverRoot"]["combat"];c["turn"]=completed+1;
                auto &k=c["runicDomeKnowledge"]["monsters"][0];
                k["completedTurns"]=completed;k["generation"]=2*completed+1;
                k["pendingMoveRolls"]=completed?0:1;
                k["knownNextMove"]=completed?json{{"kind","acid_slime_s_alternation"},{"move",completed%2==0?opening:3-opening}}:json(nullptr);
                const auto imported=one_combat::advisor::importSilverRoot(obs);
                if(!imported.ok) throw std::runtime_error("Dome small Acid phase: "+imported.reason);
                auto bc=battleContextFromWire(imported.wire);auto before=bc;
                auto &m=bc.monsters.arr[0];
                m.materializePendingMove(bc);
                if(completed==0) {
                    auto &r=before.monsters.arr[0];auto inputs=r.pendingRollInputs;
                    r.cancelPendingMove();r.rollMoveFromInputs(before,inputs);
                    if(m.moveHistory[0]!=r.moveHistory[0] || bc.aiRng!=before.aiRng)
                        throw std::runtime_error("small Acid initial secondary RNG parity");
                } else {
                    const auto expected=(completed%2==0?opening:3-opening)==1?MMID::ACID_SLIME_S_TACKLE:MMID::ACID_SLIME_S_LICK;
                    const auto previous=history.back()==1?MMID::ACID_SLIME_S_TACKLE:MMID::ACID_SLIME_S_LICK;
                    if(m.pendingMoveRolls || m.moveHistory[0]!=expected || m.moveHistory[1]!=previous || bc.aiRng!=before.aiRng)
                        throw std::runtime_error("small Acid known move/history RNG parity");
                    m.takeTurn(bc);
                    if(m.moveHistory[0]!=previous || m.moveHistory[1]!=expected || bc.aiRng!=before.aiRng)
                        throw std::runtime_error("small Acid direct alternating turn parity");
                }
                const auto rejectAcid=[&](json bad) {
                    if(one_combat::advisor::importSilverRoot(bad).ok) throw std::runtime_error("unproven Acid known intent accepted");
                };
                auto bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0].erase("knownNextMove");
                if(completed) rejectAcid(bad);
                else {
                    // Gson omits a null knownNextMove: absent reads as null, except under the legacy reading.
                    if(!one_combat::advisor::importSilverRoot(bad).ok) throw std::runtime_error("omitted null Acid proof refused");
                    setenv("STS_IMPORTER_RUNIC_DOME_WIRE_FIX","0",1);
                    const bool legacyOk=one_combat::advisor::importSilverRoot(bad).ok;
                    unsetenv("STS_IMPORTER_RUNIC_DOME_WIRE_FIX");
                    if(legacyOk) throw std::runtime_error("legacy reading accepted an omitted Acid proof");
                }
                if(completed) {
                    bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["knownNextMove"]["move"]=history.back();rejectAcid(bad);
                    bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["pendingMoveRolls"]=1;rejectAcid(bad);
                    bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["pendingAttackPredicates"]=json::array({json::array({1,true})});rejectAcid(bad);
                    bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["knownNextMove"]["kind"]="inferred_private_move";rejectAcid(bad);
                    if(history.size()==2) {
                        bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["executedMoves"][0]=history.back();rejectAcid(bad);
                    }
                }
                // Dead slots carry neither a latent nor a known future move.
                c["monsters"][0]["hp"]=0;k["pendingMoveRolls"]=0;k["knownNextMove"]=nullptr;
                const auto dead=one_combat::advisor::importSilverRoot(obs);
                if(!dead.ok || dead.wire.monsters[0].pendingMoveRolls) throw std::runtime_error("small Acid dead slot: "+dead.reason);
            }
        }
        // Public stun overrides cancel the former hidden roll. Byrd's
        // headbutt directly selects Fly; Shelled's stun instead inserts
        // Fell into history BEFORE another hidden roll.
        for(const std::string id:{"Byrd","Shelled Parasite"}) for(int phase=0;phase<3;++phase) {
            if(id=="Shelled Parasite" && phase==2) continue;
            std::vector<int> history=phase==0?std::vector<int>{}:phase==1?std::vector<int>{4}:std::vector<int>{4,5};
            auto obs=groupDome({id},{history});obs["silverRoot"]["act"]=2;
            auto &k=obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            k["schemaVersion"]=3;k["totalRolls"]=phase?2:1;
            k["knownTransitions"]=(phase==2 || (id=="Shelled Parasite" && phase==1))?2:1;
            k["generation"]=phase+k["totalRolls"].get<int>()+k["knownTransitions"].get<int>();
            k["pendingMoveRolls"]=phase==1?1:0;
            k["knownNextMove"]=phase==1?json(nullptr):json{{"kind",phase==0?"public_stun_override":"byrd_headbutt_fly"},{"move",phase==0?4:2}};
            k["knownRollPredecessor"]=id=="Shelled Parasite" && phase==1?json("shelled_stun_fell"):json(nullptr);
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome public stun lifecycle "+id+": "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);const auto rng=bc.aiRng;
            auto &m=bc.monsters.arr[0];m.materializePendingMove(bc);
            if(phase!=1 && (bc.aiRng!=rng || m.moveHistory[0]!=(phase==0?(id=="Byrd"?MMID::BYRD_STUNNED:MMID::SHELLED_PARASITE_STUNNED):MMID::BYRD_FLY)))
                throw std::runtime_error("Dome public override consumed RNG or lost move");
            if(phase==1 && id=="Byrd" && m.moveHistory[0]!=MMID::BYRD_HEADBUTT)
                throw std::runtime_error("Byrd post-stun must roll Headbutt");
            if(phase==1 && id=="Shelled Parasite" && m.moveHistory[1]!=MMID::SHELLED_PARASITE_FELL)
                throw std::runtime_error("Shelled post-stun predecessor lost");
            auto bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0].erase("knownRollPredecessor");
            // Gson omits a null predecessor: only a required non-null proof may be missing-rejected.
            if(one_combat::advisor::importSilverRoot(bad).ok!=k["knownRollPredecessor"].is_null()) throw std::runtime_error("public predecessor proof presence");
        }
        {
            auto obs=groupDome({"Exploder","Repulsor"},{{1,2},{1,1}});
            obs["silverRoot"]["act"]=3;obs["silverRoot"]["playerTurn"]=4;obs["silverRoot"]["combat"]["turn"]=4;
            auto &c=obs["silverRoot"]["combat"];
            for(auto &k:c["runicDomeKnowledge"]["monsters"]) {k["completedTurns"]=3;k["generation"]=7;}
            c["monsters"][0]["hp"]=0;c["monsters"][0]["powers"].push_back({{"id","Explosive"},{"amount",1}});
            c["runicDomeKnowledge"]["monsters"][0]["pendingMoveRolls"]=0;
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].pendingMoveRolls) throw std::runtime_error("dead Exploder retained public countdown: "+imported.reason);
        }
        for(int phase=0;phase<9;++phase) {
            const int publicMoves[]={6,2,7,5,1,3,4,5};
            std::vector<int> history;for(int i=std::max(0,phase-2);i<phase;++i) history.push_back(publicMoves[i]);
            auto obs=groupDome({"TheGuardian"},{history});obs["silverRoot"]["encounter"]="THE_GUARDIAN";
            auto &c=obs["silverRoot"]["combat"];c["turn"]=phase+1;obs["silverRoot"]["playerTurn"]=phase+1;
            auto &k=c["runicDomeKnowledge"]["monsters"][0];k["schemaVersion"]=3;k["completedTurns"]=phase;
            k["totalRolls"]=1;k["knownTransitions"]=phase+(phase>=4?1:0);k["generation"]=phase+1+k["knownTransitions"].get<int>();
            k["publicMisc"]=phase>=7?40:30;k["pendingMoveRolls"]=phase?0:1;k["knownRollPredecessor"]=nullptr;
            const int next[]={0,3,7,4,5,6,2,5};
            const int target=phase==4?1:phase?next[publicMoves[phase-1]]:6;
            k["knownNextMove"]=phase?json{{"kind",phase==4?"guardian_defensive_override":"guardian_public_cycle"},{"move",target}}:json(nullptr);
            if(phase<4 || phase>=7) c["monsters"][0]["powers"].push_back({{"id","Mode Shift"},{"amount",phase>=7?40:30}});
            if(phase==5 || phase==6) c["monsters"][0]["powers"].push_back({{"id","Sharp Hide"},{"amount",3}});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome Guardian public phase: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);const auto rng=bc.aiRng;
            bc.monsters.arr[0].materializePendingMove(bc);
            if(javaMoveByte("TheGuardian",bc.monsters.arr[0].moveHistory[0])!=target || (phase && bc.aiRng!=rng))
                throw std::runtime_error("Guardian phase consumed RNG or changed move");
            if(phase==0) {
                // An exhausted Mode Shift without its queued shift
                // (GUARDIAN_DEFENSIVE_SHIFT) is refused at a normal decision.
                for(const int amount:{0,-3}) {
                    auto unqueued=obs;
                    unqueued["silverRoot"]["combat"]["monsters"][0]["powers"].back()["amount"]=amount;
                    const auto refused=one_combat::advisor::importSilverRoot(unqueued);
                    if(refused.ok || refused.reason!="silver_unmapped_monster_power")
                        throw std::runtime_error("unqueued exhausted Mode Shift accepted: "+refused.reason);
                }
            }
            if(phase==4) {
                c["monsters"][0]["powers"].push_back({{"id","Mode Shift"},{"amount",1}});
                if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("Guardian contradictory forced defense accepted");
            }
        }
        for(int completed=0;completed<=17;++completed) {
            const int cycle[]={4,2,4,3,2,4,6};
            const auto executed=[&](int i){return i==0?5:i==1?1:cycle[(i-2)%7];};
            std::vector<int> history;for(int i=std::max(0,completed-2);i<completed;++i) history.push_back(executed(i));
            auto obs=groupDome({"Hexaghost"},{history});obs["silverRoot"]["encounter"]="HEXAGHOST";
            auto &c=obs["silverRoot"]["combat"];c["turn"]=completed+1;obs["silverRoot"]["playerTurn"]=completed+1;
            auto &k=c["runicDomeKnowledge"]["monsters"][0];k["schemaVersion"]=3;k["completedTurns"]=completed;
            k["totalRolls"]=std::max(1,completed);k["knownTransitions"]=completed?1+(completed-1)/7:0;
            k["generation"]=completed+k["totalRolls"].get<int>()+k["knownTransitions"].get<int>();
            k["publicMisc"]=completed?4:0;k["pendingMoveRolls"]=completed==1?0:1;
            k["knownNextMove"]=completed==1?json{{"kind","hexaghost_activate"},{"move",1}}:json(nullptr);
            const bool inferno=completed>=2 && (completed-2)%7==6;
            k["knownRollPredecessor"]=inferno?json("hexaghost_inferno_predecessor"):json(nullptr);
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome Hex public phase: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);const auto rng=bc.aiRng;
            bc.monsters.arr[0].materializePendingMove(bc);
            if(javaMoveByte("Hexaghost",bc.monsters.arr[0].moveHistory[0])!=executed(completed)
                    || (completed==1 && bc.aiRng!=rng)
                    || bc.monsters.arr[0].uniquePower0!=(completed==1?6:completed>=2?(completed-2)%7:0))
                throw std::runtime_error("Hex public cycle/RNG/orb count parity");
            if(completed==0) {
                const auto before=bc.aiRng;bc.player.curHp=47;bc.monsters.arr[0].takeTurn(bc);
                if(bc.aiRng!=before || bc.monsters.arr[0].miscInfo!=4 || bc.monsters.arr[0].uniquePower0!=6)
                    throw std::runtime_error("Hex Activate public HP or phantom RNG draw");
            }
            if(inferno) {
                auto bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["knownRollPredecessor"]=nullptr;
                if(one_combat::advisor::importSilverRoot(bad).ok) throw std::runtime_error("Hex missing extra setter accepted");
            }
            if(completed==8) {
                bc.cards.drawPile.assignConcrete({CardInstance(CardId::BURN),CardInstance(CardId::STRIKE_RED)});
                bc.cards.discardPile.clear();bc.cards.discardPile.push_back(CardInstance(CardId::BURN));
                bc.cards.exhaustPile.clear();bc.cards.exhaustPile.push_back(CardInstance(CardId::BURN));
                bc.cards.cardsInHand=1;bc.cards.hand[0]=CardInstance(CardId::BURN);
                const auto before=bc.aiRng;Actions::BurnIncreaseAction()(bc);
                if(!bc.cards.drawPile[0].isUpgraded() || bc.cards.drawPile[1].isUpgraded()
                        || bc.cards.discardPile.size()!=4 || bc.cards.hand[0].isUpgraded()
                        || bc.cards.exhaustPile[0].isUpgraded() || bc.aiRng!=before)
                    throw std::runtime_error("Hex Inferno BurnIncrease pile semantics");
                for(const auto &card:bc.cards.discardPile) if(card.getId()!=CardId::BURN || !card.isUpgraded())
                    throw std::runtime_error("Hex Inferno did not add exactly three upgraded Burns");
            }
        }
        // Lagavulin public natural wake and awake/event override.
        for(int mode=0;mode<3;++mode) for(int phase=0;phase<6;++phase) {
            const std::vector<int> sequence=mode==0?std::vector<int>{5,5,5,3,3,1}:mode==1?std::vector<int>{4,3,3,1,3,3}:std::vector<int>{1,3,3,1,3,3};
            std::vector<int> history(sequence.begin()+std::max(0,phase-2),sequence.begin()+phase);
            auto obs=groupDome({"Lagavulin"},{history});obs["silverRoot"]["encounter"]=mode==2?"LAGAVULIN_EVENT":"LAGAVULIN";
            auto &c=obs["silverRoot"]["combat"];c["turn"]=phase+1;obs["silverRoot"]["playerTurn"]=phase+1;
            auto &k=c["runicDomeKnowledge"]["monsters"][0];k["schemaVersion"]=3;k["completedTurns"]=phase;
            const bool known=mode==0?phase==3:phase==0;
            k["totalRolls"]=mode==0?phase+1-(phase>=3?1:0):phase+1;k["knownTransitions"]=mode==0?std::min(phase,3):1;
            k["generation"]=phase+k["totalRolls"].get<int>()+k["knownTransitions"].get<int>();
            k["pendingMoveRolls"]=known?0:1;k["publicAsleep"]=mode==0 && phase<3;k["publicSleepTurns"]=mode==0?std::min(phase,3):0;
            k["knownNextMove"]=known?json{{"kind",mode==0?"lagavulin_natural_wake":mode==1?"public_stun_override":"lagavulin_awake_event"},{"move",mode==0?3:mode==1?4:1}}:json(nullptr);
            k["knownRollPredecessor"]=mode==0 && phase>0 && phase<3?json("lagavulin_sleep_predecessor"):json(nullptr);
            if(mode==0 && phase<3) c["monsters"][0]["powers"].push_back({{"id","Metallicize"},{"amount",8}});
            auto imported=one_combat::advisor::importSilverRoot(obs);if(!imported.ok) throw std::runtime_error("Dome Lagavulin public phase: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);const auto rng=bc.aiRng;auto &m=bc.monsters.arr[0];m.materializePendingMove(bc);
            const auto target=sequence[phase]==1?MMID::LAGAVULIN_SIPHON_SOUL:sequence[phase]==3?MMID::LAGAVULIN_ATTACK:MMID::LAGAVULIN_SLEEP;
            if(m.moveHistory[0]!=target || (known && bc.aiRng!=rng)) throw std::runtime_error("Laga deferred phase/RNG mismatch");
            if(mode==0 && phase==2) {const auto before=bc.aiRng;m.takeTurn(bc);
                if(bc.aiRng!=before || m.hasStatus<MS::ASLEEP>() || m.hasStatus<MS::METALLICIZE>() || m.moveHistory[0]!=MMID::LAGAVULIN_ATTACK)
                    throw std::runtime_error("Laga natural third wake must not roll");}
        }
        for(const std::string id:{"Looter","Mugger"}) for(bool lunge:{false,true}) {
            const std::vector<int> sequence=lunge?std::vector<int>{1,1,4,2,3}:std::vector<int>{1,1,2,3};
            for(int completed=0;completed<=static_cast<int>(sequence.size());++completed) {
                std::vector<int> history(sequence.begin()+std::max(0,completed-2),sequence.begin()+completed);
                auto obs=groupDome({id,"JawWorm"},{history,history});obs["silverRoot"]["act"]=1;
                auto &c=obs["silverRoot"]["combat"];c["turn"]=completed+1;obs["silverRoot"]["playerTurn"]=completed+1;
                // Companion keeps the combat alive after the public escape.
                auto &companion=c["runicDomeKnowledge"]["monsters"][1];companion["completedTurns"]=completed;companion["generation"]=2*completed+1;
                companion["executedMoves"]=completed==0?json::array():completed==1?json::array({1}):json::array({1,1});
                auto &k=c["runicDomeKnowledge"]["monsters"][0];k["schemaVersion"]=3;k["completedTurns"]=completed;k["totalRolls"]=1;
                k["directChoices"]=completed>=2?1:0;k["knownTransitions"]=completed-(completed>=2?1:0);k["generation"]=2*completed+1;
                const bool escaped=completed==static_cast<int>(sequence.size()),direct=completed==2;
                k["pendingDirectMoveChoice"]=direct?1:0;k["pendingMoveRolls"]=completed?0:1;k["knownRollPredecessor"]=nullptr;
                k["knownNextMove"]=completed && !direct && !escaped?json{{"kind","thief_public_cycle"},{"move",sequence[completed]}}:json(nullptr);
                k["publicMisc"]=completed==0?0:completed==1?15:22;
                c["monsters"][0]["powers"].push_back({{"id","Thievery"},{"amount",15}});c["monsters"][0]["escaping"]=escaped;
                if(direct) k["pendingAttackPredicates"]=json::array({json::array({1,lunge})});
                auto imported=one_combat::advisor::importSilverRoot(obs);if(!imported.ok) throw std::runtime_error("Dome thief public phase: "+imported.reason);
                if(completed && !(imported.wire.miscBits & 1U)) throw std::runtime_error("thief public stolen-gold flag lost");
                auto bc=battleContextFromWire(imported.wire);auto &m=bc.monsters.arr[0];const auto rng=bc.aiRng;
                if(direct) {
                    auto policyState=bc;policyState.monsters.monsterCount=1;policyState.monsters.monstersAlive=1;
                    SilverRolloutAgent policy(false,0,1);
                    if(policy.getIncomingDamage(policyState)!=5) throw std::runtime_error("direct-only hidden intent used stale MUG damage");
                    policy.materializeHiddenIntents(policyState);
                    if(policyState.monsters.arr[0].pendingDirectMoveChoice || policyState.monsters.arr[0].isAttacking()!=lunge
                            || (!lunge && policy.getIncomingDamage(policyState)!=0)) throw std::runtime_error("rollout boundary ignored direct Spot evidence");
                }
                m.materializePendingMove(bc);
                if(!escaped && javaMoveByte(id.c_str(),m.moveHistory[0])!=sequence[completed]) throw std::runtime_error("thief isolated choice/known successor mismatch");
                if(completed && !direct && bc.aiRng!=rng) throw std::runtime_error("known thief successor consumed RNG");
                if(escaped && (bc.monsters.monstersAlive!=1 || m.pendingDirectMoveChoice || m.pendingMoveRolls)) throw std::runtime_error("escaped thief retained latent intent");
            }
        }
        for(int deathTurn:{0,2}) for(int phase=0;phase<4;++phase) {
            const int completed=deathTurn+phase;
            std::vector<int> bossHistory;for(int i=0;i<deathTurn;++i) bossHistory.push_back(i==0?1:2);
            for(int i=0;i<phase;++i) bossHistory.push_back(i==0?3:i==1?5:6);
            if(bossHistory.size()>2) bossHistory.erase(bossHistory.begin(),bossHistory.end()-2);
            std::vector<int> cultistHistory;for(int i=std::max(0,completed-2);i<completed;++i) cultistHistory.push_back(i==0?3:1);
            auto obs=groupDome({"Cultist","Cultist","AwakenedOne"},{cultistHistory,cultistHistory,bossHistory});
            obs["silverRoot"]["act"]=3;obs["silverRoot"]["encounter"]="AWAKENED_ONE";obs["silverRoot"]["playerTurn"]=completed+1;
            auto &c=obs["silverRoot"]["combat"];c["turn"]=completed+1;
            for(auto &row:c["runicDomeKnowledge"]["monsters"]) {row["completedTurns"]=completed;row["generation"]=2*completed+1;}
            auto &m=c["monsters"][2];m["hp"]=phase?300:0;m["maxHp"]=300;m["halfDead"]=phase==0;
            auto &k=c["runicDomeKnowledge"]["monsters"][2];k["schemaVersion"]=3;k["totalRolls"]=completed+1;k["knownTransitions"]=2;
            k["generation"]=2*completed+3;k["publicMisc"]=phase?1:0;k["rollHp"]=300;k["rollMaxHp"]=300;
            k["pendingMoveRolls"]=phase?1:0;k["knownRollPredecessor"]=nullptr;
            k["knownNextMove"]=phase?json(nullptr):json{{"kind","awakened_public_rebirth"},{"move",3}};
            auto imported=one_combat::advisor::importSilverRoot(obs);if(!imported.ok) throw std::runtime_error("Dome Awakened public phase: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);auto &boss=bc.monsters.arr[2];boss.materializePendingMove(bc);
            if(phase==0) {
                if(!boss.halfDead || boss.moveHistory[0]!=MMID::AWAKENED_ONE_REBIRTH || boss.moveHistory[1]!=MMID::AWAKENED_ONE_REBIRTH)
                    throw std::runtime_error("Awakened duplicate known Rebirth lost");
                auto expected=bc.aiRng;expected.random(99);boss.takeTurn(bc);
                while(!bc.actionQueue.isEmpty()) {auto action=bc.actionQueue.popFront();action(bc);}
                boss.materializePendingMove(bc);
                if(boss.halfDead || boss.curHp!=300 || boss.miscInfo!=1 || boss.moveHistory[0]!=MMID::AWAKENED_ONE_DARK_ECHO || bc.aiRng!=expected)
                    throw std::runtime_error("Awakened rebirth/Echo deferred draw parity");
                auto bad=obs;bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][2]["knownTransitions"]=1;
                bad["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][2]["generation"]=2*completed+2;
                if(one_combat::advisor::importSilverRoot(bad).ok) throw std::runtime_error("missing duplicate Rebirth proof accepted");
            } else if(!boss.hasStatus<MS::MINION_LEADER>() || (phase==1 && boss.moveHistory[0]!=MMID::AWAKENED_ONE_DARK_ECHO)
                    || (phase>1 && boss.moveHistory[0]!=MMID::AWAKENED_ONE_SLUDGE && boss.moveHistory[0]!=MMID::AWAKENED_ONE_TACKLE))
                throw std::runtime_error("Awakened public second-form semantics lost");
        }
        {   // Live problem 91 (seed 111200541): the roll right after Rebirth sees HP 0
            // (changeState queues the heal behind takeTurn's RollMoveAction).
            const int completed=3;
            auto obs=groupDome({"Cultist","Cultist","AwakenedOne"},{{1,1},{1,1},{2,3}});
            obs["silverRoot"]["act"]=3;obs["silverRoot"]["encounter"]="AWAKENED_ONE";obs["silverRoot"]["playerTurn"]=completed+1;
            auto &c=obs["silverRoot"]["combat"];c["turn"]=completed+1;
            for(auto &row:c["runicDomeKnowledge"]["monsters"]) {row["completedTurns"]=completed;row["generation"]=2*completed+1;}
            auto &m=c["monsters"][2];m["hp"]=320;m["maxHp"]=320;m["halfDead"]=false;
            auto &k=c["runicDomeKnowledge"]["monsters"][2];k["schemaVersion"]=3;k["totalRolls"]=completed+1;k["knownTransitions"]=2;
            k["generation"]=2*completed+3;k["publicMisc"]=1;k["rollHp"]=0;k["rollMaxHp"]=320;
            k["pendingMoveRolls"]=1;k["knownRollPredecessor"]=nullptr;k["knownNextMove"]=nullptr;
            unsetenv("STS_IMPORTER_RUNIC_DOME_REBIRTH_ROLL");
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome Awakened post-Rebirth roll at HP 0: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);auto &boss=bc.monsters.arr[2];boss.materializePendingMove(bc);
            if(boss.moveHistory[0]!=MMID::AWAKENED_ONE_DARK_ECHO) throw std::runtime_error("post-Rebirth roll must be Dark Echo");
            auto earlier=obs;earlier["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][2]["executedMoves"]=json::array({3,5});
            if(one_combat::advisor::importSilverRoot(earlier).ok) throw std::runtime_error("HP-0 roll accepted after a later move");
            setenv("STS_IMPORTER_RUNIC_DOME_REBIRTH_ROLL","0",1);
            if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("=0 must refuse the HP-0 rebirth roll");
            unsetenv("STS_IMPORTER_RUNIC_DOME_REBIRTH_ROLL");
        }
        // Ordinary Act 2/3 lifecycles: no queued byte is supplied. Import
        // exactly public execution history, then compare deferred sampling
        // to the native transition from those same public roll-time inputs.
        for(const auto &[name,history]:std::vector<std::pair<std::string,std::vector<int>>>{
                {"Chosen",{5,4}},{"SnakePlant",{1,2}},{"Snecko",{1,2}},
                {"SphericGuardian",{2,4}},{"Exploder",{1,1}},{"Repulsor",{2,1}},
                {"Maw",{2,5}},{"Nemesis",{2,4}},{"Orb Walker",{1,2}},
                {"GiantHead",{1,3}},{"Spiker",{2,1}},{"Serpent",{2,1}},
                {"SlaverBoss",{2,2}},{"GremlinFat",{2,2}},{"BookOfStabbing",{1,2}},{"TimeEater",{2,3}}}) {
            for(int completed=0;completed<=2;++completed) {
                std::vector<int> executed(history.begin(),history.begin()+completed);
                auto obs=groupDome({name},{executed});obs["silverRoot"]["act"]=3;
                auto &k=obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
                k["playerConstricted"]=true;
                k["publicMisc"]=name=="Spiker"?std::count(executed.begin(),executed.end(),2)
                    :name=="BookOfStabbing"?1+std::count(executed.begin(),executed.end(),1):0;
                if(name=="Exploder") obs["silverRoot"]["combat"]["monsters"][0]["powers"].push_back({{"id","Explosive"},{"amount",3-completed}});
                const auto imported=one_combat::advisor::importSilverRoot(obs);
                if(!imported.ok) throw std::runtime_error("expanded Dome import "+name+": "+imported.reason);
                auto actual=battleContextFromWire(imported.wire), reference=actual;
                auto &m=actual.monsters.arr[0];auto &r=reference.monsters.arr[0];
                r.pendingMoveRolls=0;r.rollMoveFromInputs(reference,m.pendingRollInputs);m.materializePendingMove(actual);
                if(!std::equal(std::begin(m.moveHistory),std::end(m.moveHistory),std::begin(r.moveHistory))
                        || m.miscInfo!=r.miscInfo || actual.aiRng!=reference.aiRng)
                    throw std::runtime_error("expanded Dome future transition "+name);
            }
        }
        for(const auto &ids:std::vector<std::vector<std::string>>{{"Centurion","Healer"},{"Deca","Donu"}}) {
            const bool bosses=ids[0]=="Deca";
            auto obs=groupDome(ids,bosses?std::vector<std::vector<int>>{{0},{2}}:std::vector<std::vector<int>>{{1},{3}});
            obs["silverRoot"]["act"]=bosses?3:2;
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("expanded Dome pair "+ids[0]+": "+imported.reason);
            auto actual=battleContextFromWire(imported.wire);
            for(int slot=0;slot<2;++slot) actual.monsters.arr[slot].materializePendingMove(actual);
            if(bosses && (actual.monsters.arr[0].moveHistory[0]!=MMID::DECA_SQUARE_OF_PROTECTION
                    || actual.monsters.arr[1].moveHistory[0]!=MMID::DONU_BEAM))
                throw std::runtime_error("Donu/Deca deferred alternation");
        }
        for(const auto &[name,history,next,misc]:std::vector<std::tuple<std::string,std::vector<int>,int,int>>{
                {"GremlinThief",{1,1},1,0},{"GremlinWarrior",{1,1},1,0},{"GremlinWizard",{2,2},2,2},
                {"GremlinTsundere",{1,1},2,0},{"BanditBear",{2,3},1,0},{"BanditLeader",{2,3},1,0},
                {"BanditChild",{1,1},1,0},{"Transient",{1,1},1,0}}) {
            auto obs=groupDome({name},{history});obs["silverRoot"]["act"]=2;
            auto &k=obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            k["publicMisc"]=misc;k["pendingMoveRolls"]=0;
            k["knownNextMove"]={{"kind","public_deterministic_transition_v1"},{"move",next}};
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("Dome known public transition "+name+": "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);const auto rng=bc.aiRng;
            bc.monsters.arr[0].materializePendingMove(bc);
            if(bc.aiRng!=rng || bc.monsters.arr[0].moveHistory[0]!=*one_combat::advisor::live_silver::monsterMove(name,next))
                throw std::runtime_error("known deterministic move sampled hidden RNG "+name);
            k["knownNextMove"]["move"]=next==1?2:1;
            if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("false deterministic proof accepted "+name);
        }
        {
            auto obs=groupDome({"WrithingMass"},{{1}});
            auto &k=obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0];
            k["schemaVersion"]=2;k["totalRolls"]=4;k["generation"]=5;k["pendingMoveRolls"]=3;
            k["pendingRollInputs"]=json::array();
            for(int hp:{35,32,30}) k["pendingRollInputs"].push_back({{"rollHp",hp},{"rollMaxHp",40},
                {"firstHp",hp},{"firstMaxHp",40},{"firstAlive",true},{"aliveCount",1},{"playerConstricted",false}});
            k["pendingAttackPredicates"]=json::array({json::array({1,true}),json::array({2,false}),json::array({3,true})});
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].pendingRollInputHistory.size()!=3)
                throw std::runtime_error("reactive Dome chain import: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);bc.monsters.arr[0].materializePendingMove(bc);
            if(!bc.monsters.arr[0].isAttacking() || bc.monsters.arr[0].pendingMoveRolls)
                throw std::runtime_error("reactive Dome public predicates not conditioned");
            k["pendingRollInputs"].erase(k["pendingRollInputs"].begin());
            if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("compressed reactive roll history accepted");
        }
        {
            auto obs=groupDome({"Champ"},{{2,7}});obs["silverRoot"]["act"]=2;
            obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["publicMisc"]=5;
            auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].miscInfo!=5) throw std::runtime_error("Champ public phase: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);bc.monsters.arr[0].materializePendingMove(bc);
            if(bc.monsters.arr[0].moveHistory[0]!=MMID::THE_CHAMP_EXECUTE) throw std::runtime_error("Champ executed Anger phase lost");
            obs=groupDome({"SlaverBoss","GremlinNob"},{{2},{3}});obs["silverRoot"]["act"]=2;
            obs["silverRoot"]["encounter"]="COLOSSEUM_EVENT_NOBS";
            if(!one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("source-qualified Colosseum Nob rejected");
            obs=groupDome({"JawWorm","JawWorm","JawWorm"},{{},{},{}});
            obs["silverRoot"]["act"]=3;obs["silverRoot"]["encounter"]="JAW_WORM_HORDE";
            imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok) throw std::runtime_error("public hard Jaw horde: "+imported.reason);
            bc=battleContextFromWire(imported.wire);
            for(int slot=0;slot<3;++slot) {
                auto &jaw=bc.monsters.arr[slot];int misc=0;
                if(jaw.getMoveForRoll(bc,jaw.pendingRollInputs,misc,99)!=MMID::JAW_WORM_BELLOW)
                    throw std::runtime_error("hard Jaw incorrectly forced ordinary opening");
            }
            auto mad=battleContextFromWire(fixtures[1].wire);mad.monsters.arr[0].id=MonsterId::MAD_GREMLIN;
            mad.monsters.arr[0].moveHistory[0]=MMID::MAD_GREMLIN_SCRATCH;
            const auto rng=mad.aiRng;mad.monsters.arr[0].takeTurn(mad);
            while(!mad.actionQueue.isEmpty()) {auto action=mad.actionQueue.popFront();action(mad);}
            if(mad.aiRng!=rng) throw std::runtime_error("Mad Gremlin consumed phantom roll");
        }
        // Independent vanilla-table expectations, including paths ordinary
        // native simulation previously bypassed with direct setMove.
        {
            auto bc=battleContextFromWire(fixtures[1].wire);auto &m=bc.monsters.arr[0];
            const auto expect=[&](MonsterId id,MonsterMoveId last,MonsterMoveId before,int roll,MonsterMoveId wanted,int turn=1,int asc=0) {
                m.id=id;m.moveHistory[0]=last;m.moveHistory[1]=before;bc.ascension=asc;
                auto in=m.captureRollInputs(bc);in.monsterTurnNumber=turn;in.curHp=30;in.maxHp=40;
                in.knightCurHp=30;in.knightMaxHp=40;in.knightAlive=true;int data=0;
                if(m.getMoveForRoll(bc,in,data,roll)!=wanted) throw std::runtime_error("expanded vanilla-table boundary "+std::to_string(static_cast<int>(id)));
            };
            expect(MonsterId::MYSTIC,MMID::MYSTIC_BUFF,MMID::INVALID,0,MMID::MYSTIC_HEAL);
            expect(MonsterId::MYSTIC,MMID::MYSTIC_HEAL,MMID::MYSTIC_HEAL,0,MMID::MYSTIC_BUFF);
            expect(MonsterId::SNAKE_PLANT,MMID::SNAKE_PLANT_CHOMP,MMID::SNAKE_PLANT_ENFEEBLING_SPORES,65,MMID::SNAKE_PLANT_CHOMP,1,17);
            expect(MonsterId::SPHERIC_GUARDIAN,MMID::SPHERIC_GUARDIAN_ACTIVATE,MMID::INVALID,99,MMID::SPHERIC_GUARDIAN_ATTACK_DEBUFF);
            expect(MonsterId::SPHERIC_GUARDIAN,MMID::SPHERIC_GUARDIAN_ATTACK_DEBUFF,MMID::SPHERIC_GUARDIAN_ACTIVATE,0,MMID::SPHERIC_GUARDIAN_SLAM);
            expect(MonsterId::SPHERIC_GUARDIAN,MMID::SPHERIC_GUARDIAN_SLAM,MMID::SPHERIC_GUARDIAN_ATTACK_DEBUFF,0,MMID::SPHERIC_GUARDIAN_HARDEN);
            expect(MonsterId::EXPLODER,MMID::EXPLODER_SLAM,MMID::INVALID,0,MMID::EXPLODER_SLAM);
            expect(MonsterId::EXPLODER,MMID::EXPLODER_SLAM,MMID::EXPLODER_SLAM,99,MMID::EXPLODER_EXPLODE);
            expect(MonsterId::THE_MAW,MMID::THE_MAW_NOM,MMID::THE_MAW_ROAR,0,MMID::THE_MAW_DROOL);
            expect(MonsterId::GIANT_HEAD,MMID::GIANT_HEAD_COUNT,MMID::GIANT_HEAD_GLARE,0,MMID::GIANT_HEAD_GLARE,3);
            expect(MonsterId::GIANT_HEAD,MMID::GIANT_HEAD_COUNT,MMID::GIANT_HEAD_GLARE,0,MMID::GIANT_HEAD_IT_IS_TIME,4);
            expect(MonsterId::GIANT_HEAD,MMID::GIANT_HEAD_COUNT,MMID::GIANT_HEAD_GLARE,0,MMID::GIANT_HEAD_IT_IS_TIME,3,18);
            for(auto id:{MonsterId::DONU,MonsterId::DECA}) {
                m.id=id;m.moveHistory[0]=id==MonsterId::DONU?MMID::DONU_CIRCLE_OF_POWER:MMID::DECA_SQUARE_OF_PROTECTION;
                bc.actionQueue.clear();const auto before=bc.aiRng;auto expected=before;expected.random(99);
                m.takeTurn(bc);while(!bc.actionQueue.isEmpty()) { auto action=bc.actionQueue.popFront();action(bc); }
                if(bc.aiRng!=expected) throw std::runtime_error("Donu/Deca missing vanilla trailing roll");
            }
        }
        // Vanilla bytecode boundaries: SlaverRed uses 55 (not 50),
        // asc17 forbids consecutive debuffs, Nob asc18 checks either of
        // the previous two moves for Bash (not two consecutive Bashes).
        {
            auto bc=battleContextFromWire(fixtures[1].wire); auto &m=bc.monsters.arr[0];
            const auto expect=[&](MonsterId id,int asc,int roll,MonsterMoveId last,MonsterMoveId before,int misc,MonsterMoveId wanted) {
                bc.ascension=asc;m.id=id;m.miscInfo=misc;m.moveHistory[0]=last;m.moveHistory[1]=before;
                auto inputs=m.captureRollInputs(bc);inputs.miscInfo=misc;int data=misc;
                const auto actual=m.getMoveForRoll(bc,inputs,data,roll);
                if(actual!=wanted) throw std::runtime_error("vanilla Dome move-rule boundary id="+std::to_string(static_cast<int>(id))+" asc="+std::to_string(asc)+" roll="+std::to_string(roll)+" expected="+std::to_string(static_cast<int>(wanted))+" actual="+std::to_string(static_cast<int>(actual)));
            };
            for(int roll:{50,54}) expect(MonsterId::RED_SLAVER,0,roll,MMID::RED_SLAVER_STAB,MMID::RED_SLAVER_SCRAPE,1,MMID::RED_SLAVER_SCRAPE);
            expect(MonsterId::RED_SLAVER,0,55,MMID::RED_SLAVER_STAB,MMID::RED_SLAVER_SCRAPE,1,MMID::RED_SLAVER_STAB);
            expect(MonsterId::RED_SLAVER,0,74,MMID::RED_SLAVER_STAB,MMID::INVALID,0,MMID::RED_SLAVER_SCRAPE);
            expect(MonsterId::RED_SLAVER,0,75,MMID::RED_SLAVER_STAB,MMID::INVALID,0,MMID::RED_SLAVER_ENTANGLE);
            expect(MonsterId::RED_SLAVER,17,0,MMID::RED_SLAVER_SCRAPE,MMID::RED_SLAVER_STAB,1,MMID::RED_SLAVER_STAB);
            expect(MonsterId::BLUE_SLAVER,17,0,MMID::BLUE_SLAVER_RAKE,MMID::BLUE_SLAVER_STAB,0,MMID::BLUE_SLAVER_STAB);
            expect(MonsterId::BLUE_SLAVER,0,0,MMID::BLUE_SLAVER_RAKE,MMID::BLUE_SLAVER_STAB,0,MMID::BLUE_SLAVER_RAKE);
            expect(MonsterId::GREMLIN_NOB,18,99,MMID::GREMLIN_NOB_BELLOW,MMID::INVALID,0,MMID::GREMLIN_NOB_SKULL_BASH);
            expect(MonsterId::GREMLIN_NOB,18,0,MMID::GREMLIN_NOB_RUSH,MMID::GREMLIN_NOB_SKULL_BASH,0,MMID::GREMLIN_NOB_RUSH);
            expect(MonsterId::GREMLIN_NOB,18,0,MMID::GREMLIN_NOB_RUSH,MMID::GREMLIN_NOB_RUSH,0,MMID::GREMLIN_NOB_SKULL_BASH);
            expect(MonsterId::GREMLIN_NOB,0,32,MMID::GREMLIN_NOB_BELLOW,MMID::INVALID,0,MMID::GREMLIN_NOB_SKULL_BASH);
            expect(MonsterId::GREMLIN_NOB,0,33,MMID::GREMLIN_NOB_BELLOW,MMID::INVALID,0,MMID::GREMLIN_NOB_RUSH);
        }
        for(bool attacking:{false,true}) {
            auto obs=groupDome({"JawWorm"},{{1}});
            obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["pendingAttackPredicates"]=json::array({json::array({1,attacking})});
            const auto imported=one_combat::advisor::importSilverRoot(obs);
            if(!imported.ok || imported.wire.monsters[0].pendingMoveRolls!=1
                    || imported.wire.monsters[0].pendingAttackPredicates!=std::vector<std::pair<int,bool>>{{1,attacking}})
                throw std::runtime_error("Dome Spot boolean projection: "+imported.reason);
            auto bc=battleContextFromWire(imported.wire);
            bc.monsters.arr[0].materializePendingMove(bc);
            if(bc.monsters.arr[0].isAttacking()!=attacking) throw std::runtime_error("Dome Spot conditioned materialization");
        }
        for(const auto &badPredicate:{json::array({json::array({1,1})}),json::array({json::array({2,true})}),json::array({json::array({1,true}),json::array({1,false})})}) {
            auto obs=groupDome({"JawWorm"},{{1}});obs["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0]["pendingAttackPredicates"]=badPredicate;
            if(one_combat::advisor::importSilverRoot(obs).ok) throw std::runtime_error("malformed Spot predicate accepted");
        }
        const auto expectDomeReject=[&](json obs,const char *reason) {
            const auto result=one_combat::advisor::importSilverRoot(obs);
            if(result.ok || result.reason!=reason)
                throw std::runtime_error(std::string("Dome rejection mismatch expected ")+reason+" got "+result.reason+" knowledge="+obs["silverRoot"]["combat"].value("runicDomeKnowledge",json()).dump());
        };
        {
            auto invalid=groupDome({"FungiBeast","FungiBeast"},{{1},{1}});
            invalid["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0].erase("pendingAttackPredicates");
            if(one_combat::advisor::importSilverRoot(invalid).ok) throw std::runtime_error("unobserved Spot history accepted");
        }
        for(const auto &mutation:{json{{"slot",1}},json{{"publicMisc",1}},json{{"monsterId","Looter"}},
                json{{"completedTurns",0}},json{{"pendingMoveRolls",0}},json{{"firstAlive","true"}}}) {
            auto invalid=groupDome({"FungiBeast","FungiBeast"},{{1},{1}});
            invalid["silverRoot"]["combat"]["runicDomeKnowledge"]["monsters"][0].update(mutation);
            if(one_combat::advisor::importSilverRoot(invalid).ok) throw std::runtime_error("malformed Dome group accepted");
        }
        auto bad=domeObservation(1,1); bad["silverRoot"]["combat"].erase("runicDomeKnowledge");
        expectDomeReject(bad,"silver_runic_dome_missing_history");
        for(const auto &field:{"nextMove","moveHistory","intentDamage","uniquePower0"}) {
            bad=domeObservation(1,1);bad["silverRoot"]["combat"]["monsters"][0][field]=1;
            expectDomeReject(bad,"silver_runic_dome_hidden_field");
        }
        for(auto mutation:{json{{"schemaVersion",2}},json{{"epoch",0}},json{{"generation","3"}},
                           json{{"pendingMoveRolls",2}}}) {
            bad=domeObservation(1,1);bad["silverRoot"]["combat"]["runicDomeKnowledge"].update(mutation);
            expectDomeReject(bad,"silver_runic_dome_history_schema");
        }
        for(auto mutation:{json{{"completedTurns",0}},json{{"generation",1}},json{{"executedMoves",json::array({2})}},json{{"rollHp",0}}}) {
            bad=domeObservation(1,1);bad["silverRoot"]["combat"]["runicDomeKnowledge"].update(mutation);
            expectDomeReject(bad,"silver_runic_dome_history_gap");
        }
        bad=domeObservation(1,1);bad["silverRoot"]["combat"]["runicDomeKnowledge"]["complete"]=false;
        expectDomeReject(bad,"silver_runic_dome_incomplete_history");
        bad=domeObservation(1,1);bad["silverRoot"]["act"]=2;
        expectDomeReject(bad,"silver_runic_dome_encounter_domain");
        // Normal Ironclad/colorless generators and their public powers
        // use the generic support contract, including generated Spot.
        auto generated=groupDome({"JawWorm"},{{1}});
        auto &gc=generated["silverRoot"]["combat"];
        gc["hand"][0]["id"]="Spot Weakness";
        gc["relics"].push_back({{"id","Dead Branch"},{"counter",0},{"usedUp",false}});
        gc["playerPowers"].push_back({{"id","Magnetism"},{"amount",1}});
        gc["playerPowers"].push_back({{"id","Mayhem"},{"amount",1}});
        gc["potions"][0]["id"]="SkillPotion";
        gc["runicDomeKnowledge"]["monsters"][0]["pendingAttackPredicates"]=json::array({json::array({1,true})});
        const auto generatedImport=one_combat::advisor::importSilverRoot(generated);
        if(!generatedImport.ok) throw std::runtime_error("Dome generated Spot generic support: "+generatedImport.reason);
        auto generatedBc=battleContextFromWire(generatedImport.wire);generatedBc.monsters.arr[0].materializePendingMove(generatedBc);
        if(!generatedBc.monsters.arr[0].isAttacking()) throw std::runtime_error("generated Spot public predicate lost");
        bad=generated;bad["silverRoot"]["combat"]["hand"][0]["id"]="Go for the Eyes";
        expectDomeReject(bad,"silver_off_color_card");
        bad=domeObservation(1,1);
        bad["silverRoot"]["combat"]["monsters"][0]["powers"].push_back({{"id","Ritual"},{"amount",3},{"justApplied",false}});
        expectDomeReject(bad,"silver_runic_dome_monster_power_domain");

    }
    {
        auto capped = battleContextFromWire(fixtures[0].wire);
        capped.player.block = 998;
        capped.player.buff<PlayerStatus::JUGGERNAUT>(5);
        capped.monsters.arr[0].curHp = capped.monsters.arr[0].maxHp = 200;
        capped.player.gainBlock(capped, 3);
        capped.player.gainBlock(capped, 4);
        if (capped.player.block != 999 || capped.actionQueue.size != 2)
            throw std::runtime_error("block cap changed positive-gain Juggernaut triggers");
        capped.player.gainBlock(capped, 0);
        capped.player.gainBlock(capped, -1);
        if (capped.actionQueue.size != 2 || capped.player.block != 999)
            throw std::runtime_error("nonpositive block gain triggered Juggernaut");
        capped.inputState = InputState::EXECUTING_ACTIONS;
        capped.executeActions();
        if (capped.monsters.arr[0].curHp != 190 || capped.player.block != 999)
            throw std::runtime_error("capped block gains lost per-action Juggernaut damage");
    }
}
