#include "live_silver_importer_detail.h"

#include <cstdlib>
#include <stdexcept>
#include <string>

namespace one_combat::advisor {
namespace live_silver_importer_detail {

// STS_IMPORTER_HIGH_RELIC_FIX: unset/1 (default) = relics with enum index >= 128
// get no combat relic bit (the combat Player has 128 bits and no combat code
// reads them); 0 = legacy aliasing, where the out-of-range shift set the bit of
// relic index - 64 (e.g. Thread and Needle -> Strike Dummy, Maw Bank -> Wrist Blade).
bool highRelicFix() {
    const char *value = std::getenv("STS_IMPORTER_HIGH_RELIC_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_HIGH_RELIC_FIX must be 0 or 1");
}

// STS_IMPORTER_PEN_NIB_PENDING_FIX: unset/1 (default) = Pen Nib at counter 9
// with its PenNibPower still queued (a pending BUFF_PLAYER Pen Nib, no Pen Nib
// power yet) imports without the Pen Nib status bit, as native holds it until
// the queued BuffPlayer runs (live parity problem 54, seed 111200445: Headbutt
// armed Pen Nib behind its grid); 0 = legacy, where the counter sentinel set
// the bit at once.
bool penNibPendingFix() {
    const char *value = std::getenv("STS_IMPORTER_PEN_NIB_PENDING_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_PEN_NIB_PENDING_FIX must be 0 or 1");
}

// STS_IMPORTER_ESCAPING_MONSTER_FIX: unset/1 (default) = a monster that Java
// reports dead (isDeadOrEscaped) with HP left, not half dead and not yet
// "escaping" (the escape animation is still running) is imported as escaping;
// 0 = legacy, where it stayed a targetable live monster natively while the
// live target list had already dropped it (silver_live_action_lowering).
bool escapingMonsterFix() {
    const char *value = std::getenv("STS_IMPORTER_ESCAPING_MONSTER_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_ESCAPING_MONSTER_FIX must be 0 or 1");
}

// STS_IMPORTER_BACK_ATTACK_FIX: unset/1 (default) = Spire Shield/Spear's
// BackAttack marker (Java AbstractMonster.applyBackAttack: the monster behind
// the Surrounded player) sets native lastTargetedMonster to the monster the
// player faces; 0 = legacy, BackAttack is silver_unmapped_monster_power.
bool backAttackFix() {
    const char *value = std::getenv("STS_IMPORTER_BACK_ATTACK_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_BACK_ATTACK_FIX must be 0 or 1");
}

// STS_SILVER_STASIS_RETURN_QUEUE: unset/1 (default) = a Bronze Orb killed by
// a source card queues StasisPower.onDeath's MakeTempCardInHandAction behind
// it; native returnStasisCard puts the card in hand at the death, so the
// importer folds it into the hand (the producer's STASIS_RETURN, problem 88);
// 0 = legacy refusal (silver_unmapped_stasis).
bool stasisReturnQueue() {
    const char *value = std::getenv("STS_SILVER_STASIS_RETURN_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_STASIS_RETURN_QUEUE must be 0 or 1");
}

// STS_SILVER_SPIRE_DEATH_QUEUE: unset/1 (default) = a Spire Shield/Spear that
// died to a source card queues RemoveSpecificPowerAction(player, "Surrounded")
// (and the survivor's "BackAttack") behind it (SpireShield/SpireSpear.die());
// native removes Surrounded at the death, so the importer folds both, and a
// dead Spire monster's leftover BackAttack marker is ignored (problem 81);
// 0 = legacy refusals (silver_selection_pending_actions / silver_back_attack_facing).
bool spireDeathQueue() {
    const char *value = std::getenv("STS_SILVER_SPIRE_DEATH_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_SPIRE_DEATH_QUEUE must be 0 or 1");
}

// STS_IMPORTER_CENTENNIAL_USED_FIX: unset/1 (default) = Centennial Puzzle
// needs the producer's usedThisCombat and gets no relic bit once it fired, as
// native clears the bit on its first HP loss; 0 = legacy, the bit stays set and
// every later root expects another free 3-card draw.
bool centennialUsedFix() {
    const char *value = std::getenv("STS_IMPORTER_CENTENNIAL_USED_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_CENTENNIAL_USED_FIX must be 0 or 1");
}

// STS_IMPORTER_MINION_LEADER_FIX: unset/1 (default) = the importer sets the
// native MINION_LEADER victory marker on Gremlin Leader, Reptomancer, The
// Collector and Bronze Automaton, as their native preBattleAction does. Java
// has no power for it (die() makes the other monsters escape or die), so
// imported states lacked it and killing the leader left the fight UNDECIDED;
// 0 = legacy import without the marker.
// STS_SILVER_LEADER_ESCAPE_PASS_THROUGH: unset/1 (default) = a Headbutt grid
// whose pending tail is GremlinLeader.die()'s Shout + Escape for every
// surviving minion is passed through with the first card (the combat ends
// after the grid whatever is picked); 0 = legacy refusal as
// silver_selection_pending_actions (live problem 72).
bool leaderEscapePassThrough() {
    const char *value = std::getenv("STS_SILVER_LEADER_ESCAPE_PASS_THROUGH");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_LEADER_ESCAPE_PASS_THROUGH must be 0 or 1");
}

bool minionLeaderFix() {
    const char *value = std::getenv("STS_IMPORTER_MINION_LEADER_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_MINION_LEADER_FIX must be 0 or 1");
}

// STS_IMPORTER_LAGAVULIN_SLEEP_FIX: unset/1 (default) = outside Runic Dome a
// Lagavulin whose public intent is IDLE (5) is imported ASLEEP; 0 = legacy
// import without ASLEEP (native then treats it as awake and stunned).
bool lagavulinSleepFix() {
    const char *value = std::getenv("STS_IMPORTER_LAGAVULIN_SLEEP_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_LAGAVULIN_SLEEP_FIX must be 0 or 1");
}

// STS_SELECTION_TOY_HEAL_FIX: unset/1 (default) = a live selection whose
// public pending tail holds Toy Ornithopter's queued potion heal (tested for
// Gambler's Brew) imports with that heal; 0 = legacy refusal as
// silver_selection_pending_actions.
bool selectionToyHealFix() {
    const char *value = std::getenv("STS_SELECTION_TOY_HEAL_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SELECTION_TOY_HEAL_FIX must be 0 or 1");
}

// STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE: unset/1 (default) = a source-card
// selection whose pending tail holds a half-dead Darkling's queued
// SetMoveAction (Headbutt killing a Darkling) imports it as a native
// SetMonsterMove; 0 = legacy refusal as silver_selection_pending_actions.
bool halfDeadSetMoveQueue() {
    const char *value = std::getenv("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE must be 0 or 1");
}

// STS_SILVER_AWAKENED_REBIRTH_QUEUE: unset/1 (default) = a source-card
// selection whose pending tail holds Awakened One's first-form death
// SetMoveAction(3) (Headbutt killing it, problem 90) imports it as a native
// SetMonsterMove(Rebirth), and under Runic Dome accepts the row from before
// that duplicate setter; 0 = legacy refusal as silver_selection_pending_actions.
bool awakenedRebirthQueue() {
    const char *value = std::getenv("STS_SILVER_AWAKENED_REBIRTH_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_AWAKENED_REBIRTH_QUEUE must be 0 or 1");
}

// STS_SILVER_DARKLING_DOME_REGROW_QUEUE: unset/1 (default) = under Runic
// Dome, a source-card selection whose pending tail holds a half-dead
// Darkling's duplicate SetMoveAction(4) (Headbutt killing it, problem 104)
// imports the row from before that duplicate setter; 0 = legacy refusal as
// silver_selection_pending_actions / silver_runic_dome_incomplete_history.
bool darklingDomeRegrowQueue() {
    const char *value = std::getenv("STS_SILVER_DARKLING_DOME_REGROW_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_DARKLING_DOME_REGROW_QUEUE must be 0 or 1");
}

// STS_SILVER_LAGAVULIN_OPEN_QUEUE: unset/1 (default) = a source-card
// selection whose pending tail holds the ChangeStateAction("OPEN") of a
// Lagavulin woken by the hit folds its Metallicize reduction into the
// imported monster, as native applies it at the hit; 0 = legacy refusal as
// silver_selection_pending_actions.
bool lagavulinOpenQueue() {
    const char *value = std::getenv("STS_SILVER_LAGAVULIN_OPEN_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_LAGAVULIN_OPEN_QUEUE must be 0 or 1");
}

// STS_SILVER_SLIME_SPLIT_QUEUE: unset/1 (default) = a source-card selection
// whose pending tail holds a large slime's or Slime Boss's queued split
// SetMoveAction (the hit took it to half HP) folds it into the imported
// monster's move history, as native sets the split at the hit; 0 = legacy
// refusal as silver_selection_pending_actions.
bool slimeSplitQueue() {
    const char *value = std::getenv("STS_SILVER_SLIME_SPLIT_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_SLIME_SPLIT_QUEUE must be 0 or 1");
}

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

// STS_SILVER_HEX_DAZED_QUEUE: unset/1 (default) = a pending tail holding
// Hex's queued Dazed (HexPower.onUseCard for a non-Attack, e.g. Discovery's
// choice under Hex) imports it as a native MakeTempCardInDrawPile(Dazed);
// 0 = legacy refusal (silver_selection_pending_actions).
bool hexDazedQueue() {
    const char *value = std::getenv("STS_SILVER_HEX_DAZED_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_HEX_DAZED_QUEUE must be 0 or 1");
}

// STS_SILVER_VOID_ENERGY_QUEUE: unset/1 (default) = a pending tail holding
// Void's queued LoseEnergyAction(1) (VoidCard.triggerWhenDrawn, e.g. Warcry
// drawing Void before its put-on-top choice) folds the loss into the imported
// energy, as native CardManager::draw applies it at the draw; 0 = legacy
// refusal (silver_selection_pending_actions).
bool voidEnergyQueue() {
    const char *value = std::getenv("STS_SILVER_VOID_ENERGY_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_VOID_ENERGY_QUEUE must be 0 or 1");
}

// STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS: unset/1 (default) = a potion's
// Discovery card reward (Attack/Skill/Power/Colorless Potion) whose typed
// public tail (Toy Ornithopter's heal) is queued behind the choice imports
// that tail; 0 = legacy refusal (silver_selection_pending_actions).
bool cardRewardPublicActions() {
    const char *value = std::getenv("STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_CARD_REWARD_PUBLIC_ACTIONS must be 0 or 1");
}

// STS_SILVER_LETHAL_REACTION_QUEUE: unset/1 (default) = a source-card
// selection whose hit killed a Byrd or Shelled Parasite still carries the
// queued Flight / Plated Armor ReducePowerAction; it folds into the dead
// monster like a living one (native applies the loss at the hit); 0 = legacy
// refusal (silver_selection_pending_actions).
bool lethalReactionQueue() {
    const char *value = std::getenv("STS_SILVER_LETHAL_REACTION_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_LETHAL_REACTION_QUEUE must be 0 or 1");
}

// STS_SILVER_BYRD_GROUNDING_QUEUE: unset/1 (default) = a source-card
// selection whose non-lethal hit took a living Byrd's Flight from 1 to 0
// still carries the queued ReducePowerAction (Java grounds the Byrd only when
// it runs); it folds into the Byrd as native applies it at the hit: Flight
// removed, any deferred Runic Dome roll cancelled, Stunned next (live problem
// 80); 0 = legacy refusal (silver_selection_pending_actions).
bool byrdGroundingQueue() {
    const char *value = std::getenv("STS_SILVER_BYRD_GROUNDING_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_BYRD_GROUNDING_QUEUE must be 0 or 1");
}

// STS_SILVER_PLATED_ARMOR_REMOVAL_QUEUE: unset/1 (default) = a queued
// Plated Armor reduction from 1 on a monster other than Shelled Parasite
// (whose stun stays unsupported), e.g. Donu after Headbutt, removes the power
// as native does at the hit; 0 = legacy refusal (silver_selection_pending_actions).
bool platedArmorRemovalQueue() {
    const char *value = std::getenv("STS_SILVER_PLATED_ARMOR_REMOVAL_QUEUE");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_SILVER_PLATED_ARMOR_REMOVAL_QUEUE must be 0 or 1");
}

// STS_IMPORTER_THIEF_GOLD_FIX: unset/1 (default) = a Looter or Mugger holding
// stolen gold (Java stolenGold, native miscInfo) sets miscBits bit 0, the
// native stolen-gold check that Java has no field for; without it Silver's
// effectiveGold ignores the gold a kill returns. 0 = legacy, bit only from an
// explicit combat.miscBits.
bool thiefGoldFix() {
    const char *value = std::getenv("STS_IMPORTER_THIEF_GOLD_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_THIEF_GOLD_FIX must be 0 or 1");
}

// STS_IMPORTER_ORANGE_PELLETS_FIX: unset/1 (default) = import the live mod's
// combat.orangePelletsCardTypesPlayed (bit 0 Attack, 1 Skill, 2 Power), read
// from the OrangePellets relic's static ATTACK/SKILL/POWER flags (live seed
// 111200414, problem 32: the older mod looked for a nonexistent power and never
// exported it). 0 = legacy, the field is ignored and always imports as 0.
bool orangePelletsFix() {
    const char *value = std::getenv("STS_IMPORTER_ORANGE_PELLETS_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_ORANGE_PELLETS_FIX must be 0 or 1");
}

} // namespace live_silver_importer_detail

// STS_IMPORTER_RUNIC_DOME_WIRE_FIX: unset/1 (default) = read the live mod's
// Runic Dome rows as the mod writes them (live seeds 111194466/111194467,
// where every first-turn Dome root was refused):
// - the pending roll of an initial occupant that has not executed yet is its
//   combat-start roll, imported at global turn 0 like the native one
//   (monsterTurnNumber 1 either way); the mod stamps it with
//   GameActionManager.turn, which already reads 1
//   (silver_runic_dome_occupant_schema);
// - Gson omits null members, so a missing knownNextMove/knownRollPredecessor
//   of a monster that carries them is null (silver_runic_dome_known_next_schema).
// 0 = legacy strict reading.
bool domeWireFix() {
    const char *value = std::getenv("STS_IMPORTER_RUNIC_DOME_WIRE_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_WIRE_FIX must be 0 or 1");
}

// STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX: unset/1 (default) = a Writhing Mass
// hit by an interrupted source card (Headbutt GRID) under Runic Dome keeps the
// queued Reactive reroll folded from the observed pending queue (live seed
// 111200416, problem 34). Native defers that reroll under hidden intents with
// the inputs of the moment the queued action runs, as Java's RollMoveAction
// rolls then; the mod's history has not counted it yet. 0 = legacy refusal
// (silver_runic_dome_monster_power_domain).
bool domeReactiveFix() {
    const char *value = std::getenv("STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_REACTIVE_FIX must be 0 or 1");
}

// Runic Dome history for the Act 4 fights (Corrupt Heart, Spire Shield and
// Spear; Philipp 2026-10-21). Their every turn ends in RollMoveAction, but only
// one roll per three-move cycle is random. =0 restores the legacy refusal of
// Act 4 under Runic Dome (silver_runic_dome_encounter_domain).
bool domeAct4Fix() {
    const char *value = std::getenv("STS_IMPORTER_RUNIC_DOME_ACT4");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_ACT4 must be 0 or 1");
}

// STS_IMPORTER_RUNIC_DOME_REBIRTH_ROLL: unset/1 (default) accepts Awakened One's
// pending roll made right after its Rebirth executed with rollHp 0: the REBIRTH
// changeState queues the heal behind takeTurn's RollMoveAction, and phase two's
// first move (Dark Echo) does not depend on HP (live problem 91, seed 111200541).
// =0 restores the refusal (silver_runic_dome_history_gap).
// STS_IMPORTER_NECRONOMICON_READY_FIX: unset/1 (default) = vanilla's private
// Necronomicon.activated is true while the copy is still available this turn,
// so it imports as !haveUsedNecronomiconThisTurn (problem 96); 0 restores the
// legacy reading, which imported the ready relic as spent.
bool necronomiconReadyFix() {
    const char *value = std::getenv("STS_IMPORTER_NECRONOMICON_READY_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_NECRONOMICON_READY_FIX must be 0 or 1");
}

// STS_IMPORTER_RUNIC_DOME_BURNING_ELITE_HP: unset/1 (default) accepts a
// burning (Emerald Key) elite's combat-start roll made at the pre-buff max HP:
// applyEmeraldEliteBuff raises max HP by round(25%) after the monsters rolled
// their first moves, as native BattleContext::init does (live problem 112,
// seed 111200666). =0 restores the refusal (silver_runic_dome_history_gap).
bool domeBurningEliteHpFix() {
    const char *value = std::getenv("STS_IMPORTER_RUNIC_DOME_BURNING_ELITE_HP");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_BURNING_ELITE_HP must be 0 or 1");
}

bool domeRebirthRollFix() {
    const char *value = std::getenv("STS_IMPORTER_RUNIC_DOME_REBIRTH_ROLL");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_REBIRTH_ROLL must be 0 or 1");
}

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

// A split/summon child rolls its first move in init(), before SpawnMonsterAction
// adds it to the group, so that roll's aliveCount can be 0 (live problem 63:
// the first Slime Boss child sees only the dead boss). =0 restores the legacy
// aliveCount >= 1 requirement for every row.
bool domeNewbornAliveFix() {
    const char *value = std::getenv("STS_IMPORTER_RUNIC_DOME_NEWBORN_ALIVE_FIX");
    if (!value || !*value || std::string(value) == "1") return true;
    if (std::string(value) == "0") return false;
    throw std::runtime_error("STS_IMPORTER_RUNIC_DOME_NEWBORN_ALIVE_FIX must be 0 or 1");
}

} // namespace one_combat::advisor
