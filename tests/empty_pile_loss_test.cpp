// An empty hand, draw and discard pile is not a loss; the game has no such rule
// (Combust, Juggernaut, Metallicize, Plated Armor, Mercury Hourglass, Stone
// Calendar, applied Poison and damage potions can all still win).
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

// Fixed seed; no gameplay is driven.
static constexpr std::uint64_t SEED = 111200702;

static void check() {
    GameContext gc(CharacterClass::IRONCLAD, SEED, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    bc.inputState = InputState::EXECUTING_ACTIONS;
    bc.executeActions(); // start of turn 1; back to PLAYER_NORMAL
    require(bc.monsters.arr[0].id == MonsterId::CULTIST, "expected a Cultist");

    while (bc.cards.cardsInHand > 0) {
        bc.cards.removeFromHandAtIdx(bc.cards.cardsInHand - 1);
    }
    bc.cards.drawPile.clear();
    bc.cards.discardPile.clear();
    require(bc.cards.cardsInHand + bc.cards.drawPile.size() + bc.cards.discardPile.size() == 0,
            "all piles must be empty");

    bc.player.buff<PS::COMBUST>(5); // still deals damage with no cards
    bc.player.maxHp = 80;
    bc.player.curHp = 60;
    const int monsterHp = bc.monsters.arr[0].curHp;

    bc.inputState = InputState::EXECUTING_ACTIONS;
    bc.endTurn();
    bc.executeActions();

    require(bc.outcome == Outcome::UNDECIDED,
            "empty piles with Combust must not lose; outcome " + std::to_string(static_cast<int>(bc.outcome)));
    require(bc.inputState == InputState::PLAYER_NORMAL, "the next player turn must start");
    require(bc.monsters.arr[0].curHp == monsterHp - 5, "Combust must hit the Cultist at end of turn");
}

int main() {
    try {
        check();
        std::cout << "empty_pile_loss: OK\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "empty_pile_loss: FAIL: " << e.what() << '\n';
        return 1;
    }
}
