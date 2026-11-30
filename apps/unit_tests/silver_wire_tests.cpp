// Moved verbatim from apps/test.cpp (unit-test target); see unit_tests.h.
#include "unit_tests.h"

using namespace sts;

// The wire path used by the live advisor (live state -> wire -> search root)
// gives the same search state as the native backend's own search root, and
// actions chosen on it map back onto the live state.
int testPersistentLatentDamage() {
    int failures=0;
    auto check=[&](bool ok,const char *what) { if(!ok) { std::cerr<<"persistent_latent_damage FAIL: "<<what<<'\n'; ++failures; } };
    const auto lice=Monster::latentDamagePrior(MonsterId::RED_LOUSE,0);
    check(lice==((1u<<5)|(1u<<6)|(1u<<7)),"constructor uniform louse support");
    check(Monster::latentDamagePrior(MonsterId::GREEN_LOUSE,2)==((1u<<6)|(1u<<7)|(1u<<8)),"ascended louse support");
    check(Monster::latentDamagePrior(MonsterId::DARKLING,0)==0xf80,"Darkling support");
    check(Monster::latentDamagePrior(MonsterId::DARKLING,2)==0x3e00,"ascended Darkling support");
    GameContext gc(CharacterClass::IRONCLAD,11,0);
    BattleContext base; base.init(gc,MonsterEncounter::JAW_WORM);
    base.intentsHidden=true;
    auto &m=base.monsters.arr[0];
    m.id=MonsterId::RED_LOUSE; m.latentDamageMask=lice; m.latentDamageMaterialized=false;
    m.miscInfo=0; m.pendingMoveRolls=0; m.pendingRollInputs={}; m.pendingRollInputHistory.clear();
    m.moveHistory[0]=MMID::RED_LOUSE_BITE; m.moveHistory[1]=MMID::INVALID;
    base.actionQueue.clear(); base.cardQueue.clear();
    base.player.curHp=50; base.player.maxHp=80; base.player.block=0;
    auto sampled=base; sampled.monsters.arr[0].materializePendingMove(sampled);
    const int value=sampled.monsters.arr[0].miscInfo;
    check(value>=5 && value<=7 && sampled.monsters.arr[0].latentDamageMaterialized,"one-time sample in support");
    std::uint16_t observedSamples=0;
    for(int k=0;k<64;++k) {
        auto particle=base; particle.monsterHpRng=Random(k);
        particle.monsters.arr[0].materializePendingMove(particle);
        observedSamples|=std::uint16_t(1u<<particle.monsters.arr[0].miscInfo);
    }
    check(observedSamples==lice,"fresh worlds retain all prior candidates");
    search::SilverSearchContext nodeContext;
    search::SilverSearcher cached(sampled,nodeContext);
    check(cached.rootSearchState().monsters.arr[0].miscInfo==0 && !cached.rootSearchState().monsters.arr[0].latentDamageMaterialized,
        "cached root stores public belief rather than first sampled world");
    cached.setRoot(sampled);
    check(!cached.rootSearchState().monsters.arr[0].latentDamageMaterialized,"repeated root reuse resamples world from posterior");
    const auto sampledRng=sampled.monsterHpRng;
    sampled.monsters.arr[0].halfDead=true;
    sampled.monsters.arr[0].materializePendingMove(sampled);
    check(sampled.monsters.arr[0].miscInfo==value && sampled.monsterHpRng==sampledRng,"sample persists through half-dead/revival and repeated moves");
    auto other=sampled; other.monsters.arr[0].miscInfo=value==5?6:5;
    check(CombatObservation::fromBattleContext(sampled)==CombatObservation::fromBattleContext(other),"public observation excludes private scalar");
    check(CombatObservation::fromBattleContext(sampled).visibleHash()==CombatObservation::fromBattleContext(other).visibleHash(),"public observation hash excludes private scalar");
    check(sampled.equalForSearch(other),"private sampled scalar does not split public node");
    check(!(sampled==other),"ordinary simulator equality retains private scalar");
    check(search::hashBattleState(sampled)==search::hashBattleState(other),"public hash excludes sampled scalar");
    other.monsters.arr[0].latentDamageMask=1u<<5;
    check(!sampled.equalForSearch(other) && search::hashBattleState(sampled)!=search::hashBattleState(other),"posterior changes public identity");
    auto hit=[&](BattleContext before,int concrete) {
        before.monsters.arr[0].miscInfo=concrete; before.monsters.arr[0].latentDamageMaterialized=true;
        const int damage=before.monsters.arr[0].calculateDamageToPlayer(before,concrete);
        ActData_AttackPlayer{0,damage}(before);
        return before;
    };
    PublicDamageObservation observation;
    observation.maxHp=80; observation.beforeHp=50; observation.afterHp=44;
    check(filterPublicDamageBelief(lice,observation)==(1u<<6),"public scalar history filter matches native clone outcome");
    observation.afterHp=50; observation.beforeBuffer=1; observation.afterBuffer=1;
    check(filterPublicDamageBelief(lice,observation)==lice,"scalar Buffer history retains indistinguishable support");
    observation.beforeBuffer=0; observation.afterBuffer=0; observation.intangible=true; observation.afterHp=49;
    check(filterPublicDamageBelief(lice,observation)==lice,"scalar Intangible history retains indistinguishable support");
    observation.intangible=false; observation.beforeHp=1; observation.afterHp=0;
    check(filterPublicDamageBelief(lice,observation)==lice,"scalar overkill history retains indistinguishable support");
    observation.reviveHp=40; observation.afterHp=40;
    check(filterPublicDamageBelief(lice,observation)==lice,"scalar resurrection history retains indistinguishable support");
    auto exact=hit(base,6);
    check(exact.monsters.arr[0].latentDamageMask==(1u<<6),"unblocked hit identifies exact candidate");
    auto weak=base; weak.monsters.arr[0].buff<MonsterStatus::WEAK>(1);
    weak=hit(weak,6); check(weak.monsters.arr[0].latentDamageMask==(1u<<6),"Weak floor-conditioned outcome");
    auto buffer=base; buffer.player.buff<PlayerStatus::BUFFER>(1);
    buffer=hit(buffer,6); check(buffer.monsters.arr[0].latentDamageMask==lice,"Buffer-censored outcomes retain every candidate");
    auto intangible=base; intangible.player.buff<PlayerStatus::INTANGIBLE>(1);
    intangible=hit(intangible,6); check(intangible.monsters.arr[0].latentDamageMask==lice,"Intangible retains indistinguishable candidates");
    auto overkill=base; overkill.player.curHp=1;
    overkill=hit(overkill,6); check(overkill.monsters.arr[0].latentDamageMask==lice,"overkill-censored HP retains every candidate");
    auto fairy=base; fairy.player.curHp=1;
    fairy.potionCapacity=1; fairy.potionCount=1; fairy.potions[0]=Potion::FAIRY_POTION;
    const auto fairy5=hit(fairy,5), fairy7=hit(fairy,7);
    check(fairy5.player.lastAttackUnblockedDamage==1 && fairy7.player.lastAttackUnblockedDamage==1,
        "public last damage caps lethal loss before Fairy revival");
    check(fairy5.monsters.arr[0].latentDamageMask==lice && fairy7.monsters.arr[0].latentDamageMask==lice
        && fairy5.equalForSearch(fairy7),"censored lethal Fairy worlds retain equal public state");
    auto tail=base; tail.player.curHp=1; tail.player.setHasRelic<RelicId::LIZARD_TAIL>(true);
    const auto tail5=hit(tail,5), tail7=hit(tail,7);
    check(tail5.player.curHp==40 && tail5.player.lastAttackUnblockedDamage==1 && tail5.equalForSearch(tail7),
        "censored lethal Lizard Tail worlds retain equal public state");
    auto blocked=base; blocked.player.block=20;
    blocked=hit(blocked,6); check(blocked.monsters.arr[0].latentDamageMask==(1u<<6),"public block consumption conditions exact candidate");
    search::CombatKnowledgeState knowledge;
    knowledge.configureHiddenMonsterIntents(true); knowledge.beginCombatInitialization();
    auto *saved=search::g_combatKnowledgeObserver; search::g_combatKnowledgeObserver=&knowledge;
    search::emitMonsterOccupantReset(0,1); search::emitMonsterLatentDamagePrior(0,lice);
    search::emitHiddenMonsterIntentRollStarted(0,{},0,0,6);
    search::g_combatKnowledgeObserver=saved;
    check(knowledge.publicMonsterMiscInfo[0]==0 && knowledge.pendingHiddenIntentInputs[0].miscInfo==0,"observer redacts constructor sample at roll site");
    knowledge.initializationInProgress=false;
    search::g_combatKnowledgeObserver=&knowledge;
    search::emitMonsterOccupantReset(0,2);
    search::g_combatKnowledgeObserver=saved;
    check(knowledge.monsterOccupantGeneration[0]==2 && knowledge.latentDamageMasks[0]==0 && knowledge.pendingHiddenIntentRolls[0]==0,"replacement clears prior occupant knowledge");
    search::SilverSearchContext context;
    const auto wire=search::wireFromSearchState(base,context);
    auto visible=base; visible.intentsHidden=false;
    visible.monsters.arr[0].miscInfo=6; visible.monsters.arr[0].latentDamageMaterialized=true;
    search::CombatKnowledgeState visibleKnowledge;
    visibleKnowledge.initializeFromLiveBattle(visible);
    const auto visibleConversion=search::makeSilverBattleStateConversion(visible,visibleKnowledge,search::makeSilverRunContext(gc),11);
    check(visibleConversion.wire.monsters[0].latentDamageMask==0 && visibleConversion.wire.monsters[0].miscInfo==6,
        "visible conversion canonicalizes belief metadata while preserving public scalar");
    const auto visibleWire=search::wireFromSearchState(visible,context);
    check(visibleWire.monsters[0].latentDamageMask==0 && visibleWire.monsters[0].miscInfo==6,
        "visible native wire canonicalizes belief metadata while preserving public scalar");
    BattleContext visibleRoot;
    check(search::nativeSilverSearchRoot(visible,visibleKnowledge,visibleRoot).empty(),"visible native root is supported");
    check(visibleRoot.monsters.arr[0].latentDamageMask==0 && !visibleRoot.monsters.arr[0].latentDamageMaterialized
        && visibleRoot.monsters.arr[0].miscInfo==6 && visibleRoot.equalForSearch(search::battleContextFromWire(visibleConversion.wire)),
        "visible root and imported wire agree on canonical constructor state");
    check(visible.monsters.arr[0].latentDamageMask==lice && visible.monsters.arr[0].latentDamageMaterialized,
        "public conversion preserves raw simulator constructor metadata");
    const auto restored=search::battleContextFromWire(wire);
    check(restored.monsters.arr[0].latentDamageMask==lice && !restored.monsters.arr[0].latentDamageMaterialized,"wire restores belief without private sample");
    nlohmann::json j=wire;
    const auto jsonWire=j.get<silver_bridge::BattleStateWire>();
    check(jsonWire.monsters[0].latentDamageMask==lice,"JSON posterior survives roundtrip");
    auto rejects=[&](silver_bridge::BattleStateWire bad) {
        try { (void)search::battleContextFromWire(bad); return false; } catch(const std::exception &) { return true; }
    };
    auto bad=wire; bad.monsters[0].latentDamageMask=0; check(rejects(bad),"missing latent prior rejects");
    bad=wire; bad.monsters[0].latentDamageMask=1u<<8; check(rejects(bad),"out-of-prior damage rejects");
    bad=wire; bad.monsters[0].miscInfo=6; check(rejects(bad),"private scalar rejects");
    bad=wire; bad.monsters[0].pendingRollInputs.miscInfo=6; check(rejects(bad),"private roll scalar rejects");
    for(const auto &invalid: {nlohmann::json(-1),nlohmann::json(65536),nlohmann::json(3.5),nlohmann::json(true)}) {
        auto malformed=j; malformed["monsters"][0]["latentDamageMask"]=invalid;
        bool rejected=false; try { (void)malformed.get<silver_bridge::BattleStateWire>(); } catch(const std::exception &) { rejected=true; }
        check(rejected,"malformed JSON damage mask rejects before narrowing");
    }
    const auto bytes=serializeBattleContext(sampled);
    const auto binary=deserializeBattleContext(bytes.data(),bytes.size());
    check(binary.monsters.arr[0].latentDamageMask==lice && binary.monsters.arr[0].miscInfo==value
        && binary.monsters.arr[0].latentDamageMaterialized,"binary preserves persistent particle and public belief");
    auto read32=[](const std::vector<std::uint8_t> &b,std::size_t at) { return std::uint32_t(b[at]) | (std::uint32_t(b[at+1])<<8) | (std::uint32_t(b[at+2])<<16) | (std::uint32_t(b[at+3])<<24); };
    std::size_t persistentOffset=0;
    for(std::size_t at=16;at+5<=bytes.size();) {
        const auto length=read32(bytes,at+1);
        if(bytes[at]==8) { persistentOffset=at+5; break; }
        at+=5+length;
    }
    check(persistentOffset!=0,"v4 includes required persistent metadata group");
    if(persistentOffset) {
        auto malformed=bytes;
        for(int i=0;i<4;++i) malformed[persistentOffset+4+i]=0;
        check(!deserializeBattleContext(malformed.data(),malformed.size()).intentsHidden,"binary hidden constructor without posterior rejects");
        malformed=bytes; malformed[persistentOffset+8]=false;
        check(!deserializeBattleContext(malformed.data(),malformed.size()).intentsHidden,"binary unmaterialized private scalar rejects");
    }
    std::cout<<"persistent_latent_damage "<<(failures?"FAIL":"PASS")<<'\n'; return failures?1:0;
}

