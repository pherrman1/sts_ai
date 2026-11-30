// Moved verbatim from apps/test.cpp (unit-test target); see unit_tests.h.
#include "unit_tests.h"

using namespace sts;

// Regression tests for issues #56 (Liquid Memories zero-cost), #66 (Omamori
// counter underflow), #68 (stale multi-select validation outside CARD_SELECT
// input state), and Smoke Bomb combat semantics.
BattleContext cardSelectFixture(CardSelectTask task, int pickCount, bool largeHand);

static void setupRelicRewardFixture(GameContext &gc,
                                    std::initializer_list<RelicId> relics,
                                    bool sapphireKey) {
    gc.screenState = ScreenState::REWARDS;
    gc.info.rewardsContainer.clear();
    for (const RelicId relic : relics) {
        gc.info.rewardsContainer.addRelic(relic);
    }
    gc.info.rewardsContainer.sapphireKey = sapphireKey;
}

static bool hasRewardAction(const GameContext &gc,
                            search::GameAction::RewardsActionType type,
                            int idx1 = 0) {
    for (const auto action : search::GameAction::getAllActionsInState(gc)) {
        if (action.getRewardsActionType() == type && action.getIdx1() == idx1) {
            return true;
        }
    }
    return false;
}

int testRelicRewardSapphire() {
    using RewardsActionType = search::GameAction::RewardsActionType;
    auto fail = [&](const char *msg) {
        std::cout << "relic_reward_sapphire FAIL: " << msg << '\n';
        return 1;
    };

    // The Sapphire-paired relic is the last relic before any reward mutation.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xA11CEu, 0);
        setupRelicRewardFixture(gc, {RelicId::AKABEKO}, true);
        if (!hasRewardAction(gc, RewardsActionType::RELIC)
            || !hasRewardAction(gc, RewardsActionType::KEY)) {
            return fail("one-relic Sapphire fixture did not expose relic and key");
        }
        search::GameAction(RewardsActionType::RELIC, 0).execute(gc);
        if (!gc.relics.has(RelicId::AKABEKO)
            || gc.info.rewardsContainer.relicCount != 0
            || gc.info.rewardsContainer.sapphireKey
            || hasRewardAction(gc, RewardsActionType::KEY)) {
            return fail("taking the only Sapphire-paired relic kept the key option");
        }
    }

    {
        GameContext gc(CharacterClass::IRONCLAD, 0xA11CEu, 0);
        setupRelicRewardFixture(gc, {RelicId::AKABEKO, RelicId::ART_OF_WAR}, true);
        search::GameAction(RewardsActionType::RELIC, 1).execute(gc);
        const auto &rewards = gc.info.rewardsContainer;
        if (!gc.relics.has(RelicId::ART_OF_WAR)
            || rewards.relicCount != 1
            || rewards.relics[0] != RelicId::AKABEKO
            || rewards.sapphireKey
            || !hasRewardAction(gc, RewardsActionType::RELIC, 0)
            || hasRewardAction(gc, RewardsActionType::RELIC, 1)
            || hasRewardAction(gc, RewardsActionType::KEY)) {
            return fail("taking the paired last relic did not remove the key option");
        }
    }

    {
        GameContext gc(CharacterClass::IRONCLAD, 0xA11CEu, 0);
        setupRelicRewardFixture(gc, {RelicId::AKABEKO, RelicId::ART_OF_WAR}, true);
        search::GameAction(RewardsActionType::RELIC, 0).execute(gc);
        const auto &rewards = gc.info.rewardsContainer;
        if (!gc.relics.has(RelicId::AKABEKO)
            || rewards.relicCount != 1
            || rewards.relics[0] != RelicId::ART_OF_WAR
            || !rewards.sapphireKey
            || !hasRewardAction(gc, RewardsActionType::RELIC, 0)
            || !hasRewardAction(gc, RewardsActionType::KEY)
            || hasRewardAction(gc, RewardsActionType::RELIC, 1)) {
            return fail("taking the first unpaired relic removed its paired option");
        }
    }

    {
        GameContext gc(CharacterClass::IRONCLAD, 0xA11CEu, 0);
        setupRelicRewardFixture(gc, {
            RelicId::AKABEKO, RelicId::ART_OF_WAR, RelicId::BIRD_FACED_URN
        }, true);
        search::GameAction(RewardsActionType::RELIC, 1).execute(gc);
        const auto &rewards = gc.info.rewardsContainer;
        if (!gc.relics.has(RelicId::ART_OF_WAR)
            || rewards.relicCount != 2
            || rewards.relics[0] != RelicId::AKABEKO
            || rewards.relics[1] != RelicId::BIRD_FACED_URN
            || !rewards.sapphireKey
            || !hasRewardAction(gc, RewardsActionType::RELIC, 0)
            || !hasRewardAction(gc, RewardsActionType::RELIC, 1)
            || !hasRewardAction(gc, RewardsActionType::KEY)) {
            return fail("taking a non-paired middle relic removed the key option");
        }
    }

    {
        GameContext gc(CharacterClass::IRONCLAD, 0xA11CEu, 0);
        setupRelicRewardFixture(gc, {RelicId::AKABEKO, RelicId::ART_OF_WAR}, true);
        if (!hasRewardAction(gc, RewardsActionType::KEY)) {
            return fail("Sapphire key action was not legal");
        }
        search::GameAction(RewardsActionType::KEY).execute(gc);
        const auto &rewards = gc.info.rewardsContainer;
        if (!gc.blueKey
            || rewards.relicCount != 1
            || rewards.relics[0] != RelicId::AKABEKO
            || rewards.sapphireKey
            || !hasRewardAction(gc, RewardsActionType::RELIC, 0)
            || hasRewardAction(gc, RewardsActionType::KEY)) {
            return fail("taking Sapphire key did not remove the paired last relic");
        }
    }

    {
        GameContext gc(CharacterClass::IRONCLAD, 0xA11CEu, 0);
        setupRelicRewardFixture(gc, {RelicId::AKABEKO, RelicId::ART_OF_WAR}, false);
        search::GameAction(RewardsActionType::RELIC, 0).execute(gc);
        const auto &rewards = gc.info.rewardsContainer;
        if (!gc.relics.has(RelicId::AKABEKO)
            || rewards.relicCount != 1
            || rewards.relics[0] != RelicId::ART_OF_WAR
            || rewards.sapphireKey
            || hasRewardAction(gc, RewardsActionType::KEY)
            || !hasRewardAction(gc, RewardsActionType::RELIC, 0)) {
            return fail("no-Sapphire relic reward behavior changed");
        }
    }

    std::cout << "relic_reward_sapphire PASS\n";
    return 0;
}

// Card colors, Dolly's Mirror and Orrery: simulator fidelity fixes for the
// Ironclad A0 domain.
int testSimulatorRelicFidelity() {
    auto fail = [&](const std::string &msg) {
        std::cout << "simulator_relic_fidelity FAIL: " << msg << '\n';
        return 1;
    };

    // Every class transform-pool card carries its class color.
    const CardColor classColors[4] {CardColor::RED, CardColor::GREEN, CardColor::BLUE, CardColor::PURPLE};
    for (int cc = 0; cc < 4; ++cc) {
        for (int i = 0; i < TransformCardPool::cardPoolSize[cc]; ++i) {
            const CardId id = TransformCardPool::colorCardPool[cc][i];
            if (getCardColor(id) != classColors[cc]) {
                return fail(std::string("wrong color for ") + cardEnumStrings[static_cast<int>(id)]);
            }
        }
    }

    // A red card is excluded from its own Ironclad transform.
    {
        GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
        Random rng(42);
        for (int i = 0; i < 500; ++i) {
            for (CardId exclude : {CardId::BRUTALITY, CardId::COMBUST}) {
                if (gc.getTransformedCard(rng, exclude, false).getId() == exclude) {
                    return fail("transform returned its own red source card");
                }
            }
        }
    }

    // Dolly's Mirror opens a whole-deck duplicate selector and copies the pick.
    {
        GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
        const int deckSize = gc.deck.size();
        if (!gc.obtainRelic(RelicId::DOLLYS_MIRROR)) return fail("Dolly's Mirror opened no screen");
        if (gc.screenState != ScreenState::CARD_SELECT
                || gc.info.selectScreenType != CardSelectScreenType::DUPLICATE
                || gc.info.toSelectCount != 1
                || static_cast<int>(gc.info.toSelectCards.size()) != deckSize) {
            return fail("Dolly's Mirror selector is not a one-pick whole-deck duplicate");
        }
        const CardId picked = gc.info.toSelectCards[deckSize - 1].card.getId();
        gc.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
        gc.chooseSelectCardScreenOption(deckSize - 1);
        if (gc.deck.size() != deckSize + 1 || gc.deck.cards[deckSize].getId() != picked) {
            return fail("Dolly's Mirror did not add a copy of the picked card");
        }
    }

    // Necronomicon adds Necronomicurse on equip (#406); Omamori blocks it, and
    // removing the curse from the master deck returns it.
    {
        auto countCurse = [](const GameContext &gc) {
            int n = 0;
            for (const auto &c : gc.deck.cards) n += c.getId() == CardId::NECRONOMICURSE;
            return n;
        };
        GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
        const int deckSize = gc.deck.size();
        if (gc.obtainRelic(RelicId::NECRONOMICON)) return fail("Necronomicon opened a screen");
        if (gc.deck.size() != deckSize + 1 || countCurse(gc) != 1) {
            return fail("Necronomicon did not add exactly one Necronomicurse");
        }
        gc.deck.remove(gc, gc.deck.size() - 1);
        if (gc.deck.size() != deckSize + 1 || countCurse(gc) != 1) {
            return fail("removing Necronomicurse did not return it to the deck");
        }

        GameContext warded(CharacterClass::IRONCLAD, 123456789, 0);
        warded.obtainRelic(RelicId::OMAMORI);
        warded.obtainRelic(RelicId::NECRONOMICON);
        if (countCurse(warded) != 0 || warded.relics.getRelicValue(RelicId::OMAMORI) != 1) {
            return fail("Omamori did not block Necronomicurse");
        }
    }

    // Orrery opens five ordinary card rewards.
    {
        GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
        gc.curRoom = Room::SHOP;
        if (!gc.obtainRelic(RelicId::ORRERY)) return fail("Orrery opened no screen");
        const auto &r = gc.info.rewardsContainer;
        if (gc.screenState != ScreenState::REWARDS || r.cardRewardCount != 5
                || r.goldRewardCount != 0 || r.relicCount != 0 || r.potionCount != 0) {
            return fail("Orrery did not open exactly five card rewards");
        }
        for (int i = 0; i < 5; ++i) {
            if (r.cardRewards[i].size() != 3) return fail("Orrery card reward is not three cards");
        }
    }

    // Colosseum: a reward-less slaver fight reopens the event; Victory adds
    // rare+uncommon relics, 100 gold, a potion roll and a card reward.
    {
        auto colosseum = [](GameContext &gc) {
            gc.act = 2;
            gc.floorNum = 25;
            gc.curMapNodeY = 9;
            gc.curRoom = Room::EVENT;
            gc.curEvent = Event::COLOSSEUM;
            gc.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
            gc.setupEvent();
            gc.chooseEventOption(0);
            return gc.screenState == ScreenState::BATTLE
                && gc.info.encounter == MonsterEncounter::COLOSSEUM_EVENT_SLAVERS;
        };

        GameContext leave(CharacterClass::IRONCLAD, 123456789, 0);
        if (!colosseum(leave)) return fail("Colosseum did not enter the slaver fight");
        leave.regainControl(); // BattleContext::exitBattle hands back control
        if (leave.screenState != ScreenState::EVENT_SCREEN || leave.info.eventData != 1
                || search::GameAction::getValidEventSelectBits(leave) != 0x3) {
            return fail("Colosseum did not reopen with Cowardice/Victory");
        }
        leave.chooseEventOption(0);
        if (leave.screenState != ScreenState::MAP_SCREEN) return fail("Colosseum Cowardice did not leave");

        GameContext fight(CharacterClass::IRONCLAD, 123456789, 0);
        if (!colosseum(fight)) return fail("Colosseum did not enter the slaver fight");
        fight.regainControl();
        fight.chooseEventOption(1);
        if (fight.screenState != ScreenState::BATTLE
                || fight.info.encounter != MonsterEncounter::COLOSSEUM_EVENT_NOBS) {
            return fail("Colosseum Victory did not enter the Nob fight");
        }
        fight.regainControl();
        const auto &r = fight.info.rewardsContainer;
        if (fight.screenState != ScreenState::REWARDS || r.goldRewardCount != 1 || r.gold[0] != 100
                || r.relicCount != 2 || getRelicTier(r.relics[0]) != RelicTier::RARE
                || getRelicTier(r.relics[1]) != RelicTier::UNCOMMON || r.cardRewardCount != 1) {
            return fail("Colosseum Victory rewards are wrong");
        }

        // Black Star adds nothing to Colosseum's fixed two-relic reward.
        GameContext star(CharacterClass::IRONCLAD, 123456789, 0);
        star.obtainRelic(RelicId::BLACK_STAR);
        if (!colosseum(star)) return fail("Colosseum did not enter the slaver fight");
        star.regainControl();
        star.chooseEventOption(1);
        star.regainControl();
        if (star.info.rewardsContainer.relicCount != 2) return fail("Black Star changed Colosseum rewards");

        // eliteTrigger: the Nob and Dead Adventurer fights are elites for
        // combat relics; the slaver fight and ordinary event fights are not.
        auto slingStrength = [](Room room, Event event, MonsterEncounter encounter) {
            GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
            gc.obtainRelic(RelicId::SLING_OF_COURAGE);
            gc.curRoom = room;
            gc.curEvent = event;
            gc.info.encounter = encounter;
            BattleContext bc;
            bc.init(gc, encounter);
            return bc.player.strength;
        };
        if (slingStrength(Room::EVENT, Event::COLOSSEUM, MonsterEncounter::COLOSSEUM_EVENT_NOBS) != 2
                || slingStrength(Room::EVENT, Event::DEAD_ADVENTURER, MonsterEncounter::GREMLIN_NOB) != 2
                || slingStrength(Room::ELITE, Event::INVALID, MonsterEncounter::GREMLIN_NOB) != 2) {
            return fail("Sling of Courage did not trigger in an elite-trigger fight");
        }
        if (slingStrength(Room::EVENT, Event::COLOSSEUM, MonsterEncounter::COLOSSEUM_EVENT_SLAVERS) != 0
                || slingStrength(Room::EVENT, Event::MASKED_BANDITS, MonsterEncounter::MASKED_BANDITS_EVENT) != 0) {
            return fail("Sling of Courage triggered outside an elite-trigger fight");
        }

        // Black Star and the Dead Adventurer fight.
        auto adventurerRelics = [](bool blackStar) {
            GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
            if (blackStar) gc.obtainRelic(RelicId::BLACK_STAR);
            gc.curRoom = Room::EVENT;
            gc.curEvent = Event::DEAD_ADVENTURER;
            gc.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
            gc.setupEvent();
            for (int i = 0; i < 3 && gc.screenState == ScreenState::EVENT_SCREEN; ++i) {
                gc.chooseEventOption(0);
            }
            if (gc.screenState != ScreenState::BATTLE) return -1;
            gc.regainControl();
            return gc.screenState == ScreenState::REWARDS ? gc.info.rewardsContainer.relicCount : -1;
        };
        // The game reads Black Star only in MonsterRoomElite.dropReward, so the
        // default (STS_ENGINE_FIDELITY_FIX) adds nothing; =0 keeps the legacy relic.
        unsetenv("STS_ENGINE_FIDELITY_FIX");
        const int withoutStar = adventurerRelics(false);
        if (withoutStar < 0 || adventurerRelics(true) != withoutStar) {
            return fail("Dead Adventurer fight added a Black Star relic");
        }
        setenv("STS_ENGINE_FIDELITY_FIX", "0", 1);
        const int legacyWithStar = adventurerRelics(true);
        unsetenv("STS_ENGINE_FIDELITY_FIX");
        if (legacyWithStar != adventurerRelics(false) + 1) {
            return fail("legacy: Dead Adventurer fight did not add the Black Star relic");
        }

        // The Nob fight continues the same-floor streams; other fights reseed.
        GameContext a(CharacterClass::IRONCLAD, 123456789, 0);
        GameContext b = a;
        b.aiRng = Random(777, 5);
        b.monsterHpRng = Random(778, 6);
        b.shuffleRng = Random(779, 7);
        b.cardRandomRng = Random(780, 8);
        BattleContext nobsA, nobsB, slaversA, slaversB;
        nobsA.init(a, MonsterEncounter::COLOSSEUM_EVENT_NOBS);
        nobsB.init(b, MonsterEncounter::COLOSSEUM_EVENT_NOBS);
        slaversA.init(a, MonsterEncounter::COLOSSEUM_EVENT_SLAVERS);
        slaversB.init(b, MonsterEncounter::COLOSSEUM_EVENT_SLAVERS);
        if (nobsA.shuffleRng == nobsB.shuffleRng || nobsA.cardRandomRng == nobsB.cardRandomRng
                || nobsA.aiRng == nobsB.aiRng) {
            return fail("Colosseum Nob fight reseeded same-floor streams");
        }
        if (!(slaversA.shuffleRng == slaversB.shuffleRng) || !(slaversA.aiRng == slaversB.aiRng)
                || !(slaversA.cardRandomRng == slaversB.cardRandomRng)) {
            return fail("ordinary fight did not reseed from seed+floor");
        }
    }

    std::cout << "simulator_relic_fidelity PASS\n";
    return 0;
}

