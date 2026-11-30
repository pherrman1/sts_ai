// An Acid Slime (L) split draws aiRng only for the two medium slimes' first
// moves, a Spike Slime (L) split one more for its own queued RollMoveAction,
// and the split trigger records the split move twice in the move history, as
// in the game.
//
// Live problem 99: a split triggered while the slime's own RollMoveAction is
// queued (thorns or Flame Barrier during its turn) stays the next move,
// history [SPLIT, rolled], and later hits leave a pending split alone.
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

// Fixed seed from the monster RNG fix thread's block; no gameplay is driven.
static constexpr std::uint64_t SEED = 111200153;

static void check(MonsterId large, MonsterId medium, MMID split, int rolls) {
    const std::string name = monsterIdStrings[static_cast<int>(large)];
    GameContext gc(CharacterClass::IRONCLAD, SEED, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::LARGE_SLIME);
    Monster &slime = bc.monsters.arr[0];
    if (slime.id != large) slime.construct(bc, large, 0);

    slime.attacked(bc, slime.curHp - slime.maxHp / 2);
    require(slime.isAlive() && slime.moveHistory[0] == split, name + ": half HP must trigger the split");
    require(slime.moveHistory[1] == split, name + ": moveHistory[1] after the split trigger");

    while (bc.actionQueue.size > 0) bc.actionQueue.popFront()(bc);
    const int before = bc.aiRng.counter;
    bc.monsterTurnIdx = 0;
    bc.monsters.doMonsterTurn(bc);
    require(bc.monsters.arr[0].id == medium && bc.monsters.arr[1].id == medium,
            name + ": the split must spawn two medium slimes");
    require(bc.monsters.monstersAlive == 2, name + ": two slimes alive after the split");
    require(bc.aiRng.counter - before == rolls, name + ": aiRng draws on the split turn");
    require(bc.monsterTurnIdx == 2, name + ": the new slimes must not act this turn");
}

static void checkRollOrder(MonsterId large, MMID split) {
    const std::string name = std::string(monsterIdStrings[static_cast<int>(large)]) + " roll order";
    GameContext gc(CharacterClass::IRONCLAD, SEED, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::LARGE_SLIME);
    while (bc.actionQueue.size > 0) bc.actionQueue.popFront()(bc);
    Monster &slime = bc.monsters.arr[0];
    if (slime.id != large) slime.construct(bc, large, 0);

    // The slime's attack queued its RollMoveAction; the reflected damage then
    // takes it to half HP before the roll runs.
    bc.addToBot(Actions::RollMove(0));
    const int before = bc.aiRng.counter;
    slime.attacked(bc, slime.curHp - slime.maxHp / 2);
    while (bc.actionQueue.size > 0) bc.actionQueue.popFront()(bc);
    require(bc.aiRng.counter - before == 1, name + ": the queued roll must still draw aiRng");
    const auto rolled = slime.moveHistory[1];
    require(rolled != split, name + ": the roll must not produce the split");
    require(slime.moveHistory[0] == split, name + ": the split must stay the next move");

    // A later hit leaves the pending split and its history alone.
    slime.attacked(bc, 1);
    while (bc.actionQueue.size > 0) bc.actionQueue.popFront()(bc);
    require(slime.moveHistory[0] == split && slime.moveHistory[1] == rolled,
            name + ": a hit on a pending split must not rewrite moveHistory[1]");
}

int main() {
    try {
        checkRollOrder(MonsterId::ACID_SLIME_L, MMID::ACID_SLIME_L_SPLIT);
        checkRollOrder(MonsterId::SPIKE_SLIME_L, MMID::SPIKE_SLIME_L_SPLIT);
        check(MonsterId::ACID_SLIME_L, MonsterId::ACID_SLIME_M, MMID::ACID_SLIME_L_SPLIT, 2);
        check(MonsterId::SPIKE_SLIME_L, MonsterId::SPIKE_SLIME_M, MMID::SPIKE_SLIME_L_SPLIT, 3);
        std::cout << "slime_split_rng: OK\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "slime_split_rng: FAIL: " << e.what() << '\n';
        return 1;
    }
}