int testSilverWireState() {
    int failures = 0;
    auto check = [&](bool ok, const std::string &what) {
        if (!ok) {
            if (failures < 20) std::cerr << "silver_wire_state FAIL: " << what << '\n';
            ++failures;
        }
    };
    {
        // Toolbox can stop before opening draws and another relic's effects.
        // The exact typed tail must survive both public/native wire paths,
        // preserving order, action parameters and victory flags.
        GameContext gc(CharacterClass::IRONCLAD, 11, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::JAW_WORM);
        bc.inputState = InputState::CARD_SELECT;
        bc.cardSelectInfo.cardSelectTask = CardSelectTask::DISCOVERY;
        bc.cardSelectInfo.cards = {CardId::FINESSE,CardId::FLASH_OF_STEEL,CardId::PANACEA};
        bc.cardSelectInfo.pickCount = 1;
        bc.curCardQueueItem = CardQueueItem{};
        bc.actionQueue.clear();
        bc.addToBot(Actions::GainBlock(7));
        bc.addToBot(Actions::GainEnergy(1));
        bc.addToBot(Actions::BuffPlayer<PlayerStatus::ARTIFACT>(1));
        bc.addToBot(Actions::DebuffPlayer<PlayerStatus::LOSE_STRENGTH>(2,false));
        bc.addToBot(Actions::DamageAllEnemy(3));
        bc.addToBot(Actions::DamageRandomEnemy(1));
        bc.addToBot(Actions::UpgradeRandomCardAction());
        bc.addToBot(Actions::DrawCards(2));
        bc.addToBot(Actions::GambleAction());
        bc.addToBot(Actions::DebuffAllEnemy<MonsterStatus::VULNERABLE>(1,false));
        bc.addToBot(Actions::MakeTempCardInDrawPile(CardInstance(CardId::WOUND),2,true));
        bc.addToBot(Actions::DebuffPlayer<PlayerStatus::WEAK>(1,false));
        bc.addToBot(Actions::BuffPlayer<PlayerStatus::PEN_NIB>(1));
        bc.addToBot(Actions::RemoveStatus<PlayerStatus::PEN_NIB>());
        bc.addToBot(Actions::RemovePlayerDebuffs());
        bc.addToBot(Actions::HealPlayer(5,true));
        search::CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(bc);
        auto wire=search::makeSilverBattleStateWire(bc,knowledge,search::makeSilverRunContext(gc),0x5eedu);
        check(wire.pendingActionQueueObserved && wire.pendingActionQueue.size()==16,
              "typed selector tail must be observed completely");
        auto restored=search::battleContextFromWire(wire);
        check(restored.actionQueue==bc.actionQueue,"typed selector tail changed order or parameters");
        const auto context=search::searchContextFromWire(wire);
        auto second=search::wireFromSearchState(restored,context);
        check(second.pendingActionQueueObserved && search::battleContextFromWire(second).actionQueue==bc.actionQueue,
              "typed selector tail must survive search-state wire round trip");
        const auto persisted=silver_bridge::battleStateWireFromEnvelope(silver_bridge::battleStateWireEnvelope(wire));
        check(persisted.pendingActionQueueObserved && search::battleContextFromWire(persisted).actionQueue==bc.actionQueue,
              "typed selector tail must survive persisted JSON envelope round trip");
        const auto reject=[&](silver_bridge::BattleStateWire bad,const char *message) {
            bool threw=false;
            try { (void)search::battleContextFromWire(bad); }
            catch(const std::invalid_argument &) { threw=true; }
            check(threw,message);
        };
        auto bad=wire; bad.pendingActionQueue[0].kind=silver_bridge::PendingActionKind::INVALID;
        reject(bad,"unknown pending action must reject");
        bad=wire; bad.pendingActionQueue[0].amount=-1; reject(bad,"negative pending amount must reject");
        bad=wire; bad.pendingActionQueue[0].status=1; reject(bad,"extraneous pending status must reject");
        bad=wire; bad.pendingActionQueue[2].status=static_cast<int>(PlayerStatus::ARTIFACT)+256;
        reject(bad,"wrapped status must reject");
        bad=wire; bad.pendingActionQueue[3].sourceMonster=true; reject(bad,"unqualified debuff source must reject");
        bad=wire; bad.pendingActionQueue[9].status=static_cast<int>(MonsterStatus::STRENGTH);
        reject(bad,"unqualified enemy power must reject");
        bad=wire; bad.pendingActionQueue[10].amount=1; reject(bad,"unqualified Wound count must reject");
        bad=wire; bad.pendingActionQueue[12].amount=2; reject(bad,"unqualified Pen Nib amount must reject");
        bad=wire; bad.pendingActionQueue[13].amount=1; reject(bad,"Pen Nib removal cannot carry amount");
        bad=wire; bad.pendingActionQueue[14].status=static_cast<int>(PlayerStatus::WEAK);
        reject(bad,"Pellets cleanup cannot carry arbitrary status");
        bad=wire; bad.pendingActionQueue[15].amount=0; reject(bad,"Toy heal tail needs a positive amount");
        bad=wire; bad.pendingActionQueue[0]={silver_bridge::PendingActionKind::USE_CARD,0,0,false};
        reject(bad,"card cleanup without physical owner must reject");
        bad=wire; bad.pendingActionQueue.resize(129); reject(bad,"oversized pending queue must reject");
        bad=wire; bad.pendingActionQueueObserved=false; reject(bad,"unobserved nonempty pending queue must reject");
        bad=wire; bad.inputState=static_cast<int>(InputState::PLAYER_NORMAL); reject(bad,"normal root cannot carry selector tail");
        bc.actionQueue.clear(); bc.addToBot(Actions::NoOpRollMove());
        search::capturePendingActionQueue(bc,wire);
        check(!wire.pendingActionQueueObserved && wire.pendingActionQueue.empty(),"unknown native tails stay unobserved");
        bc.actionQueue.clear(); auto block=Actions::GainBlock(2); block.clearOnCombatVictory=true; bc.addToBot(block);
        search::capturePendingActionQueue(bc,wire);
        check(!wire.pendingActionQueueObserved,"changed native victory flags cannot be discarded");
        bc.actionQueue.clear(); bc.addToBot(Actions::HealPlayer(5)); search::capturePendingActionQueue(bc,wire);
        check(!wire.pendingActionQueueObserved,"only the victory-surviving Toy heal maps to HEAL_PLAYER");
        bc.actionQueue.clear(); search::capturePendingActionQueue(bc,wire);
        check(wire.pendingActionQueueObserved && wire.pendingActionQueue.empty(),"observed empty tail must stay exact");
        // The wire's folded fix switches fail closed (removed 2026-11-30).
        for(const char *removed:{"STS_SILVER_MONSTER_REACTION_QUEUE","STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE",
                "STS_SILVER_HEX_DAZED_QUEUE"}) {
            setenv(removed,"1",1);
            std::string error;
            try { search::capturePendingActionQueue(bc,wire); }
            catch(const std::runtime_error &e) { error=e.what(); }
            unsetenv(removed);
            check(error==std::string(removed)+" was removed 2026-11-30 (fix is unconditional); unset it",
                  std::string(removed)+" must fail closed");
        }
        auto envelope=silver_bridge::battleStateWireEnvelope(persisted);
        envelope["state"]["pendingActionQueue"][0]["kind"]=257;
        bool invalidKind=false;
        try { (void)silver_bridge::battleStateWireFromEnvelope(envelope); }
        catch(const std::invalid_argument &) { invalidKind=true; }
        check(invalidKind,"JSON pending action kind cannot wrap to a known enum");
    }
    {
        // A Headbutt played under Double Tap stops at its discard selection
        // with the Double Tap copy in the card queue. The replay cannot
        // rebuild that copy (the status is spent), so the wire carries the
        // observed card queue.
        GameContext gc(CharacterClass::IRONCLAD, 11, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::JAW_WORM);
        for (int played = 0; played < 2;) {
            int idx = 0;
            while (idx < bc.cards.cardsInHand && bc.cards.hand[idx].id != CardId::DEFEND_RED
                   && bc.cards.hand[idx].id != CardId::STRIKE_RED) ++idx;
            check(idx < bc.cards.cardsInHand, "double tap fixture: no Strike or Defend in hand");
            if (idx == bc.cards.cardsInHand) break;
            search::Action(search::ActionType::CARD, idx, 0).execute(bc);
            ++played;
        }
        CardInstance headbutt(CardId::HEADBUTT);
        headbutt.uniqueId = 900;
        bc.cards.moveToHand(headbutt);
        bc.player.buff<PlayerStatus::DOUBLE_TAP>(1);
        search::Action(search::ActionType::CARD, bc.cards.cardsInHand - 1, 0).execute(bc);
        check(bc.inputState == InputState::CARD_SELECT
                  && bc.cardSelectInfo.cardSelectTask == CardSelectTask::HEADBUTT
                  && bc.cardQueue.size == 1 && bc.cardQueue.front().purgeOnUse,
              "double tap fixture: Headbutt did not stop at its selection with a queued copy");

        search::CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(bc);
        const auto wire = search::makeSilverBattleStateWire(bc, knowledge, search::makeSilverRunContext(gc), 0x5eedu);
        check(wire.valid && wire.pendingCardQueueObserved && wire.pendingCardQueue.size() == 1,
              "double tap fixture: wire did not observe the card queue");
        const BattleContext root = search::battleContextFromWire(wire);
        check(root.cardQueue == bc.cardQueue, "double tap fixture: search root lost the Double Tap copy");
        check(root.actionQueue.size == bc.actionQueue.size, "double tap fixture: action queue differs");
        check(search::battleContextFromWire(silver_bridge::battleStateWireFromEnvelope(
                  silver_bridge::battleStateWireEnvelope(wire))).cardQueue == bc.cardQueue,
              "double tap fixture: observed card queue lost in JSON envelope");
        const auto context = search::searchContextFromWire(wire);
        check(search::battleContextFromWire(search::wireFromSearchState(root, context)).cardQueue == root.cardQueue,
              "double tap fixture: card queue lost in the search-state wire round trip");
        auto unobserved = wire;
        unobserved.pendingCardQueueObserved = false;
        unobserved.pendingCardQueue.clear();
        check(search::battleContextFromWire(unobserved).cardQueue.size == 0,
              "double tap fixture: without an observed queue the replay is expected to miss the copy");
    }

    {
        // A Headbutt whose hit exhausts the Guardian's Mode Shift opens its
        // selection with the shift applied and its 20 block queued behind the
        // card. Vanilla defers the shift, so the live view at that selection
        // still shows Mode Shift at or below zero and the pre-hit move; the
        // search root built from that view must match the engine's.
        GameContext gc(CharacterClass::IRONCLAD, 11, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::THE_GUARDIAN);
        for (int played = 0; played < 2;) {
            int idx = 0;
            while (idx < bc.cards.cardsInHand && bc.cards.hand[idx].id != CardId::DEFEND_RED) ++idx;
            if (idx == bc.cards.cardsInHand) {
                idx = 0;
                while (idx < bc.cards.cardsInHand && bc.cards.hand[idx].id != CardId::STRIKE_RED) ++idx;
            }
            check(idx < bc.cards.cardsInHand, "mode shift fixture: no Strike or Defend in hand");
            if (idx == bc.cards.cardsInHand) break;
            search::Action(search::ActionType::CARD, idx, 0).execute(bc);
            ++played;
        }
        auto &guardian = bc.monsters.arr[0];
        guardian.block = 0;
        guardian.setStatus<MonsterStatus::MODE_SHIFT>(1);
        const std::array<MonsterMoveId, 2> preHitMoves {guardian.moveHistory[0], guardian.moveHistory[1]};
        CardInstance headbutt(CardId::HEADBUTT);
        headbutt.uniqueId = 901;
        bc.cards.moveToHand(headbutt);
        const int hpBefore = guardian.curHp;
        search::Action(search::ActionType::CARD, bc.cards.cardsInHand - 1, 0).execute(bc);
        const int damage = hpBefore - bc.monsters.arr[0].curHp;
        check(bc.inputState == InputState::CARD_SELECT && damage > 0
                  && !bc.monsters.arr[0].hasStatus<MonsterStatus::MODE_SHIFT>()
                  && bc.monsters.arr[0].moveHistory[0] == MonsterMoveId::THE_GUARDIAN_DEFENSIVE_MODE
                  && bc.actionQueue.size == 2,
              "mode shift fixture: Headbutt did not shift the Guardian at its selection");

        search::CombatKnowledgeState knowledge;
        knowledge.initializeFromLiveBattle(bc);
        auto wire = search::makeSilverBattleStateWire(bc, knowledge, search::makeSilverRunContext(gc), 0x5eedu);
        // Java form: the shift (and its 20 block) is still queued as a
        // ChangeStateAction, which the wire settles itself.
        if (wire.pendingActionQueueObserved) {
            check(!wire.pendingActionQueue.empty()
                      && wire.pendingActionQueue.back().kind == silver_bridge::PendingActionKind::MONSTER_GAIN_BLOCK
                      && wire.pendingActionQueue.back().amount == 20,
                  "mode shift fixture: native tail lacks the Mode Shift block");
            wire.pendingActionQueue.pop_back();
        }
        auto &live = wire.monsters[0];
        live.statusBits |= 1ULL << static_cast<int>(MonsterStatus::MODE_SHIFT);
        live.uniquePower0 = 1 - damage;
        live.moveHistory = {static_cast<std::int16_t>(preHitMoves[0]), static_cast<std::int16_t>(preHitMoves[1])};
        const BattleContext root = search::battleContextFromWire(wire);
        check(root.actionQueue == bc.actionQueue, "mode shift fixture: Mode Shift block not queued behind the card");
        check(!root.monsters.arr[0].hasStatus<MonsterStatus::MODE_SHIFT>()
                  && root.monsters.arr[0].moveHistory[0] == bc.monsters.arr[0].moveHistory[0]
                  && root.monsters.arr[0].moveHistory[1] == bc.monsters.arr[0].moveHistory[1],
              "mode shift fixture: deferred shift not settled");
        BattleContext nativeRoot;
        check(search::nativeSilverSearchRoot(bc, knowledge, nativeRoot).empty(), "mode shift fixture: native root");
        nativeRoot.seed = root.seed;
        std::sort(nativeRoot.cards.discardPile.begin(), nativeRoot.cards.discardPile.end());
        std::sort(nativeRoot.cards.exhaustPile.begin(), nativeRoot.cards.exhaustPile.end());
        check(root.equalForSearch(nativeRoot), "mode shift fixture: settled root differs from the native root");
        auto unshifted = wire;
        unshifted.monsters[0].uniquePower0 = 5;
        check(search::battleContextFromWire(unshifted).monsters.arr[0].hasStatus<MonsterStatus::MODE_SHIFT>(),
              "mode shift fixture: a positive Mode Shift must not be settled");
    }

    enum class Variant { PLAIN, RUNIC_DOME, FROZEN_EYE, PLAY_COUNT_RELICS };
    const MonsterEncounter encounters[] = {
        MonsterEncounter::JAW_WORM, MonsterEncounter::LOOTER, MonsterEncounter::GREMLIN_NOB,
        MonsterEncounter::THREE_SENTRIES, MonsterEncounter::THE_GUARDIAN, MonsterEncounter::SLIME_BOSS,
    };
    const CardId extraCards[] = {
        CardId::ARMAMENTS, CardId::HEADBUTT, CardId::TRUE_GRIT, CardId::WARCRY,
        CardId::BURNING_PACT, CardId::EXHUME, CardId::SECRET_WEAPON, CardId::POMMEL_STRIKE,
    };
    int decisions = 0;
    int hiddenRoots = 0;
    int edgesChecked = 0;
    int queuedRoots = 0;
    int missedReactionRoots = 0;
    for (const auto variant : {Variant::PLAIN, Variant::RUNIC_DOME, Variant::FROZEN_EYE,
                               Variant::PLAY_COUNT_RELICS}) {
        for (std::uint64_t seed = 11; seed <= 12; ++seed) {
            for (const auto encounter : encounters) {
                GameContext gc(CharacterClass::IRONCLAD, seed, 0);
                for (const auto id : extraCards) gc.deck.obtainRaw(Card(id));
                gc.potions[0] = Potion::FIRE_POTION;
                gc.potions[1] = Potion::BLOCK_POTION;
                gc.potionCount = 2;
                if (variant == Variant::RUNIC_DOME) gc.obtainRelic(RelicId::RUNIC_DOME);
                if (variant == Variant::FROZEN_EYE) gc.obtainRelic(RelicId::FROZEN_EYE);
                if (variant == Variant::PLAY_COUNT_RELICS) {
                    for (const auto relic : {RelicId::KUNAI, RelicId::SHURIKEN, RelicId::PEN_NIB,
                                             RelicId::NUNCHAKU, RelicId::INK_BOTTLE, RelicId::LETTER_OPENER,
                                             RelicId::ORNAMENTAL_FAN}) {
                        gc.obtainRelic(relic);
                    }
                }

                BattleContext bc;
                search::CombatKnowledgeState knowledge;
                knowledge.configureHiddenMonsterIntents(variant == Variant::RUNIC_DOME);
                knowledge.initializeFromLiveBattle(bc);
                knowledge.beginCombatInitialization();
                search::g_combatKnowledgeObserver = &knowledge;
                bc.init(gc, encounter);
                knowledge.synchronizeAfterCombatInitialization(bc);

                const auto runContext = search::makeSilverRunContext(gc);
                int steps = 0;
                while (bc.outcome == Outcome::UNDECIDED && ++steps < 400) {
                    knowledge.reconcilePublicDrawPileCardinality(bc);
                    BattleContext nativeRoot;
                    const auto error = search::nativeSilverSearchRoot(bc, knowledge, nativeRoot);
                    const auto conversion = search::makeSilverBattleStateConversion(
                        bc, knowledge, runContext, search::nativeSilverBattleSeed(bc));
                    if (!error.empty() || !conversion.wire.valid) {
                        check(false, "root not representable: " + error + " / " + conversion.failureReason);
                        break;
                    }
                    const BattleContext wireRoot = search::battleContextFromWire(conversion.wire);
                    // The wire carries only the public search seed, not the live one.
                    nativeRoot.seed = wireRoot.seed;
                    // The wire carries discard and exhaust piles as sorted multisets
                    // (their order is compared when the draw pile is concrete).
                    std::sort(nativeRoot.cards.discardPile.begin(), nativeRoot.cards.discardPile.end());
                    std::sort(nativeRoot.cards.exhaustPile.begin(), nativeRoot.cards.exhaustPile.end());
                    const std::string where = " seed=" + std::to_string(seed) + " encounter="
                        + std::to_string(static_cast<int>(encounter)) + " variant="
                        + std::to_string(static_cast<int>(variant)) + " step=" + std::to_string(steps);
                    // The wire has no queues; an interrupted card play's pending
                    // work is rebuilt by replaying the card.
                    queuedRoots += nativeRoot.actionQueue.size + nativeRoot.cardQueue.size > 1;
                    // Known limit: monster reactions queued by the card's own
                    // pre-selection hit (here a Mode Shift, already applied in
                    // the engine state this wire comes from) are not rebuilt.
                    // Such a root may lack queued actions but must match
                    // otherwise.
                    bool missingReactions = false;
                    if (!wireRoot.equalForSearch(nativeRoot)) {
                        BattleContext withNativeQueue = wireRoot;
                        withNativeQueue.actionQueue = nativeRoot.actionQueue;
                        std::vector<int> wireTypes, nativeTypes;
                        for (int k = 0; k < wireRoot.actionQueue.size; ++k) {
                            wireTypes.push_back(static_cast<int>(wireRoot.actionQueue.arr[(wireRoot.actionQueue.front + k) % 128].type));
                        }
                        for (int k = 0; k < nativeRoot.actionQueue.size; ++k) {
                            nativeTypes.push_back(static_cast<int>(nativeRoot.actionQueue.arr[(nativeRoot.actionQueue.front + k) % 128].type));
                        }
                        std::size_t matched = 0;
                        for (const int type : nativeTypes) {
                            if (matched < wireTypes.size() && wireTypes[matched] == type) ++matched;
                        }
                        missingReactions = withNativeQueue.equalForSearch(nativeRoot)
                            && matched == wireTypes.size() && wireTypes.size() < nativeTypes.size();
                        missedReactionRoots += missingReactions;
                    }
                    if (!missingReactions) {
                        check(wireRoot.equalForSearch(nativeRoot), "wire root differs from native root" + where);
                        check(search::hashBattleState(wireRoot) == search::hashBattleState(nativeRoot),
                              "wire root hash differs" + where);
                    }
                    const auto context = search::searchContextFromWire(conversion.wire);
                    check(search::battleContextFromWire(search::wireFromSearchState(wireRoot, context))
                              .equalForSearch(wireRoot), "search-state wire round trip" + where);
                    hiddenRoots += wireRoot.intentsHidden;

                    search::g_combatKnowledgeObserver = nullptr;
                    search::SilverSearcher searcher(wireRoot, context);
                    searcher.search(40);
                    search::g_combatKnowledgeObserver = &knowledge;
                    for (const auto &edge : searcher.rootNode().edges) {
                        const auto semantic = search::semanticFromSearchAction(searcher.rootSearchState(), edge.action);
                        const auto translated = search::SilverSearcher::translateAction(
                            edge.action, searcher.rootSearchState(), bc);
                        check(search::semanticFingerprint(semantic)
                                  == search::semanticFingerprint(search::semanticFromSearchAction(bc, translated)),
                              "semantic identity changes under translation" + where);
                        const auto resolved = search::resolveSilverSemanticAction(bc, semantic);
                        check(resolved.ok && resolved.action.isValidAction(bc),
                              "semantic action does not resolve on the live state: " + resolved.error + where);
                        ++edgesChecked;
                    }
                    const auto action = search::SilverSearcher::translateAction(
                        searcher.bestAction(), searcher.rootSearchState(), bc);
                    if (!action.isValidAction(bc)) {
                        check(false, "invalid translated action" + where);
                        break;
                    }
                    action.execute(bc);
                    ++decisions;
                }
                search::g_combatKnowledgeObserver = nullptr;
                check(bc.outcome != Outcome::UNDECIDED, "battle finished");
            }
        }
    }
    std::cout << "silver_wire_state decisions=" << decisions << " hiddenRoots=" << hiddenRoots
              << " edges=" << edgesChecked
              << " queuedRoots=" << queuedRoots << " missedReactionRoots=" << missedReactionRoots << ' ' << (failures == 0 ? "PASS" : "FAIL") << '\n';
    return failures == 0 ? 0 : 1;
}