// Match and Keep: one click per action, pair resolution, and a fair
// fixed-pattern chooser that never reads unseen slots.
int testMatchAndKeep() {
    auto fail = [&](const std::string &msg) {
        std::cout << "match_and_keep FAIL: " << msg << '\n';
        return 1;
    };
    auto start = [](std::uint64_t seed) {
        GameContext gc(CharacterClass::IRONCLAD, seed, 0);
        gc.curRoom = Room::EVENT;
        gc.curEvent = Event::MATCH_AND_KEEP;
        gc.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
        gc.setupEvent();
        return gc;
    };
    using GC = GameContext;
    auto slotActions = [](const GameContext &gc) {
        return static_cast<int>(search::GameAction::getAllActionsInState(gc).size());
    };

    // Mechanics: the first click only turns a card face up.
    {
        auto gc = start(123456789);
        if (gc.info.toSelectCards.size() != 12 || gc.info.eventData != 5 || slotActions(gc) != 12) {
            return fail("setup is not 12 unseen slots with 5 attempts");
        }
        for (const auto &s : gc.info.toSelectCards) {
            if (s.deckIdx != GC::MATCH_AND_KEEP_UNSEEN) return fail("slot not unseen at setup");
        }
        const int deckSize = gc.deck.size();
        search::GameAction(0).execute(gc);
        if (gc.info.toSelectCards[0].deckIdx != GC::MATCH_AND_KEEP_FACE_UP || gc.info.eventData != 5
                || slotActions(gc) != 11 || search::GameAction(0).isValidAction(gc)) {
            return fail("first click did not only turn slot 0 face up");
        }
        int twin = -1, other = -1;
        for (int i = 1; i < 12; ++i) {
            if (gc.info.toSelectCards[i].card.id == gc.info.toSelectCards[0].card.id) twin = i;
            else if (other < 0) other = i;
        }
        GameContext mismatch = gc;
        search::GameAction(twin).execute(gc);
        if (gc.deck.size() != deckSize + 1 || gc.info.eventData != 4
                || gc.info.toSelectCards[0].deckIdx != GC::MATCH_AND_KEEP_MATCHED
                || gc.info.toSelectCards[twin].deckIdx != GC::MATCH_AND_KEEP_MATCHED
                || slotActions(gc) != 10) {
            return fail("matching pair was not added and removed");
        }
        search::GameAction(other).execute(mismatch);
        if (mismatch.deck.size() != deckSize || mismatch.info.eventData != 4
                || mismatch.info.toSelectCards[0].deckIdx != GC::MATCH_AND_KEEP_SEEN
                || mismatch.info.toSelectCards[other].deckIdx != GC::MATCH_AND_KEEP_SEEN) {
            return fail("mismatch did not leave both cards seen face down");
        }
    }

    // Five attempts end the event on the map.
    {
        auto gc = start(987654321);
        for (int click = 0; click < 10; ++click) {
            if (gc.screenState != ScreenState::EVENT_SCREEN) return fail("event ended early");
            search::GameAction(search::chooseMatchAndKeepSlot(gc, [](const Card &) { return false; })).execute(gc);
        }
        if (gc.screenState != ScreenState::MAP_SCREEN || !gc.info.toSelectCards.empty()) {
            return fail("event did not end after five attempts");
        }
    }

    // Fairness: permuting the hidden cards of unseen slots never changes a click.
    for (std::uint64_t seed : {11ULL, 22ULL, 33ULL, 44ULL}) {
        for (bool wantAll : {false, true}) {
            auto gc = start(seed);
            const auto want = [wantAll](const Card &) { return wantAll; };
            while (gc.screenState == ScreenState::EVENT_SCREEN) {
                auto shuffled = gc;
                std::vector<int> unseen;
                for (int i = 0; i < 12; ++i) {
                    if (shuffled.info.toSelectCards[i].deckIdx == GC::MATCH_AND_KEEP_UNSEEN) unseen.push_back(i);
                }
                for (std::size_t k = 1; k < unseen.size(); ++k) {
                    std::swap(shuffled.info.toSelectCards[unseen[0]].card, shuffled.info.toSelectCards[unseen[k]].card);
                }
                const int slot = search::chooseMatchAndKeepSlot(gc, want);
                if (search::chooseMatchAndKeepSlot(shuffled, want) != slot) {
                    return fail("chooser read a hidden card");
                }
                search::GameAction(slot).execute(gc);
            }
        }
    }

    // Declining: after the first attempt, an unwanted card is never matched.
    // Wanting: every pair seen before the last attempt is completed.
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        auto gc = start(seed);
        search::GameAction(search::chooseMatchAndKeepSlot(gc, [](const Card &) { return false; })).execute(gc);
        search::GameAction(search::chooseMatchAndKeepSlot(gc, [](const Card &) { return false; })).execute(gc);
        const int afterFirst = gc.deck.size();
        while (gc.screenState == ScreenState::EVENT_SCREEN) {
            search::GameAction(search::chooseMatchAndKeepSlot(gc, [](const Card &) { return false; })).execute(gc);
        }
        if (gc.deck.size() != afterFirst) return fail("declining policy matched an unwanted card");

        auto greedy = start(seed);
        const int before = greedy.deck.size();
        while (greedy.screenState == ScreenState::EVENT_SCREEN) {
            search::GameAction(search::chooseMatchAndKeepSlot(greedy, [](const Card &) { return true; })).execute(greedy);
        }
        if (greedy.deck.size() < before + 1) return fail("wanting policy matched nothing in five attempts");
    }

    std::cout << "match_and_keep PASS\n";
    return 0;
}

