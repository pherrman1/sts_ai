#include "live_silver_importer_detail.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <limits>
#include <iterator>
#include <optional>
#include <utility>

#include "constants/CharacterClasses.h"
#include "constants/Relics.h"
#include "constants/MonsterIds.h"
#include "constants/MonsterMoves.h"
#include "constants/SaveFileMappings.h"
#include "constants/Potions.h"
#include "constants/PlayerStatusEffects.h"
#include "combat/CardSelectInfo.h"
#include "combat/InputState.h"
#include "combat/CardInstance.h"
#include "combat/CardQueue.h"
#include "combat/PublicDamageBelief.h"
#include "combat/Monster.h"
#include "combat/BattleContext.h"
#include "live_silver_mapping.h"

namespace one_combat::advisor {

// Audited stable-slot monsters whose next roll depends on public executed history.
// Spot Weakness carries only its public attack predicate for the pending roll.
// Generators and unaudited monster lifecycles remain outside this domain.
std::string importBoundedRunicDome(const json &combat, silver_bridge::BattleStateWire &wire, bool burningElite) {
    const auto found=combat.find("runicDomeKnowledge");
    if(found==combat.end() || !found->is_object()) return "silver_runic_dome_missing_history";
    const auto validInteger=[](const json &obj,const char *name,std::int64_t lo,std::int64_t hi) {
        return obj.contains(name) && obj.at(name).is_number_integer() && obj.at(name)>=lo && obj.at(name)<=hi;
    };
    if(!validInteger(*found,"schemaVersion",1,3) || !found->contains("complete") || !found->at("complete").is_boolean())
        return "silver_runic_dome_history_schema";
    if(!found->at("complete").get<bool>()) return "silver_runic_dome_incomplete_history";
    const bool bound=found->at("schemaVersion")==3;
    const bool multi=found->at("schemaVersion")>=2;
    json rows=multi?found->value("monsters",json()):json::array({*found});
    if(!validInteger(*found,"epoch",1,9007199254740991LL) || !rows.is_array()
            || rows.size()!=static_cast<std::size_t>(wire.monsterCount)) return "silver_runic_dome_history_schema";
    const bool act4Fight=wire.act==4 && domeAct4Fix() && ((wire.encounter==static_cast<int>(sts::MonsterEncounter::THE_HEART) && wire.monsterCount==1)
            || (wire.encounter==static_cast<int>(sts::MonsterEncounter::SHIELD_AND_SPEAR) && wire.monsterCount==2));
    if((!act4Fight && (wire.act<1 || wire.act>3)) || wire.monsterCount<1 || wire.monsterCount>5) return "silver_runic_dome_encounter_domain";
    for(int slot=0;slot<wire.monsterCount;++slot) {
        auto k=rows.at(slot);
        if(bound && k.is_object() && k.value("absent",false)) {
            if(k.size()!=3 || !validInteger(k,"slot",slot,slot) || !validInteger(k,"occupantGeneration",0,0)
                    || wire.monsters[slot].id!=static_cast<int>(sts::MonsterId::INVALID))return "silver_runic_dome_occupant_schema";
            wire.monsters[slot].occupantGeneration=0;continue;
        }
        int birthTurn=0,rollTurn=0,lastExecution=-1;bool unexecutedInitial=false,newbornRoll=false;
        if(bound) {
            if(!validInteger(k,"schemaVersion",4,4) || !validInteger(k,"historySchemaVersion",1,3)
                    || !validInteger(k,"occupantGeneration",1,1000000) || !validInteger(k,"birthGlobalTurn",0,wire.turn)
                    || !validInteger(k,"rollGlobalTurn",0,1000000) || !validInteger(k,"lastExecutionGlobalTurn",-1,wire.turn)
                    || !validInteger(k,"birthParentSlot",-1,4) || !validInteger(k,"birthParentGeneration",0,1000000)
                    || !k.contains("birthKind") || !k.at("birthKind").is_string())return "silver_runic_dome_occupant_schema";
            birthTurn=k.at("birthGlobalTurn");rollTurn=k.at("rollGlobalTurn");lastExecution=k.at("lastExecutionGlobalTurn");
            const auto kind=k.at("birthKind").get<std::string>();
            // The first roll of an initial occupant that has not executed yet is its combat-start roll.
            unexecutedInitial=kind=="initial" && lastExecution==-1 && k.contains("completedTurns") && k.at("completedTurns")==0
                && domeWireFix();
            if(unexecutedInitial && (k.at("historySchemaVersion")==1 || (k.contains("totalRolls") && k.at("totalRolls")==1))) {
                rollTurn=0;k["rollGlobalTurn"]=0;
            }
            if(rollTurn>wire.turn+1)return "silver_runic_dome_occupant_schema";
            if((kind=="initial"?(birthTurn!=0 || k.at("occupantGeneration")!=1 || k.at("birthParentSlot")!=-1 || k.at("birthParentGeneration")!=0)
                    :((kind!="split" && kind!="summon") || birthTurn<1 || k.at("birthParentSlot")==-1 || k.at("birthParentGeneration")==0))
                    || rollTurn<birthTurn || (lastExecution!=-1 && lastExecution<birthTurn))return "silver_runic_dome_occupant_schema";
            newbornRoll=kind!="initial" && rollTurn==birthTurn && domeNewbornAliveFix();
            wire.monsters[slot].occupantGeneration=k.at("occupantGeneration").get<std::uint32_t>();
            k["schemaVersion"]=k.at("historySchemaVersion");
        }
        const auto integer=[&](const char *name,std::int64_t lo,std::int64_t hi) {return validInteger(k,name,lo,hi);};
        auto &m=wire.monsters[slot];
        const bool dead=(m.curHp<=0 && !m.halfDead) || m.isEscapingB;
        if(!k.is_object() || !integer("schemaVersion",1,3) || !integer("epoch",1,9007199254740991LL) || k.at("epoch")!=found->at("epoch")
                || !k.contains("complete") || k.at("complete")!=true || !integer("completedTurns",0,9999)
                || !integer("generation",1,1000000) || !integer("slot",slot,slot)
                || !integer("pendingMoveRolls",0,255)
                || !integer("rollHp",0,999) || !integer("rollMaxHp",1,999)
                || !k.contains("monsterId") || !k.at("monsterId").is_string()
                || !k.contains("executedMoves") || !k.at("executedMoves").is_array())
            return "silver_runic_dome_history_schema";
        const int completed=k.at("completedTurns").get<int>();
        const auto &moves=k.at("executedMoves");
        const auto monsterId=k.at("monsterId").get<std::string>();
        const auto id=live_silver::monsterId(monsterId);
        const bool jaw=monsterId=="JawWorm",cultist=monsterId=="Cultist",fungi=monsterId=="FungiBeast",
            red=monsterId=="SlaverRed",blue=monsterId=="SlaverBlue",acid=monsterId=="AcidSlime_M",smallAcid=monsterId=="AcidSlime_S",
            spike=monsterId=="SpikeSlime_M",smallSpike=monsterId=="SpikeSlime_S",sentry=monsterId=="Sentry",nob=monsterId=="GremlinNob";
        const std::set<std::string> ordinary={"Centurion","Healer","Chosen","SnakePlant","Snecko","SphericGuardian",
            "Exploder","Repulsor","Maw","Nemesis","Orb Walker","GiantHead","Donu","Deca","Spiker","Serpent","SlaverBoss",
            "GremlinFat","BookOfStabbing","TimeEater","GremlinThief","GremlinWarrior","GremlinWizard",
            "GremlinTsundere","BanditBear","BanditLeader","BanditChild","Transient","WrithingMass","Champ","Byrd","Shelled Parasite","TheGuardian","Hexaghost","Lagavulin","Looter","Mugger","AwakenedOne","AcidSlime_L","SpikeSlime_L","SlimeBoss","BronzeAutomaton","BronzeOrb","GremlinLeader","Reptomancer","Dagger","TheCollector","TorchHead","FuzzyLouseNormal","FuzzyLouseDefensive","Darkling",
            "CorruptHeart","SpireShield","SpireSpear"};
        const bool slimeBoss=monsterId=="SlimeBoss",split=slimeBoss||monsterId=="AcidSlime_L"||monsterId=="SpikeSlime_L";
        const bool darkling=monsterId=="Darkling",lice=monsterId=="FuzzyLouseNormal"||monsterId=="FuzzyLouseDefensive",latent=darkling||lice;
        const bool automaton=monsterId=="BronzeAutomaton",orb=monsterId=="BronzeOrb",torch=monsterId=="TorchHead";
        const bool remaining=split||latent||automaton||orb||torch||monsterId=="GremlinLeader"||monsterId=="Reptomancer"||monsterId=="Dagger"||monsterId=="TheCollector";
        if(remaining && !bound)return "silver_runic_dome_occupant_schema";
        const bool expanded=ordinary.count(monsterId),book=monsterId=="BookOfStabbing",spiker=monsterId=="Spiker",timeEater=monsterId=="TimeEater";
        if((!multi && (!(jaw||cultist) || wire.monsterCount!=1 || k.contains("pendingAttackPredicates")))
                || !(jaw||cultist||fungi||red||blue||acid||smallAcid||spike||smallSpike||sentry||nob||expanded) || !id || m.id!=static_cast<int>(*id)
                || m.idx!=slot || (m.halfDead && monsterId!="AwakenedOne" && !darkling) || (m.isEscapingB && monsterId!="Looter" && monsterId!="Mugger") || m.escapeNext
                || (nob && !((wire.monsterCount==1 && wire.encounter==static_cast<int>(sts::MonsterEncounter::GREMLIN_NOB))
                    || (wire.monsterCount==2 && slot==1 && wire.monsters[0].id==static_cast<int>(sts::MonsterId::TASKMASTER)
                        && wire.encounter==static_cast<int>(sts::MonsterEncounter::COLOSSEUM_EVENT_NOBS)))))
            return "silver_runic_dome_encounter_domain";
        const bool heart=monsterId=="CorruptHeart",act4=heart || monsterId=="SpireShield" || monsterId=="SpireSpear";
        if(act4!=act4Fight || (act4 && slot!=(monsterId=="SpireSpear"?1:0)))
            return "silver_runic_dome_encounter_domain";
        if(monsterId=="Healer" && (wire.monsterCount!=2 || slot!=1
                || wire.monsters[0].id!=static_cast<int>(sts::MonsterId::CENTURION)))
            return "silver_runic_dome_encounter_domain";
        const bool reactive=monsterId=="WrithingMass",champ=monsterId=="Champ";
        const bool byrd=monsterId=="Byrd",shelled=monsterId=="Shelled Parasite",guardian=monsterId=="TheGuardian",hex=monsterId=="Hexaghost",laga=monsterId=="Lagavulin",thief=monsterId=="Looter" || monsterId=="Mugger",awakened=monsterId=="AwakenedOne",dynamic=byrd||shelled||guardian||hex||laga||thief||awakened||remaining||act4;
        if(bound && rollTurn>wire.turn && !reactive)return "silver_runic_dome_occupant_schema";
        if(k.at("schemaVersion")!=(dynamic?3:reactive?2:1)) return "silver_runic_dome_history_schema";
        const int pending=k.at("pendingMoveRolls").get<int>();
        if(!reactive && pending>1) return "silver_runic_dome_history_schema";
        const bool wizard=monsterId=="GremlinWizard",shield=monsterId=="GremlinTsundere";
        const bool deterministic=torch || slimeBoss || smallAcid || wizard || shield || monsterId=="GremlinThief" || monsterId=="GremlinWarrior"
                || monsterId=="BanditBear" || monsterId=="BanditLeader" || monsterId=="BanditChild" || monsterId=="Transient";
        const bool hardJaw=jaw && wire.encounter==static_cast<int>(sts::MonsterEncounter::JAW_WORM_HORDE);
        if((jaw && wire.act!=1 && !hardJaw) || ((monsterId=="Donu" || monsterId=="Deca") && (wire.monsterCount!=2
                || wire.monsters[0].id!=static_cast<int>(sts::MonsterId::DECA) || wire.monsters[1].id!=static_cast<int>(sts::MonsterId::DONU))))
            return "silver_runic_dome_encounter_domain";
        if(hardJaw && (wire.monsterCount!=3 || std::any_of(wire.monsters.begin(),wire.monsters.begin()+3,
                [](const auto &member){return member.id!=static_cast<int>(sts::MonsterId::JAW_WORM);})))
            return "silver_runic_dome_encounter_domain";
        int direct=0;
        if(thief) {
            if(!integer("pendingDirectMoveChoice",0,1) || !integer("directChoices",0,1)
                    || k.at("directChoices")!=(completed>=2?1:0)) return "silver_runic_dome_history_schema";
            direct=k.at("pendingDirectMoveChoice").get<int>();
            if(direct!=(completed==2 && !dead?1:0) || (completed>0 && pending)) return "silver_runic_dome_history_gap";
        } else if(k.contains("pendingDirectMoveChoice") || k.contains("directChoices")) return "silver_runic_dome_history_schema";
        const bool knownNext=!dead && !direct && ((deterministic && completed>0) || (dynamic && pending==0));
        if((dead || knownNext || direct)?pending!=0:(reactive?pending<1:pending!=1)) return "silver_runic_dome_history_gap";
        if(act4 && !dead && knownNext!=(domeAct4Cycle(monsterId,completed,moves.empty() || !moves.back().is_number_integer()?-1:moves.back().get<int>())!=0))
            return "silver_runic_dome_history_gap";
        if(domeWireFix()) {
            if((deterministic || dynamic) && !k.contains("knownNextMove")) k["knownNextMove"]=nullptr;
            if(dynamic && !k.contains("knownRollPredecessor")) k["knownRollPredecessor"]=nullptr;
        }
        if(deterministic || dynamic) {
            if(!k.contains("knownNextMove")) return "silver_runic_dome_known_next_schema";
            const auto &proof=k.at("knownNextMove");
            if(knownNext) {
                if(!proof.is_object() || proof.size()!=2 || !proof.contains("kind")
                        || !validInteger(proof,"move",1,guardian?7:hex?6:dynamic?4:3)
                        || (!dynamic && proof.at("kind")!=(smallAcid?"acid_slime_s_alternation":"public_deterministic_transition_v1"))
                        || (dynamic && (act4?proof.at("kind")!="act4_public_cycle":remaining?(proof.at("kind")!=(split?(slimeBoss && proof.value("move",0)!=3?"slime_boss_public_cycle":"public_split_override"):darkling?"darkling_public_regrow":"public_deterministic_transition_v1")):awakened?proof.at("kind")!="awakened_public_rebirth":thief?proof.at("kind")!="thief_public_cycle":laga?(proof.at("kind")!="public_stun_override" && proof.at("kind")!="lagavulin_awake_event" && proof.at("kind")!="lagavulin_natural_wake"):hex?proof.at("kind")!="hexaghost_activate":guardian?(proof.at("kind")!="guardian_defensive_override" && proof.at("kind")!="guardian_public_cycle")
                            :(proof.at("kind")!="public_stun_override" && proof.at("kind")!="byrd_headbutt_fly"))))
                    return "silver_runic_dome_known_next_schema";
            } else if(!proof.is_null()) return "silver_runic_dome_known_next_schema";
        } else if(k.contains("knownNextMove")) return "silver_runic_dome_known_next_schema";
        const auto generation=k.at("generation").get<int>();
        // A burning elite's combat-start roll saw the max HP from before the
        // Emerald Key buff (problem 112); later rolls see the buffed one.
        const int preBuffMaxHp=k.at("rollMaxHp").get<int>();
        const bool buffedInitialRoll=burningElite && domeBurningEliteHpFix() && unexecutedInitial && completed==0
            && (k.contains("totalRolls")?k.at("totalRolls")==1:generation==1)
            && m.maxHp==preBuffMaxHp+static_cast<int>(std::round(static_cast<float>(preBuffMaxHp)*0.25f));
        const bool generationValid=dynamic
            ? integer("totalRolls",1,1000000) && integer("knownTransitions",0,1000000)
                && generation==completed+k.at("totalRolls").get<int>()+k.at("knownTransitions").get<int>()+(thief?k.at("directChoices").get<int>():0)
            : reactive
            ? integer("totalRolls",std::max(1,completed+(dead?0:1)),1000000) && generation==completed+k.at("totalRolls").get<int>()
                && pending<=k.at("totalRolls").get<int>()-completed
            : generation>=2*completed && generation<=2*completed+1 && (dead || generation==2*completed+1);
        if((bound?(completed>wire.turn-birthTurn || (completed==0?lastExecution!=-1:lastExecution<birthTurn)
                || (!dead && !(lastExecution==wire.turn || (completed==0 && birthTurn==wire.turn)))):(dead?completed>wire.turn:completed!=wire.turn)) || !generationValid || moves.size()!=static_cast<std::size_t>(std::min(completed,2))
                || k.at("rollHp")>k.at("rollMaxHp") || (k.at("rollMaxHp")!=m.maxHp && !buffedInitialRoll))
            return "silver_runic_dome_history_gap";
        int misc=0;
        if(multi) {
            if(!integer("publicMisc",book?1:0,book?completed+1:(guardian||hex)?10000:thief?completed*(wire.ascension>=17?20:15):champ?6:wizard?3:spiker?6:automaton?5:(red||timeEater||reactive||awakened||orb)?1:0)) return "silver_runic_dome_history_schema";
            misc=k.at("publicMisc").get<int>();
            if(red && completed<2 && misc!=0) return "silver_runic_dome_history_gap";
        }
        m.moveHistory.fill(static_cast<std::int16_t>(sts::MonsterMoveId::INVALID));
        for(std::size_t i=0;i<moves.size();++i) {
            if(!moves[i].is_number_integer() || moves[i]<0 || moves[i]>(awakened?8:(champ||guardian)?7:(byrd||hex||laga)?6:5)) return "silver_runic_dome_history_schema";
            const int move=moves[i].get<int>();
            const int execution=completed-static_cast<int>(moves.size())+static_cast<int>(i);
            bool legal=smallAcid?(move==1||move==2):smallSpike?move==1:sentry?move==((slot+execution)%2==0?3:4):jaw?(execution==0&&!hardJaw?move==1:move>=1&&move<=3)
                :cultist?move==(execution==0?3:1):nob?(execution==0?move==3:move==1||move==2)
                :red?(execution==0?move==1:move==1||move==2||move==3)
                :(blue||spike)?move==1||move==4:acid?move==1||move==2||move==4:move==1||move==2;
            if(expanded) {
                if(remaining) legal=live_silver::monsterMove(monsterId,move).has_value();
                else if(awakened) legal=move==1 || move==2 || move==3 || move==5 || move==6 || move==8;
                else if(thief) legal=execution<2?move==1:move>=2 && move<=4;
                else if(laga) legal=move==1 || move==3 || move==4 || move==5 || move==6;
                else if(hex) {const int cycle[]={4,2,4,3,2,4,6};legal=move==(execution==0?5:execution==1?1:cycle[(execution-2)%7]);}
                else if(guardian) legal=move>=1 && move<=7;
                else if(monsterId=="Centurion" || monsterId=="Healer" || monsterId=="Serpent") legal=move>=1 && move<=3;
                else if(monsterId=="Chosen") legal=execution==0?move==(wire.ascension>=17?4:5):move>=1 && move<=5;
                else if(monsterId=="SnakePlant" || monsterId=="Repulsor" || monsterId=="Orb Walker" || spiker || book) legal=move==1 || move==2;
                else if(monsterId=="Snecko") legal=execution==0?move==1:move==2 || move==3;
                else if(monsterId=="SphericGuardian") legal=move==(execution==0?2:execution==1?4:execution%2==0?1:3);
                else if(monsterId=="Exploder") legal=move==(execution<2?1:2);
                else if(monsterId=="Maw") legal=execution==0?move==2:move>=3 && move<=5;
                else if(monsterId=="Nemesis") legal=move>=2 && move<=4;
                else if(monsterId=="GiantHead") legal=execution>=(wire.ascension>=18?3:4)?move==2:move==1 || move==3;
                else if(monsterId=="Donu") legal=move==(execution%2==0?2:0);
                else if(monsterId=="Deca") legal=move==(execution%2==0?0:2);
                else if(monsterId=="SlaverBoss" || monsterId=="GremlinFat") legal=move==2;
                else if(wizard) legal=move==(wire.ascension>=17?(execution<3?2:1):(execution%4<3?2:1));
                else if(shield) legal=execution==0?move==1:move==1 || move==2;
                else if(monsterId=="GremlinThief" || monsterId=="GremlinWarrior" || monsterId=="BanditChild" || monsterId=="Transient") legal=move==1;
                else if(monsterId=="BanditBear") legal=move==(execution==0?2:execution%2==1?3:1);
                else if(monsterId=="BanditLeader") legal=move==(execution==0?2:wire.ascension>=17?(execution%3==1?3:1):(execution%2==1?3:1));
                else if(byrd) legal=move>=1 && move<=6;
                else if(shelled) legal=move>=1 && move<=4;
                else if(champ) legal=move>=1 && move<=7 && (move!=2 || (misc & 3)>0) && (move!=7 || (misc & 4)!=0);
                else if(reactive) legal=move>=0 && move<=4 && (move!=4 || misc==1);
                else if(timeEater) legal=move>=2 && move<=5 && (move!=5 || misc==1);
                else if(act4) {
                    const int known=domeAct4Cycle(monsterId,execution,i>0?moves[i-1].get<int>():-1);
                    legal=known>0?move==known:move==1 || move==2;
                }
            }
            if(!legal || (smallAcid && ((i>0 && moves[i-1]==move)
                    || (wire.ascension>=17 && move!=(execution%2==0?2:1)))) || (red && move==2 && misc!=1)) return "silver_runic_dome_history_gap";
            const auto native=live_silver::monsterMove(monsterId,move);
            if(!native) return "silver_runic_dome_history_schema";
            m.moveHistory[moves.size()-1-i]=static_cast<std::int16_t>(*native);
        }
        if(hardJaw && completed==0) m.moveHistory[0]=static_cast<std::int16_t>(sts::MonsterMoveId::DARKLING_REGROW);
        if(awakened) {
            if(wire.encounter!=static_cast<int>(sts::MonsterEncounter::AWAKENED_ONE)
                    || (wire.monsterCount!=1 && (wire.monsterCount!=3 || slot!=2
                        || wire.monsters[0].id!=static_cast<int>(sts::MonsterId::CULTIST)
                        || wire.monsters[1].id!=static_cast<int>(sts::MonsterId::CULTIST)))) return "silver_runic_dome_encounter_domain";
            // Under a source card's grid the duplicate Rebirth setter is still
            // queued (problem 90): one known transition, with the pending item.
            const auto queue=combat.find("pendingActionQueue");
            const bool rebirthWindow=m.halfDead && queue!=combat.end() && queue->is_array() && awakenedRebirthQueue()
                && std::any_of(queue->begin(),queue->end(),[&](const json &item) {
                    return item.is_object() && item.value("kind","")=="MONSTER_SET_MOVE"
                        && item.value("move",-1)==3 && item.value("slot",-1)==slot;});
            if((m.halfDead && (misc!=0 || m.curHp>0 || !knownNext))
                    || (knownNext && !m.halfDead) || k.at("knownTransitions")!=((misc || m.halfDead)?(rebirthWindow?1:2):0)) return "silver_runic_dome_history_gap";
            if(!misc && std::any_of(moves.begin(),moves.end(),[](const json &v){return v!=1 && v!=2;})) return "silver_runic_dome_history_gap";
        }
        if(laga) {
            if(wire.monsterCount!=1 || (wire.encounter!=static_cast<int>(sts::MonsterEncounter::LAGAVULIN)
                    && wire.encounter!=static_cast<int>(sts::MonsterEncounter::LAGAVULIN_EVENT))) return "silver_runic_dome_encounter_domain";
            if(!integer("publicSleepTurns",0,3) || k.at("publicSleepTurns")>completed
                    || !k.contains("publicAsleep") || !k.at("publicAsleep").is_boolean()) return "silver_runic_dome_history_schema";
            const bool asleep=k.at("publicAsleep").get<bool>();
            if((asleep && (k.at("publicSleepTurns")>=3 || wire.encounter==static_cast<int>(sts::MonsterEncounter::LAGAVULIN_EVENT)))
                    || k.at("publicSleepTurns").get<int>()<std::count(moves.begin(),moves.end(),json(5))) return "silver_runic_dome_history_gap";
            if(asleep) m.statusBits|=1ULL<<static_cast<int>(sts::MonsterStatus::ASLEEP);
        }
        if(darkling) {
            // Each half-death adds two known transitions: Darkling.damage's
            // setMove(4) and its queued duplicate. An odd count is the window
            // under a source card's grid, with that duplicate still pending.
            const auto queue=combat.find("pendingActionQueue");
            const bool regrowQueued=queue!=combat.end() && queue->is_array()
                && std::any_of(queue->begin(),queue->end(),[&](const json &item) {
                    return item.is_object() && item.value("kind","")=="MONSTER_SET_MOVE"
                        && item.value("move",-1)==4 && item.value("slot",-1)==slot;});
            const bool window=k.at("knownTransitions").get<int>()%2==1;
            if(window && (!darklingDomeRegrowQueue() || !regrowQueued || !knownNext))return "silver_runic_dome_history_gap";
            if(regrowQueued && !window)return "silver_runic_dome_history_gap";
        }
        if(darkling && ((knownNext && (!m.halfDead || m.curHp!=0))
                || (!knownNext && m.halfDead && (moves.empty() || moves.back()!=4 || k.at("rollHp")!=0))))return "silver_runic_dome_history_gap";
        if(split && knownNext && k.at("knownNextMove").at("move")==3 && m.curHp*2>m.maxHp)return "silver_runic_dome_history_gap";
        const bool rebirthRoll=awakened && misc==1 && !m.halfDead && pending==1 && !moves.empty() && moves.back()==3
                && domeRebirthRollFix();
        if(k.at("rollHp")==0 && !(darkling && m.halfDead) && !rebirthRoll)return "silver_runic_dome_history_gap";
        if(hex && (completed==0?misc!=0:misc<1 || misc>834)) return "silver_runic_dome_history_gap";
        if(guardian && (misc<(wire.ascension>=19?40:wire.ascension>=9?35:30)
                || (misc-(wire.ascension>=19?40:wire.ascension>=9?35:30))%10 || misc>(wire.ascension>=19?40:wire.ascension>=9?35:30)+10*completed))
            return "silver_runic_dome_history_gap";
        if(champ && ((misc & 3)>2 || (misc & 3)>completed || (misc & 3)<std::count(moves.begin(),moves.end(),json(2))))
            return "silver_runic_dome_history_gap";
        if(book && ((wire.ascension>=18 && misc!=completed+1)
                || (wire.ascension<18 && misc<1+std::count(moves.begin(),moves.end(),json(1)))))
            return "silver_runic_dome_history_gap";
        if(spiker && (misc>completed || misc<std::count(moves.begin(),moves.end(),json(2))))
            return "silver_runic_dome_history_gap";
        if(monsterId=="Exploder" && !dead) {
            for(const auto &power:combat.at("monsters").at(slot).value("powers",json::array()))
                if(power.value("id",std::string())=="Explosive" && power.value("amount",0)!=3-completed)
                    return "silver_runic_dome_monster_power_domain";
        }
        if(wizard && misc!=(wire.ascension>=17?(completed<=3?completed:0):completed%4))
            return "silver_runic_dome_history_gap";
        if(knownNext) {
            const int last=moves.empty()?0:moves.back().get<int>();int derived=1;
            if(dynamic) {
                const auto &proof=k.at("knownNextMove");
                if(act4) {
                    derived=domeAct4Cycle(monsterId,completed,moves.empty()?-1:last);
                    if(derived<=0) return "silver_runic_dome_known_next_schema";
                } else if(remaining) {
                    if(split)derived=slimeBoss && k.at("knownNextMove").at("kind")=="slime_boss_public_cycle"?(last==4?2:last==2?1:4):3;
                    else if(darkling)derived=4;else if(torch)derived=1;else return "silver_runic_dome_known_next_schema";
                } else if(awakened) {derived=3;} else if(thief) {
                    if(completed<1) return "silver_runic_dome_known_next_schema";
                    derived=last==1?1:last==4?2:3;
                } else if(laga) {
                    if(k.at("publicAsleep")==true) return "silver_runic_dome_known_next_schema";
                    if(proof.at("kind")=="public_stun_override") derived=4;
                    else if(proof.at("kind")=="lagavulin_awake_event") {
                        if(completed || wire.encounter!=static_cast<int>(sts::MonsterEncounter::LAGAVULIN_EVENT)) return "silver_runic_dome_known_next_schema";
                        derived=1;
                    } else {
                        if(k.at("publicSleepTurns")!=3 || last!=5) return "silver_runic_dome_known_next_schema";
                        derived=3;
                    }
                } else if(hex) {
                    if(completed!=1 || last!=5) return "silver_runic_dome_known_next_schema";
                    derived=1;
                } else if(guardian) {
                    if(proof.at("kind")=="guardian_defensive_override") {
                        if(m.statusBits & (1ULL<<static_cast<int>(sts::MonsterStatus::MODE_SHIFT))) return "silver_runic_dome_known_next_schema";
                        derived=1;
                    } else {
                        if(last<1 || last>7) return "silver_runic_dome_known_next_schema";
                        const int next[]={0,3,7,4,5,6,2,5};derived=next[last];
                    }
                } else if(proof.at("kind")=="public_stun_override") {
                    if((byrd && (m.statusBits & (1ULL<<static_cast<int>(sts::MonsterStatus::FLIGHT))))
                            || (shelled && m.smallPowers[static_cast<int>(sts::MonsterStatus::PLATED_ARMOR)]!=0))
                        return "silver_runic_dome_known_next_schema";
                    derived=4;
                } else {
                    if(!byrd || last!=5) return "silver_runic_dome_known_next_schema";
                    derived=2;
                }
            } else if(smallAcid) derived=3-last;
            else if(monsterId=="BanditBear") derived=last==3?1:3;
            else if(monsterId=="BanditLeader") derived=last==3?1:last==1 && wire.ascension>=17
                    && (moves.size()<2 || moves.front()!=1)?1:3;
            else if(wizard) derived=misc>=3 || (last==1 && wire.ascension>=17)?1:2;
            else if(shield) {
                if(!integer("aliveCount",1,wire.monsterCount)) return "silver_runic_dome_history_schema";
                derived=last==2 || k.at("aliveCount")==1?2:1;
            }
            if(k.at("knownNextMove").at("move")!=derived) return "silver_runic_dome_known_next_schema";
            m.moveHistory[1]=m.moveHistory[0];
            m.moveHistory[0]=static_cast<std::int16_t>(*live_silver::monsterMove(monsterId,derived));
            if(awakened || darkling || (split && derived==3)) m.moveHistory[1]=m.moveHistory[0];
        }
        if(dynamic) {
            if(!k.contains("knownRollPredecessor")) return "silver_runic_dome_known_next_schema";
            const bool predecessor=!knownNext && !dead && ((shelled && !moves.empty() && moves.back()==4)
                    || (hex && completed>=2 && (completed-2)%7==6)
                    || (laga && !moves.empty() && (moves.back()==5 || moves.back()==6)));
            if(predecessor) {
                if(k.at("knownRollPredecessor")!=(laga?"lagavulin_sleep_predecessor":hex?"hexaghost_inferno_predecessor":"shelled_stun_fell")) return "silver_runic_dome_known_next_schema";
                m.moveHistory[1]=m.moveHistory[0];m.moveHistory[0]=static_cast<std::int16_t>(laga?(moves.back()==5?sts::MonsterMoveId::LAGAVULIN_SLEEP:sts::MonsterMoveId::LAGAVULIN_ATTACK):hex?sts::MonsterMoveId::HEXAGHOST_INFERNO:sts::MonsterMoveId::SHELLED_PARASITE_FELL);
            } else if(torch && completed==0 && pending==1 && k.at("knownRollPredecessor")=="torch_constructor_tackle") {
                m.moveHistory[0]=static_cast<std::int16_t>(sts::MonsterMoveId::TORCH_HEAD_TACKLE);
            } else if(darkling && knownNext && k.at("knownRollPredecessor")=="darkling_reincarnate_before_regrow") {
                m.moveHistory[1]=static_cast<std::int16_t>(sts::MonsterMoveId::DARKLING_REINCARNATE);
            } else if((torch && completed==0 && !dead) || !k.at("knownRollPredecessor").is_null()) return "silver_runic_dome_known_next_schema";
        } else if(k.contains("knownTransitions") || k.contains("knownRollPredecessor")) return "silver_runic_dome_history_schema";
        // Generic import validates public scalar powers. Only class-specific
        // unique powers below may carry a monster's lifecycle state.
        std::uint64_t allowed=(1ULL<<(static_cast<int>(sts::MonsterStatus::WEAK)+1))-1;
        allowed|=(1ULL<<62) | (1ULL<<63);
        if(cultist) allowed|=(1ULL<<static_cast<int>(sts::MonsterStatus::RITUAL)) | (1ULL<<61);
        if(fungi) allowed|=1ULL<<static_cast<int>(sts::MonsterStatus::SPORE_CLOUD);
        if(nob) allowed|=1ULL<<static_cast<int>(sts::MonsterStatus::ENRAGE);
        const auto allow=[&](sts::MonsterStatus status) {allowed|=1ULL<<static_cast<int>(status);};
        if(monsterId=="SnakePlant") allow(sts::MonsterStatus::MALLEABLE);
        if(monsterId=="SphericGuardian") allow(sts::MonsterStatus::BARRICADE);
        if(monsterId=="Orb Walker") allow(sts::MonsterStatus::GENERIC_STRENGTH_UP);
        if(monsterId=="Nemesis") allow(sts::MonsterStatus::INTANGIBLE);
        if(monsterId=="GiantHead") allow(sts::MonsterStatus::SLOW);
        if(monsterId=="Donu" || monsterId=="Deca") allow(sts::MonsterStatus::PLATED_ARMOR);
        if(spiker) allow(sts::MonsterStatus::THORNS);
        if(book) allow(sts::MonsterStatus::PAINFUL_STABS);
        if(timeEater) allow(sts::MonsterStatus::TIME_WARP);
        if(lice)allow(sts::MonsterStatus::CURL_UP);
        if(darkling)allow(sts::MonsterStatus::REGROW);
        if(orb)allow(sts::MonsterStatus::STASIS);
        if(monsterId=="GremlinLeader" || monsterId=="Reptomancer" || monsterId=="TheCollector" || automaton)allow(sts::MonsterStatus::MINION_LEADER);
        if(bound)allow(sts::MonsterStatus::MINION);
        if(awakened) {allow(sts::MonsterStatus::CURIOSITY);allow(sts::MonsterStatus::MINION_LEADER);}
        if(thief) allow(sts::MonsterStatus::THIEVERY);
        if(laga) allow(sts::MonsterStatus::ASLEEP);
        if(byrd) allow(sts::MonsterStatus::FLIGHT);
        if(guardian) {allow(sts::MonsterStatus::MODE_SHIFT);allow(sts::MonsterStatus::SHARP_HIDE);}
        if(heart) {allow(sts::MonsterStatus::BEAT_OF_DEATH);allow(sts::MonsterStatus::INVINCIBLE);allow(sts::MonsterStatus::PAINFUL_STABS);}
        if(reactive) {allow(sts::MonsterStatus::MALLEABLE);allow(sts::MonsterStatus::REACTIVE);}
        if(monsterId=="GremlinWarrior") allow(sts::MonsterStatus::ANGRY);
        if(monsterId=="Transient") {allow(sts::MonsterStatus::FADING);allow(sts::MonsterStatus::SHIFTING);}
        const auto uniqueMask=((1ULL<<(static_cast<int>(sts::MonsterStatus::TIME_WARP)+1))-1)
                ^ ((1ULL<<static_cast<int>(sts::MonsterStatus::ANGRY))-1);
        // Generic import maps Compulsive to 0; a nonzero count can only be the
        // folded REACTIVE_ROLL_MOVE of the pending queue.
        const bool queuedReroll=reactive && domeReactiveFix() && m.uniquePower1>0
            && std::any_of(wire.pendingActionQueue.begin(),wire.pendingActionQueue.end(),[](const auto &action) {
                return action.kind==silver_bridge::PendingActionKind::REACTIVE_ROLL_MOVE;});
        if((m.statusBits & ~allowed) || (!guardian && !heart && !queuedReroll && m.uniquePower1) || (!(m.statusBits & uniqueMask) && m.uniquePower0))
            return "silver_runic_dome_monster_power_domain";
        for(std::size_t i=1;i<m.smallPowers.size();++i)
            if(m.smallPowers[i] && !(allowed & (1ULL<<i))) return "silver_runic_dome_monster_power_domain";
        if(hex) m.uniquePower0=completed==1?6:completed>=2?(completed-2)%7:0;
        if(awakened && misc) m.statusBits|=1ULL<<static_cast<int>(sts::MonsterStatus::MINION_LEADER);
        if(thief && misc>0) wire.miscBits|=1U;
        if(automaton && misc!=(completed==0?0:((completed-1)%6==5?0:(completed-1)%6)))return "silver_runic_dome_history_gap";
        if(torch && (k.at("totalRolls")!=1 || k.at("knownTransitions")!=completed+1))return "silver_runic_dome_history_gap";
        if(orb && (misc<std::count(moves.begin(),moves.end(),json(3)) || (completed==0 && misc)))return "silver_runic_dome_history_gap";
        if(latent) {
            const unsigned prior=sts::Monster::latentDamagePrior(*id,wire.ascension);
            if(!integer("latentDamageMask",1,65535) || (k.at("latentDamageMask").get<unsigned>() & ~prior)
                    || !k.contains("latentDamageObservations") || !k.at("latentDamageObservations").is_array())return "silver_runic_dome_latent_damage_schema";
            std::uint16_t posterior=static_cast<std::uint16_t>(prior);
            if(!integer("latentDamageExecutions",std::count(moves.begin(),moves.end(),json(3)),completed)
                    || k.at("latentDamageObservations").size()!=k.at("latentDamageExecutions").get<std::size_t>())return "silver_runic_dome_latent_damage_schema";
            for(const auto &o:k.at("latentDamageObservations")) {
                if(!o.is_object() || o.size()!=17)return "silver_runic_dome_latent_damage_schema";
                for(const char *field:{"beforeHp","afterHp","beforeBlock","afterBlock","beforeBuffer","afterBuffer","maxHp","strength","reviveHp"})
                    if(!validInteger(o,field,std::string(field)=="strength"?-999:0,99999))return "silver_runic_dome_latent_damage_schema";
                for(const char *field:{"weak","vulnerable","intangible","oddMushroom","paperKrane","torii","tungstenRod","wrath"})
                    if(!o.contains(field) || !o.at(field).is_boolean())return "silver_runic_dome_latent_damage_schema";
                sts::PublicDamageObservation observation;
                observation.beforeHp=o.at("beforeHp");observation.afterHp=o.at("afterHp");observation.beforeBlock=o.at("beforeBlock");observation.afterBlock=o.at("afterBlock");
                observation.beforeBuffer=o.at("beforeBuffer");observation.afterBuffer=o.at("afterBuffer");observation.maxHp=o.at("maxHp");observation.strength=o.at("strength");observation.reviveHp=o.at("reviveHp");
                observation.weak=o.at("weak");observation.vulnerable=o.at("vulnerable");observation.intangible=o.at("intangible");observation.oddMushroom=o.at("oddMushroom");
                observation.paperKrane=o.at("paperKrane");observation.torii=o.at("torii");observation.tungstenRod=o.at("tungstenRod");observation.wrath=o.at("wrath");
                try {posterior=sts::filterPublicDamageBelief(posterior,observation);}catch(const std::exception &){return "silver_runic_dome_latent_damage_observation";}
            }
            if(posterior!=k.at("latentDamageMask"))return "silver_runic_dome_latent_damage_observation";
            m.latentDamageMask=posterior;
        } else if(k.contains("latentDamageMask") || k.contains("latentDamageObservations") || k.contains("latentDamageExecutions"))return "silver_runic_dome_latent_damage_schema";
        m.miscInfo=misc; m.pendingMoveRolls=pending; m.pendingDirectMoveChoice=direct?(monsterId=="Looter"?1:2):0;
        auto &inputs=m.pendingRollInputs;
        inputs.curHp=k.at("rollHp").get<int>(); inputs.maxHp=k.at("rollMaxHp").get<int>();
        inputs.knightCurHp=inputs.curHp; inputs.knightMaxHp=inputs.maxHp; inputs.knightAlive=true;
        inputs.aliveCount=1; inputs.monstersAlive=1;
        if(multi) {
            if(!integer("firstHp",0,999) || !integer("firstMaxHp",1,999) || k.at("firstHp")>k.at("firstMaxHp")
                    || !k.contains("firstAlive") || !k.at("firstAlive").is_boolean()
                    || !integer("aliveCount",newbornRoll?0:1,wire.monsterCount)) return "silver_runic_dome_history_schema";
            inputs.knightCurHp=k.at("firstHp").get<int>();inputs.knightMaxHp=k.at("firstMaxHp").get<int>();
            inputs.knightAlive=k.at("firstAlive").get<bool>();inputs.aliveCount=k.at("aliveCount").get<int>();
            inputs.monstersAlive=inputs.aliveCount;
        }
        if(multi && !k.contains("pendingAttackPredicates")) return "silver_runic_dome_predicate_schema";
        if(k.contains("pendingAttackPredicates")) {
            const auto &predicates=k.at("pendingAttackPredicates");int previous=0;
            if(!predicates.is_array() || predicates.size()>static_cast<std::size_t>(pending+direct)) return "silver_runic_dome_predicate_schema";
            for(const auto &predicate:predicates) {
                if(!predicate.is_array() || predicate.size()!=2 || !predicate[0].is_number_integer()
                        || predicate[0]<=previous || predicate[0]>pending+direct || !predicate[1].is_boolean())
                    return "silver_runic_dome_predicate_schema";
                previous=predicate[0].get<int>();m.pendingAttackPredicates.emplace_back(previous,predicate[1].get<bool>());
            }
        }
        inputs.monsterTurnNumber=std::max(1,bound?rollTurn:completed); inputs.miscInfo=misc;
        if(monsterId=="Serpent" && (!k.contains("playerConstricted") || !k.at("playerConstricted").is_boolean()))
            return "silver_runic_dome_history_schema";
        inputs.playerConstricted=k.value("playerConstricted",false);inputs.asleep=laga && k.at("publicAsleep").get<bool>();inputs.halfDead=darkling && m.halfDead;
        if(reactive) {
            if(!k.contains("pendingRollInputs") || !k.at("pendingRollInputs").is_array()
                    || k.at("pendingRollInputs").size()!=static_cast<std::size_t>(pending))
                return "silver_runic_dome_history_schema";
            bool front=true;
            for(auto r:k.at("pendingRollInputs")) {
                const bool initialRow=std::exchange(front,false) && unexecutedInitial && pending==k.at("totalRolls").get<int>();
                if(initialRow && r.is_object() && r.contains("rollGlobalTurn")) r["rollGlobalTurn"]=0;
                if(!r.is_object() || r.size()!=(bound?8:7) || !validInteger(r,"rollHp",1,999) || !validInteger(r,"rollMaxHp",1,999)
                        || r.at("rollHp")>r.at("rollMaxHp") || r.at("rollMaxHp")!=m.maxHp
                        || !validInteger(r,"firstHp",0,999) || !validInteger(r,"firstMaxHp",1,999)
                        || r.at("firstHp")>r.at("firstMaxHp") || !validInteger(r,"aliveCount",1,wire.monsterCount)
                        || !r.contains("firstAlive") || !r.at("firstAlive").is_boolean()
                        || !r.contains("playerConstricted") || !r.at("playerConstricted").is_boolean())
                    return "silver_runic_dome_history_schema";
                auto step=inputs;
                if(bound) {
                    if(!validInteger(r,"rollGlobalTurn",birthTurn,wire.turn+1))return "silver_runic_dome_history_schema";
                    step.monsterTurnNumber=std::max(1,r.at("rollGlobalTurn").get<int>());
                }
                step.curHp=r.at("rollHp").get<int>();step.maxHp=r.at("rollMaxHp").get<int>();
                step.knightCurHp=r.at("firstHp").get<int>();step.knightMaxHp=r.at("firstMaxHp").get<int>();
                step.knightAlive=r.at("firstAlive").get<bool>();step.aliveCount=r.at("aliveCount").get<int>();
                step.monstersAlive=step.aliveCount;step.playerConstricted=r.at("playerConstricted").get<bool>();
                m.pendingRollInputHistory.push_back(step);
            }
            if(pending) m.pendingRollInputs=m.pendingRollInputHistory.front();
        } else if(k.contains("pendingRollInputs") || (!dynamic && k.contains("totalRolls"))) return "silver_runic_dome_history_schema";

    }
    // Card/power/relic/potion support is validated by the generic importer.
    // Spot Weakness, including generated copies, is the only native Ironclad
    // intent query and carries an indexed public predicate above.
    bool owned=false;
    for(const auto &relic:combat.at("relics")) {
        sts::RelicId id;
        if(!parseEnumId(relic,"id",id)) return "silver_runic_dome_relic_domain";
        owned |= id==sts::RelicId::RUNIC_DOME;
    }
    if(!owned) return "silver_runic_dome_relic_domain";
    wire.intentsHidden=true;
    return {};
}

} // namespace one_combat::advisor