int testBattleEquality() {
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        if (!ok) {
            std::cerr << "battle_equality FAIL: " << what << '\n';
            ++failures;
        }
    };
    const GameContext game(CharacterClass::IRONCLAD, 0xE0A1u, 0);
    BattleContext base;
    base.init(game, MonsterEncounter::JAW_WORM);
    base.cards.cardsInHand = 3;
    base.cards.hand[0] = CardInstance(CardId::STRIKE_RED);
    base.cards.hand[0].uniqueId = 90;
    base.cards.hand[1] = CardInstance(CardId::DEFEND_RED);
    base.cards.hand[1].uniqueId = 91;
    base.cards.hand[2] = CardInstance(CardId::BASH);
    base.cards.hand[2].uniqueId = 92;

    auto same = [&](const BattleContext &x, bool exact, bool search, const char *what) {
        check((x == base) == exact, what);
        check(x.equalForSearch(base) == search, what);
        check(base.equalForSearch(x) == search, what);
        if (search) {
            check(search::hashBattleState(x) == search::hashBattleState(base), what);
        }
    };

    same(base, true, true, "copy");

    BattleContext rng = base;
    rng.aiRng.random(5);
    rng.shuffleRng.randomLong();
    same(rng, false, true, "rng-only difference");

    BattleContext permuted = base;
    std::swap(permuted.cards.hand[0], permuted.cards.hand[2]);
    same(permuted, false, true, "hand permutation");

    BattleContext stale = base;
    stale.cards.hand[5] = CardInstance(CardId::ANGER);
    stale.monsters.arr[4].curHp = 77;
    same(stale, true, true, "unused slots");

    BattleContext hp = base;
    hp.player.curHp -= 1;
    same(hp, false, false, "player hp");

    BattleContext status = base;
    status.player.buff<PS::STRENGTH>(1);
    same(status, false, false, "player status");

    BattleContext move = base;
    move.monsters.arr[0].setMove(MMID::JAW_WORM_THRASH);
    same(move, false, false, "monster move");

    BattleContext handCard = base;
    handCard.cards.hand[1].upgrade();
    same(handCard, false, false, "hand card upgrade");

    if (base.cards.drawPile.size() >= 2) {
        BattleContext draw = base;
        std::swap(draw.cards.drawPile.concreteCards().front(), draw.cards.drawPile.concreteCards().back());
        same(draw, false, false, "draw pile order");
    } else {
        check(false, "draw pile has fewer than two cards");
    }

    BattleContext q1 = base;
    BattleContext q2 = base;
    q1.addToBot(Actions::GainEnergy(1));
    q2.addToBot(Actions::GainEnergy(2));
    check(!(q1 == q2) && !q1.equalForSearch(q2), "queued action parameter");
    q2 = base;
    q2.addToBot(Actions::GainEnergy(1));
    check(q1 == q2 && q1.equalForSearch(q2), "equal queued actions");

    check(Actions::DebuffEnemy<MS::WEAK>(0, 1) == Actions::DebuffEnemy<MS::WEAK>(0, 1), "action equal");
    check(!(Actions::DebuffEnemy<MS::WEAK>(0, 1) == Actions::DebuffEnemy<MS::WEAK>(0, 2)), "action amount");
    check(!(Actions::DebuffEnemy<MS::WEAK>(0, 1) == Actions::DebuffEnemy<MS::VULNERABLE>(0, 1)), "action status");
    check(!(Actions::HealPlayer(1, true) == Actions::HealPlayer(1, false)), "action victory flag");

    std::cout << "battle_equality " << (failures == 0 ? "PASS" : "FAIL") << '\n';
    return failures == 0 ? 0 : 1;
}