// Focused semantic regressions for upstream gamerpuppy/sts_lightspeed PRs #9-#19.
// Each block is deliberately a small native fixture so the check fails on the
// pre-port behavior without depending on a gameplay sweep.
int testSimulatorCorrectnessPr9To19() {
    auto fail = [&](const char *msg) {
        std::cout << "simulator_correctness_pr9_19 FAIL: " << msg << '\n';
        return 1;
    };

    // #9: Iron Wave applies block modifiers exactly once.
    {
        auto bc = simulatorCorrectnessBattle({}, Card(CardId::IRON_WAVE), 10);
        bc.player.dexterity = 2;
        simulatorCorrectnessPlay(bc);
        if (bc.player.block != 7) return fail("#9 Iron Wave double-counted Dexterity");

        auto frail = simulatorCorrectnessBattle({}, Card(CardId::IRON_WAVE), 10);
        frail.player.debuff<PS::FRAIL>(1, false);
        simulatorCorrectnessPlay(frail);
        if (frail.player.block != 3) return fail("#9 Iron Wave double-applied Frail");
    }

    // #10: every relic-pool shuffle consumes one counted relic RNG draw.
    {
        GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
        if (gc.relicRng.counter != 5) return fail("#10 relic pool shuffles did not advance the counter");
    }

    // #11: Red Mask's opening Weak is player-sourced and expires after one
    // enemy turn, while Artifact still consumes the attempted debuff.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::RED_MASK}, Card(CardId::FLEX), 10);
        if (bc.monsters.arr[0].getStatus<MS::WEAK>() != 1) {
            return fail("#11 Red Mask did not apply one Weak");
        }
        search::Action(search::ActionType::END_TURN).execute(bc);
        if (bc.monsters.arr[0].getStatus<MS::WEAK>() != 0) {
            return fail("#11 Red Mask Weak lasted an extra enemy turn");
        }
        auto artifact = simulatorCorrectnessBattle({RelicId::RED_MASK}, Card(CardId::FLEX), 10,
                                                   MonsterEncounter::THREE_SENTRIES);
        for (int i = 0; i < artifact.monsters.monsterCount; ++i) {
            if (artifact.monsters.arr[i].getStatus<MS::WEAK>() != 0 ||
                    artifact.monsters.arr[i].getStatus<MS::ARTIFACT>() != 0) {
                return fail("#11 Red Mask did not preserve Artifact handling");
            }
        }
    }

    // #12: Choker limits ordinary/autoplay queue entries. Purge-on-use replay
    // copies are limited too (Java getNextAction has no purge exception;
    // STS_PURGE_COPY_CAN_USE_FIX, problem 55); =0 keeps the legacy exception.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::VELVET_CHOKER}, Card(CardId::HAVOC, true), 20);
        simulatorCorrectnessPlay(bc);
        if (bc.player.cardsPlayedThisTurn != 6 || !bc.actionQueue.isEmpty() || !bc.cardQueue.isEmpty()) {
            return fail("#12 Velvet Choker allowed an autoplay chain past six cards");
        }

        auto replay = simulatorCorrectnessBattle({RelicId::VELVET_CHOKER}, Card(CardId::FLEX), 10);
        replay.player.cardsPlayedThisTurn = 6;
        CardQueueItem item(CardInstance(CardId::STRIKE_RED), 0, 0);
        item.purgeOnUse = true;
        item.autoplay = true;
        replay.playCardQueueItem(item);
        const char *purgeFlag = std::getenv("STS_PURGE_COPY_CAN_USE_FIX");
        const bool purgeLegacy = purgeFlag && std::string(purgeFlag) == "0";
        if (replay.player.cardsPlayedThisTurn != (purgeLegacy ? 7 : 6)) {
            return fail("#12 Choker purge-on-use replay count");
        }
    }

    // Live problem 101 (seed 111200627): Havoc autoplayed Immolate (cost 2) and
    // Necronomicon replayed it in the game. Java checks only the card
    // (costForTurn >= 2 && !freeToPlayOnce); a Forethought-free card still does
    // not trigger. STS_NECRONOMICON_AUTOPLAY_FIX=0 restores the legacy skip of
    // every free-to-play queue item.
    for (const bool fix : {true, false}) {
        for (const bool freeCard : {false, true}) {
            if (fix) unsetenv("STS_NECRONOMICON_AUTOPLAY_FIX");
            else setenv("STS_NECRONOMICON_AUTOPLAY_FIX", "0", 1);
            auto bc = simulatorCorrectnessBattle({RelicId::NECRONOMICON}, Card(CardId::FLEX), 10);
            while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
                bc.executeActions();
            }
            CardInstance blade(CardId::HEAVY_BLADE);
            if (freeCard) blade.freeToPlayOnce = true;
            CardQueueItem item(blade, 0, bc.player.energy);
            item.autoplay = true;
            item.freeToPlay = true; // as playTopCardInDrawPile (Havoc) queues it
            bc.inputState = InputState::EXECUTING_ACTIONS;
            bc.playCardQueueItem(item);
            bc.executeActions();
            unsetenv("STS_NECRONOMICON_AUTOPLAY_FIX");
            const int want = (fix && !freeCard) ? 2 : 1;
            if (bc.player.attacksPlayedThisTurn != want) {
                const std::string msg = std::string(fix ? "Necronomicon" : "STS_NECRONOMICON_AUTOPLAY_FIX=0")
                    + (freeCard ? " on a freeToPlayOnce autoplay" : " on a Havoc autoplay") + ": "
                    + std::to_string(bc.player.attacksPlayedThisTurn) + " attacks played, want "
                    + std::to_string(want);
                return fail(msg.c_str());
            }
        }
    }

    // Live problem 108 (seed 111200647): Reaper fully blocked by a Gremlin
    // Warrior. Java AngryPower.onAttacked sees the damage left after block, so
    // a fully blocked hit gives no Strength. STS_ANGRY_UNBLOCKED_FIX=0 restores
    // the legacy buff on every attack.
    for (const bool fix : {true, false}) {
        for (const int hit : {4, 10, 15}) {
            if (fix) unsetenv("STS_ANGRY_UNBLOCKED_FIX");
            else setenv("STS_ANGRY_UNBLOCKED_FIX", "0", 1);
            auto bc = simulatorCorrectnessBattle({}, Card(CardId::FLEX), 10);
            auto &m = bc.monsters.arr[0];
            m.curHp = m.maxHp = 100;
            m.block = 10;
            m.buff<MonsterStatus::ANGRY>(2);
            const int before = m.strength;
            m.attacked(bc, hit);
            unsetenv("STS_ANGRY_UNBLOCKED_FIX");
            const int want = before + ((fix && hit <= 10) ? 0 : 2);
            if (m.strength != want) {
                const std::string msg = std::string(fix ? "Angry" : "STS_ANGRY_UNBLOCKED_FIX=0") + " on a "
                    + std::to_string(hit) + "-damage hit into 10 block: strength " + std::to_string(m.strength)
                    + ", want " + std::to_string(want);
                return fail(msg.c_str());
            }
        }
    }

    // Live problem 106 (seed 111200646): Hand of Greed into Writhing Mass. Java
    // GreedAction hits with a NORMAL DamageInfo, so Malleable grows and queues
    // its block. STS_HAND_OF_GREED_ATTACK_FIX=0 restores the non-attack path.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_HAND_OF_GREED_ATTACK_FIX");
        else setenv("STS_HAND_OF_GREED_ATTACK_FIX", "0", 1);
        auto bc = simulatorCorrectnessBattle({}, Card(CardId::FLEX), 10);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        auto &m = bc.monsters.arr[0];
        m.curHp = m.maxHp = 200;
        m.block = 0;
        m.buff<MonsterStatus::MALLEABLE>(3);
        bc.inputState = InputState::EXECUTING_ACTIONS;
        bc.addToBot(Actions::HandOfGreedAction(0, 23, false));
        bc.executeActions();
        unsetenv("STS_HAND_OF_GREED_ATTACK_FIX");
        const auto &hit = bc.monsters.arr[0];
        const int wantMalleable = fix ? 4 : 3, wantBlock = fix ? 3 : 0;
        if (hit.curHp != 177 || hit.getStatus<MonsterStatus::MALLEABLE>() != wantMalleable || hit.block != wantBlock) {
            const std::string msg = std::string(fix ? "Hand of Greed" : "STS_HAND_OF_GREED_ATTACK_FIX=0")
                + " into Malleable: hp " + std::to_string(hit.curHp) + " malleable "
                + std::to_string(hit.getStatus<MonsterStatus::MALLEABLE>()) + " block " + std::to_string(hit.block)
                + ", want hp 177 malleable " + std::to_string(wantMalleable) + " block " + std::to_string(wantBlock);
            return fail(msg.c_str());
        }
    }

    // Live problem 109 (seed 111200653): Java TimeEater.getMove sets usedHaste
    // when it rolls Haste, not when Haste executes. STS_TIME_EATER_HASTE_ROLL_FIX=0
    // restores the legacy engine, which marked it only on execution.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_TIME_EATER_HASTE_ROLL_FIX");
        else setenv("STS_TIME_EATER_HASTE_ROLL_FIX", "0", 1);
        GameContext gc(CharacterClass::IRONCLAD, 91, 20);
        BattleContext bc; bc.init(gc, MonsterEncounter::TIME_EATER);
        auto &m = bc.monsters.arr[0];
        m.curHp = m.maxHp / 2 - 1;
        m.miscInfo = 0;
        m.rollMove(bc);
        unsetenv("STS_TIME_EATER_HASTE_ROLL_FIX");
        if (m.moveHistory[0] != MonsterMoveId::TIME_EATER_HASTE) {
            return fail("Time Eater under half HP did not roll Haste");
        }
        if (m.miscInfo != (fix ? 1 : 0)) {
            return fail(fix ? "Time Eater did not mark usedHaste when rolling Haste"
                            : "STS_TIME_EATER_HASTE_ROLL_FIX=0 marked usedHaste at roll time");
        }
    }

    // Live problem 110 (seed 111200656): Java Trip costs 0 (upgraded too).
    // STS_TRIP_COST_FIX=0 restores the legacy engine cost of 1.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_TRIP_COST_FIX");
        else setenv("STS_TRIP_COST_FIX", "0", 1);
        refreshEngineFlags();
        CardInstance trip(CardId::TRIP, false);
        CardInstance tripPlus(CardId::TRIP, true);
        CardInstance upgraded(CardId::TRIP, false);
        upgraded.upgrade();
        unsetenv("STS_TRIP_COST_FIX");
        refreshEngineFlags();
        const int want = fix ? 0 : 1;
        for (const auto *c : {&trip, &tripPlus, &upgraded}) {
            if (c->cost != want || c->costForTurn != want) {
                return fail(fix ? "Trip does not cost 0" : "STS_TRIP_COST_FIX=0 did not restore Trip cost 1");
            }
        }
    }

    // #13: Unceasing Top resolves the shuffle/draw work before returning control.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::UNCEASING_TOP}, Card(CardId::FLEX), 5);
        for (int i = 0; i < 5; ++i) simulatorCorrectnessPlay(bc);
        if (bc.cards.cardsInHand != 1 || bc.cards.drawPile.size() != 4 ||
                !bc.actionQueue.isEmpty() || !bc.cardQueue.isEmpty()) {
            return fail("#13 Unceasing Top returned before its queued draw resolved");
        }
    }

    // #14: Meat on the Bone settles before Burning/Black Blood regardless of
    // relic acquisition order, and never heals a defeat.
    auto combatExitHp = [](std::initializer_list<RelicId> relics, Outcome outcome) {
        GameContext gc(CharacterClass::IRONCLAD, 100123, 0);
        gc.curHp = 40;
        gc.maxHp = 80;
        gc.relics = {};
        for (const RelicId relic : relics) gc.relics.add({relic, 0});
        BattleContext bc;
        bc.outcome = outcome;
        bc.updateRelicsOnExit(gc);
        return gc.curHp;
    };
    if (combatExitHp({RelicId::BURNING_BLOOD, RelicId::MEAT_ON_THE_BONE}, Outcome::PLAYER_VICTORY) != 58 ||
            combatExitHp({RelicId::MEAT_ON_THE_BONE, RelicId::BURNING_BLOOD}, Outcome::PLAYER_VICTORY) != 58 ||
            combatExitHp({RelicId::BLACK_BLOOD, RelicId::MEAT_ON_THE_BONE}, Outcome::PLAYER_VICTORY) != 64 ||
            combatExitHp({RelicId::MEAT_ON_THE_BONE}, Outcome::PLAYER_LOSS) != 40) {
        return fail("#14 Meat on the Bone ordering or defeat guard is wrong");
    }

    // #15: crossing above half HP removes Red Skull strength.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::RED_SKULL});
        bc.player.maxHp = 80;
        bc.player.curHp = 40;
        bc.player.strength = 3;
        bc.player.heal(5);
        if (bc.player.curHp != 45 || bc.player.strength != 0) {
            return fail("#15 Red Skull added instead of removing Strength");
        }
    }

    // #16: Magic Flower rounds positive odd healing, rather than truncating it.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::MAGIC_FLOWER});
        bc.player.maxHp = 80;
        bc.player.curHp = 60;
        bc.player.heal(5);
        if (bc.player.curHp != 68) return fail("#16 Magic Flower truncated 7.5 healing");
    }

    // #17: Toy Ornithopter is routed through ordinary potion consumption.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::TOY_ORNITHOPTER});
        bc.player.maxHp = 80;
        bc.player.curHp = 70;
        bc.potions[0] = Potion::BLOCK_POTION;
        bc.potionCount = 1;
        search::Action(search::ActionType::POTION, 0, 0).execute(bc);
        if (bc.player.curHp != 75 || bc.potionCount != 0 ||
                bc.potions[0] != Potion::EMPTY_POTION_SLOT) {
            return fail("#17 Toy Ornithopter did not heal on potion use");
        }
    }

    // #17a: Smoke Bomb resolves Toy Ornithopter before its immediate escape.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::TOY_ORNITHOPTER});
        bc.player.maxHp = 80;
        bc.player.curHp = 70;
        bc.potions[0] = Potion::SMOKE_BOMB;
        bc.potionCount = 1;
        search::Action(search::ActionType::POTION, 0, 0).execute(bc);
        if (bc.player.curHp != 75 || bc.potionCount != 0 ||
                bc.potions[0] != Potion::EMPTY_POTION_SLOT ||
                bc.outcome != Outcome::PLAYER_VICTORY ||
                !bc.actionQueue.isEmpty()) {
            return fail("#17a Smoke Bomb abandoned Toy Ornithopter heal");
        }
    }

    // #17b: Ancient Potion's Artifact resolves before Toy Ornithopter crosses
    // Red Skull's half-HP threshold, so the debuff consumes Artifact.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::RED_SKULL,
                                               RelicId::TOY_ORNITHOPTER});
        bc.player.maxHp = 80;
        bc.player.curHp = 40;
        bc.player.strength = 3;
        bc.potions[0] = Potion::ANCIENT_POTION;
        bc.potionCount = 1;
        search::Action(search::ActionType::POTION, 0, 0).execute(bc);
        if (bc.player.curHp != 45 || bc.player.strength != 3 ||
                bc.player.hasStatus<PS::ARTIFACT>()) {
            return fail("#17b Ancient Potion resolved after Toy Ornithopter heal");
        }
    }

    // #17c: a lethal Fire Potion still completes the Toy trigger after the
    // potion effect wins the fight.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::TOY_ORNITHOPTER});
        bc.player.maxHp = 80;
        bc.player.curHp = 70;
        bc.monsters.arr[0].curHp = 1;
        bc.potions[0] = Potion::FIRE_POTION;
        bc.potionCount = 1;
        search::Action(search::ActionType::POTION, 0, 0).execute(bc);
        if (bc.outcome != Outcome::PLAYER_VICTORY || bc.player.curHp != 75 ||
                !bc.actionQueue.isEmpty()) {
            return fail("#17c lethal Fire Potion abandoned Toy Ornithopter heal");
        }
    }

    // #18: direct positive HP loss consumes Buffer before Tungsten Rod.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::FOSSILIZED_HELIX, RelicId::TUNGSTEN_ROD});
        const int before = bc.player.curHp;
        bc.player.loseHp(bc, 5, false);
        if (bc.player.curHp != before || bc.player.hasStatus<PS::BUFFER>()) {
            return fail("#18 Buffer did not intercept direct HP loss before Rod");
        }
        auto rodOnly = simulatorCorrectnessBattle({RelicId::TUNGSTEN_ROD});
        const int rodBefore = rodOnly.player.curHp;
        rodOnly.player.loseHp(rodOnly, 5, false);
        if (rodOnly.player.curHp != rodBefore - 4) {
            return fail("#18 Tungsten Rod direct-loss control changed");
        }
    }

    // #19: Neow's Lament only changes actual encounter entities, not the
    // reserved Gremlin Leader placeholder at slot zero.
    {
        auto bc = simulatorCorrectnessBattle({RelicId::NEOWS_LAMENT}, Card(CardId::FLEX), 10,
                                              MonsterEncounter::GREMLIN_LEADER);
        if (bc.monsters.monsterCount != 4 || bc.monsters.arr[0].idx != -1 ||
                bc.monsters.arr[0].curHp != 0) {
            return fail("#19 Neow's Lament assigned HP to a reserved monster slot");
        }
        for (int i = 1; i < bc.monsters.monsterCount; ++i) {
            if (bc.monsters.arr[i].idx < 0 || bc.monsters.arr[i].curHp != 1) {
                return fail("#19 Neow's Lament missed an actual monster");
            }
        }
    }

    std::cout << "simulator_correctness_pr9_19 PASS\n";
    return 0;
}

