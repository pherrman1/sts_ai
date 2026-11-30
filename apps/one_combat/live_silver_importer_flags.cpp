#include "live_silver_importer_detail.h"

#include <cstdlib>
#include <stdexcept>
#include <string>

namespace one_combat::advisor {

// The importer's former fix switches (STS_IMPORTER_*, STS_SILVER_*_QUEUE,
// STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS, STS_SILVER_LEADER_ESCAPE_PASS_THROUGH,
// STS_SELECTION_TOY_HEAL_FIX) were folded 2026-11-30: each fix is
// unconditional, and a set name fails closed (live_removed_fix_flags.h).
// STS_SILVER_CHAMPION_BELT_WEAK_QUEUE stays: the inspector mod reads the same
// name for its producer side.
namespace live_silver_importer_detail {

// STS_SILVER_CHAMPION_BELT_WEAK_QUEUE: unset/1 (default) = a pending tail
// holding Champion Belt's queued Weak 1 on one monster (a player Vulnerable
// landed, e.g. Bag of Marbles before Gambling Chip's choice) imports it as a
// native DebuffEnemy<WEAK>; 0 = legacy refusal (silver_selection_pending_actions).
bool championBeltWeakQueue() {
    const char *value = std::getenv("STS_SILVER_CHAMPION_BELT_WEAK_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_CHAMPION_BELT_WEAK_QUEUE must be 0 or 1");
}

} // namespace live_silver_importer_detail

// The public result of the Act 4 roll made after `done` executions (Java
// getMove), 0 if that roll is random, or -1 if it needs an unknown last move.
int domeAct4Cycle(const std::string &id,int done,int last) {
    if(id=="CorruptHeart") {
        if(done==0) return 3;
        const int mc=(done-1)%3;
        return mc==2?4:mc==1?(last<0?-1:last==2?1:2):0;
    }
    const int mc=done%3;
    if(id=="SpireShield") return mc==2?3:mc==1?(last<0?-1:last==1?2:1):0;
    if(id=="SpireSpear") return mc==1?3:mc==0?(done==0?1:last<0?-1:last==1?2:1):0;
    return 0;
}

} // namespace one_combat::advisor