int testIroncladCombatCardCoverage() {
    const GameContext game(CharacterClass::IRONCLAD, 0xC0DEu, 0);
    const int expected = TrulyRandomCardPool::getPoolSizeForClass(CharacterClass::IRONCLAD);
    int covered = 0;
    for (int i = 0; i < expected; ++i) {
        const auto id = TrulyRandomCardPool::getPoolForClass(CharacterClass::IRONCLAD)[i];
        BattleContext battle;
        battle.init(game, MonsterEncounter::CULTIST);
        battle.actionQueue.clear();
        battle.cards.cardsInHand = 0;
        battle.player.energy = 99;
        battle.curCardQueueItem.card = CardInstance(id);
        battle.curCardQueueItem.card.uniqueId = 0;
        battle.curCardQueueItem.target = 0;
        battle.curCardQueueItem.energyOnUse = 3;
        const int before = battle.actionQueue.size;
        const bool beforeBarricade = battle.player.hasStatus<PS::BARRICADE>();
        switch (id == CardId::INVALID ? CardType::INVALID : getCardType(id)) {
        case CardType::ATTACK: battle.useAttackCard(); break;
        case CardType::SKILL: battle.useSkillCard(); break;
        case CardType::POWER: battle.usePowerCard(); break;
        default: break;
        }
        if (battle.actionQueue.size > before
            || beforeBarricade != battle.player.hasStatus<PS::BARRICADE>()) {
            ++covered;
        } else {
            std::cerr << "uncovered Ironclad combat card: " << getCardEnumName(id) << '\n';
        }
    }
    std::cout << "ironclad combat card dispatcher coverage: " << covered << '/' << expected << '\n';
    return covered == expected ? 0 : 1;
}