int testIssueFixes() {
    auto fail = [&](const char *msg) {
        std::cout << "issue_fixes FAIL: " << msg << '\n';
        return 1;
    };

    // Rewards::removeCardReward on a full rewards screen (5 card groups) must not read past the
    // array (libstdc++ assertions, on by default in GCC 15 Debug builds, abort on it) and must keep
    // the remaining groups in order.
    {
        Rewards r;
        const CardId ids[5] = {CardId::BASH, CardId::ANGER, CardId::CLEAVE, CardId::CLOTHESLINE, CardId::FLEX};
        for (const auto id : ids) {
            CardReward group;
            group.push_back(Card(id));
            r.addCardReward(group);
        }
        r.removeCardReward(2);
        if (r.cardRewardCount != 4 || r.cardRewards[0][0].getId() != CardId::BASH
                || r.cardRewards[1][0].getId() != CardId::ANGER || r.cardRewards[2][0].getId() != CardId::CLOTHESLINE
                || r.cardRewards[3][0].getId() != CardId::FLEX) {
            return fail("removeCardReward on 5 groups: wrong remaining groups");
        }
        r.removeCardReward(3);
        if (r.cardRewardCount != 3 || r.cardRewards[2][0].getId() != CardId::CLOTHESLINE) {
            return fail("removeCardReward of the last group: wrong remaining groups");
        }
    }

    // #56: chooseDiscardToHandCard must honor its forZeroCost parameter, not
    // the stale cardSelectInfo.cardSelectTask field.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        bc.cards.cardsInHand = 0;
        bc.cards.discardPile.clear();
        bc.cards.discardPile.push_back(CardInstance(CardId::BASH));
        // Stale task left over from a prior (non-Liquid-Memories) select.
        bc.cardSelectInfo.cardSelectTask = CardSelectTask::HOLOGRAM;
        bc.chooseDiscardToHandCard(0, true); // Liquid Memories zero-cost
        if (bc.cards.hand[0].costForTurn != 0) {
            return fail("liquid memories did not zero-cost with stale cardSelectTask");
        }
    }
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        bc.cards.cardsInHand = 0;
        bc.cards.discardPile.clear();
        bc.cards.discardPile.push_back(CardInstance(CardId::BASH));
        // Stale task left over from a prior Liquid Memories select: a Hologram
        // pickup must NOT be zero-cost.
        bc.cardSelectInfo.cardSelectTask = CardSelectTask::LIQUID_MEMORIES_POTION;
        bc.chooseDiscardToHandCard(0, false); // Hologram pickup
        if (bc.cards.hand[0].costForTurn == 0) {
            return fail("hologram pickup wrongly zero-costed by stale cardSelectTask");
        }
    }

    // #66: exitBattle must not underflow a 0-charge Omamori counter.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        gc.relics.add({RelicId::OMAMORI, 0});
        BattleContext bc;
        bc.init(gc, MonsterEncounter::WRITHING_MASS);
        bc.monsters.arr[0].miscInfo = 1; // Implant move was used
        bc.exitBattle(gc);
        if (gc.relics.getRelicValue(RelicId::OMAMORI) < 0) {
            return fail("omamori counter underflowed below 0");
        }
    }
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        gc.relics.add({RelicId::OMAMORI, 1});
        BattleContext bc;
        bc.init(gc, MonsterEncounter::WRITHING_MASS);
        bc.monsters.arr[0].miscInfo = 1;
        bc.exitBattle(gc);
        if (gc.relics.getRelicValue(RelicId::OMAMORI) != 0) {
            return fail("omamori counter not decremented from 1");
        }
    }

    // An eligible hallway Smoke Bomb is a legal action, is enumerated by both
    // searchers, and exits through normal bookkeeping without rewards.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        bc.potionCapacity = 3;
        bc.potions[0] = Potion::SMOKE_BOMB;
        bc.potionCount = 1;
        gc.curRoom = Room::MONSTER;
        gc.screenState = ScreenState::BATTLE;
        gc.info.encounter = MonsterEncounter::CULTIST;
        gc.regainControlAction = [](GameContext &g) { g.afterBattle(); };
        const search::Action useSmoke(search::ActionType::POTION, 0);
        if (!useSmoke.isValidAction(bc)) {
            return fail("eligible smoke bomb use was invalid");
        }
        useSmoke.execute(bc);
        if (bc.potions[0] != Potion::EMPTY_POTION_SLOT || bc.potionCount != 0
            || bc.outcome != Outcome::PLAYER_VICTORY) {
            return fail("eligible smoke bomb did not consume and terminate");
        }
        bc.exitBattle(gc);
        if (gc.screenState != ScreenState::MAP_SCREEN || gc.smokeBombUsed
            || gc.outcome != GameOutcome::UNDECIDED) {
            return fail("smoke bomb did not return to map without reward");
        }
    }
    // Face of Cleric still runs on a Smoke Bomb exit, while the reward screen
    // and event-specific continuation are skipped.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        gc.curRoom = Room::MONSTER;
        gc.screenState = ScreenState::BATTLE;
        gc.relics.add({RelicId::FACE_OF_CLERIC, 0});
        gc.curHp = 50;
        gc.maxHp = 80;
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        bc.potions[0] = Potion::SMOKE_BOMB;
        bc.potionCount = 1;
        gc.regainControlAction = [](GameContext &g) { g.afterBattle(); };
        search::Action(search::ActionType::POTION, 0).execute(bc);
        const int maxHpBeforeExit = gc.maxHp;
        const int curHpBeforeExit = bc.player.curHp;
        bc.exitBattle(gc);
        if (gc.maxHp != maxHpBeforeExit + 1 || gc.curHp != curHpBeforeExit + 7
            || gc.screenState != ScreenState::MAP_SCREEN) {
            return fail("Smoke Bomb skipped normal combat-exit bookkeeping");
        }
    }
    // Problem 46: Java DuVuDoll's counter is the master deck's CURSE-type card
    // count (Ascender's Bane included), set by onEquip and onMasterDeckChange;
    // atBattleStart grants that much Strength. STS_DU_VU_DOLL_COUNT_FIX=0
    // keeps the legacy data 0.
    for (const bool fix : {true, false}) {
        if (fix) unsetenv("STS_DU_VU_DOLL_COUNT_FIX");
        else setenv("STS_DU_VU_DOLL_COUNT_FIX", "0", 1);
        GameContext gc(CharacterClass::IRONCLAD, 464646464u, 20);
        gc.obtainRelic(RelicId::DU_VU_DOLL);
        const int equipped = gc.relics.getRelicValueRef(RelicId::DU_VU_DOLL);
        gc.deck.obtain(gc, Card(CardId::REGRET));
        gc.deck.obtain(gc, Card(CardId::INFLAME));
        const int withRegret = gc.relics.getRelicValueRef(RelicId::DU_VU_DOLL);
        int regretIdx = -1;
        for (int i = 0; i < gc.deck.size(); ++i)
            if (gc.deck.cards[i].getId() == CardId::REGRET) regretIdx = i;
        gc.deck.obtain(gc, Card(CardId::DOUBT));
        gc.deck.remove(gc, regretIdx);
        const int afterRemove = gc.relics.getRelicValueRef(RelicId::DU_VU_DOLL);
        gc.curRoom = Room::MONSTER;
        gc.screenState = ScreenState::BATTLE;
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        const int strength = bc.player.getStatus<PS::STRENGTH>();
        unsetenv("STS_DU_VU_DOLL_COUNT_FIX");
        const int expected[] = {1, 2, 2, 2};
        const int actual[] = {equipped, withRegret, afterRemove, strength};
        for (int i = 0; i < 4; ++i) {
            if (actual[i] != (fix ? expected[i] : 0)) {
                std::cerr << "fix=" << fix << " step " << i << " got " << actual[i] << '\n';
                return fail("Du-Vu Doll counter does not track the master-deck curse count");
            }
        }
    }
    // Issue #641: Java makes the reward RNG rolls even when no reward is
    // granted. A Smoke Bomb escape rolls gold (treasureRng), an elite relic
    // (relicRng, popped from its pool; Black Star adds a second) and a potion
    // (potionRng, potionChance) but no card reward; the reward-less Colosseum
    // slaver fight rolls a potion whether won or escaped.
    // STS_REWARDLESS_COMBAT_RNG_FIX=0 skips them (legacy).
    {
        struct RngState {
            int treasure, potion, relic, card, chance; std::size_t pools; ScreenState screen;
        };
        auto exitCombat = [](bool fix, Room room, MonsterEncounter encounter, bool smoke, bool blackStar) {
            if (fix) unsetenv("STS_REWARDLESS_COMBAT_RNG_FIX");
            else setenv("STS_REWARDLESS_COMBAT_RNG_FIX", "0", 1);
            GameContext gc(CharacterClass::IRONCLAD, 641641641u, 0);
            gc.curRoom = room;
            if (blackStar) gc.relics.add({RelicId::BLACK_STAR, 0});
            if (room == Room::EVENT) {
                gc.act = 2;
                gc.floorNum = 25;
                gc.curMapNodeY = 9;
                gc.curEvent = Event::COLOSSEUM;
                gc.setupEvent();
                gc.chooseEventOption(0);
            } else {
                gc.screenState = ScreenState::BATTLE;
                gc.regainControlAction = [](GameContext &g) { g.afterBattle(); };
            }
            BattleContext bc;
            bc.init(gc, encounter);
            if (smoke) {
                bc.potions[0] = Potion::SMOKE_BOMB;
                bc.potionCount = 1;
                search::Action(search::ActionType::POTION, 0).execute(bc);
            } else {
                bc.outcome = Outcome::PLAYER_VICTORY;
            }
            bc.exitBattle(gc);
            unsetenv("STS_REWARDLESS_COMBAT_RNG_FIX");
            return RngState{gc.treasureRng.counter, gc.potionRng.counter, gc.relicRng.counter,
                            gc.cardRng.counter, gc.potionChance,
                            gc.commonRelicPool.size() + gc.uncommonRelicPool.size() + gc.rareRelicPool.size(),
                            gc.screenState};
        };
        struct Case { Room room; MonsterEncounter encounter; bool smoke; bool blackStar; const char *name; };
        for (const Case c : {Case{Room::MONSTER, MonsterEncounter::CULTIST, true, false, "hallway escape"},
                             Case{Room::ELITE, MonsterEncounter::GREMLIN_NOB, true, false, "elite escape"},
                             Case{Room::ELITE, MonsterEncounter::GREMLIN_NOB, true, true, "elite escape with Black Star"},
                             Case{Room::EVENT, MonsterEncounter::COLOSSEUM_EVENT_SLAVERS, true, false, "slaver escape"},
                             Case{Room::EVENT, MonsterEncounter::COLOSSEUM_EVENT_SLAVERS, false, false, "slaver win"}}) {
            const RngState legacy = exitCombat(false, c.room, c.encounter, c.smoke, c.blackStar);
            const RngState fixed = exitCombat(true, c.room, c.encounter, c.smoke, c.blackStar);
            const bool elite = c.room == Room::ELITE;
            if (fixed.treasure - legacy.treasure != (c.room == Room::EVENT ? 0 : 1)
                    || fixed.potion - legacy.potion < 1
                    || std::abs(fixed.chance - legacy.chance) != 10
                    || (fixed.relic > legacy.relic) != elite
                    || fixed.relic - legacy.relic != (elite ? (c.blackStar ? 2 : 1) : 0)
                    || legacy.pools - fixed.pools != (elite ? (c.blackStar ? 2u : 1u) : 0u)
                    || fixed.card != legacy.card
                    || fixed.screen != legacy.screen) {
                std::cerr << c.name << '\n';
                return fail("reward-less combat end did not make exactly Java's reward RNG rolls");
            }
        }
    }
    // Acquiring Calling Bell rolls and discards one card reward (cardRng)
    // before its three relics; STS_CALLING_BELL_CARD_RNG_FIX=0 skips it.
    {
        auto takeBell = [](bool fix) {
            if (fix) unsetenv("STS_CALLING_BELL_CARD_RNG_FIX");
            else setenv("STS_CALLING_BELL_CARD_RNG_FIX", "0", 1);
            GameContext gc(CharacterClass::IRONCLAD, 641641641u, 20);
            gc.obtainRelic(RelicId::CALLING_BELL);
            unsetenv("STS_CALLING_BELL_CARD_RNG_FIX");
            return gc;
        };
        const GameContext legacy = takeBell(false);
        const GameContext fixed = takeBell(true);
        const auto &lr = legacy.info.rewardsContainer;
        const auto &fr = fixed.info.rewardsContainer;
        bool sameRelics = lr.relicCount == 3 && fr.relicCount == 3;
        for (int i = 0; sameRelics && i < 3; ++i) sameRelics = lr.relics[i] == fr.relics[i];
        if (fixed.cardRng.counter <= legacy.cardRng.counter || !sameRelics
                || fixed.relicRng.counter != legacy.relicRng.counter
                || fr.cardRewardCount != 0 || fixed.screenState != ScreenState::REWARDS) {
            return fail("Calling Bell did not roll exactly one discarded card reward before its relics");
        }
    }
    // Colosseum's fight continuations bypass afterBattle(): a slaver escape
    // must still clear smokeBombUsed and reopen the event, and a Nob escape
    // must forfeit the Victory rewards and return to the map.
    {
        GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
        gc.act = 2;
        gc.floorNum = 25;
        gc.curMapNodeY = 9;
        gc.curRoom = Room::EVENT;
        gc.curEvent = Event::COLOSSEUM;
        gc.setupEvent();
        auto escape = [&](MonsterEncounter encounter) {
            gc.chooseEventOption(encounter == MonsterEncounter::COLOSSEUM_EVENT_SLAVERS ? 0 : 1);
            if (gc.screenState != ScreenState::BATTLE || gc.info.encounter != encounter) return false;
            BattleContext bc;
            bc.init(gc, encounter);
            bc.potions[0] = Potion::SMOKE_BOMB;
            bc.potionCount = 1;
            const search::Action useSmoke(search::ActionType::POTION, 0);
            if (!useSmoke.isValidAction(bc)) return false;
            useSmoke.execute(bc);
            bc.exitBattle(gc);
            return !gc.smokeBombUsed && gc.outcome == GameOutcome::UNDECIDED;
        };
        if (!escape(MonsterEncounter::COLOSSEUM_EVENT_SLAVERS)
                || gc.screenState != ScreenState::EVENT_SCREEN || gc.info.eventData != 1) {
            return fail("Colosseum slaver Smoke Bomb escape left smokeBombUsed or skipped the event");
        }
        const int goldBefore = gc.gold;
        if (!escape(MonsterEncounter::COLOSSEUM_EVENT_NOBS)
                || gc.screenState != ScreenState::MAP_SCREEN || gc.gold != goldBefore) {
            return fail("Colosseum Nob Smoke Bomb escape left smokeBombUsed or granted rewards");
        }
    }
    // Dead Adventurer, Masked Bandits and the Mushrooms set their reward
    // screen as the fight continuation, bypassing afterBattle(): an escape
    // must forfeit those rewards, clear smokeBombUsed and return to the map.
    {
        struct Case { Event event; int act; int option; const char *name; };
        for (const Case c : {Case{Event::DEAD_ADVENTURER, 1, 0, "Dead Adventurer"},
                             Case{Event::MASKED_BANDITS, 2, 1, "Masked Bandits"},
                             Case{Event::HYPNOTIZING_COLORED_MUSHROOMS, 1, 0, "Mushrooms"}}) {
            bool fought = false;
            for (std::uint64_t seed = 123456789; seed < 123456789 + 64 && !fought; ++seed) {
                GameContext gc(CharacterClass::IRONCLAD, seed, 0);
                gc.act = c.act;
                gc.floorNum = c.act == 1 ? 8 : 25;
                gc.curMapNodeY = 7;
                gc.curRoom = Room::EVENT;
                gc.curEvent = c.event;
                gc.setupEvent();
                // Dead Adventurer may need several searches before the fight.
                for (int i = 0; i < 3 && gc.screenState == ScreenState::EVENT_SCREEN; ++i)
                    gc.chooseEventOption(c.option);
                if (gc.screenState != ScreenState::BATTLE) continue;
                fought = true;
                const int goldBefore = gc.gold;
                const auto relicsBefore = gc.relics.relics.size();
                BattleContext bc;
                bc.init(gc, gc.info.encounter);
                bc.potions[0] = Potion::SMOKE_BOMB;
                bc.potionCount = 1;
                const search::Action useSmoke(search::ActionType::POTION, 0);
                if (!useSmoke.isValidAction(bc)) return fail("event fight rejected Smoke Bomb");
                useSmoke.execute(bc);
                bc.exitBattle(gc);
                if (gc.smokeBombUsed || gc.outcome != GameOutcome::UNDECIDED
                        || gc.screenState != ScreenState::MAP_SCREEN || gc.gold != goldBefore
                        || gc.relics.relics.size() != relicsBefore) {
                    { std::cerr << c.name << '\n'; return fail("event Smoke Bomb escape granted rewards or kept smokeBombUsed"); }
                }
            }
            if (!fought) { std::cerr << c.name << '\n'; return fail("event Smoke Bomb test found no seed reaching the fight"); }
        }
    }
    // Face of Cleric (Java onVictory) gains exactly +1 max HP after every
    // won or escaped event fight, including those whose continuation
    // replaces afterBattle() (Colosseum, Dead Adventurer, Masked Bandits,
    // Mushrooms, Mind Bloom).
    {
        struct Case { Event event; int act; int option; const char *name; };
        for (const bool escapeFight : {false, true}) {
            for (const Case c : {Case{Event::COLOSSEUM, 2, 0, "Colosseum slavers"},
                                 Case{Event::COLOSSEUM, 2, 1, "Colosseum Nobs"},
                                 Case{Event::DEAD_ADVENTURER, 1, 0, "Dead Adventurer"},
                                 Case{Event::MASKED_BANDITS, 2, 1, "Masked Bandits"},
                                 Case{Event::HYPNOTIZING_COLORED_MUSHROOMS, 1, 0, "Mushrooms"},
                                 Case{Event::MINDBLOOM, 3, 0, "Mind Bloom"},
                                 Case{Event::MYSTERIOUS_SPHERE, 3, 0, "Mysterious Sphere"}}) {
                // Mind Bloom fights a boss, which blocks Smoke Bomb.
                if (escapeFight && c.event == Event::MINDBLOOM) continue;
                bool fought = false;
                for (std::uint64_t seed = 123456789; seed < 123456789 + 64 && !fought; ++seed) {
                    GameContext gc(CharacterClass::IRONCLAD, seed, 0);
                    gc.act = c.act;
                    gc.floorNum = c.act == 1 ? 8 : (c.act == 2 ? 25 : 42);
                    gc.curMapNodeY = 9;
                    gc.curRoom = Room::EVENT;
                    gc.curEvent = c.event;
                    gc.setupEvent();
                    gc.relics.add({RelicId::FACE_OF_CLERIC, 0});
                    if (c.event == Event::COLOSSEUM && c.option == 1) {
                        // Win the slaver fight first to reach the Nob choice.
                        gc.chooseEventOption(0);
                        BattleContext slavers;
                        slavers.init(gc, gc.info.encounter);
                        slavers.outcome = Outcome::PLAYER_VICTORY;
                        slavers.exitBattle(gc);
                        if (gc.screenState != ScreenState::EVENT_SCREEN) return fail("Colosseum slaver win did not reopen the event");
                    }
                    for (int i = 0; i < 3 && gc.screenState == ScreenState::EVENT_SCREEN; ++i)
                        gc.chooseEventOption(c.option);
                    if (gc.screenState != ScreenState::BATTLE) continue;
                    fought = true;
                    BattleContext bc;
                    bc.init(gc, gc.info.encounter);
                    if (escapeFight) {
                        bc.potions[0] = Potion::SMOKE_BOMB;
                        bc.potionCount = 1;
                        const search::Action useSmoke(search::ActionType::POTION, 0);
                        if (!useSmoke.isValidAction(bc)) { std::cerr << c.name << '\n'; return fail("event fight rejected Smoke Bomb"); }
                        useSmoke.execute(bc);
                    } else {
                        bc.outcome = Outcome::PLAYER_VICTORY;
                    }
                    const int maxHpBefore = bc.player.maxHp;
                    bc.exitBattle(gc);
                    if (gc.maxHp != maxHpBefore + 1 || gc.outcome != GameOutcome::UNDECIDED) {
                        std::cerr << c.name << (escapeFight ? " escape" : " victory")
                                  << " maxHp " << maxHpBefore << " -> " << gc.maxHp << '\n';
                        return fail("Face of Cleric did not fire exactly once after an event fight");
                    }
                }
                if (!fought) { std::cerr << c.name << '\n'; return fail("Face of Cleric test found no seed reaching the fight"); }
            }
        }
    }
    // Boss and SURROUNDED fights reject use, preserve the potion on direct
    // execution, and still expose the independent discard action.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        BattleContext boss;
        boss.init(gc, MonsterEncounter::HEXAGHOST);
        boss.potions[0] = Potion::SMOKE_BOMB;
        boss.potionCount = 1;
        const search::Action useSmoke(search::ActionType::POTION, 0);
        const search::Action discardSmoke(search::ActionType::POTION, 0, -1);
        if (!boss.smokeBombEscapeBlocked() || useSmoke.isValidAction(boss)
            || !discardSmoke.isValidAction(boss)) {
            return fail("boss Smoke Bomb legality was incorrect");
        }
        boss.drinkPotion(0); // defensive direct call must not consume it
        if (boss.potions[0] != Potion::SMOKE_BOMB || boss.potionCount != 1) {
            return fail("boss Smoke Bomb was consumed by direct execution");
        }
        discardSmoke.execute(boss);
        if (boss.potions[0] != Potion::EMPTY_POTION_SLOT || boss.potionCount != 0) {
            return fail("blocked Smoke Bomb discard did not consume only the discard");
        }
    }
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        BattleContext surrounded;
        surrounded.init(gc, MonsterEncounter::CULTIST);
        surrounded.player.buff<PS::SURROUNDED>();
        surrounded.potions[0] = Potion::SMOKE_BOMB;
        surrounded.potionCount = 1;
        const search::Action useSmoke(search::ActionType::POTION, 0);
        if (!surrounded.smokeBombEscapeBlocked() || useSmoke.isValidAction(surrounded)) {
            return fail("SURROUNDED Smoke Bomb use was valid");
        }
        surrounded.drinkPotion(0);
        if (surrounded.potions[0] != Potion::SMOKE_BOMB || surrounded.potionCount != 1) {
            return fail("SURROUNDED Smoke Bomb was consumed by direct use");
        }
    }
    // SimpleAgent must use the same live eligibility contract; an ordinary
    // potion remains a normal combat action.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        bc.potions[0] = Potion::BLOCK_POTION;
        bc.potionCount = 1;
        const int oldBlock = bc.player.block;
        search::SimpleAgent agent;
        if (agent.playPotion(bc) || bc.player.block <= oldBlock || bc.potionCount != 0) {
            return fail("ordinary potion path changed");
        }
    }
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        bc.potions[0] = Potion::SMOKE_BOMB;
        bc.potionCount = 1;
        search::SimpleAgent agent;
        agent.playPotion(bc);
        if (bc.outcome != Outcome::PLAYER_VICTORY || bc.potionCount != 0) {
            return fail("SimpleAgent did not use eligible Smoke Bomb");
        }
    }

    // #53: Fairy in a Bottle + Sacred Bark must revive at 60% max HP, not 1.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        gc.maxHp = 100;
        gc.curHp = 0;
        gc.potions[0] = Potion::FAIRY_POTION;
        gc.potionCount = 1;
        gc.relics.add({RelicId::SACRED_BARK, 0});
        gc.playerOnDie();
        if (gc.curHp != 60) {
            return fail("fairy+bark revive did not restore 60% max HP");
        }
    }
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        gc.maxHp = 100;
        gc.curHp = 0;
        gc.potions[0] = Potion::FAIRY_POTION;
        gc.potionCount = 1;
        gc.playerOnDie();
        if (gc.curHp != 30) {
            return fail("fairy revive without bark did not restore 30% max HP");
        }
    }

    // #63: Peace Pipe TOKE must keep the remove card-select screen open so a
    // pick can be made (regainControl is invoked when the pick is resolved).
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        gc.screenState = ScreenState::REST_ROOM;
        // Equivalent of the internal returnToMapAction: what a prior floor's
        // resolution leaves installed. Old TOKE code would invoke it eagerly.
        gc.regainControlAction = [](GameContext &gs) {
            gs.screenState = ScreenState::MAP_SCREEN;
            gs.regainControlAction = nullptr;
        };
        gc.chooseCampfireOption(4); // TOKE
        if (gc.screenState != ScreenState::CARD_SELECT
            || gc.info.selectScreenType != CardSelectScreenType::REMOVE) {
            return fail("toke did not open and keep the remove card-select screen");
        }
    }

    // #64: an event-fight regainControlAction lambda inherited by a branch
    // copy must consume the branch's RNG, never the captured original's.
    {
        GameContext live(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        live.curEvent = Event::DESIGNER_IN_SPIRE;
        live.screenState = ScreenState::EVENT_SCREEN;
        live.chooseEventOption(4); // remove + random upgrade; sets the lambda
        const int liveMiscCounter = live.miscRng.counter;
        GameContext branch = live; // branch copy inherits the pending lambda
        branch.chooseSelectCardScreenOption(0); // resolve the remove select
        if (live.miscRng.counter != liveMiscCounter) {
            return fail("branch event lambda advanced the original's miscRng");
        }
    }

    // #68: multi-select validation must require CARD_SELECT input state. After
    // a select resolves, cardSelectInfo.cardSelectTask is stale (EXHAUST_MANY /
    // GAMBLE masks are re-validated against it in fair-mode edge re-checks), so
    // MULTI_CARD_SELECT actions must not validate once inputState leaves
    // CARD_SELECT -- matching isValidSingleCardSelectAction's guard.
    {
        BattleContext bc = cardSelectFixture(CardSelectTask::EXHAUST_MANY, 2, false);
        search::Action valid(search::ActionType::MULTI_CARD_SELECT, 0b11); // hand idx {0,1}
        if (!valid.isValidAction(bc)) {
            return fail("multi-select EXHAUST_MANY mask invalid in CARD_SELECT state");
        }
        bc.inputState = InputState::PLAYER_NORMAL; // stale task remains installed
        if (valid.isValidAction(bc)) {
            return fail("multi-select EXHAUST_MANY validated with stale task outside CARD_SELECT");
        }
    }
    {
        BattleContext bc = cardSelectFixture(CardSelectTask::GAMBLE, 1, false);
        search::Action valid(search::ActionType::MULTI_CARD_SELECT, 0b101); // hand idx {0,2}
        if (!valid.isValidAction(bc)) {
            return fail("multi-select GAMBLE mask invalid in CARD_SELECT state");
        }
        bc.inputState = InputState::PLAYER_NORMAL; // stale task remains installed
        if (valid.isValidAction(bc)) {
            return fail("multi-select GAMBLE validated with stale task outside CARD_SELECT");
        }
    }

    // #67: default-constructed GameContext/BattleContext potion slots must be
    // EMPTY_POTION_SLOT (1), not Potion::INVALID (0), so obtainPotion does not
    // silently drop potions on an uninitialized context.
    {
        GameContext gc;
        for (int i = 0; i < 5; ++i) {
            if (gc.potions[i] != Potion::EMPTY_POTION_SLOT) {
                return fail("default GameContext potion slot is INVALID");
            }
        }
        BattleContext bc;
        for (int i = 0; i < 5; ++i) {
            if (bc.potions[i] != Potion::EMPTY_POTION_SLOT) {
                return fail("default BattleContext potion slot is INVALID");
            }
        }
    }

    // #84: anyCardBottled must be true when ANY bottle slot is active (a
    // bottled card exists), and remove() must keep the bottle indices aligned
    // when a card is removed from below a bottled card.
    {
        GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
        Deck d;
        d.obtainRaw(Card(CardId::STRIKE_RED));   // idx 0 (attack)
        d.obtainRaw(Card(CardId::DEFEND_RED));   // idx 1 (skill)
        d.obtainRaw(Card(CardId::IRON_WAVE));    // idx 2 (attack)
        d.obtainRaw(Card(CardId::DEMON_FORM));   // idx 3 (power)
        if (d.anyCardBottled()) {
            return fail("anyCardBottled true with no bottled cards");
        }
        d.bottleCard(1, CardType::SKILL);        // Bottled Lightning on idx 1
        if (!d.anyCardBottled()) {
            return fail("anyCardBottled false with one bottled card");
        }
        d.bottleCard(3, CardType::POWER);        // Bottled Tornado on idx 3
        d.bottleCard(0, CardType::ATTACK);       // Bottled Flame on idx 0
        if (!d.anyCardBottled()) {
            return fail("anyCardBottled false with three bottled cards");
        }
        d.remove(gc, 2);                         // remove the card between bottled cards
        if (!d.isCardBottled(2)) {
            return fail("bottle index not shifted after removal");
        }
        if (d.isCardBottled(3)) {
            return fail("bottle index stale after removal");
        }
    }

    // A new Ritual Dagger starts at 15 base damage (its misc), whether The
    // Nest or a direct obtain creates it, and a combat copy hits for 15.
    {
        GameContext gc(CharacterClass::IRONCLAD, 123456789, 0);
        gc.curRoom = Room::EVENT;
        gc.curEvent = Event::THE_NEST;
        gc.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
        gc.setupEvent();
        gc.chooseEventOption(1);
        const Card nestDagger = gc.deck.cards[gc.deck.size() - 1];
        if (nestDagger.getId() != CardId::RITUAL_DAGGER || nestDagger.misc != 15) {
            return fail("The Nest Ritual Dagger does not start at 15 damage");
        }
        gc.deck.obtain(gc, CardId::RITUAL_DAGGER);
        if (gc.deck.cards[gc.deck.size() - 1].misc != 15) {
            return fail("obtained Ritual Dagger does not start at 15 damage");
        }

        BattleContext bc;
        bc.init(gc, MonsterEncounter::CULTIST);
        while (bc.inputState != InputState::PLAYER_NORMAL && bc.outcome == Outcome::UNDECIDED) {
            bc.executeActions();
        }
        CardInstance dagger(nestDagger);
        dagger.uniqueId = 900;
        bc.cards.moveToHand(dagger);
        auto &cultist = bc.monsters.arr[0];
        cultist.block = 0;
        const int hpBefore = cultist.curHp;
        search::Action(search::ActionType::CARD, bc.cards.cardsInHand - 1, 0).execute(bc);
        if (hpBefore - cultist.curHp != 15) {
            return fail("new Ritual Dagger does not deal 15 damage");
        }
    }

    std::cout << "issue_fixes PASS\n";
    return 0;
}

