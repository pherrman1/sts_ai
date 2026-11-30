// Internal declarations shared by the heart1_*.cpp files (split of heart1_policy.cpp). Not a public header.
// Included after each file's using-declarations (sts, GA, RT).
#pragma once

#include "heart1_policy.h"

namespace one_combat::heart1 {
namespace detail {

// silverbot/network.py FixedAction (IntEnum values).
enum FA : int {
    FA_SKIP = 1, FA_REMOVE = 2, FA_SINGING_BOWL = 3, FA_REST = 4, FA_SMITH = 5, FA_RECALL = 6,
    FA_LIFT = 7, FA_TOKE = 8, FA_DIG = 9,
    FA_NEOW_FIRST = 10,  // NEOW_THREE_CARDS .. NEOW_BOSS_RELIC follow Neow::Bonus order (10..28)
    FA_BIG_FISH_BANANA = 29, FA_FACE_TRADER_LOSE_GOLD = 32, FA_FACE_TRADER_LOSE_HP = 33,
    FA_GOLDEN_SHRINE_PRAY = 35, FA_NLOTH_OFFER_0 = 38, FA_NLOTH_OFFER_1 = 39,
    FA_SENSORY_STONE_MEMORIES = 41, FA_WINDING_HALLS_MADNESS = 44, FA_WINDING_HALLS_WRITHE = 45,
    FA_KNOWING_SKULL_OPTION_0 = 47, FA_WOMAN_IN_BLUE_OPTION_0 = 51,
    FA_ANCIENT_WRITING_ELEGANCE = 55, FA_DEAD_ADVENTURER_SEARCH = 57, FA_DUPLICATOR_DUPLICATE = 59,
    FA_OLD_BEGGAR_GIVE_GOLD = 61, FA_DIVINE_FOUNTAIN_HEAL = 63, FA_GHOSTS_AGREE = 65,
    FA_SSSSSERPENT_AGREE = 67, FA_MASKED_BANDITS_PAY = 69, FA_MUSHROOMS_HEAL = 71,
    FA_MYSTERIOUS_SPHERE_OPEN = 73, FA_NEST_AGREE = 75, FA_NOTE_FOR_YOURSELF_IGNORE = 77,
    FA_SCRAP_OOZE_ATTACK = 79, FA_SECRET_PORTAL_ENTER = 81, FA_SHINING_LIGHT_ENTER = 83,
    FA_JOUST_GIVE_GOLD = 85, FA_LIBRARY_READ = 87, FA_MAUSOLEUM_OPEN = 89,
    FA_WORLD_OF_GOOP_ENTER = 91, FA_LAB_OPTION = 93, FA_WHEEL_OF_CHANGE_OPTION = 94,
    FA_PLEADING_VAGRANT_GIVE_GOLD = 95, FA_COLOSSEUM_PHASE1_PROCEED = 98,
    FA_COLOSSEUM_PHASE2_OPTION_0 = 99, FA_CURSED_TOME_READ = 101, FA_CURSED_TOME_PHASE1_OPTION = 103,
    FA_CURSED_TOME_PHASE4_OPTION_0 = 106, FA_DESIGNER_UPGRADE_ONE = 108, FA_AUGMENTER_AGREE = 114,
    FA_FALLING_SKILL = 117, FA_FALLING_POWER = 118, FA_FALLING_ATTACK = 119,
    FA_FORGOTTEN_ALTAR_PRAY = 121, FA_GOLDEN_IDOL_TAKE = 124, FA_GOLDEN_IDOL_PHASE2_OPTION_0 = 126,
    FA_WING_STATUE_REMOVE_CARD = 129, FA_LIVING_WALL_CHANGE = 132, FA_MINDBLOOM_ACT1_BOSS = 135,
    FA_PURIFIER_PURIFY = 139, FA_TRANSMORGRIFIER_TRANSFORM = 141, FA_CLERIC_HEAL = 143,
    FA_MOAI_HEAD_GOLDEN_IDOL = 146, FA_TOMB_RED_MASK_DON_MASK = 149, FA_UPGRADE_SHRINE_UPGRADE = 152,
    FA_VAMPIRES_ACCEPT = 154, FA_WE_MEET_AGAIN_POTION = 157, FA_OMINOUS_FORGE_UPGRADE = 161,
    FA_TAKE_KEY = 164, FA_OPEN_CHEST = 165,
};

constexpr float kNormEps = 1e-5f;
constexpr int kMapAggCap = 15;
constexpr int kRelicInvalid = static_cast<int>(RelicId::INVALID);
constexpr int kCardInvalid = static_cast<int>(CardId::INVALID);

// heart1_kernels.cpp
float dot(const float *a, const float *b, int n);
bool useAvx();
void linear(const Net::Linear &l, const float *x, int n, float *y, bool accumulate = false);
void expInPlace(float *v, int n);
__attribute__((target("avx"))) void attendHeadAvx(const float *qkv, int n, int q0, int dim, int off, int headDim,
                                                  float scale, float *scores, float *att);

}  // namespace detail

using namespace detail;

}  // namespace one_combat::heart1
