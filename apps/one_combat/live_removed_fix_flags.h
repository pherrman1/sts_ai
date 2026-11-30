#pragma once

#include <cstdlib>
#include <stdexcept>
#include <string>

namespace one_combat::advisor {

// Default-on live importer / Silver wire / advisor fix switches whose legacy
// (=0) arm was removed 2026-11-30: each fix is unconditional. A set name fails
// closed instead of being ignored. src/sim/search/SilverWireState.cpp guards
// the three wire names it read itself.
inline constexpr const char *kRemovedLiveFixFlags[] = {
    "STS_IMPORTER_ACT4_BOSS_MAP_FIX", "STS_IMPORTER_ACT4_MAP_FIX", "STS_IMPORTER_BACK_ATTACK_FIX",
    "STS_IMPORTER_CENTENNIAL_USED_FIX", "STS_IMPORTER_ESCAPING_MONSTER_FIX", "STS_IMPORTER_HIGH_RELIC_FIX",
    "STS_IMPORTER_JOUST_HALT_FIX", "STS_IMPORTER_LAGAVULIN_SLEEP_FIX", "STS_IMPORTER_MINION_LEADER_FIX",
    "STS_IMPORTER_MUSHROOMS_FIGHT_FIX", "STS_IMPORTER_NECRONOMICON_READY_FIX",
    "STS_IMPORTER_ORANGE_PELLETS_FIX", "STS_IMPORTER_PEN_NIB_PENDING_FIX", "STS_IMPORTER_RUNIC_DOME_ACT4",
    "STS_IMPORTER_RUNIC_DOME_BURNING_ELITE_HP", "STS_IMPORTER_RUNIC_DOME_NEWBORN_ALIVE_FIX",
    "STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX", "STS_IMPORTER_RUNIC_DOME_REBIRTH_ROLL",
    "STS_IMPORTER_RUNIC_DOME_WIRE_FIX", "STS_IMPORTER_THIEF_GOLD_FIX",
    "STS_SELECTION_TOY_HEAL_FIX",
    "STS_SILVER_AWAKENED_REBIRTH_QUEUE", "STS_SILVER_BYRD_GROUNDING_QUEUE",
    "STS_SILVER_DARKLING_DOME_REGROW_QUEUE", "STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE",
    "STS_SILVER_HEX_DAZED_QUEUE", "STS_SILVER_LAGAVULIN_OPEN_QUEUE", "STS_SILVER_LETHAL_REACTION_QUEUE",
    "STS_SILVER_MONSTER_REACTION_QUEUE", "STS_SILVER_PLATED_ARMOR_REMOVAL_QUEUE",
    "STS_SILVER_SLIME_SPLIT_QUEUE", "STS_SILVER_SPIRE_DEATH_QUEUE", "STS_SILVER_STASIS_RETURN_QUEUE",
    "STS_SILVER_VOID_ENERGY_QUEUE", "STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS",
    "STS_SILVER_LEADER_ESCAPE_PASS_THROUGH",
    "STS_LIVE_OOC_EXACT_PITY", "STS_LIVE_PASS_THROUGH_KEEPS_PLAN", "STS_LIVE_SELECTOR_PREVIEW_RETAIN",
};

// The error for the first removed name set in the environment, or empty.
inline std::string removedLiveFixFlagError() {
    for (const char *removed : kRemovedLiveFixFlags)
        if (std::getenv(removed))
            return std::string(removed) + " was removed 2026-11-30 (fix is unconditional); unset it";
    return {};
}

inline void requireNoRemovedLiveFixFlag() {
    if (const auto error = removedLiveFixFlagError(); !error.empty()) throw std::runtime_error(error);
}

} // namespace one_combat::advisor