int testObsIdentity(std::uint64_t seed) {
    GameContext gc(CharacterClass::IRONCLAD, seed, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    CombatObservation a = CombatObservation::fromBattleContext(bc);
    CombatObservation b = CombatObservation::fromBattleContext(bc);
    if (!(a == b) || a.visibleHash() != b.visibleHash()) {
        std::cout << "obs_identity FAIL: identical observations diverge\n";
        return 1;
    }
    if (a.hand.size() >= 2) {
        CombatObservation c = a;
        CardInstance tmp = c.hand[0]; c.hand[0] = c.hand[1]; c.hand[1] = tmp;
        if (!(a == c)) {
            std::cout << "obs_identity FAIL: hand multiset order not equal\n";
            return 1;
        }
        if (a.visibleHash() != c.visibleHash()) {
            std::cout << "obs_identity FAIL: equal observations hash differently\n";
            return 1;
        }
        CombatObservation d = a;
        d.hand[0] = CardInstance(d.hand[0].getId() == CardId::STRIKE_RED
                                     ? CardId::DEFEND_RED : CardId::STRIKE_RED, false);
        if (a == d) {
            std::cout << "obs_identity FAIL: different hand contents compare equal\n";
            return 1;
        }
    }

    // Decision context must be part of identity: a PLAYER_NORMAL state and a
    // CARD_SELECT state with otherwise identical fields are different decisions.
    CombatObservation e = a;
    e.inputState = InputState::CARD_SELECT;
    e.cardSelectTask = CardSelectTask::WARCRY;
    e.pickCount = 1;
    e.canPickZero = false;
    e.canPickAnyNumber = false;
    if (a == e || a.visibleHash() == e.visibleHash()) {
        std::cout << "obs_identity FAIL: decision context (inputState/task) ignored\n";
        return 1;
    }
    CombatObservation f = e;
    f.cardSelectTask = CardSelectTask::SEEK;
    if (e == f || e.visibleHash() == f.visibleHash()) {
        std::cout << "obs_identity FAIL: different card-select tasks conflated\n";
        return 1;
    }
    CombatObservation g = e;
    g.cardSelectOffers = {CardId::STRIKE_RED, CardId::DEFEND_RED, CardId::STRIKE_RED};
    if (e == g || e.visibleHash() == g.visibleHash()) {
        std::cout << "obs_identity FAIL: different card-select offers conflated\n";
        return 1;
    }
    CombatObservation h = e;
    h.pickCount = 2;
    if (e == h || e.visibleHash() == h.visibleHash()) {
        std::cout << "obs_identity FAIL: different pickCount conflated\n";
        return 1;
    }
    std::cout << "obs_identity PASS\n";
    return 0;
}

// BattleContext binary round-trip contract. The serializer captures the visible
// state + 6 RNG streams (skipping the transient ActionQueue/CardQueue and
// execution flags), and the round-trip correctness contract is
// combatExtractFeatures identity:
//   combatExtractFeatures(bc) == combatExtractFeatures(deserialize(serialize(bc)))
// Byte-for-byte feature equality plus RNG-stream equality across multiple
// seeds, encounters, and several executed turns of play.
int testBattleContextRoundtrip() {
    search::g_richCombatFeatures = true;   // the 1766-feature rich path
    const MonsterEncounter encounters[] = {
        MonsterEncounter::JAW_WORM, MonsterEncounter::CULTIST,
        MonsterEncounter::GREMLIN_NOB, MonsterEncounter::SLIME_BOSS,
    };
    const int nf = search::combatFeatureCount();
    int failures = 0;
    for (std::uint64_t seed = 0; seed < 4; ++seed) {
        for (MonsterEncounter enc : encounters) {
            GameContext gc(CharacterClass::IRONCLAD, seed, 0);
            BattleContext bc;
            bc.init(gc, enc);
            // Execute several turns of random legal play (cards + END_TURN,
            // card-select actions included) so the round-trip is exercised on
            // a non-trivial, action-advanced state.
            std::mt19937 rng(seed * 2654435761u + (std::uint32_t)enc + 1);
            int guard = 0;
            while (bc.outcome == Outcome::UNDECIDED && bc.turn < 3 && guard++ < 300) {
                const auto legal = bc.inputState == InputState::CARD_SELECT
                    ? cardSelectGroundTruth(bc) : playerNormalGroundTruth(bc);
                if (legal.empty()) break;
                const search::Action a(legal[rng() % legal.size()]);
                if (!a.isValidAction(bc)) break;
                a.execute(bc);
            }

            const std::vector<std::uint8_t> bytes = sts::serializeBattleContext(bc);
            const BattleContext restored =
                sts::deserializeBattleContext(bytes.data(), bytes.size());

            std::vector<float> f1(nf), f2(nf);
            search::combatExtractFeatures(bc, f1.data());
            search::combatExtractFeatures(restored, f2.data());
            bool same = true;
            int badIdx = -1;
            for (int i = 0; i < nf; ++i) {
                if (f1[i] != f2[i]) { same = false; badIdx = i; break; }
            }
            const bool stateSame = bc.inputState == restored.inputState
                && bc.turn == restored.turn && bc.player.curHp == restored.player.curHp
                && bc.cards.cardsInHand == restored.cards.cardsInHand
                && (int)bc.cards.drawPile.size() == (int)restored.cards.drawPile.size()
                && bc.cardSelectInfo.cardSelectTask == restored.cardSelectInfo.cardSelectTask;
            const bool rngSame = bc.aiRng.counter == restored.aiRng.counter
                && bc.aiRng.seed0 == restored.aiRng.seed0
                && bc.aiRng.seed1 == restored.aiRng.seed1
                && bc.cardRandomRng.counter == restored.cardRandomRng.counter
                && bc.cardRandomRng.seed0 == restored.cardRandomRng.seed0
                && bc.cardRandomRng.seed1 == restored.cardRandomRng.seed1
                && bc.miscRng.counter == restored.miscRng.counter
                && bc.miscRng.seed0 == restored.miscRng.seed0
                && bc.miscRng.seed1 == restored.miscRng.seed1
                && bc.monsterHpRng.counter == restored.monsterHpRng.counter
                && bc.monsterHpRng.seed0 == restored.monsterHpRng.seed0
                && bc.monsterHpRng.seed1 == restored.monsterHpRng.seed1
                && bc.potionRng.counter == restored.potionRng.counter
                && bc.potionRng.seed0 == restored.potionRng.seed0
                && bc.potionRng.seed1 == restored.potionRng.seed1
                && bc.shuffleRng.counter == restored.shuffleRng.counter
                && bc.shuffleRng.seed0 == restored.shuffleRng.seed0
                && bc.shuffleRng.seed1 == restored.shuffleRng.seed1;
            if (!same || !rngSame || !stateSame || restored.actionQueue.size != 0) {
                ++failures;
                std::cout << "battlecontext_roundtrip FAIL: seed " << seed
                          << " encounter " << monsterEncounterEnumNames[(int)enc]
                          << " turn " << bc.turn
                          << (same ? "" : " features differ at index " + std::to_string(badIdx))
                          << (rngSame ? "" : " RNG streams differ")
                          << (stateSame ? "" : " decision-state fields differ (inputState/turn/hp/hand/task)")
                          << (restored.actionQueue.size == 0 ? "" : " action queue non-empty")
                          << '\n';
            }
        }
    }
    if (failures == 0) {
        std::cout << "battlecontext_roundtrip PASS\n";
        return 0;
    }
    std::cout << "battlecontext_roundtrip FAIL (" << failures << " cases)\n";
    return 1;
}

// Simulator-health monitor: issue-87 regression. Empty-hand multi-select tasks
// have one canonical legal action: MULTI_CARD_SELECT mask=0. Executing it must
// resolve CARD_SELECT normally without producing a zero-progression diagnostic.
int testSimHealthGambleEmptyHand() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) {
            std::cout << "    " << msg << '\n';
            ++failures;
        }
    };

    const auto nlpBefore = search::g_simHealthFailureCounts[(int)search::SimHealthFailure::NO_LEGAL_PROGRESSION];
    {
        BattleContext bc = cardSelectFixture(CardSelectTask::GAMBLE, 1, false);
        bc.cards.cardsInHand = 0;   // issue-87 shape: empty hand at GAMBLE
        const auto actions = search::Action::enumerateCardSelectActions(bc);
        check(actions.size() == 1, "empty-hand GAMBLE must enumerate one action");
        if (actions.size() == 1) {
            check(actions[0].getActionType() == search::ActionType::MULTI_CARD_SELECT,
                  "empty-hand GAMBLE action must be MULTI_CARD_SELECT");
            check(actions[0].getSelectedIdxs().empty(),
                  "empty-hand GAMBLE action must select no cards");
            check(actions[0].isValidAction(bc),
                  "empty-hand GAMBLE mask=0 must validate");
            actions[0].execute(bc);
            check(bc.inputState != InputState::CARD_SELECT,
                  "empty-hand GAMBLE execution must leave CARD_SELECT");
        }
    }
    {
        BattleContext bc = cardSelectFixture(CardSelectTask::EXHAUST_MANY, 2, false);
        bc.cards.cardsInHand = 0;   // empty-hand multi-select regression
        const auto actions = search::Action::enumerateCardSelectActions(bc);
        check(actions.size() == 1, "empty-hand EXHAUST_MANY must enumerate one action");
        if (actions.size() == 1) {
            check(actions[0].getActionType() == search::ActionType::MULTI_CARD_SELECT,
                  "empty-hand EXHAUST_MANY action must be MULTI_CARD_SELECT");
            check(actions[0].getSelectedIdxs().empty(),
                  "empty-hand EXHAUST_MANY action must select no cards");
            check(actions[0].isValidAction(bc),
                  "empty-hand EXHAUST_MANY mask=0 must validate");
            actions[0].execute(bc);
            check(bc.inputState != InputState::CARD_SELECT,
                  "empty-hand EXHAUST_MANY execution must leave CARD_SELECT");
        }
    }
    const int nlpFired = search::g_simHealthFailureCounts[(int)search::SimHealthFailure::NO_LEGAL_PROGRESSION] - nlpBefore;
    check(nlpFired == 0,
          "empty-hand GAMBLE must not fire NO_LEGAL_PROGRESSION (got "
          + std::to_string(nlpFired) + ")");

    if (failures == 0) {
        std::cout << "simhealth_gamble_empty_hand PASS\n";
        return 0;
    }
    std::cout << "simhealth_gamble_empty_hand FAIL (" << failures << " cases)\n";
    return 1;
}

