// heart1 feature encoding: event fixed actions, observation, choices, record JSON.
// Split from heart1_policy.cpp; declarations shared by the heart1_*.cpp files are in heart1_detail.h.
#include "heart1_policy.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <immintrin.h>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <iostream>
#include <utility>

#include "constants/Events.h"
#include "game/Map.h"
#include "game/Neow.h"
#include "sim/search/RunGoal.h"

using namespace sts;
using GA = sts::search::GameAction;
using RT = sts::search::GameAction::RewardsActionType;
#include "heart1_detail.h"  // after the using-declarations it relies on
extern bool g_collectKeys;

namespace one_combat::heart1 {

// STS_OOC_HEART1_WING_BOOTS_COUNTER (#638): 1 = the Wing Boots relic counter
// carries gc.wingBootsCharges (0-3), so x_relic_counter weights trained on it
// can tell charged from spent boots. Unset or 0 = the frozen encoding, where
// the counter is relic.data, always 0 for Wing Boots (initRelicsFromSave).
// Other values are fatal. Read only when Wing Boots is owned, and by the
// capture/run provenance writers.
bool wingBootsCounter() {
    const char *value = std::getenv("STS_OOC_HEART1_WING_BOOTS_COUNTER");
    if (!value || !*value || std::string(value) == "0") return false;
    if (std::string(value) == "1") return true;
    throw std::runtime_error("STS_OOC_HEART1_WING_BOOTS_COUNTER must be 0 or 1");
}

namespace {


// map_event_action_to_fixed_action. -1: silverbot has no mapping (it returns
// None for Match and Keep and raises for anything else).
int eventFixedAction(const GameContext &gc, int idx1) {
    const int phase = gc.info.eventData;
    const auto pick = [&](int first, int n) { return idx1 < n ? first + idx1 : first + n - 1; };
    switch (gc.curEvent) {
        case Event::LAB: return FA_LAB_OPTION;
        case Event::WHEEL_OF_CHANGE: return FA_WHEEL_OF_CHANGE_OPTION;
        case Event::ANCIENT_WRITING: return FA_ANCIENT_WRITING_ELEGANCE + (idx1 == 0 ? 0 : 1);
        case Event::DEAD_ADVENTURER: return FA_DEAD_ADVENTURER_SEARCH + (idx1 == 0 ? 0 : 1);
        case Event::DUPLICATOR: return FA_DUPLICATOR_DUPLICATE + (idx1 == 0 ? 0 : 1);
        case Event::OLD_BEGGAR: return FA_OLD_BEGGAR_GIVE_GOLD + (idx1 == 0 ? 0 : 1);
        case Event::THE_DIVINE_FOUNTAIN: return FA_DIVINE_FOUNTAIN_HEAL + (idx1 == 0 ? 0 : 1);
        case Event::GHOSTS: return FA_GHOSTS_AGREE + (idx1 == 0 ? 0 : 1);
        case Event::THE_SSSSSERPENT: return FA_SSSSSERPENT_AGREE + (idx1 == 0 ? 0 : 1);
        case Event::MASKED_BANDITS: return FA_MASKED_BANDITS_PAY + (idx1 == 0 ? 0 : 1);
        case Event::HYPNOTIZING_COLORED_MUSHROOMS: return FA_MUSHROOMS_HEAL + (idx1 == 0 ? 0 : 1);
        case Event::MYSTERIOUS_SPHERE: return FA_MYSTERIOUS_SPHERE_OPEN + (idx1 == 0 ? 0 : 1);
        case Event::THE_NEST: return FA_NEST_AGREE + (idx1 == 0 ? 0 : 1);
        case Event::NOTE_FOR_YOURSELF: return FA_NOTE_FOR_YOURSELF_IGNORE + (idx1 == 0 ? 0 : 1);
        case Event::SCRAP_OOZE: return FA_SCRAP_OOZE_ATTACK + (idx1 == 0 ? 0 : 1);
        case Event::SECRET_PORTAL: return FA_SECRET_PORTAL_ENTER + (idx1 == 0 ? 0 : 1);
        case Event::SHINING_LIGHT: return FA_SHINING_LIGHT_ENTER + (idx1 == 0 ? 0 : 1);
        case Event::THE_JOUST: return FA_JOUST_GIVE_GOLD + (idx1 == 0 ? 0 : 1);
        case Event::THE_LIBRARY: return FA_LIBRARY_READ + (idx1 == 0 ? 0 : 1);
        case Event::THE_MAUSOLEUM: return FA_MAUSOLEUM_OPEN + (idx1 == 0 ? 0 : 1);
        case Event::WORLD_OF_GOOP: return FA_WORLD_OF_GOOP_ENTER + (idx1 == 0 ? 0 : 1);
        case Event::BIG_FISH: return pick(FA_BIG_FISH_BANANA, 3);
        case Event::FACE_TRADER: return pick(FA_FACE_TRADER_LOSE_GOLD, 3);
        case Event::GOLDEN_SHRINE: return pick(FA_GOLDEN_SHRINE_PRAY, 3);
        case Event::NLOTH: return pick(FA_NLOTH_OFFER_0, 3);
        case Event::SENSORY_STONE: return pick(FA_SENSORY_STONE_MEMORIES, 3);
        case Event::WINDING_HALLS: return pick(FA_WINDING_HALLS_MADNESS, 3);
        case Event::NEOW: {
            if (idx1 < 0 || idx1 >= int(gc.info.neowRewards.size())) return -1;
            const auto bonus = gc.info.neowRewards[idx1].r;
            if (bonus == Neow::Bonus::INVALID) return -1;
            return FA_NEOW_FIRST + static_cast<int>(bonus);
        }
        case Event::KNOWING_SKULL: return pick(FA_KNOWING_SKULL_OPTION_0, 4);
        case Event::THE_WOMAN_IN_BLUE: return pick(FA_WOMAN_IN_BLUE_OPTION_0, 4);
        case Event::PLEADING_VAGRANT: return pick(FA_PLEADING_VAGRANT_GIVE_GOLD, 3);
        case Event::COLOSSEUM:
            if (phase == 0) return FA_COLOSSEUM_PHASE1_PROCEED;
            return FA_COLOSSEUM_PHASE2_OPTION_0 + (idx1 == 0 ? 0 : 1);
        case Event::CURSED_TOME:
            switch (phase) {
                case 0: return FA_CURSED_TOME_READ + (idx1 == 0 ? 0 : 1);
                case 1: case 2: case 3: return FA_CURSED_TOME_PHASE1_OPTION + phase - 1;
                case 4: return FA_CURSED_TOME_PHASE4_OPTION_0 + (idx1 == 0 ? 0 : 1);
                default: return -1;
            }
        // The conditional events raise in silverbot on an out-of-range idx1.
        case Event::DESIGNER_IN_SPIRE: return idx1 < 6 ? FA_DESIGNER_UPGRADE_ONE + idx1 : -1;
        case Event::AUGMENTER: return idx1 < 3 ? FA_AUGMENTER_AGREE + idx1 : -1;
        case Event::FALLING: return idx1 < 4 ? FA_FALLING_SKILL + idx1 : -1;
        case Event::FORGOTTEN_ALTAR: return idx1 < 3 ? FA_FORGOTTEN_ALTAR_PRAY + idx1 : -1;
        case Event::GOLDEN_IDOL: return idx1 < 5 ? FA_GOLDEN_IDOL_TAKE + idx1 : -1;
        case Event::WING_STATUE: return idx1 < 3 ? FA_WING_STATUE_REMOVE_CARD + idx1 : -1;
        case Event::LIVING_WALL: return idx1 < 3 ? FA_LIVING_WALL_CHANGE + idx1 : -1;
        case Event::MINDBLOOM: return idx1 < 4 ? FA_MINDBLOOM_ACT1_BOSS + idx1 : -1;
        case Event::PURIFIER: return idx1 < 2 ? FA_PURIFIER_PURIFY + idx1 : -1;
        case Event::TRANSMORGRIFIER: return idx1 < 2 ? FA_TRANSMORGRIFIER_TRANSFORM + idx1 : -1;
        case Event::THE_CLERIC: return idx1 < 3 ? FA_CLERIC_HEAL + idx1 : -1;
        case Event::THE_MOAI_HEAD: return idx1 < 3 ? FA_MOAI_HEAD_GOLDEN_IDOL + idx1 : -1;
        case Event::TOMB_OF_LORD_RED_MASK: return idx1 < 3 ? FA_TOMB_RED_MASK_DON_MASK + idx1 : -1;
        case Event::UPGRADE_SHRINE: return idx1 < 2 ? FA_UPGRADE_SHRINE_UPGRADE + idx1 : -1;
        case Event::VAMPIRES: return idx1 < 3 ? FA_VAMPIRES_ACCEPT + idx1 : -1;
        case Event::WE_MEET_AGAIN: return idx1 < 4 ? FA_WE_MEET_AGAIN_POTION + idx1 : -1;
        case Event::OMINOUS_FORGE: return idx1 < 3 ? FA_OMINOUS_FORGE_UPGRADE + idx1 : -1;
        default: return -1;  // MATCH_AND_KEEP, BONFIRE_SPIRITS and unmapped events
    }
}

// extract_event_info.
FixedChoice eventFixedChoice(const GameContext &gc, int idx1, int fa) {
    FixedChoice c;
    c.action = fa;
    const auto &info = gc.info;
    const auto deckCard = [&](int idx) { return static_cast<int>(gc.deck.cards[idx].id); };
    switch (gc.curEvent) {
        case Event::NEOW:
            if (idx1 < int(info.neowRewards.size())) {
                switch (info.neowRewards[idx1].d) {
                    case Neow::Drawback::TEN_PERCENT_HP_LOSS: c.info = 1; break;
                    case Neow::Drawback::NO_GOLD: c.info = 2; break;
                    case Neow::Drawback::CURSE: c.info = 3; break;
                    case Neow::Drawback::PERCENT_DAMAGE: c.info = 4; break;
                    case Neow::Drawback::LOSE_STARTER_RELIC: c.info = 5; break;
                    default: break;
                }
            }
            break;
        case Event::FALLING:
            if (fa == FA_FALLING_SKILL && info.skillCardDeckIdx != -1) c.card = deckCard(info.skillCardDeckIdx);
            else if (fa == FA_FALLING_POWER && info.powerCardDeckIdx != -1) c.card = deckCard(info.powerCardDeckIdx);
            else if (fa == FA_FALLING_ATTACK && info.attackCardDeckIdx != -1) c.card = deckCard(info.attackCardDeckIdx);
            break;
        case Event::WE_MEET_AGAIN:
            if (info.cardIdx != -1) c.card = deckCard(info.cardIdx);
            c.gold = info.gold != -1 ? info.gold : 0;
            break;
        case Event::NLOTH:
            if (fa == FA_NLOTH_OFFER_0 && info.relicIdx0 != -1)
                c.relic = static_cast<int>(gc.relics.relics[info.relicIdx0].id);
            else if (fa == FA_NLOTH_OFFER_1 && info.relicIdx1 != -1)
                c.relic = static_cast<int>(gc.relics.relics[info.relicIdx1].id);
            break;
        case Event::WORLD_OF_GOOP:
            if (fa == FA_WORLD_OF_GOOP_ENTER) c.gold = info.goldLoss;
            break;
        case Event::FACE_TRADER:
            if (fa == FA_FACE_TRADER_LOSE_HP) c.gold = info.hpAmount0;
            break;
        case Event::GOLDEN_IDOL:
            if (fa == FA_GOLDEN_IDOL_TAKE) c.gold = info.hpAmount0;
            else if (fa == FA_GOLDEN_IDOL_PHASE2_OPTION_0) c.gold = info.hpAmount1;
            break;
        case Event::WINDING_HALLS:
            if (fa == FA_WINDING_HALLS_MADNESS) c.gold = info.hpAmount0;
            else if (fa == FA_WINDING_HALLS_WRITHE) c.gold = info.hpAmount1;
            break;
        default: break;
    }
    return c;
}

int bossEncoding(MonsterEncounter boss) {
    switch (boss) {
        case MonsterEncounter::SLIME_BOSS: return 0;
        case MonsterEncounter::HEXAGHOST: return 1;
        case MonsterEncounter::THE_GUARDIAN: return 2;
        case MonsterEncounter::CHAMP: return 3;
        case MonsterEncounter::AUTOMATON: return 4;
        case MonsterEncounter::COLLECTOR: return 5;
        case MonsterEncounter::TIME_EATER: return 6;
        case MonsterEncounter::DONU_AND_DECA: return 7;
        case MonsterEncounter::AWAKENED_ONE: return 8;
        case MonsterEncounter::THE_HEART: return 9;
        default: throw std::runtime_error("heart1: boss outside the encoding");
    }
}

// getNNRepresentation (bindings-util.cpp).
void encodeObservation(const GameContext &gc, Record &r) {
    r.fixedObservation = {std::min(gc.curHp, 200), std::min(gc.maxHp, 200), std::min(gc.gold, 1800),
                          gc.floorNum, bossEncoding(gc.boss), gc.info.toSelectCount, gc.ascension,
                          gc.redKey ? 1 : 0, gc.greenKey ? 1 : 0, gc.blueKey ? 1 : 0};
    for (const auto &c : gc.deck.cards) {
        r.deckCards.push_back(static_cast<int>(c.id));
        r.deckUpgrades.push_back(c.getUpgraded());
        r.deckMisc.push_back(c.misc);
    }
    r.act = gc.act;
    for (const auto &relic : gc.relics.relics) {
        r.relics.push_back(static_cast<int>(relic.id));
        r.relicCounters.push_back(relic.id == RelicId::WING_BOOTS && wingBootsCounter()
                                  ? gc.wingBootsCharges : relic.data);
    }
    for (int i = 0; i < gc.potionCapacity; ++i) r.potions.push_back(static_cast<int>(gc.potions[i]));

    const Map &map = *gc.map;
    bool haveLastRow = false;
    for (int y = 0; y < 15; ++y)
        for (int x = 0; x < 7; ++x) {
            const MapNode &node = map.getNode(x, y);
            if (node.room == Room::NONE) continue;
            r.mapRooms.push_back(static_cast<int>(node.room));
            r.mapXs.push_back(x);
            r.mapYs.push_back(y);
            if (y == 14) haveLastRow = true;
        }
    if (haveLastRow) {
        r.mapRooms.push_back(static_cast<int>(Room::BOSS));
        r.mapXs.push_back(3);
        r.mapYs.push_back(15);
    }
    for (int y = 0; y < 15; ++y)
        for (int x = 0; x < 7; ++x) {
            const MapNode &node = map.getNode(x, y);
            if (node.room == Room::NONE) continue;
            std::array<int, 3> paths{-1, -1, -1};
            for (int k = 0; k < node.edgeCount; ++k) {
                const int e = node.edges[k];
                if (y == 14) paths[1] = e;
                else if (e == x - 1) paths[0] = e;
                else if (e == x) paths[1] = e;
                else if (e == x + 1) paths[2] = e;
            }
            r.mapPathXs.push_back(paths);
        }
    if (haveLastRow) r.mapPathXs.push_back({-1, -1, -1});
    r.burningEliteX = map.burningEliteX;
    r.burningEliteY = map.burningEliteY;
    r.mapX = gc.curMapNodeX;
    r.mapY = gc.curMapNodeY;

    // v2 inputs (Record::runCounters): removals bought so far and the shop's current
    // removal price (-1 outside a shop or once bought). The pity counters (potion
    // chance, card rarity offset, "?" room chances) stay out: the game does not show
    // them and the invariance selftest treats them as private.
    const bool inShop = gc.screenState == ScreenState::SHOP_ROOM;
    r.runCounters = {gc.shopRemoveCount, inShop ? gc.info.shop.removeCost : -1};
    // Encounters already fought this act: the consumed prefix of the queues. OOC
    // MCTS resamples only the unconsumed suffix, so this prefix is never hidden.
    r.foughtEncounters.clear();
    for (int i = 0; i < std::min<int>(gc.monsterListOffset, gc.monsterList.size()); ++i)
        r.foughtEncounters.push_back(static_cast<int>(gc.monsterList[i]));
    for (int i = 0; i < std::min<int>(gc.eliteMonsterListOffset, gc.eliteMonsterList.size()); ++i)
        r.foughtEncounters.push_back(static_cast<int>(gc.eliteMonsterList[i]));
    if (int(r.foughtEncounters.size()) > kMaxFoughtEncounters) r.foughtEncounters.resize(kMaxFoughtEncounters);
}

// Reward groups expose their valid cards in order. Shop action indices instead
// remain physical slots after a purchase, so shops must not use this helper.
template <typename Cards>
std::vector<Card> validCards(const Cards &cards, int n) {
    std::vector<Card> out;
    for (int i = 0; i < n; ++i)
        if (cards[i].id != CardId::INVALID) out.push_back(cards[i]);
    return out;
}

}  // namespace

bool buildChoice(const GameContext &gc, Choice &out, std::string *reason, const ChoiceOptions &options) {
    const auto fail = [&](const char *why) {
        if (reason) *reason = why;
        return false;
    };
    out = Choice{};
    Record &r = out.record;
    std::vector<GA> cardActs, relicActs, potionActs, fixedActs, pathActs;
    std::vector<int> cardPrices, relicPrices, potionPrices;  // shop only (Record::offerPrices)
    auto actions = GA::getAllActionsInState(gc);
    if (options.keyMask)
        actions.erase(std::remove_if(actions.begin(), actions.end(), [&](const GA &a) {
            return !search::heartKeyActionAllowed(gc, g_collectKeys, a);
        }), actions.end());
    const auto fixed = [&](const FixedChoice &c, const GA &a) {
        r.fixedActions.push_back(c);
        fixedActs.push_back(a);
    };
    const auto simpleFixed = [](int fa) { FixedChoice c; c.action = fa; return c; };
    const auto card = [&](const Card &c, const GA &a) {
        r.offeredCards.push_back(static_cast<int>(c.id));
        r.offeredUpgrades.push_back(c.getUpgraded());
        cardActs.push_back(a);
    };
    // fullCoverage: one discard token per discardable held potion when a potion
    // offer is blocked only by full slots (the one case where discarding gains).
    const auto discardTokens = [&](bool blockedOffer) {
        if (!options.fullCoverage || !blockedOffer || gc.hasRelic(RelicId::SOZU)
                || gc.potionCount < gc.potionCapacity)
            return;
        for (int slot = 0; slot < gc.potionCapacity; ++slot) {
            const GA discard(0xC0000000u | static_cast<unsigned>(slot));
            if (!discard.isValidAction(gc)) continue;
            FixedChoice c;
            c.action = kFaDiscardPotion;
            c.potion = static_cast<int>(gc.potions[slot]);
            fixed(c, discard);
        }
    };

    switch (gc.screenState) {
        case ScreenState::REWARDS: {
            const auto &rc = gc.info.rewardsContainer;
            auto all = actions;
            // silverbot's engine also offers Singing Bowl (+2 max HP) on the
            // last card reward; ours executes but does not enumerate it.
            if (rc.cardRewardCount > 0 && gc.hasRelic(RelicId::SINGING_BOWL)) {
                const GA bowl(RT::CARD, rc.cardRewardCount - 1, 5);
                if (bowl.isValidAction(gc)) {
                    const auto skip = std::find_if(all.begin(), all.end(), [](const GA &a) {
                        return a.getRewardsActionType() != RT::GOLD && a.getRewardsActionType() != RT::CARD;
                    });
                    all.insert(skip, bowl);
                }
            }
            for (const auto &a : all) {
                switch (a.getRewardsActionType()) {
                    case RT::CARD:
                        if (a.getIdx2() == 5) fixed(simpleFixed(FA_SINGING_BOWL), a);
                        else {
                            const auto cards = validCards(rc.cardRewards[a.getIdx1()],
                                                          int(rc.cardRewards[a.getIdx1()].size()));
                            card(cards.at(a.getIdx2()), a);
                        }
                        break;
                    case RT::POTION:
                        r.offeredPotions.push_back(static_cast<int>(rc.potions[a.getIdx1()]));
                        potionActs.push_back(a);
                        break;
                    case RT::RELIC:
                        r.offeredRelics.push_back(static_cast<int>(rc.relics[a.getIdx1()]));
                        relicActs.push_back(a);
                        break;
                    case RT::SKIP: fixed(simpleFixed(FA_SKIP), a); break;
                    case RT::KEY: fixed(simpleFixed(FA_TAKE_KEY), a); break;
                    default: break;  // gold is not in the choice space
                }
            }
            discardTokens(rc.potionCount > 0);
            break;
        }
        case ScreenState::TREASURE_ROOM:
            for (const auto &a : actions) fixed(simpleFixed(a.getIdx1() == 0 ? FA_OPEN_CHEST : FA_SKIP), a);
            break;
        case ScreenState::SHOP_ROOM: {
            const auto &shop = gc.info.shop;
            for (const auto &a : actions) {
                switch (a.getRewardsActionType()) {
                    case RT::CARD:
                        card(shop.cards[a.getIdx1()], a);
                        cardPrices.push_back(shop.cardPrice(a.getIdx1()));
                        break;
                    case RT::RELIC:
                        r.offeredRelics.push_back(static_cast<int>(shop.relics[a.getIdx1()]));
                        relicActs.push_back(a);
                        relicPrices.push_back(shop.relicPrice(a.getIdx1()));
                        break;
                    case RT::POTION:
                        r.offeredPotions.push_back(static_cast<int>(shop.potions[a.getIdx1()]));
                        potionActs.push_back(a);
                        potionPrices.push_back(shop.potionPrice(a.getIdx1()));
                        break;
                    case RT::SKIP: fixed(simpleFixed(FA_SKIP), a); break;
                    case RT::CARD_REMOVE: fixed(simpleFixed(FA_REMOVE), a); break;
                    default: break;
                }
            }
            {
                bool blocked = false;
                for (int i = 0; i < 3; ++i) {
                    const int price = shop.potionPrice(i);
                    blocked = blocked || (price != -1 && gc.gold >= price);
                }
                discardTokens(blocked);
            }
            break;
        }
        case ScreenState::BOSS_RELIC_REWARDS:
            // Ours: idx 0..2 take that relic, 3 skips. silverbot: RELIC i / SKIP.
            for (const auto &a : actions) {
                if (a.getIdx1() < 3) {
                    r.offeredRelics.push_back(static_cast<int>(gc.info.bossRelics[a.getIdx1()]));
                    relicActs.push_back(a);
                } else {
                    fixed(simpleFixed(FA_SKIP), a);
                }
            }
            break;
        case ScreenState::REST_ROOM:
            for (const auto &a : actions) {
                static constexpr int restFa[] = {FA_REST, FA_SMITH, FA_RECALL, FA_LIFT, FA_TOKE, FA_DIG};
                fixed(simpleFixed(a.getIdx1() >= 0 && a.getIdx1() < 6 ? restFa[a.getIdx1()] : FA_SKIP), a);
            }
            break;
        case ScreenState::CARD_SELECT:
            for (const auto &a : actions)
                if (a.getIdx1() < int(gc.info.toSelectCards.size()))
                    card(gc.info.toSelectCards[a.getIdx1()].card, a);
            break;
        case ScreenState::MAP_SCREEN:
            for (const auto &a : actions) {
                r.paths.push_back(a.getIdx1());
                pathActs.push_back(a);
            }
            break;
        case ScreenState::EVENT_SCREEN:
            if (gc.curEvent == Event::MATCH_AND_KEEP) {
                if (!options.fullCoverage) return fail("match_and_keep");
                // Public information only: a slot's card once flipped (seen), the
                // face-up card of a pending pair, and the attempts left.
                const auto &slots = gc.info.toSelectCards;
                int faceUp = kCardInvalid;
                for (const auto &slot : slots)
                    if (slot.deckIdx == GameContext::MATCH_AND_KEEP_FACE_UP) faceUp = static_cast<int>(slot.card.id);
                for (const auto &a : actions) {
                    const int i = a.getIdx1();
                    if (i < 0 || i >= int(slots.size())) continue;
                    FixedChoice c;
                    c.gold = gc.info.eventData;
                    if (slots[i].deckIdx == GameContext::MATCH_AND_KEEP_UNSEEN) {
                        c.action = kFaMatchUnseen;
                        c.card = faceUp;
                    } else {
                        c.card = static_cast<int>(slots[i].card.id);
                        c.action = faceUp != kCardInvalid && c.card == faceUp ? kFaMatchPair : kFaMatchSeen;
                    }
                    fixed(c, a);
                }
                break;
            }
            for (const auto &a : actions) {
                int fa = eventFixedAction(gc, a.getIdx1());
                if (fa < 0 && !options.fullCoverage) return fail("unmapped_event");
                if (fa < 0) {
                    FixedChoice c;
                    c.action = kFaEventOption0 + std::min(a.getIdx1(), kFaDrinkPotion - 1 - kFaEventOption0);
                    c.gold = static_cast<int>(gc.curEvent);
                    fixed(c, a);
                    continue;
                }
                fixed(eventFixedChoice(gc, a.getIdx1(), fa), a);
            }
            break;
        default:
            return fail("unsupported_screen");
    }
    // Out-of-combat drinks (Java BloodPotion/FruitJuice/EntropicBrew.canUse: true outside combat except in
    // We Meet Again). Card selects are a modal grid; they get none.
    if (options.fullCoverage && options.drinkTokens && gc.screenState != ScreenState::CARD_SELECT
            && !(gc.screenState == ScreenState::EVENT_SCREEN && gc.curEvent == Event::WE_MEET_AGAIN)) {
        for (int slot = 0; slot < gc.potionCapacity; ++slot) {
            const Potion p = gc.potions[slot];
            if (p != Potion::BLOOD_POTION && p != Potion::FRUIT_JUICE && p != Potion::ENTROPIC_BREW) continue;
            const GA drink(0x80000000u | static_cast<unsigned>(slot));
            if (!drink.isValidAction(gc)) continue;
            FixedChoice c;
            c.action = kFaDrinkPotion;
            c.potion = static_cast<int>(p);
            fixed(c, drink);
        }
    }

    encodeObservation(gc, r);
    r.screenState = static_cast<int>(gc.screenState);
    r.selectScreenType = static_cast<int>(gc.info.selectScreenType);
    if (gc.screenState == ScreenState::SHOP_ROOM)
        for (auto *v : {&cardPrices, &relicPrices, &potionPrices}) r.offerPrices.insert(r.offerPrices.end(), v->begin(), v->end());
    for (auto *v : {&cardActs, &relicActs, &potionActs, &fixedActs, &pathActs})
        out.actions.insert(out.actions.end(), v->begin(), v->end());
    return true;
}

int takeFreeRewards(GameContext &gc, bool relics) {
    int taken = 0;
    while (gc.outcome == GameOutcome::UNDECIDED && gc.screenState == ScreenState::REWARDS) {
        const auto actions = GA::getAllActionsInState(gc);
        const bool hasKey = std::any_of(actions.begin(), actions.end(),
                                        [](const GA &a) { return a.getRewardsActionType() == RT::KEY; });
        const auto it = std::find_if(actions.begin(), actions.end(), [&](const GA &a) {
            return a.getRewardsActionType() == RT::GOLD || (relics && a.getRewardsActionType() == RT::RELIC && !hasKey);
        });
        if (it == actions.end()) break;
        it->execute(gc);
        ++taken;
    }
    return taken;
}

// ---------------------------------------------------------------- JSON

nlohmann::json recordToJson(const Record &r) {
    nlohmann::json fixed = nlohmann::json::array();
    for (const auto &f : r.fixedActions) {
        fixed.push_back({{"action", f.action}, {"gold", f.gold}, {"card", f.card},
                         {"relic", f.relic}, {"info", f.info}});
        if (f.potion >= 0) fixed.back()["potion"] = f.potion;
    }
    nlohmann::json pathXs = nlohmann::json::array();
    for (const auto &p : r.mapPathXs) pathXs.push_back({p[0], p[1], p[2]});
    return {{"obs.fixed_observation", r.fixedObservation},
            {"obs.deck.cards", r.deckCards}, {"obs.deck.upgrades", r.deckUpgrades},
            {"obs.deck.misc", r.deckMisc}, {"obs.act", r.act},
            {"obs.relics.relics", r.relics}, {"obs.relics.relic_counters", r.relicCounters},
            {"obs.potions", r.potions},
            {"obs.map.xs", r.mapXs}, {"obs.map.ys", r.mapYs}, {"obs.map.roomTypes", r.mapRooms},
            {"obs.map.pathXs", pathXs},
            {"obs.map.burningEliteX", r.burningEliteX}, {"obs.map.burningEliteY", r.burningEliteY},
            {"obs.mapX", r.mapX}, {"obs.mapY", r.mapY},
            {"cards_offered.cards", r.offeredCards}, {"cards_offered.upgrades", r.offeredUpgrades},
            {"relics_offered", r.offeredRelics}, {"potions_offered", r.offeredPotions},
            {"fixed_actions", fixed}, {"paths_offered", r.paths},
            {"screen_state", r.screenState}, {"select_screen_type", r.selectScreenType},
            {"obs.v2.run_counters", r.runCounters}, {"obs.v2.fought", r.foughtEncounters},
            {"offer_prices", r.offerPrices}};
}

bool buildPublicLeafRecord(const GameContext &gc, nlohmann::json &out, std::string *reason) {
    if (gc.outcome != GameOutcome::UNDECIDED) {
        if (reason) *reason = "decided_outcome";
        return false;
    }
    Choice choice;
    if (gc.screenState != ScreenState::BATTLE && buildChoice(gc, choice, reason)) {
        out = recordToJson(choice.record);
        return true;
    }
    const bool battle = gc.screenState == ScreenState::BATTLE;
    const bool match = gc.screenState == ScreenState::EVENT_SCREEN && gc.curEvent == Event::MATCH_AND_KEEP;
    if (!battle && !match) return false;
    Record record;
    encodeObservation(gc, record);
    record.screenState = static_cast<int>(gc.screenState);
    out = recordToJson(record);
    if (battle) {
        // OOC adapter boundaries precede BattleContext construction: this is the
        // encounter just entered, visible now, never a future encounter queue.
        const int encounter = static_cast<int>(gc.info.encounter);
        if (encounter <= static_cast<int>(MonsterEncounter::INVALID)
                || encounter > static_cast<int>(MonsterEncounter::MYSTERIOUS_SPHERE_EVENT)) {
            if (reason) *reason = "invalid_public_encounter";
            return false;
        }
        out["leaf.publicBattleEncounter"] = encounter;
    } else {
        out["leaf.matchAttempts"] = gc.info.eventData;
        auto &slots = out["leaf.matchSlots"] = nlohmann::json::array();
        for (int i = 0; i < static_cast<int>(gc.info.toSelectCards.size()); ++i) {
            const auto &slot = gc.info.toSelectCards[i];
            const bool seen = slot.deckIdx != GameContext::MATCH_AND_KEEP_UNSEEN;
            slots.push_back({{"position", i}, {"state", slot.deckIdx},
                {"card", seen ? static_cast<int>(slot.card.id) : -1},
                {"upgrades", seen ? slot.card.getUpgraded() : 0}});
        }
    }
    if (reason) reason->clear();
    return true;
}

Record recordFromJson(const nlohmann::json &j) {
    Record r;
    const auto ints = [&](const char *k) { return j.at(k).get<std::vector<int>>(); };
    r.fixedObservation = ints("obs.fixed_observation");
    r.deckCards = ints("obs.deck.cards");
    r.deckUpgrades = ints("obs.deck.upgrades");
    if (j.contains("obs.deck.misc")) r.deckMisc = ints("obs.deck.misc");
    r.act = j.value("obs.act", 0);
    r.relics = ints("obs.relics.relics");
    if (j.contains("obs.relics.relic_counters")) r.relicCounters = ints("obs.relics.relic_counters");
    r.potions = ints("obs.potions");
    r.mapXs = ints("obs.map.xs");
    r.mapYs = ints("obs.map.ys");
    r.mapRooms = ints("obs.map.roomTypes");
    for (const auto &p : j.at("obs.map.pathXs")) r.mapPathXs.push_back({p.at(0).get<int>(), p.at(1).get<int>(), p.at(2).get<int>()});
    r.burningEliteX = j.value("obs.map.burningEliteX", -1);
    r.burningEliteY = j.value("obs.map.burningEliteY", -1);
    r.mapX = j.at("obs.mapX").get<int>();
    r.mapY = j.at("obs.mapY").get<int>();
    r.offeredCards = ints("cards_offered.cards");
    r.offeredUpgrades = ints("cards_offered.upgrades");
    r.offeredRelics = ints("relics_offered");
    r.offeredPotions = ints("potions_offered");
    for (const auto &f : j.at("fixed_actions")) {
        FixedChoice c;
        c.action = f.at("action").get<int>();
        c.gold = f.value("gold", 0);
        c.card = f.value("card", kCardInvalid);
        c.relic = f.value("relic", kRelicInvalid);
        c.info = f.value("info", 0);
        c.potion = f.value("potion", -1);
        r.fixedActions.push_back(c);
    }
    r.paths = ints("paths_offered");
    r.screenState = j.at("screen_state").get<int>();
    r.selectScreenType = j.at("select_screen_type").get<int>();
    if (j.contains("obs.v2.run_counters")) r.runCounters = ints("obs.v2.run_counters");
    if (j.contains("obs.v2.fought")) r.foughtEncounters = ints("obs.v2.fought");
    if (j.contains("offer_prices")) r.offerPrices = ints("offer_prices");
    return r;
}

}  // namespace one_combat::heart1
