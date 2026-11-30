// A debuff or buff on a dead or escaped monster does nothing, as in the game.
#include "combat/BattleContext.h"
#include "game/GameContext.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace sts;

static void require(bool value, const std::string &message) {
    if (!value) throw std::runtime_error(message);
}

// Fixed seed from the engine parity thread's block; no gameplay is driven.
static constexpr std::uint64_t SEED = 111194451;

static void check() {
    GameContext gc(CharacterClass::IRONCLAD, SEED, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::JAW_WORM);
    Monster &m = bc.monsters.arr[0];

    bc.debuffEnemy<MS::VULNERABLE>(0, 1);
    require(m.vulnerable == 1, "a living target must take Vulnerable");

    m.curHp = 0; // killed by the attack part of Uppercut
    bc.debuffEnemy<MS::WEAK>(0, 1);
    bc.debuffEnemy<MS::VULNERABLE>(0, 1);
    require(m.weak == 0, "Weak on a dead target");
    require(m.vulnerable == 1, "Vulnerable on a dead target");

    const int strength = m.strength;
    Actions::BuffEnemy<MS::STRENGTH>(0, 3)(bc);
    require(m.strength == strength, "Strength on a dead target");
}

int main() {
    try {
        check();
        std::cout << "dead_target_debuff_fix: OK\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "dead_target_debuff_fix: FAIL: " << e.what() << '\n';
        return 1;
    }
}