// Gambler's Brew is not a legal PLAYER_NORMAL action when the hand is empty:
// using it would open GAMBLE with no selectable cards. A non-empty hand must
// retain the normal potion-use legality.
int testGamblersBrewLegality() {
    GameContext gc(CharacterClass::IRONCLAD, 0xABCDEFu, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    bc.inputState = InputState::PLAYER_NORMAL;
    bc.potions[0] = Potion::GAMBLERS_BREW;
    bc.potionCount = 1;
    const search::Action useBrew(search::ActionType::POTION, 0, 0);

    bc.cards.cardsInHand = 0;
    if (useBrew.isValidAction(bc)) {
        std::cout << "gamblers_brew_legality FAIL: empty-hand use was legal\n";
        return 1;
    }

    bc.cards.cardsInHand = 1;
    bc.cards.hand[0] = CardInstance(CardId::STRIKE_RED);
    if (!useBrew.isValidAction(bc)) {
        std::cout << "gamblers_brew_legality FAIL: non-empty-hand use was illegal\n";
        return 1;
    }

    std::cout << "gamblers_brew_legality PASS\n";
    return 0;
}

// Simulator-health monitor: ACTION_SELECTION_FAILED classification (Test C).
// When canonical live actions exist but root/action selection fails, the
// monitor must classify the failure as ACTION_SELECTION_FAILED, not
// NO_LEGAL_PROGRESSION. This is the classification contract used at the
// fair-S2 invalid-pick guard. The contract is unit-tested here on controlled states,
// plus the reporter/counter wiring for the new reason.
int testSimHealthSelectionFailure() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) {
            std::cout << "    " << msg << '\n';
            ++failures;
        }
    };

    // (a) Genuinely empty canonical action set -> NO_LEGAL_PROGRESSION.
    {
        BattleContext bc = cardSelectFixture(CardSelectTask::SECRET_WEAPON, 1, false);
        bc.cards.drawPile.clear();
        bc.cards.drawPile.concreteCards().push_back(CardInstance(CardId::DEFEND_RED));
        check(!search::hasLegalProgressionAction(bc),
              "empty SECRET_WEAPON options must have no legal progression action");
        check(search::classifySelectionFailure(bc) == search::SimHealthFailure::NO_LEGAL_PROGRESSION,
              "empty canonical set must classify as NO_LEGAL_PROGRESSION");
    }

    // (b) Legal live actions exist -> a selection failure must classify as
    //     ACTION_SELECTION_FAILED, and the per-reason counter must count it.
    {
        BattleContext bc = cardSelectFixture(CardSelectTask::GAMBLE, 1, false);  // 5-card hand -> subsets
        check(search::hasLegalProgressionAction(bc),
              "GAMBLE with a 5-card hand must have legal progression actions");
        check(search::classifySelectionFailure(bc) == search::SimHealthFailure::ACTION_SELECTION_FAILED,
              "legal actions present + selection failure must classify as ACTION_SELECTION_FAILED");
        const int asfBefore = search::g_simHealthFailureCounts[(int)search::SimHealthFailure::ACTION_SELECTION_FAILED];
        const int totalBefore = search::g_simHealthFailureCount;
        search::reportSimHealthFailure(bc, search::SimHealthFailure::ACTION_SELECTION_FAILED);
        check(search::g_simHealthFailureCounts[(int)search::SimHealthFailure::ACTION_SELECTION_FAILED] == asfBefore + 1,
              "ACTION_SELECTION_FAILED must be countable by the per-reason counter");
        check(search::g_simHealthFailureCount == totalBefore + 1,
              "total failure counter must also increment");
    }

    // (c) PLAYER_NORMAL always has a legal progression action (END_TURN).
    {
        BattleContext bc = playerNormalFixture(12345, 3);
        check(search::hasLegalProgressionAction(bc),
              "PLAYER_NORMAL must always have a legal progression action (END_TURN)");
        check(search::classifySelectionFailure(bc) == search::SimHealthFailure::ACTION_SELECTION_FAILED,
              "PLAYER_NORMAL selection failure must classify as ACTION_SELECTION_FAILED");
    }

    // (d) A decided battle is not an agent decision boundary.
    {
        BattleContext bc = cardSelectFixture(CardSelectTask::GAMBLE, 1, false);
        bc.outcome = Outcome::PLAYER_VICTORY;
        check(!search::hasLegalProgressionAction(bc),
              "a decided battle must not report legal progression actions");
    }

    if (failures == 0) {
        std::cout << "simhealth_selection_failure PASS\n";
        return 0;
    }
    std::cout << "simhealth_selection_failure FAIL (" << failures << " cases)\n";
    return 1;
}