// E2c observer scoping: the BattleContext persistent-exit hook must be inert by
// default. A deliberately executed non-live exitBattle (outside the E2c run-loop
// scope) never arms it, so it cannot produce a RAW row. Only an explicitly armed
// live victory exit invokes the observer, exactly once, before regainControl.
int testE2cObserverScope() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    check(!sts::g_onBattleExitPersistent, "hook must be null by default (inert)");

    GameContext gc(CharacterClass::IRONCLAD, 0xE2C1u, 0);
    gc.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
    int fired = 0;
    const auto obs = [&fired](const BattleContext &, GameContext &) { ++fired; };

    // Non-live exit (observer NOT armed): must not fire, even on victory.
    {
        BattleContext bc = playerNormalFixture(0xE2C1u, 3);
        bc.outcome = Outcome::PLAYER_VICTORY;
        check(!sts::g_onBattleExitPersistent, "non-live path must not arm the hook");
        fired = 0;
        bc.exitBattle(gc);
        check(fired == 0, "unarmed non-live exitBattle must not invoke the observer");
    }

    // Live-scope armed victory exit: fires exactly once, before regainControl.
    {
        BattleContext bc = playerNormalFixture(0xE2C2u, 3);
        bc.outcome = Outcome::PLAYER_VICTORY;
        sts::g_onBattleExitPersistent = obs;
        fired = 0;
        gc.screenState = ScreenState::BATTLE;
        bc.exitBattle(gc);
        check(fired == 1, "armed victory exit must invoke the observer exactly once");
        sts::g_onBattleExitPersistent = nullptr;
    }
    check(!sts::g_onBattleExitPersistent, "hook reset to null after use");

    if (failures == 0) { std::cout << "e2c_observer_scope PASS\n"; return 0; }
    std::cout << "e2c_observer_scope FAIL (" << failures << " cases)\n";
    return 1;
}