int testTrainingIntegrity() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char *msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };
    check(search::isValidTrainingTerminal(true, 0, 0),
          "decided victory/loss with no health failure is valid");
    check(search::isValidTrainingTerminal(false, 0, 0, true),
          "clean unresolved bounded bootstrap is valid");
    check(!search::isValidTrainingTerminal(false, 0, 0),
          "unresolved ordinary label is invalid");
    check(!search::isValidTrainingTerminal(true, 0, 1),
          "health-failed decided label is invalid");
    check(!search::isValidTrainingTerminal(false, 0, 1, true),
          "health-failed bootstrap is invalid");
    check(!search::hasCompleteCounterfactualFutureSet(1, 2, 2),
          "one valid and one invalid future quarantines the label rather than averaging with zero");
    check(search::hasCompleteCounterfactualFutureSet(2, 2, 2),
          "all requested counterfactual futures permit a label");
    check(search::hasCompleteCounterfactualFutureSet(3, 3, 2),
          "adaptive extra futures remain valid when every evaluated future succeeded");
    {
        BattleContext bc = playerNormalFixture(0xFACEu, 3);
        const int totalBefore = search::g_simHealthFailureCount;
        const int reasonBefore = search::g_simHealthFailureCounts[
            (int)search::SimHealthFailure::ACTION_SELECTION_FAILED];
        search::reportSimHealthFailure(bc, search::SimHealthFailure::ACTION_SELECTION_FAILED);
        const int branchDelta = search::g_simHealthFailureCount - totalBefore;
        check(branchDelta == 1, "branch failure increments canonical total exactly once");
        check(search::g_simHealthFailureCounts[(int)search::SimHealthFailure::ACTION_SELECTION_FAILED]
              == reasonBefore + 1, "branch failure increments canonical per-reason count");
        int reasonSum = 0;
        for (const int count : search::g_simHealthFailureCounts) reasonSum += count;
        check(reasonSum == search::g_simHealthFailureCount,
              "canonical total remains consistent with per-reason counts");
        check(search::isValidTrainingTerminal(true, totalBefore,
                                              search::g_simHealthFailureCount - branchDelta),
              "excluding only branch-local failures preserves a clean source run");
        check(!search::isValidTrainingTerminal(true, totalBefore,
                                               search::g_simHealthFailureCount),
              "unexcluded health failure invalidates a source run");
    }
    if (failures == 0) {
        std::cout << "training_integrity PASS\n";
        return 0;
    }
    std::cout << "training_integrity FAIL (" << failures << " cases)\n";
    return 1;
}

// simhealth_load <path>: deserialize a sim-health capture .bin and print its
// key fields. Load-only proof that a captured snapshot round-trips (used to
// verify STS_SIM_HEALTH_CAPTURE_DIR outputs; no replay).
int simHealthLoad(const std::string &path) {
    std::ifstream bin(path, std::ios::binary);
    if (!bin) {
        std::cout << "simhealth_load FAIL: cannot open " << path << '\n';
        return 1;
    }
    std::vector<std::uint8_t> blob((std::istreambuf_iterator<char>(bin)),
                                   std::istreambuf_iterator<char>());
    const BattleContext bc = sts::deserializeBattleContext(blob.data(), blob.size());
    if (bc.encounter == MonsterEncounter::INVALID) {
        std::cout << "simhealth_load FAIL: malformed/corrupt blob " << path << '\n';
        return 1;
    }
    std::cout << "seed=" << bc.seed << '\n';
    std::cout << "floor=" << bc.floorNum << '\n';
    std::cout << "encounter=" << monsterEncounterEnumNames[(int)bc.encounter]
              << '(' << (int)bc.encounter << ")\n";
    std::cout << "turn=" << bc.turn << '\n';
    std::cout << "outcome=" << battleOutcomeStrings[(int)bc.outcome]
              << '(' << (int)bc.outcome << ")\n";
    std::cout << "inputState=" << (int)bc.inputState << '\n';
    std::cout << "cardSelectTask=" << cardSelectTaskStrings[(int)bc.cardSelectInfo.cardSelectTask]
              << '(' << (int)bc.cardSelectInfo.cardSelectTask << ")\n";
    std::cout << "pickCount=" << bc.cardSelectInfo.pickCount << '\n';
    std::cout << "cardsInHand=" << bc.cards.cardsInHand << '\n';
    std::cout << "playerHp=" << bc.player.curHp << '/' << bc.player.maxHp << '\n';
    std::cout << "drawPile=" << bc.cards.drawPile.size()
              << " discardPile=" << bc.cards.discardPile.size()
              << " exhaustPile=" << bc.cards.exhaustPile.size() << '\n';
    std::cout << "simhealth_load PASS\n";
    return 0;
}

// Regression: Designer In-Spire event options 3 and 4 must not fall through to
// the next case. Before the fix, option 3 also paid the option-4 gold cost,
// opened a REMOVE card select, and lost 5 HP; option 4 also lost 5 HP.
int testDesignerInSpireOptions() {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string &msg) {
        if (!ok) {
            std::cout << "    " << msg << '\n';
            ++failures;
        }
    };

    // Ascension 15 => unfavorable => option 3 costs 75 gold, option 4 costs
    // 110 gold, and the option-5 HP loss is 5.
    GameContext gc(sts::CharacterClass::IRONCLAD, 0xDE51u, 15);
    gc.curEvent = Event::DESIGNER_IN_SPIRE;
    gc.gold = 500;
    gc.curHp = 80;
    gc.deck.obtain(gc, CardId::STRIKE_RED, 3);
    gc.regainControlAction = [](auto &gs) { gs.screenState = ScreenState::MAP_SCREEN; };

    // Option 3: pay 75 gold, then choose two distinct public transform targets.
    const auto beforeTransform=gc.deck.cards;
    gc.chooseEventOption(3);
    check(gc.gold == 425, "option 3: expected gold 425, got " + std::to_string(gc.gold));
    check(gc.curHp == 80, "option 3: expected hp 80, got " + std::to_string(gc.curHp));
    check(gc.screenState == ScreenState::CARD_SELECT
            && gc.info.selectScreenType == CardSelectScreenType::TRANSFORM
            && gc.info.toSelectCount == 2 && gc.info.haveSelectedCards.empty(),
          "option 3: expected an unselected two-card transform grid");
    check(gc.deck.cards.size() == beforeTransform.size() && std::equal(gc.deck.cards.begin(),gc.deck.cards.end(),beforeTransform.begin()), "option 3: deck changed before target selection");
    if(gc.screenState == ScreenState::CARD_SELECT && gc.info.toSelectCards.size() >= 2) {
        const int firstTarget=gc.info.toSelectCards[0].deckIdx;
        gc.chooseSelectCardScreenOption(0);
        check(gc.screenState == ScreenState::CARD_SELECT && gc.info.haveSelectedCards.size() == 1,
              "option 3: first selection must leave one pick outstanding");
        check(gc.deck.cards.size() == beforeTransform.size() && std::equal(gc.deck.cards.begin(),gc.deck.cards.end(),beforeTransform.begin()), "option 3: deck changed before both targets were selected");
        check(gc.info.toSelectCards[0].deckIdx != firstTarget, "option 3: selected target remained available");
        gc.chooseSelectCardScreenOption(0);
        check(gc.screenState == ScreenState::MAP_SCREEN && gc.deck.cards.size() == beforeTransform.size(),
              "option 3: completed transforms must preserve deck size and return to map");
        check(gc.gold == 425 && gc.curHp == 80, "option 3: selection charged extra gold or HP");
    } else check(false, "option 3: insufficient selectable transform targets");

    // Option 4: pay 110 gold, open a REMOVE card select (control not regained).
    gc.gold = 500;
    gc.curHp = 80;
    gc.screenState = ScreenState::EVENT_SCREEN;
    gc.chooseEventOption(4);
    check(gc.gold == 390, "option 4: expected gold 390, got " + std::to_string(gc.gold));
    check(gc.curHp == 80, "option 4: expected hp 80, got " + std::to_string(gc.curHp));
    check(gc.screenState == ScreenState::CARD_SELECT,
          "option 4: expected CARD_SELECT, got " + std::to_string((int)gc.screenState));
    check(gc.info.selectScreenType == CardSelectScreenType::REMOVE,
          "option 4: expected REMOVE card select, got " + std::to_string((int)gc.info.selectScreenType));
    check(gc.info.toSelectCount == 1,
          "option 4: expected 1 card to select, got " + std::to_string(gc.info.toSelectCount));

    if (failures == 0) {
        std::cout << "designer_in_spire PASS\n";
        return 0;
    }
    std::cout << "designer_in_spire FAIL (" << failures << " cases)\n";
    return 1;
}

// Regression test for the CardQueue overflow fix: the capacity assertions in
// CardQueue.cpp are guarded by sts_asserts (defined unconditionally in
// sts_common.h), so pushing an 11th item into the capacity-10 ring must abort
// in every build regime. A raw assert() would be compiled out under NDEBUG and
// the overflow would silently wrap and corrupt the ring buffer.
int testCardQueueOverflow() {
    pid_t pid = fork();
    if (pid == 0) {
        CardQueue q;
        for (int i = 0; i < CardQueue::capacity; ++i) {
            q.pushBack(CardQueueItem{});
        }
        q.pushBack(CardQueueItem{}); // must abort, not wrap
        _exit(0); // unreachable while the assertion fires
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid) {
        std::cout << "cardqueue_overflow FAIL (fork/waitpid error)\n";
        return 1;
    }
    if (WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT) {
        std::cout << "cardqueue_overflow PASS (overflow aborts)\n";
        return 0;
    }
    std::cout << "cardqueue_overflow FAIL (expected SIGABRT, status " << status << ")\n";
    return 1;
}
// Regression test for key collection in the default OOC policy chain: the
// rewards handlers must take the emerald (burning elite) and sapphire (chest)
// keys, and act-3+ rest rooms must take the ruby key (RECALL), otherwise
// Act 4 is unreachable (ScumSearchAgent2 follows the ADR-0063 Ruby rule: by
// default only the pre-boss campfire forces Recall). This pins the shared fallback behavior
// (ScumSearchAgent2::stepRewardsPolicy / REST_ROOM case and
// SimpleAgent::stepRestScreen); the apps/one_combat.cpp REWARDS/rest chains
// mirror these handlers.
extern bool g_collectKeys;
int testKeyCollection() {
    g_collectKeys = true;
    int failures = 0;
    auto check = [&](bool ok, const std::string &msg) {
        if (!ok) { std::cout << "    " << msg << '\n'; ++failures; }
    };

    // 1) Emerald key on the rewards screen is taken by stepRewardsPolicy.
    {
        GameContext gc(sts::CharacterClass::IRONCLAD, 1, 0);
        gc.screenState = ScreenState::REWARDS;
        gc.regainControlAction = [](auto &gs) { gs.screenState = ScreenState::MAP_SCREEN; };
        gc.info.rewardsContainer.emeraldKey = true;
        search::ScumSearchAgent2 agent;
        agent.rng = std::default_random_engine(1);
        agent.stepRewardsPolicy(gc);
        check(gc.hasKey(sts::Key::EMERALD_KEY),
              "stepRewardsPolicy: emerald key not taken");
    }

    // 2) Sapphire key on the rewards screen is taken by stepRewardsPolicy.
    {
        GameContext gc(sts::CharacterClass::IRONCLAD, 2, 0);
        gc.screenState = ScreenState::REWARDS;
        gc.regainControlAction = [](auto &gs) { gs.screenState = ScreenState::MAP_SCREEN; };
        gc.info.rewardsContainer.sapphireKey = true;
        search::ScumSearchAgent2 agent;
        agent.rng = std::default_random_engine(2);
        agent.stepRewardsPolicy(gc);
        check(gc.hasKey(sts::Key::SAPPHIRE_KEY),
              "stepRewardsPolicy: sapphire key not taken");
    }

    // 3) Ruby key at act-3 rest rooms (ScumSearchAgent2 fallback). ADR-0063 (default, STS_KEY_RUBY=policy):
    //    Recall is forced only at the pre-boss campfire (row 14), which every map has; an earlier act-3
    //    campfire is the policy's choice (here: Smith, 80/80 HP). ADR-0041 rules (STS_KEY_RUBY=first):
    //    Recall at the first act-3 campfire. heartKeyRules() is read from the environment once, so the
    //    ADR-0041 case sets the rules directly and the previous rules are restored afterwards.
    const auto restRuby = [&](int seed, int row, const char *what, bool expectRuby) {
        GameContext gc(sts::CharacterClass::IRONCLAD, seed, 0);
        gc.screenState = ScreenState::REST_ROOM;
        gc.regainControlAction = [](auto &gs) { gs.screenState = ScreenState::MAP_SCREEN; };
        gc.act = 3;
        gc.curMapNodeY = row;
        search::ScumSearchAgent2 agent;
        agent.rng = std::default_random_engine(seed);
        agent.stepOutOfCombatPolicy(gc);
        check(gc.hasKey(sts::Key::RUBY_KEY) == expectRuby,
              std::string("ScumSearchAgent2 REST_ROOM act 3 ") + what
              + (expectRuby ? ": ruby key not taken" : ": ruby key forced"));
    };
    {
        const auto saved = search::heartKeyRules();
        if (!std::getenv("STS_KEY_RUBY")) {
            restRuby(3, 14, "pre-boss campfire (ADR-0063 default)", true);
            restRuby(3, 5, "mid-act campfire (ADR-0063 default)", false);
        }
        search::heartKeyRules() = search::HeartKeyRules{};
        restRuby(3, 5, "mid-act campfire (ADR-0041 rules)", true);
        search::heartKeyRules() = saved;
    }

    // 4) Ruby key is taken at an act-3 rest room (SimpleAgent fallback).
    {
        GameContext gc(sts::CharacterClass::IRONCLAD, 4, 0);
        gc.screenState = ScreenState::REST_ROOM;
        gc.regainControlAction = [](auto &gs) { gs.screenState = ScreenState::MAP_SCREEN; };
        gc.act = 3;
        search::SimpleAgent agent;
        agent.stepRestScreen(gc);
        check(gc.hasKey(sts::Key::RUBY_KEY),
              "SimpleAgent::stepRestScreen act 3: ruby key not taken");
    }

    g_collectKeys = false;
    if (failures == 0) {
        std::cout << "keys_collect PASS\n";
        return 0;
    }
    std::cout << "keys_collect FAIL (" << failures << " cases)\n";
    return 1;
}

int testThornsRetaliationVictory() {
    int failures = 0;

    // Issue #50: player kills the last enemy with an attack while its Thorns
    // retaliation would be lethal. Real StS ends the fight on the killing blow:
    // the retaliation must never run and the outcome must stay PLAYER_VICTORY.
    GameContext gc(CharacterClass::IRONCLAD, 0x42, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);

    auto &m = bc.monsters.arr[0];
    m.curHp = 1;                 // one hit from death
    m.buff<MS::THORNS>(3);       // lethal retaliation for a 1 HP player
    bc.player.curHp = 1;

    bc.setState(InputState::EXECUTING_ACTIONS);
    bc.addToBot(Actions::AttackEnemy(0, 6)); // killing blow; Thorns queued to top
    bc.executeActions();

    if (bc.outcome != Outcome::PLAYER_VICTORY) {
        std::cout << "thorns_retaliation FAIL: outcome=" << (int)bc.outcome
                  << " (expected PLAYER_VICTORY=" << (int)Outcome::PLAYER_VICTORY << ")\n";
        ++failures;
    }

    if (failures == 0) {
        std::cout << "thorns_retaliation PASS\n";
        return 0;
    }
    std::cout << "thorns_retaliation FAIL (" << failures << " checks)\n";
    return 1;
}

int testAwakenedOneStage2() {
    int failures = 0;

    // Issue #51: Awakened One stage 1 dies first (half-dead, rebirth queued),
    // then both Cultists die in the same round. monstersAlive reaches 0 while
    // the boss is mid-revival; victory must NOT be granted yet and stage 2
    // (the rebirth turn) must still be reachable.
    GameContext gc(CharacterClass::IRONCLAD, 0x45, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::AWAKENED_ONE);

    bc.setState(InputState::EXECUTING_ACTIONS);
    bc.addToBot(Actions::DamageEnemy(2, 9999)); // Awakened One stage 1 dies first
    bc.addToBot(Actions::DamageEnemy(0, 9999)); // cultist
    bc.addToBot(Actions::DamageEnemy(1, 9999)); // cultist -> monstersAlive 0
    bc.executeActions();

    if (bc.outcome != Outcome::UNDECIDED) {
        std::cout << "awakened_one_stage2 FAIL: outcome=" << (int)bc.outcome
                  << " (expected UNDECIDED=" << (int)Outcome::UNDECIDED << ")\n";
        ++failures;
    }
    if (!bc.monsters.arr[2].isHalfDead()) {
        std::cout << "awakened_one_stage2 FAIL: Awakened One not half-dead after stage 1\n";
        ++failures;
    }
    if (bc.monsters.monstersAlive != 0) {
        std::cout << "awakened_one_stage2 FAIL: monstersAlive=" << bc.monsters.monstersAlive
                  << " (expected 0)\n";
        ++failures;
    }

    // Stage 2 must still be playable: run the Awakened One's rebirth turn.
    bc.monsters.arr[2].takeTurn(bc);
    if (bc.monsters.arr[2].isHalfDead()) {
        std::cout << "awakened_one_stage2 FAIL: still half-dead after rebirth turn\n";
        ++failures;
    }
    if (!bc.monsters.arr[2].hasStatus<MS::MINION_LEADER>()) {
        std::cout << "awakened_one_stage2 FAIL: no MINION_LEADER after rebirth (stage 2 missing)\n";
        ++failures;
    }
    if (bc.monsters.monstersAlive != 1) {
        std::cout << "awakened_one_stage2 FAIL: monstersAlive=" << bc.monsters.monstersAlive
                  << " after rebirth (expected 1)\n";
        ++failures;
    }

    if (failures == 0) {
        std::cout << "awakened_one_stage2 PASS\n";
        return 0;
    }
    std::cout << "awakened_one_stage2 FAIL (" << failures << " checks)\n";
    return 1;
}

// Issue #52: PoisonLoseHpAction must not be an empty stub. A poisoned monster
// takes poison damage (ignoring block) at end of turn and its poison counter
// decreases by 1.
int testPoisonLoseHp() {
    int failures = 0;

    GameContext gc(CharacterClass::IRONCLAD, 0x45, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);

    Monster &m = bc.monsters.arr[0];
    m.curHp = 20;
    m.maxHp = 20;
    m.block = 10;
    m.addDebuff<MS::POISON>(5);

    Actions::PoisonLoseHpAction(0)(bc);

    if (m.curHp != 15) {
        std::cout << "poison_lose_hp FAIL: curHp=" << m.curHp
                  << " (expected 15; poison damage must be applied)\n";
        ++failures;
    }
    if (m.block != 10) {
        std::cout << "poison_lose_hp FAIL: block=" << m.block
                  << " (expected 10; poison damage must ignore block)\n";
        ++failures;
    }
    if (m.getStatus<MS::POISON>() != 4) {
        std::cout << "poison_lose_hp FAIL: poison=" << m.getStatus<MS::POISON>()
                  << " (expected 4 after tick)\n";
        ++failures;
    }

    if (failures == 0) {
        std::cout << "poison_lose_hp PASS\n";
        return 0;
    }
    std::cout << "poison_lose_hp FAIL (" << failures << " checks)\n";
    return 1;
}

// Issue #57: TimeEaterPlayCardQueueItem must use the replayed card's own
// exhaust property, not the triggering card's.
int testTimeEaterExhaust() {
    int failures = 0;

    GameContext gc(CharacterClass::IRONCLAD, 0x45, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::TIME_EATER);

    // Triggering card is a non-exhaust Strike; the replayed card is Fiend
    // Fire (exhausts). The replayed item must exhaust.
    bc.curCardQueueItem = CardQueueItem(CardInstance(CardId::STRIKE_RED), 0, 1);
    CardQueueItem replayed(CardInstance(CardId::FIEND_FIRE), 0, 1);
    replayed.exhaustOnUse = false;

    Actions::TimeEaterPlayCardQueueItem(replayed)(bc);

    if (!bc.curCardQueueItem.exhaustOnUse) {
        std::cout << "time_eater_exhaust FAIL: replayed Fiend Fire did not exhaust\n";
        ++failures;
    }
    if (bc.curCardQueueItem.card.getId() != CardId::FIEND_FIRE) {
        std::cout << "time_eater_exhaust FAIL: curCardQueueItem card is not the replayed card\n";
        ++failures;
    }
    if (bc.curCardQueueItem.triggerOnUse) {
        std::cout << "time_eater_exhaust FAIL: triggerOnUse not cleared for replay\n";
        ++failures;
    }

    if (failures == 0) {
        std::cout << "time_eater_exhaust PASS\n";
        return 0;
    }
    std::cout << "time_eater_exhaust FAIL (" << failures << " checks)\n";
    return 1;
}

int testDarklingVictory() {
    int failures = 0;

    // The last Darkling to die must NOT regrow: victory fires when all three
    // are dead even though the first two are half-dead (real StS
    // max-two-revives rule, pre-empted by victory at monstersAlive == 0). A
    // blanket "no monster half-dead" victory predicate would loop forever
    // here, so this guards the Awakened-One-only deferral in Monster::die.
    GameContext gc(CharacterClass::IRONCLAD, 0x46, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::THREE_DARKLINGS);

    bc.setState(InputState::EXECUTING_ACTIONS);
    bc.addToBot(Actions::DamageAllEnemy(9999)); // all 3 die; last one ends the fight
    bc.executeActions();

    if (bc.outcome != Outcome::PLAYER_VICTORY) {
        std::cout << "darkling_victory FAIL: outcome=" << (int)bc.outcome
                  << " (expected PLAYER_VICTORY=" << (int)Outcome::PLAYER_VICTORY << ")\n";
        ++failures;
    }

    if (failures == 0) {
        std::cout << "darkling_victory PASS\n";
        return 0;
    }
    std::cout << "darkling_victory FAIL (" << failures << " checks)\n";
    return 1;
}

// #407: Java AbstractDungeon.populateFirstStrongEnemy re-rolls monsterRng
// until the draw is not in the act's generateExclusions() for the last weak
// encounter (STS1 V2.3.4 Exordium/TheCity/TheBeyond). The simulator must
// produce the same encounter and leave monsterRng at the same counter.
int testFirstStrongExclusions() {
    auto fail = [&](const std::string &msg) {
        std::cout << "first_strong_exclusions FAIL: " << msg << '\n';
        return 1;
    };
    typedef MonsterEncounter ME;
    struct Exclusion { ME lastWeak; ME excluded; };
    static const Exclusion javaTable[] = {
            {ME::SMALL_SLIMES, ME::LARGE_SLIME},
            {ME::SMALL_SLIMES, ME::LOTS_OF_SLIMES},
            {ME::TWO_LOUSE, ME::THREE_LOUSE},
            {ME::SPHERIC_GUARDIAN, ME::SENTRY_AND_SPHERE},
            {ME::THREE_BYRDS, ME::CHOSEN_AND_BYRDS},
            {ME::CHOSEN, ME::CHOSEN_AND_BYRDS},
            {ME::CHOSEN, ME::CULTIST_AND_CHOSEN},
            {ME::THREE_DARKLINGS, ME::THREE_DARKLINGS},
            {ME::ORB_WALKER, ME::ORB_WALKER},
            {ME::THREE_SHAPES, ME::FOUR_SHAPES},
    };
    auto excluded = [&](ME lastWeak, ME draw) {
        for (const auto &e : javaTable) {
            if (e.lastWeak == lastWeak && e.excluded == draw) return true;
        }
        return false;
    };
    auto javaRoll = [](float roll, const float *weights, int count) {
        float cur = 0.0f;
        for (int i = 0; i < count; ++i) {
            cur += weights[i];
            if (roll < cur) return i;
        }
        return count - 1;
    };

    int rerolls = 0;
    for (int act = 1; act <= 3; ++act) {
        const ME *strong = MonsterEncounterPool::strongEnemies[act-1];
        const float *weights = MonsterEncounterPool::strongWeights[act-1];
        const int count = MonsterEncounterPool::strongCount[act-1];
        for (int w = 0; w < MonsterEncounterPool::weakCount[act-1]; ++w) {
            const ME lastWeak = MonsterEncounterPool::weakEnemies[act-1][w];
            for (std::uint64_t s = 1; s <= 400; ++s) {
                GameContext gc(CharacterClass::IRONCLAD, 0x407u, 0);
                gc.act = act;
                gc.monsterList.clear();
                gc.monsterList.push_back(lastWeak);
                gc.monsterRng = Random(s * 7919u + act * 31u + w);
                Random ref = gc.monsterRng;

                ME expected;
                int draws = 0;
                do {
                    expected = strong[javaRoll(ref.random(), weights, count)];
                    ++draws;
                } while (excluded(lastWeak, expected));
                rerolls += draws - 1;

                gc.populateFirstStrongEnemy(strong, weights, count);
                if (gc.monsterList.size() != 2 || gc.monsterList.back() != expected) {
                    return fail(std::string("act ") + std::to_string(act) + " after "
                        + monsterEncounterStrings[static_cast<int>(lastWeak)] + ": got "
                        + monsterEncounterStrings[static_cast<int>(gc.monsterList.back())] + ", Java "
                        + monsterEncounterStrings[static_cast<int>(expected)]);
                }
                if (gc.monsterRng.counter != ref.counter) {
                    return fail(std::string("monsterRng counter diverged in act ") + std::to_string(act)
                        + " after " + monsterEncounterStrings[static_cast<int>(lastWeak)]);
                }
            }
        }
    }
    if (rerolls == 0) {
        return fail("no exclusion re-roll exercised");
    }
    std::cout << "first_strong_exclusions PASS (" << rerolls << " re-rolls)\n";
    return 0;
}