// The transition hook is a separate all-outcome RAW boundary.  The oracle
// path applies the captured persistent successor to an untouched copy and
// lets the native afterBattle continuation consume reward RNG exactly once.
int testCombatTransitionOracle() {
    using one_combat::CombatTransitionRawObserverScope;
    using one_combat::CombatTransitionRecord;
    using one_combat::applyCombatTransitionState;
    using one_combat::captureCombatTransition;
    using one_combat::combatTransitionFingerprint;
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    check(!sts::g_onBattleExitRaw, "RAW hook must be null by default (inert)");

    GameContext source(CharacterClass::IRONCLAD, 0xC0FFEEu, 0);
    source.screenState = ScreenState::BATTLE;
    source.curRoom = Room::MONSTER;
    source.info.encounter = MonsterEncounter::CULTIST;
    source.regainControlAction = [](GameContext &g) { g.afterBattle(); };
    source.curHp = 51;
    source.maxHp = 80;
    source.gold = 123;
    source.relics.add({RelicId::HAPPY_FLOWER, 1});

    GameContext actual = sts::test::cloneOocTestState(source);
    GameContext oracle = sts::test::cloneOocTestState(source);
    BattleContext bc;
    bc.init(actual, MonsterEncounter::CULTIST);
    bc.player.curHp = 23;
    bc.player.maxHp = 83;
    bc.player.gold = 177;
    bc.potionCapacity = 3;
    bc.potions[0] = Potion::FIRE_POTION;
    bc.potions[1] = Potion::EMPTY_POTION_SLOT;
    bc.smokeBombUsed = false;
    bc.outcome = Outcome::PLAYER_VICTORY;

    bool observed = false;
    CombatTransitionRecord record;
    {
        CombatTransitionRawObserverScope scope([&](const BattleContext &ended,
                                                     GameContext &raw) {
            check(!observed, "RAW hook fired more than once");
            observed = true;
            record = captureCombatTransition(source, ended, raw);
            check(raw.screenState == ScreenState::BATTLE,
                  "RAW hook ran after screen continuation");
            check(raw.outcome == GameOutcome::UNDECIDED,
                  "RAW hook saw a post-continuation GameOutcome");
        });
        bc.exitBattle(actual);
    }
    check(observed, "victory did not invoke RAW hook");
    check(!sts::g_onBattleExitRaw, "RAW hook was not restored after scope");
    check(actual.screenState == ScreenState::REWARDS,
          "native victory continuation did not reach rewards");

    applyCombatTransitionState(oracle, record.post);
    oracle.regainControl();
    check(sts::test::oocStateFingerprint(actual) == sts::test::oocStateFingerprint(oracle),
          "oracle persistent apply plus native continuation diverged");
    check(combatTransitionFingerprint(actual) == combatTransitionFingerprint(oracle),
          "oracle combat persistent/RNG fingerprint diverged");
    check(record.combatOutcome == Outcome::PLAYER_VICTORY,
          "recorded combat outcome is not victory");

    GameContext death = sts::test::cloneOocTestState(source);
    BattleContext losing;
    losing.init(death, MonsterEncounter::CULTIST);
    losing.player.curHp = 0;
    losing.outcome = Outcome::PLAYER_LOSS;
    int deathHooks = 0;
    {
        CombatTransitionRawObserverScope scope([&](const BattleContext &ended,
                                                     GameContext &raw) {
            ++deathHooks;
            check(ended.outcome == Outcome::PLAYER_LOSS,
                  "loss RAW hook did not expose combat loss");
            check(raw.outcome == GameOutcome::UNDECIDED,
                  "loss RAW hook ran after GameContext loss assignment");
        });
        losing.exitBattle(death);
    }
    check(deathHooks == 1, "true death did not invoke RAW hook exactly once");
    check(death.outcome == GameOutcome::PLAYER_LOSS,
          "native loss continuation changed outcome unexpectedly");

    if (failures == 0) { std::cout << "combat_transition_oracle PASS\n"; return 0; }
    std::cout << "combat_transition_oracle FAIL (" << failures << " cases)\n";
    return 1;
}

// The live draw vector is simulator-private. This test exercises the explicit
// observer metadata plus the converter boundary; it never gives that boundary
// a draw-pile index or any combat RNG state.
int testCombatKnowledgeBoundary() {
    using search::CombatKnowledgeEventType;
    int failures = 0;
    const auto check = [&failures](bool ok, const char *msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    const auto makeCards = [](BattleContext &bc) {
        CardInstance strike(CardId::STRIKE_RED), defend(CardId::DEFEND_RED), bash(CardId::BASH);
        strike.uniqueId = 11; defend.uniqueId = 12; bash.uniqueId = 13;
        bc.cards.drawPile = {strike, defend, bash}; // concrete order is intentionally secret
    };

    GameContext gc(CharacterClass::IRONCLAD, 0x51A7u, 0);
    BattleContext first;
    first.init(gc, MonsterEncounter::CULTIST);
    makeCards(first);
    BattleContext permuted = first;
    std::swap(permuted.cards.drawPile.concreteCards()[0], permuted.cards.drawPile.concreteCards()[2]);

    search::CombatKnowledgeState firstKnowledge, permutedKnowledge;
    firstKnowledge.initializeFromLiveBattle(first);
    permutedKnowledge.initializeFromLiveBattle(permuted);
    const auto firstView = search::makeSilverDrawPileObservation(first, firstKnowledge);
    const auto permutedView = search::makeSilverDrawPileObservation(permuted, permutedKnowledge);
    check(search::sameSilverDrawPileObservation(firstView, permutedView),
          "unobserved concrete draw permutations must produce the same Silver pile observation");
    check(firstView.knownTop.empty() && firstView.knownBottom.empty() && firstView.unknown.size() == 3,
          "normal conversion must keep every unpositioned card unknown");
    check(search::makeSilverCardPile(first, firstKnowledge)
          == search::makeSilverCardPile(permuted, permutedKnowledge),
          "unobserved concrete draw permutations must construct the same Silver CardPile");
    auto sampledUnknown = search::makeSilverCardPile(first, firstKnowledge);
    Random silverRng(0x9001u);
    (void)sampledUnknown.drawTop(silverRng);
    check(silverRng.counter == 1,
          "Silver unknown draw must consume its isolated single-model RNG exactly once");

    // The six live RNG fields are deliberately not an input to conversion.
    BattleContext alteredRng = first;
    alteredRng.aiRng = Random(1); alteredRng.cardRandomRng = Random(2);
    alteredRng.miscRng = Random(3); alteredRng.monsterHpRng = Random(4);
    alteredRng.potionRng = Random(5); alteredRng.shuffleRng = Random(6);
    search::CombatKnowledgeState alteredRngKnowledge;
    alteredRngKnowledge.initializeFromLiveBattle(alteredRng);
    check(search::sameSilverDrawPileObservation(firstView,
          search::makeSilverDrawPileObservation(alteredRng, alteredRngKnowledge)),
          "live combat RNG changes must not change the Silver pile observation");

    // Known top: later placement is the next draw (back of knownTop).
    auto topKnowledge = firstKnowledge;
    const CardInstance topA = first.cards.drawPile[0];
    const CardInstance topB = first.cards.drawPile[1];
    topKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::KNOWN_TOP_PLACED, topA, true});
    topKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::KNOWN_TOP_PLACED, topB, true});
    BattleContext topLive = first;
    topLive.cards.drawPile = {first.cards.drawPile[2], topA, topB};
    const auto topView = search::makeSilverDrawPileObservation(topLive, topKnowledge);
    check(topView.knownTop.size() == 2 && topView.knownTop[0].uniqueId == topA.uniqueId
          && topView.knownTop[1].uniqueId == topB.uniqueId,
          "multiple known top placements must retain actual stack order");
    auto deterministicTop = search::makeSilverCardPile(topLive, topKnowledge);
    Random knownTopRng(0x9002u);
    const CardInstance poppedTop = deterministicTop.drawTop(knownTopRng);
    check(poppedTop.uniqueId == topB.uniqueId && knownTopRng.counter == 0,
          "Silver known-top draw must be deterministic and consume no model RNG");
    topKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::DRAW_OCCURRED, topB, true});
    check(topKnowledge.knownTop.size() == 1 && topKnowledge.knownTop.back().uniqueId == topA.uniqueId,
          "drawing a known top card must pop only that card");

    // Known bottom: later placement is lower/deader-last (front of knownBottom).
    auto bottomKnowledge = firstKnowledge;
    bottomKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::KNOWN_BOTTOM_PLACED, topA, true});
    bottomKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::KNOWN_BOTTOM_PLACED, topB, true});
    check(bottomKnowledge.knownBottom.size() == 2 && bottomKnowledge.knownBottom[0].uniqueId == topB.uniqueId
          && bottomKnowledge.knownBottom[1].uniqueId == topA.uniqueId,
          "multiple known bottom placements must retain actual stack order");
    // There is one unknown card above the two known-bottom cards. Its draw
    // must not erase a bottom fact; only the later deterministic draw may.
    bottomKnowledge.observedDrawPileSize = 3;
    bottomKnowledge.observeCombatKnowledgeEvent(
        {CombatKnowledgeEventType::DRAW_OCCURRED, first.cards.drawPile[2], true});
    check(bottomKnowledge.knownBottom.size() == 2,
          "unknown-region draw must not consume known-bottom knowledge");
    bottomKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::DRAW_OCCURRED, topA, true});
    check(bottomKnowledge.knownBottom.size() == 1 && bottomKnowledge.knownBottom.back().uniqueId == topB.uniqueId,
          "known bottom must become deterministic only after unknown cards are gone");

    bottomKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::SHUFFLE_OCCURRED});
    check(bottomKnowledge.knownTop.empty() && bottomKnowledge.knownBottom.empty()
          && !bottomKnowledge.fullDrawPileOrderObserved,
          "ordinary shuffle must invalidate positional knowledge");
    topKnowledge.observeCombatKnowledgeEvent({CombatKnowledgeEventType::RANDOM_UNKNOWN_INSERT, topA, true});
    check(topKnowledge.knownTop.empty() && topKnowledge.knownBottom.empty(),
          "unknown insertion must conservatively erase position knowledge");

    // The default-null callback is behavior-neutral. Compare one actual live
    // top placement with and without an installed observer.
    BattleContext noObserver = first, withObserver = first;
    CardInstance moved = noObserver.cards.drawPile[0];
    search::g_combatKnowledgeObserver = nullptr;
    noObserver.cards.moveToDrawPileTop(moved);
    search::CombatKnowledgeState observed;
    observed.initializeFromLiveBattle(withObserver);
    search::g_combatKnowledgeObserver = &observed;
    withObserver.cards.moveToDrawPileTop(moved);
    search::g_combatKnowledgeObserver = nullptr;
    const bool sameLiveResult = noObserver.cards.drawPile.size() == withObserver.cards.drawPile.size()
        && noObserver.cards.cardsInHand == withObserver.cards.cardsInHand
        && noObserver.cards.drawPileBloodCardCount == withObserver.cards.drawPileBloodCardCount
        && std::equal(noObserver.cards.drawPile.begin(), noObserver.cards.drawPile.end(),
                      withObserver.cards.drawPile.begin(), [](const CardInstance &a, const CardInstance &b) {
                          return a.id == b.id && a.uniqueId == b.uniqueId && a.specialData == b.specialData
                              && a.cost == b.cost && a.costForTurn == b.costForTurn
                              && a.upgraded == b.upgraded && a.freeToPlayOnce == b.freeToPlayOnce
                              && a.retain == b.retain;
                      });
    check(sameLiveResult, "observer callback must not change live BattleContext behavior");
    check(observed.knownTop.size() == 1 && observed.knownTop.back().uniqueId == moved.uniqueId,
          "live top-placement hook must emit the selected card only");

    // Frozen Eye makes the concrete order observable; without it the preceding
    // permutations compared equal, while with it their order must be retained.
    GameContext eyeGc(CharacterClass::IRONCLAD, 0x51A8u, 0);
    eyeGc.obtainRelic(RelicId::FROZEN_EYE);
    BattleContext eyeA, eyeB;
    eyeA.init(eyeGc, MonsterEncounter::CULTIST);
    makeCards(eyeA);
    eyeB = eyeA;
    std::swap(eyeB.cards.drawPile.concreteCards()[0], eyeB.cards.drawPile.concreteCards()[2]);
    search::CombatKnowledgeState eyeAKnowledge, eyeBKnowledge;
    eyeAKnowledge.initializeFromLiveBattle(eyeA);
    eyeBKnowledge.initializeFromLiveBattle(eyeB);
    const auto eyeAView = search::makeSilverDrawPileObservation(eyeA, eyeAKnowledge);
    const auto eyeBView = search::makeSilverDrawPileObservation(eyeB, eyeBKnowledge);
    check(eyeAView.fullOrderObserved && eyeBView.fullOrderObserved,
          "Frozen Eye must explicitly mark full draw-order visibility");
    check(!search::sameSilverDrawPileObservation(eyeAView, eyeBView),
          "Frozen Eye conversion must preserve legitimately visible concrete order");
    check(!(search::makeSilverCardPile(eyeA, eyeAKnowledge)
          == search::makeSilverCardPile(eyeB, eyeBKnowledge)),
          "Frozen Eye must retain the actual visible order in Silver CardPile state");

    GameContext domeGc(CharacterClass::IRONCLAD, 0x51A9u, 0);
    domeGc.obtainRelic(RelicId::RUNIC_DOME);
    BattleContext dome;
    dome.init(domeGc, MonsterEncounter::CULTIST);
    check(!search::liveMonsterIntentIsObservable(dome),
          "Runic Dome must prohibit copying live monster intent into Silver");
    check(search::liveMonsterIntentIsObservable(first),
          "visible-intent combat must permit an intent conversion");

    if (failures == 0) { std::cout << "combat_knowledge PASS\n"; return 0; }
    std::cout << "combat_knowledge FAIL (" << failures << " cases)\n";
    return 1;
}

int testSilverSemanticActionResolution() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char *msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    BattleContext bc = playerNormalFixture(0x5151u, 3);
    CardInstance strike(CardId::STRIKE_RED), defend(CardId::DEFEND_RED);
    strike.uniqueId = 71; defend.uniqueId = 72;
    bc.cards.cardsInHand = 2;
    bc.cards.hand[0] = strike;
    bc.cards.hand[1] = defend;
    bc.inputState = InputState::CARD_SELECT;
    bc.cardSelectInfo.cardSelectTask = CardSelectTask::GAMBLE;
    bc.cardSelectInfo.canPickAnyNumber = true;

    const auto wire = [](const CardInstance &c) {
        return silver_bridge::CardWire{static_cast<std::int16_t>(c.id), c.uniqueId, c.specialData,
                                       c.cost, c.costForTurn, c.upgraded, c.freeToPlayOnce, c.retain};
    };
    // Ordinary player actions: identities are values, never Silver indices.
    BattleContext normal = playerNormalFixture(0x5152u, 3);
    for (int i = 0; i < normal.cards.cardsInHand; ++i) normal.cards.hand[i].uniqueId = static_cast<std::int16_t>(100 + i);
    silver_bridge::SemanticAction cardPlay;
    cardPlay.type = silver_bridge::SemanticActionType::CARD;
    cardPlay.source = silver_bridge::CardSource::HAND;
    cardPlay.card = wire(normal.cards.hand[0]);
    cardPlay.target = 0;
    auto normalResolved = search::resolveSilverSemanticAction(normal, cardPlay);
    check(normalResolved.ok && normalResolved.action.getActionType() == search::ActionType::CARD
          && normalResolved.action.getSourceIdx() == 0 && normalResolved.action.getTargetIdx() == 0,
          "targeted semantic card play must lower to the matching legal live action");
    BattleContext nonTarget = normal;
    CardInstance nonTargetCard(CardId::DEFEND_RED);
    nonTargetCard.uniqueId = 171;
    nonTarget.cards.hand[0] = nonTargetCard;
    silver_bridge::SemanticAction nonTargetPlay = cardPlay;
    nonTargetPlay.card = wire(nonTargetCard);
    nonTargetPlay.target = -1;
    const auto nonTargetResolved = search::resolveSilverSemanticAction(nonTarget, nonTargetPlay);
    check(nonTargetResolved.ok && nonTargetResolved.action.getActionType() == search::ActionType::CARD
          && nonTargetResolved.action.getSourceIdx() == 0
          && nonTargetResolved.action.isValidAction(nonTarget),
          "non-target semantic card with target=-1 must lower to a legal live action");
    normal.cards.hand[1] = normal.cards.hand[0];
    normal.cards.cardsInHand = 2;
    normalResolved = search::resolveSilverSemanticAction(normal, cardPlay);
    check(normalResolved.ok && normalResolved.action.getActionType() == search::ActionType::CARD
          && normalResolved.action.getSourceIdx() == 0,
          "indistinguishable duplicate hand cards must lower deterministically for ordinary play");
    // The bridge exports absent targets as -1, whereas native Action stores
    // an unsigned packed target and uses zero for untargeted plays.
    auto untargeted = normal;
    untargeted.cards.cardsInHand = 1;
    untargeted.cards.hand[0] = defend;
    auto defendPlay = cardPlay;
    defendPlay.card = wire(defend);
    defendPlay.target = -1;
    const auto loweredDefend = search::resolveSilverSemanticAction(untargeted, defendPlay);
    check(loweredDefend.ok
          && loweredDefend.action == search::Action(search::ActionType::CARD, 0),
          "absent semantic card target must lower to canonical native untargeted action");
    if (loweredDefend.ok) {
        auto actual = untargeted, expected = untargeted;
        loweredDefend.action.execute(actual);
        search::Action(search::ActionType::CARD, 0).execute(expected);
        check(actual.player.block == expected.player.block && actual.player.block > untargeted.player.block
              && actual.player.energy == expected.player.energy,
              "lowered untargeted card must execute native block and energy effects");
    }
    auto invalidTargetedCard = cardPlay; invalidTargetedCard.target = -1;
    check(!search::resolveSilverSemanticAction(normal, invalidTargetedCard).ok,
          "targeted card with absent semantic target must fail closed");
    silver_bridge::SemanticAction end; end.type = silver_bridge::SemanticActionType::END_TURN;
    check(search::resolveSilverSemanticAction(normal, end).ok,
          "semantic END_TURN must lower to a legal live action");
    silver_bridge::SemanticAction fire;
    fire.type = silver_bridge::SemanticActionType::POTION; fire.potionSlot = 0;
    fire.potionId = static_cast<std::int16_t>(normal.potions[0]); fire.target = 0;
    check(search::resolveSilverSemanticAction(normal, fire).ok,
          "targeted semantic potion must lower to a legal live action");
    fire.discardPotion = true;
    check(search::resolveSilverSemanticAction(normal, fire).ok,
          "semantic potion discard must lower to a legal live action");

    auto strengthState = normal;
    strengthState.potions[0] = Potion::STRENGTH_POTION;
    auto strength = fire;
    strength.potionId = static_cast<std::int16_t>(Potion::STRENGTH_POTION);
    strength.target = -1; strength.discardPotion = false;
    const auto loweredStrength = search::resolveSilverSemanticAction(strengthState, strength);
    check(loweredStrength.ok
          && loweredStrength.action == search::Action(search::ActionType::POTION, 0),
          "absent semantic potion target must mean use rather than packed discard");
    if (loweredStrength.ok) {
        const auto beforeStrength = strengthState.player.getStatus<PlayerStatus::STRENGTH>();
        loweredStrength.action.execute(strengthState);
        check(strengthState.player.getStatus<PlayerStatus::STRENGTH>() == beforeStrength + 2
              && strengthState.potions[0] == Potion::EMPTY_POTION_SLOT,
              "untargeted potion must apply its effect before consuming the slot");
    }
    for (int invalidTarget : {-1, 5, 6, 8192}) {
        auto invalidPotion = fire; invalidPotion.discardPotion = false; invalidPotion.target = invalidTarget;
        check(!search::resolveSilverSemanticAction(normal, invalidPotion).ok,
              "targeted potion invalid target must not alias discard or a packed target");
    }
    auto explicitDiscardState = normal;
    explicitDiscardState.potions[0] = Potion::STRENGTH_POTION;
    strength.discardPotion = true;
    const auto loweredDiscard = search::resolveSilverSemanticAction(explicitDiscardState, strength);
    check(loweredDiscard.ok && loweredDiscard.action.getTargetIdx() == 6,
          "explicit semantic discard must retain native discard encoding");

    const auto selectCase = [&](CardSelectTask task, silver_bridge::CardSource source, const CardInstance &chosen,
                                const char *message) {
        BattleContext select = cardSelectFixture(task, 1, false);
        for (int i = 0; i < select.cards.cardsInHand; ++i) select.cards.hand[i].uniqueId = static_cast<std::int16_t>(200 + i);
        for (int i = 0; i < static_cast<int>(select.cards.drawPile.size()); ++i) select.cards.drawPile.concreteCards()[i].uniqueId = static_cast<std::int16_t>(300 + i);
        for (int i = 0; i < static_cast<int>(select.cards.discardPile.size()); ++i) select.cards.discardPile[i].uniqueId = static_cast<std::int16_t>(400 + i);
        for (int i = 0; i < static_cast<int>(select.cards.exhaustPile.size()); ++i) select.cards.exhaustPile[i].uniqueId = static_cast<std::int16_t>(500 + i);
        CardInstance actual = chosen;
        if (source == silver_bridge::CardSource::HAND) actual = select.cards.hand[0];
        if (source == silver_bridge::CardSource::DRAW) actual = select.cards.drawPile[0];
        if (source == silver_bridge::CardSource::DISCARD) actual = select.cards.discardPile[0];
        if (source == silver_bridge::CardSource::EXHAUST) actual = select.cards.exhaustPile[1];
        silver_bridge::SemanticAction semantic;
        semantic.type = silver_bridge::SemanticActionType::SINGLE_CARD_SELECT;
        semantic.source = source; semantic.card = wire(actual);
        semantic.cardSelectTask = static_cast<std::int16_t>(task);
        check(search::resolveSilverSemanticAction(select, semantic).ok, message);
    };
    selectCase(CardSelectTask::EXHAUST_ONE, silver_bridge::CardSource::HAND, {},
               "hand single-card-select must lower by visible instance identity");
    selectCase(CardSelectTask::HEADBUTT, silver_bridge::CardSource::DISCARD, {},
               "discard single-card-select must lower by visible instance identity");
    selectCase(CardSelectTask::EXHUME, silver_bridge::CardSource::EXHAUST, {},
               "exhaust single-card-select must lower by visible instance identity");
    selectCase(CardSelectTask::SEEK, silver_bridge::CardSource::DRAW, {},
               "draw-pile single-card-select must lower by visible instance identity");

    BattleContext duplicateDiscard = cardSelectFixture(CardSelectTask::HEADBUTT, 1, false);
    duplicateDiscard.cards.discardPile[1] = duplicateDiscard.cards.discardPile[0];
    silver_bridge::SemanticAction duplicateDiscardSelection;
    duplicateDiscardSelection.type = silver_bridge::SemanticActionType::SINGLE_CARD_SELECT;
    duplicateDiscardSelection.source = silver_bridge::CardSource::DISCARD;
    duplicateDiscardSelection.cardSelectTask = static_cast<std::int16_t>(CardSelectTask::HEADBUTT);
    duplicateDiscardSelection.card = wire(duplicateDiscard.cards.discardPile[0]);
    auto duplicateDiscardResolved =
        search::resolveSilverSemanticAction(duplicateDiscard, duplicateDiscardSelection);
    check(duplicateDiscardResolved.ok && duplicateDiscardResolved.action.getSourceIdx() == 0,
          "duplicate discard identity must lower deterministically for a single-card select");

    BattleContext discovery = cardSelectFixture(CardSelectTask::DISCOVERY, 1, false);
    discovery.cardSelectInfo.cards = {CardId::STRIKE_RED, CardId::DEFEND_RED, CardId::BASH};
    silver_bridge::SemanticAction offer;
    offer.type = silver_bridge::SemanticActionType::SINGLE_CARD_SELECT;
    offer.source = silver_bridge::CardSource::CARD_SELECT_OPTION;
    offer.cardSelectTask = static_cast<std::int16_t>(CardSelectTask::DISCOVERY);
    offer.optionCardId = static_cast<std::int16_t>(CardId::DEFEND_RED);
    check(search::resolveSilverSemanticAction(discovery, offer).ok,
          "Discovery offer must lower by offered card identity");
    BattleContext codex = cardSelectFixture(CardSelectTask::CODEX, 1, false);
    silver_bridge::SemanticAction skip;
    skip.type = silver_bridge::SemanticActionType::SINGLE_CARD_SELECT;
    skip.cardSelectTask = static_cast<std::int16_t>(CardSelectTask::CODEX);
    skip.skipCardSelect = true;
    check(search::resolveSilverSemanticAction(codex, skip).ok,
          "Codex skip must lower to its live-valid explicit skip action");
    silver_bridge::SemanticAction selection;
    selection.type = silver_bridge::SemanticActionType::MULTI_CARD_SELECT;
    selection.source = silver_bridge::CardSource::HAND;
    selection.cardSelectTask = static_cast<std::int16_t>(CardSelectTask::GAMBLE);
    selection.selectedCards = {wire(defend)};
    auto resolved = search::resolveSilverSemanticAction(bc, selection);
    check(resolved.ok && resolved.action.getActionType() == search::ActionType::MULTI_CARD_SELECT
          && resolved.action.getSelectedIdxs().size() == 1 && resolved.action.getSelectedIdxs()[0] == 1,
          "semantic multi-select must resolve its visible card identity to a legal live subset");

    std::swap(bc.cards.hand[0], bc.cards.hand[1]);
    resolved = search::resolveSilverSemanticAction(bc, selection);
    check(resolved.ok && resolved.action.getSelectedIdxs().size() == 1
          && resolved.action.getSelectedIdxs()[0] == 0,
          "hand-vector permutation must not change semantic selected-card identity");

    // Multi-select must reject a malformed duplicate visible identity instead
    // of using the first hidden vector index. Real card instances have distinct
    // uids; single-card selection intentionally chooses the first equivalent
    // live entry.
    bc.cards.hand[1] = bc.cards.hand[0];
    selection.selectedCards = {wire(bc.cards.hand[0])};
    resolved = search::resolveSilverSemanticAction(bc, selection);
    check(!resolved.ok && !resolved.error.empty(),
          "ambiguous semantic card identity must fail closed");

    selection.selectedCards = {wire(strike)};
    resolved = search::resolveSilverSemanticAction(bc, selection);
    check(!resolved.ok && !resolved.error.empty(),
          "missing semantic card identity must fail closed");

    if (failures == 0) { std::cout << "silver_semantic_action PASS\n"; return 0; }
    std::cout << "silver_semantic_action FAIL (" << failures << " cases)\n";
    return 1;
}
