"""Live-game constants, MCP state helpers, legal-action enumeration and deterministic actions.

Moved verbatim from tools/live_game_driver.py, which re-exports every name defined here.
"""

from __future__ import annotations

import hashlib
import itertools
import json
import os
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Mapping, Sequence

DEFAULT_MCP_URL = "http://127.0.0.1:8080/mcp"
DEFAULT_INSPECTOR = Path.home() / ".cache" / "sts-model-inspector" / "latest.json"
DEFAULT_TRACE_DIR = Path.home() / ".cache" / "sts-live-driver"
READ_TOOLS = {"get_screen_state", "get_available_commands"}
EXPECTED_TOOLS = READ_TOOLS | {
    "get_game_state", "get_card_info", "play_card", "end_turn", "use_potion",
    "discard_potion", "choose", "skip", "proceed", "cancel", "confirm",
    "select_cards", "start_game", "continue_game",
}
ACTION_TOOLS = EXPECTED_TOOLS - READ_TOOLS - {"get_game_state", "get_card_info"}
MAX_CANDIDATES = 128
SILVER_END_TURN_FINGERPRINT = "sa/t=5/s=0/c=0_0_0_0_0_0_0_0/o=0/p=0_-1/x=-1/d=0/k=0/task=0/sel="


class DriverError(RuntimeError):
    """A fail-closed driver error."""


class CandidateEnumerationError(DriverError):
    pass


class IntegrationFailure(DriverError):
    def __init__(self, reason: str, *, matches: Sequence[Any] = ()):
        super().__init__(reason)
        self.matches = list(matches)


def _mapping(value: Any) -> Mapping[str, Any]:
    return value if isinstance(value, Mapping) else {}


def _first_mapping(*values: Any) -> Mapping[str, Any]:
    for value in values:
        if isinstance(value, Mapping):
            return value
    return {}


def _list(value: Any) -> list[Any]:
    return list(value) if isinstance(value, (list, tuple)) else []


def _text(value: Any) -> str:
    return str(value) if value is not None else ""


def _tool_names(commands: Any) -> list[str]:
    commands = _mapping(commands)
    raw = commands.get("available_tools", commands.get("tools", commands.get("commands", [])))
    names: list[str] = []
    for item in _list(raw):
        name = item if isinstance(item, str) else _mapping(item).get("tool", _mapping(item).get("name"))
        if name and str(name) not in names:
            names.append(str(name))
    return names


POTION_REFILL_SCREENS = frozenset({"COMBAT_REWARD", "SHOP", "SHOP_SCREEN"})


def _effective_tool_names(commands: Any, game_state: Mapping[str, Any] | None,
                          screen: Mapping[str, Any] | None) -> list[str]:
    """MCP never advertises discard_potion, but its executor accepts
    "potion discard N" whenever a held potion exists, with no room-phase
    check (MCPTheSpire 1.0.4-dev). Out of combat, add it on reward and shop
    screens only, so a full belt can make room for a potion there; per-slot
    can_discard still gates each candidate, and other screens keep their
    exact advertised surface."""
    names = _tool_names(commands)
    phase = _mapping(commands).get("room_phase")
    potions = _list(normalize_game_state(game_state).get("potions"))
    # In combat the same executor path accepts the discard; offer it only
    # where MCP itself offers use_potion (COMBAT, no screen up), so Silver's
    # discard-before-Entropic-Brew line maps. STS_LIVE_COMBAT_POTION_DISCARD=0
    # restores the advertised-only combat surface.
    in_combat = (phase == "COMBAT" and "use_potion" in names
                 and os.environ.get("STS_LIVE_COMBAT_POTION_DISCARD", "1") != "0")
    if ("discard_potion" not in names and isinstance(phase, str)
            and (in_combat or (phase != "COMBAT" and _mapping(screen).get("screen_type") in POTION_REFILL_SCREENS))
            and any(_mapping(p).get("can_discard", _mapping(p).get("canDiscard")) is True for p in potions)):
        names.append("discard_potion")
    return names


def _unwrap_mcp_result(result: Any) -> Any:
    if isinstance(result, Mapping):
        if result.get("isError") or result.get("is_error"):
            raise DriverError(str(result))
        for key in ("structuredContent", "structured_content", "data", "result"):
            if key in result and result[key] is not None:
                return result[key]
        return result
    if getattr(result, "isError", False) or getattr(result, "is_error", False):
        raise DriverError(str(result))
    for key in ("structuredContent", "structured_content"):
        value = getattr(result, key, None)
        if value is not None:
            return value
    content = getattr(result, "content", None)
    if content is not None:
        parts: list[str] = []
        for item in content:
            text = getattr(item, "text", None)
            if text is None and isinstance(item, Mapping):
                text = item.get("text")
            if text is not None:
                parts.append(text)
        joined = "\n".join(parts)
        if joined:
            try:
                return json.loads(joined)
            except json.JSONDecodeError:
                return {"text": joined}
    return result


def _exception_text(error: BaseException) -> str:
    nested_errors = getattr(error, "exceptions", None)
    if nested_errors is not None:
        nested = "; ".join(_exception_text(item) for item in nested_errors)
        return nested or error.__class__.__name__
    return str(error) or error.__class__.__name__


def _compact(value: Any, limit: int = 12000) -> Any:
    if isinstance(value, Mapping):
        result = {str(k): _compact(v, limit) for k, v in value.items()}
    elif isinstance(value, list):
        result = [_compact(v, limit) for v in value]
    else:
        return value
    encoded = json.dumps(result, sort_keys=True, separators=(",", ":"), default=str)
    if len(encoded) <= limit:
        return result
    return {"truncated": True, "sha256": hashlib.sha256(encoded.encode()).hexdigest(), "bytes": len(encoded)}


def _without_readiness(value: Any) -> Any:
    if isinstance(value, Mapping):
        return {key: _without_readiness(item) for key, item in value.items()
                if key not in {"ready_for_command", "readyForCommand"}}
    if isinstance(value, list):
        return [_without_readiness(item) for item in value]
    return value


def state_identity(state: Mapping[str, Any]) -> str:
    """Return state identity while ignoring only ephemeral command readiness."""
    explicit = {key: state[key] for key in ("session", "sequence", "observationHash") if key in state}
    if len(explicit) == 3:
        return json.dumps(explicit, sort_keys=True, separators=(",", ":"))
    payload = _compact(_without_readiness(dict(state)), 50000)
    encoded = json.dumps(payload, sort_keys=True, separators=(",", ":"), default=str)
    return hashlib.sha256(encoded.encode()).hexdigest()


# Hand cards stay strict: their displayed values are what Silver plays.
_DISPLAY_RESET_PILES = ("draw_pile", "discard_pile", "exhaust_pile")


def _canonical_combat_piles(state: Mapping[str, Any]) -> dict[str, Any]:
    """Keep intrinsic pile stats stable across Soul.clearPowers animations.

    MCP emits positive derived stats and includes base_* only when different.
    Soul completion resets those cached display values in draw/discard piles;
    exhausted cards keep whatever value was last displayed (e.g. Strength-
    boosted damage) until the game refreshes them.
    Canonicalize to the explicitly known positive base value, never drop the
    stat itself; changed base stats, costs, identity, ordering and hand values
    therefore remain observable. Ambiguous zero/absent values remain strict.
    """
    result = dict(state)
    for pile in _DISPLAY_RESET_PILES:
        if not isinstance(state.get(pile), list):
            continue
        cards = []
        for raw in state[pile]:
            if not isinstance(raw, Mapping):
                cards.append(raw)
                continue
            card = dict(raw)
            for stat in ("damage", "block", "magic_number"):
                base = "base_" + stat
                if base in card and card[base] is None:
                    del card[base]  # null base == absent base
                if type(card.get(base)) is int and card[base] < 0:
                    # Java's -1 base marks a card without this stat; the
                    # displayed value derived from it carries no state.
                    del card[base]
                    card.pop(stat, None)
                    continue
                if (type(card.get(base)) is int and card[base] > 0
                        and type(card.get(stat)) is int and card[stat] > 0):
                    card[stat] = card.pop(base)
            cards.append(card)
        result[pile] = cards
    for key in ("combat_state", "combatState"):
        if isinstance(state.get(key), Mapping):
            result[key] = _canonical_combat_piles(state[key])
    return result


# Wheel of Change: after MCP's Spin click Java finishes the bounce-in (<= 2 s),
# spins (2 s), settles (3 s), pauses (1 s) and bounces out (1 s) before the
# COMPLETE dialog appears; MCP's state stays unchanged throughout.
WHEEL_SPIN_EXTRA_SECONDS = 10.0


def _is_wheel_spin(screen: Mapping[str, Any], action: "LegalAction") -> bool:
    state = _mapping(screen.get("screen_state"))
    return (screen.get("screen_type") == "EVENT" and state.get("event_id") == "Wheel of Change"
            and action.mcp_tool == "choose" and action.semantic.get("choice") == "spin")


# Overnight 2026-10-19 (#18): after a Smoke Bomb MCP stays ready in screen NONE,
# phase COMBAT while the player runs off. The inspector publishes no combat
# decision in that window (#695) and next shows the post-escape reward screen.
SMOKE_BOMB_EXTRA_SECONDS = 10.0


def _is_smoke_bomb_use(screen: Mapping[str, Any], game_state: Mapping[str, Any],
                       action: "LegalAction") -> bool:
    slot = action.mcp_arguments.get("potion_slot")
    if action.mcp_tool != "use_potion" or type(slot) is not int or slot < 1 or not _is_combat(screen):
        return False
    potions = _list(screen.get("potions", normalize_game_state(game_state).get("potions")))
    if slot > len(potions):
        return False
    potion = _mapping(potions[slot - 1])
    return any(_text(potion.get(key)).replace(" ", "").lower() == "smokebomb" for key in ("id", "name"))


# End Turn: the monster turn plays every queued monster action before MCP is
# ready again (The Collector's turn took > 8 s on 2026-10-19). End Turn always
# gets the extra seconds; while the polled screen keeps changing the wait also
# extends to one poll timeout after the last change, up to the cap.
MONSTER_TURN_EXTRA_SECONDS = 10.0
MONSTER_TURN_PROGRESS_CAP_SECONDS = 30.0


def _is_combat_end_turn(screen: Mapping[str, Any], action: "LegalAction") -> bool:
    return _is_combat(screen) and action.mcp_tool == "end_turn"


def transition_identity(screen: Mapping[str, Any], game_state: Mapping[str, Any] | None = None) -> str:
    """Hash decision state, excluding readiness and qualified pile display resets."""
    screen_state = dict(screen)
    game = normalize_game_state(game_state or {})
    if _is_combat(screen):
        screen_state = _canonical_combat_piles(screen_state)
        game = _canonical_combat_piles(game)
    payload = {"screen": _without_readiness(screen_state),
               "game_state": _without_readiness(game)}
    encoded = json.dumps(payload, sort_keys=True, separators=(",", ":"), default=str)
    return hashlib.sha256(encoded.encode()).hexdigest()


_ABSENT = object()


def ooc_game_state_stats_fix() -> bool:
    """STS_LIVE_OOC_GAME_STATE_STATS: unset/1 (default) correlates the OOC
    inspector with game_state's act/floor/hp/maxHp/gold when get_screen's copy
    lags (problem 86, Ceramic Fish gold); 0 restores the screen-first merge."""
    value = os.environ.get("STS_LIVE_OOC_GAME_STATE_STATS", "1")
    if value in ("", "1"):
        return True
    if value == "0":
        return False
    raise DriverError("STS_LIVE_OOC_GAME_STATE_STATS must be 0 or 1")


_OOC_RUN_STAT_KEYS = ("act", "act_num", "floor", "floor_num", "hp", "current_hp", "current_health",
                      "maxHp", "max_hp", "max_health", "gold")


def ooc_inspector_state(game_state: Mapping[str, Any], screen: Mapping[str, Any]) -> dict[str, Any]:
    """The MCP state an OOC inspector snapshot is correlated against. get_screen
    can keep a stale gold/HP for the whole wait after a relic changes it
    (Ceramic Fish: screen 229, game_state and the inspector 238), so game_state
    wins for those run stats."""
    state = {**game_state, **screen}
    if ooc_game_state_stats_fix():
        state.update({key: game_state[key] for key in _OOC_RUN_STAT_KEYS if key in game_state})
    return state


def rebirth_correlation_fix() -> bool:
    """STS_LIVE_REBIRTH_CORRELATION: unset/1 (default) correlates an empty MCP
    monster list and hand with an inspector combat whose hand is empty and whose
    monsters are all dead or halfDead (problem 85, Awakened One's rebirth window);
    0 restores the legacy refusal."""
    value = os.environ.get("STS_LIVE_REBIRTH_CORRELATION", "1")
    if value in ("", "1"):
        return True
    if value == "0":
        return False
    raise DriverError("STS_LIVE_REBIRTH_CORRELATION must be 0 or 1")


def pile_settling_fix() -> bool:
    """STS_LIVE_PILE_SETTLING_REFRESH: unset/1 (default) refreshes on settling
    pile cost/stat values (problem 82); 0 restores the legacy transient."""
    value = os.environ.get("STS_LIVE_PILE_SETTLING_REFRESH", "1")
    if value in ("", "1"):
        return True
    if value == "0":
        return False
    raise DriverError("STS_LIVE_PILE_SETTLING_REFRESH must be 0 or 1")


# A pile entry's cost and derived/base stats can settle a frame after the card
# moved (problem 82: a card exhausted by its own use is first snapshotted with
# its in-use cost 0, playability and hand stats; 36/36 transient dumps).
_PILE_SETTLING_KEYS = ("cost", "is_playable", "damage", "block", "magic_number",
                       "base_damage", "base_block", "base_magic_number")


def _pile_display_only_change(screen: Mapping[str, Any], game: Mapping[str, Any],
                              current_screen: Mapping[str, Any], current_game: Mapping[str, Any]) -> bool:
    """Classify settling pile display values; never authorize a click.

    Only the same card (uuid and id) in the same pile position qualifies: a
    cached positive stat appearing/disappearing, or its cost and stat values
    settling. A match only discards the decision and re-reads the state.
    """
    if not (_is_combat(screen) and _is_combat(current_screen)
            and screen.get("screen_type") == current_screen.get("screen_type") == "NONE"):
        return False
    before = {"screen": _canonical_combat_piles(screen), "game": _canonical_combat_piles(game)}
    after = {"screen": _canonical_combat_piles(current_screen), "game": _canonical_combat_piles(current_game)}
    changed = False
    def strip_display_pair(left, right):
        nonlocal changed
        for pile in _DISPLAY_RESET_PILES:
            a, b = left.get(pile), right.get(pile)
            if not (isinstance(a, list) and isinstance(b, list) and len(a) == len(b)):
                continue
            for old, new in zip(a, b):
                if not (isinstance(old, dict) and isinstance(new, dict)):
                    continue
                if (pile_settling_fix() and old.get("uuid") is not None
                        and old.get("uuid") == new.get("uuid") and old.get("id") == new.get("id")):
                    for key in _PILE_SETTLING_KEYS:
                        if old.get(key, _ABSENT) != new.get(key, _ABSENT):
                            old.pop(key, None)
                            new.pop(key, None)
                            changed = True
                    continue
                for stat in ("damage", "block", "magic_number"):
                    if (stat in old) == (stat in new) or "base_" + stat in old or "base_" + stat in new:
                        continue
                    value = old.get(stat, new.get(stat))
                    if type(value) is int and value > 0:
                        old.pop(stat, None)
                        new.pop(stat, None)
                        changed = True
        for key in ("combat_state", "combatState"):
            if isinstance(left.get(key), dict) and isinstance(right.get(key), dict):
                strip_display_pair(left[key], right[key])
    for key in before:
        strip_display_pair(before[key], after[key])
    return changed and _without_readiness(before) == _without_readiness(after)


def _ready(value: Any) -> bool:
    data = _mapping(value)
    return data.get("ready_for_command", data.get("readyForCommand", True)) is True


def normalize_game_state(value: Any) -> dict[str, Any]:
    """Flatten nested MCP `game_state` and `combat_state` fields."""
    outer = dict(_mapping(value))
    nested = dict(_mapping(outer.get("game_state")))
    combat = dict(_mapping(nested.get("combat_state", nested.get("combatState"))))
    result = {key: item for key, item in outer.items() if key != "game_state"}
    result.update(nested)
    result.update(combat)
    return result


def _is_live_target(monster: Any) -> bool:
    monster = _mapping(monster)
    if monster.get("is_gone") or monster.get("isGone") or monster.get("gone"):
        return False
    if monster.get("half_dead") or monster.get("halfDead"):
        return False
    hp = monster.get("current_hp", monster.get("currentHp", monster.get("hp")))
    return hp is None or hp > 0


def _card_uuid(card: Mapping[str, Any]) -> str:
    return _text(card.get("uuid", card.get("unique_id", card.get("uniqueId", ""))))


def _card_name(card: Mapping[str, Any]) -> str:
    return _text(card.get("name", card.get("id", card.get("card_id", "card"))))


def _choice_label(choice: Any) -> str:
    if isinstance(choice, Mapping):
        return _text(choice.get("name", choice.get("label", choice.get("id", choice.get("text", choice)))))
    return _text(choice)


@dataclass(frozen=True)
class LegalAction:
    id: str
    human_description: str
    mcp_tool: str
    mcp_arguments: dict[str, Any]
    semantic: dict[str, Any] = field(default_factory=dict)
    silver_fingerprint: str | None = None

    def trace(self) -> dict[str, Any]:
        return {"id": self.id, "human_description": self.human_description,
                "mcp_tool": self.mcp_tool, "mcp_arguments": self.mcp_arguments,
                "semantic": self.semantic, "silver_fingerprint": self.silver_fingerprint}


def _append(actions: list[LegalAction], tool: str, args: dict[str, Any], description: str,
            semantic: dict[str, Any] | None = None, fingerprint: str | None = None) -> None:
    actions.append(LegalAction(f"a{len(actions)}", description, tool, args, semantic or {}, fingerprint))


def _selection_arguments(option: Any) -> dict[str, Any] | None:
    if not isinstance(option, Mapping):
        return None
    if isinstance(option.get("arguments"), Mapping):
        return dict(option["arguments"])
    for key in ("drop", "keep"):
        if key in option:
            return {key: list(option[key]) if isinstance(option[key], list) else option[key]}
    return None


def build_legal_actions(screen: Mapping[str, Any], commands: Mapping[str, Any] | Sequence[str],
                        game_state: Mapping[str, Any] | None = None, *,
                        max_candidates: int = MAX_CANDIDATES) -> list[LegalAction]:
    """Materialize concrete MCP calls from the advertised surface."""
    screen = dict(screen)
    game_state = normalize_game_state(game_state or {})
    names = _effective_tool_names(commands, game_state, screen) if isinstance(commands, Mapping) else list(commands)
    hand = _list(screen.get("hand", game_state.get("hand")))
    monsters = _list(screen.get("monsters", game_state.get("monsters")))
    targets = [index + 1 for index, monster in enumerate(monsters) if _is_live_target(monster)]
    potions = _list(screen.get("potions", game_state.get("potions")))
    choices = _list(screen.get("choice_list", screen.get("choices", screen.get("options", game_state.get("choices")))))
    actions: list[LegalAction] = []
    for tool in names:
        if tool == "play_card":
            for index, raw_card in enumerate(hand):
                card = _mapping(raw_card)
                if card.get("is_playable") is False or card.get("isPlayable") is False:
                    continue
                name, uuid = _card_name(card), _card_uuid(card)
                suffix = f" uuid={uuid}" if uuid else f" index={index + 1}"
                semantic = {"kind": "card", "card_uuid": uuid, "card_id": card.get("id"),
                            "card_index": index + 1, "silver_label": name}
                fingerprint = card.get("silver_fingerprint", card.get("semantic_fingerprint"))
                if card.get("has_target") or card.get("hasTarget"):
                    for target in targets:
                        _append(actions, tool, {"card_index": index + 1, "target_index": target},
                                f"Play {name}{suffix} -> monster {target}",
                                {**semantic, "target_index": target,
                                 "silver_label": f"{name} -> Monster {target}"},
                                _text(fingerprint) if fingerprint else None)
                else:
                    _append(actions, tool, {"card_index": index + 1}, f"Play {name}{suffix}", semantic,
                             _text(fingerprint) if fingerprint else None)
        elif tool == "end_turn":
            _append(actions, tool, {}, "End turn", {"kind": "end_turn", "silver_label": "End Turn"},
                    SILVER_END_TURN_FINGERPRINT)
        elif tool in {"use_potion", "discard_potion"}:
            for index, raw_potion in enumerate(potions):
                potion = _mapping(raw_potion)
                potion_id = _text(potion.get("id", potion.get("name", "Potion Slot")))
                if not potion_id or potion_id.lower() in {"potion slot", "empty", "none"}:
                    continue
                can_use = potion.get("can_use", potion.get("canUse")) is True
                can_discard = potion.get("can_discard", potion.get("canDiscard")) is True
                if tool == "use_potion" and not can_use:
                    continue
                if tool == "discard_potion" and not can_discard:
                    continue
                semantic = {"kind": "potion", "potion_slot": index + 1, "discard": tool == "discard_potion"}
                args = {"potion_slot": index + 1}
                requires_target = tool == "use_potion" and potion.get("requires_target", potion.get("requiresTarget", potion.get("has_target", False)))
                for target in (targets if requires_target else [None]):
                    target_args = {**args, **({"target_index": target} if target is not None else {})}
                    target_semantic = {**semantic, **({"target_index": target} if target is not None else {})}
                    suffix = f" -> monster {target}" if target is not None else ""
                    _append(actions, tool, target_args,
                            f"{tool.replace('_', ' ').title()} {potion_id} slot {index + 1}{suffix}", target_semantic)
        elif tool == "choose":
            for index, choice in enumerate(choices):
                _append(actions, tool, {"choice_index": index + 1},
                        f"Choose {index + 1}: {_choice_label(choice)}",
                        {"kind": "choice", "choice_index": index + 1, "choice": choice})
        elif tool in {"skip", "proceed", "cancel", "confirm", "continue_game"}:
            _append(actions, tool, {}, tool.replace("_", " ").title(), {"kind": tool})
        elif tool == "start_game":
            character = screen.get("character", screen.get("character_class", screen.get("characterClass")))
            if character is not None and _text(character):
                _append(actions, tool, {"character": character}, "Start game", {"kind": tool, "character": character})
        elif tool == "select_cards":
            # MCP mutates hand indices in ascending order. HAND_SELECT batches
            # are executed only by the verified UUID transaction below.
            if screen.get("screen_type") == "HAND_SELECT":
                continue
            options = screen.get("selection_options", screen.get("select_options", game_state.get("selection_options")))
            selection = _first_mapping(screen.get("selection"), game_state.get("selection"))
            selection_cards = _list(selection.get("cards", hand))
            def card_uuids(args: Mapping[str, Any]) -> list[str]:
                indexes = args.get("drop", args.get("keep", []))
                return [_card_uuid(_mapping(selection_cards[index - 1])) for index in indexes
                        if isinstance(index, int) and 0 < index <= len(selection_cards)]
            for option in _list(options):
                args = _selection_arguments(option)
                if args is not None:
                    _append(actions, tool, args, f"Select cards: {args}",
                             {"kind": "select_cards", **args, "card_uuids": card_uuids(args)})
            if not options:
                cards = selection_cards
                minimum = int(selection.get("min", selection.get("pick_count", selection.get("pickCount", 0))))
                maximum = min(int(selection.get("max", selection.get("pick_count", selection.get("pickCount", len(cards))))), len(cards))
                if maximum >= minimum:
                    for count in range(minimum, maximum + 1):
                        for indexes in itertools.combinations(range(1, len(cards) + 1), count):
                            _append(actions, tool, {"drop": list(indexes)}, f"Select cards to drop {list(indexes)}",
                                     {"kind": "select_cards", "drop": list(indexes),
                                      "card_uuids": card_uuids({"drop": list(indexes)})})
    if len(actions) > max_candidates:
        raise CandidateEnumerationError(f"legal action set has {len(actions)} candidates; configured limit is {max_candidates}")
    actionable = [name for name in names if name in ACTION_TOOLS]
    if actionable and not actions:
        raise CandidateEnumerationError(f"MCP advertises actionable tools {actionable} but no legal candidate was constructed")
    return actions


def _semantic_match(selected: Mapping[str, Any], action: LegalAction) -> bool:
    semantic = action.semantic
    selected_kind = selected.get("kind")
    if selected_kind and selected_kind != semantic.get("kind"):
        if not ((selected_kind == "card_select" and semantic.get("kind") == "select_cards")
                or (selected_kind == "choose" and semantic.get("kind") == "choice")):
            return False
    for selected_key, action_key in (("cardUuid", "card_uuid"), ("card_uuid", "card_uuid"),
                                     ("targetIndex", "target_index"),
                                     ("target_index", "target_index"), ("potionSlot", "potion_slot"),
                                     ("potion_slot", "potion_slot"), ("choiceIndex", "choice_index"),
                                     ("choice_index", "choice_index"), ("discard", "discard")):
        if selected_key in selected and selected[selected_key] != semantic.get(action_key):
            return False
    if "cardUuids" in selected:
        return selected["cardUuids"] == semantic.get("card_uuids")
    return bool(selected)


def hand_selection_transaction(selected: Any, observation: Mapping[str, Any], screen: Mapping[str, Any]) -> LegalAction:
    combat = _mapping(observation.get("combat", _mapping(observation.get("silverRoot")).get("combat")))
    selection = _mapping(combat.get("cardSelect"))
    task = selection.get("task")
    owners = {
        "FORETHOUGHT": ("unique.ForethoughtAction", (99,)),
        "GAMBLE": ("unique.GamblingChipAction", (99,)),
        "EXHAUST_MANY": ("common.ExhaustAction", (3, 5, 99)),
    }
    owner, counts = owners.get(task, ("", ()))
    pick_count = selection.get("pickCount")
    if (not isinstance(selected, Mapping) or set(selected) != {"kind", "cardUuids"}
            or selected.get("kind") != "card_select"
            or not owner or selection.get("origin") != "HAND_SELECT"
            or selection.get("actionClass") != "com.megacrit.cardcrawl.actions." + owner
            or selection.get("canPickAnyNumber") is not True or selection.get("canPickZero") is not True
            or type(selection.get("selectedCount")) is not int or selection["selectedCount"] != 0
            or type(selection.get("selectedBits")) is not int or selection["selectedBits"] != 0
            or type(pick_count) is not int or pick_count not in counts
            or (selection.get("continuation") == "source_card_actions"
                and (not isinstance(combat.get("pendingActionQueue"), list)
                     or not combat["pendingActionQueue"]
                     or not isinstance(combat.get("pendingCardQueue"), list)))
            or screen.get("screen_type") != "HAND_SELECT"):
        raise IntegrationFailure("unqualified hand multi-selection transaction")
    hand = [_card_uuid(_mapping(card)) for card in _list(combat.get("hand"))]
    choices = _list(selection.get("liveChoices"))
    wanted = selected.get("cardUuids")
    if (not hand or any(not uuid for uuid in hand) or len(set(hand)) != len(hand)
            or choices != [{"uuid": uuid, "choiceIndex": i+1} for i, uuid in enumerate(hand)]
            or not isinstance(wanted, list) or any(not isinstance(uuid, str) for uuid in wanted)
            or len(wanted) > pick_count
            or len(set(wanted)) != len(wanted) or any(uuid not in hand for uuid in wanted)
            or wanted != [uuid for uuid in hand if uuid in wanted]):
        raise IntegrationFailure("Selected UUIDs do not match the ordered physical hand or selection limit")
    validate_hand_selection_screen(screen, hand, [], pick_count)
    return LegalAction("hand-selection-transaction", "Select cards and confirm",
                       "select_cards_transaction", {"card_uuids": wanted},
                       {"kind": "card_select", "card_uuids": wanted, "original_hand": hand,
                        "task": task, "pick_count": pick_count})


def validate_hand_selection_screen(screen: Mapping[str, Any], remaining: list[str], selected: list[str],
                                   pick_count: int) -> None:
    state = _mapping(screen.get("screen_state"))
    uuids = lambda cards: [_card_uuid(_mapping(card)) for card in _list(cards)]
    if (screen.get("screen_type") != "HAND_SELECT" or not _is_combat(screen)
            or state.get("max_cards") != pick_count or state.get("can_pick_zero") is not True
            or uuids(state.get("hand")) != remaining or uuids(state.get("selected")) != selected
            or uuids(screen.get("hand")) != remaining
            or len(_list(screen.get("choice_list"))) != (0 if len(selected) == pick_count else len(remaining))):
        raise IntegrationFailure("Hand or selected cards changed during transaction")


def grid_selection_transaction(selected: Any, observation: Mapping[str, Any], screen: Mapping[str, Any]) -> LegalAction:
    combat = _mapping(observation.get("combat", _mapping(observation.get("silverRoot")).get("combat")))
    selection = _mapping(combat.get("cardSelect"))
    integers = {"pickCount": 2, "selectedCount": 0, "selectedBits": 0, "newCost": 0}
    if (not isinstance(selected, Mapping) or set(selected) != {"kind", "cardUuids"}
            or selected.get("kind") != "grid_card_select"
            or selection.get("task") != "LIQUID_MEMORIES_POTION" or selection.get("origin") != "GRID"
            or selection.get("actionClass") != "com.megacrit.cardcrawl.actions.common.BetterDiscardPileToHandAction"
            or any(type(selection.get(key)) is not int or selection[key] != value for key,value in integers.items())
            or selection.get("canPickZero") is not False or selection.get("canPickAnyNumber") is not False
            or selection.get("setCostToZero") is not True or selection.get("optional") is not False
            or selection.get("continuation") not in {"none", "public_actions"}
            or (selection.get("continuation") == "public_actions"
                and (not isinstance(combat.get("pendingActionQueue"), list) or not combat["pendingActionQueue"]))):
        raise IntegrationFailure("Unqualified Liquid Memories grid transaction")
    discard = [_card_uuid(_mapping(card)) for card in _list(combat.get("discard"))]
    choices = _list(selection.get("liveChoices"))
    offered = [_mapping(choice).get("uuid") for choice in choices]
    wanted = selected.get("cardUuids")
    if (not discard or any(not uuid for uuid in discard) or len(set(discard)) != len(discard)
            or any(not isinstance(uuid, str) or not uuid for uuid in offered)
            or len(set(offered)) != len(offered) or set(offered) != set(discard)
            or choices != [{"uuid": uuid, "choiceIndex": i+1} for i,uuid in enumerate(offered)]
            or not isinstance(wanted, list) or len(wanted) != 2
            or any(not isinstance(uuid, str) or uuid not in offered for uuid in wanted)
            or len(set(wanted)) != 2):
        raise IntegrationFailure("Liquid Memories pair does not match the physical discard grid")
    validate_grid_selection_screen(screen, offered, [])
    return LegalAction("grid-selection-transaction", "Choose Liquid Memories cards in order",
                       "select_grid_transaction", {"card_uuids": wanted},
                       {"kind": "grid_card_select", "card_uuids": wanted, "offered": offered})


def validate_grid_selection_screen(screen: Mapping[str, Any], offered: list[str], selected: list[str]) -> None:
    state = _mapping(screen.get("screen_state"))
    uuids = lambda cards: [_card_uuid(_mapping(card)) for card in _list(cards)]
    if (screen.get("screen_type") != "GRID" or not _is_combat(screen)
            or state.get("num_cards") != 2
            or any(state.get(key) is not False for key in ("any_number", "for_upgrade", "for_transform", "for_purge", "confirm_up"))
            or uuids(state.get("cards")) != offered or uuids(state.get("selected_cards")) != selected
            or len(_list(screen.get("choice_list"))) != len(offered)):
        raise IntegrationFailure("Liquid Memories grid changed during transaction")


def map_silver_action(selected_live_action: Any, candidates: Sequence[LegalAction]) -> LegalAction:
    """Map Silver's structured live action to exactly one MCP candidate."""
    if not isinstance(selected_live_action, Mapping):
        raise IntegrationFailure("Silver response has no structured selectedLiveAction")
    matches = [candidate for candidate in candidates if _semantic_match(selected_live_action, candidate)]
    if (len(matches) > 1 and selected_live_action.get("kind") == "potion"
            and not {"targetIndex", "target_index"} & set(selected_live_action)
            and len({(m.mcp_tool, m.semantic.get("potion_slot"), m.semantic.get("discard")) for m in matches}) == 1
            and all("target_index" in m.semantic for m in matches)):
        # Silver gives a target for every potion that needs one. MCP offers
        # some untargeted potions (Explosive Potion) once per monster; the
        # game ignores that target, so any one of them is the same action.
        matches = matches[:1]
    if len(matches) != 1:
        raise IntegrationFailure(f"Silver action mapping expected exactly one candidate, got {len(matches)} for {selected_live_action!r}")
    return matches[0]


def map_ooc_action(selected: Any, candidates: Sequence[LegalAction], screen_type: str = "") -> LegalAction:
    """Resolve one structured provider hint; labels are never action identities."""
    if not isinstance(selected, Mapping):
        raise IntegrationFailure("OOC response has no structured selectedLiveAction")
    kind = selected.get("kind")
    allowed = {"choose": {"kind", "choiceIndex"}, "map": {"kind", "x", "y"},
               "discard_potion": {"kind", "potionSlot"},
               **{name: {"kind"} for name in ("skip", "proceed", "cancel", "confirm")}}
    if not isinstance(kind, str) or kind not in allowed or set(selected) != allowed[kind]:
        raise IntegrationFailure(f"malformed OOC selectedLiveAction: {selected!r}")
    if kind == "choose":
        index = selected["choiceIndex"]
        if type(index) is not int or index < 1:
            raise IntegrationFailure("OOC choiceIndex must be a positive integer")
        matches = [a for a in candidates if a.mcp_tool == "choose" and a.mcp_arguments == {"choice_index": index}]
    elif kind == "discard_potion":
        slot = selected["potionSlot"]
        if type(slot) is not int or not 1 <= slot <= 5:
            raise IntegrationFailure("OOC potionSlot must be a valid one-based slot")
        matches = [a for a in candidates if a.mcp_tool == "discard_potion"
                   and a.mcp_arguments == {"potion_slot": slot}]
    elif kind == "map":
        if any(type(selected[key]) is not int for key in ("x", "y")):
            raise IntegrationFailure("OOC map coordinates must be integers")
        matches = [a for a in candidates if a.mcp_tool == "choose"
                   and all(_mapping(a.semantic.get("choice")).get(key) == selected[key] for key in ("x", "y"))]
    else:
        matches = [a for a in candidates if a.mcp_tool == kind and not a.mcp_arguments]
        # The inspector publishes the boss-relic Skip button as "cancel"; MCP
        # advertises that same button only as its "skip" tool (problem 71).
        if kind == "cancel" and not matches and screen_type == "BOSS_REWARD":
            matches = [a for a in candidates if a.mcp_tool == "skip" and not a.mcp_arguments]
    if len(matches) != 1:
        raise IntegrationFailure(f"OOC action mapping expected exactly one candidate, got {len(matches)} for {selected!r}",
                                 matches=[a.trace() for a in matches])
    return matches[0]


OOC_SCREENS = {
    "card_reward": {"CARD_REWARD"}, "combat_reward": {"COMBAT_REWARD"},
    "rest": {"REST", "CAMPFIRE", "NONE"}, "map": {"MAP"},
    "event": {"EVENT", "NONE"}, "neow": {"EVENT", "NONE", "NEOW"},
    "shop": {"SHOP", "SHOP_SCREEN"}, "shop_room": {"NONE", "SHOP", "SHOP_ROOM"}, "upgrade": {"GRID", "GRID_SELECT", "GRID_SELECT_SCREEN"},
    "remove": {"GRID", "GRID_SELECT", "GRID_SELECT_SCREEN"},
    "selector": {"GRID", "GRID_SELECT", "GRID_SELECT_SCREEN", "HAND_SELECT"},
    "treasure": {"TREASURE", "CHEST", "NONE"}, "boss_relic": {"BOSS_REWARD", "BOSS_RELIC"},
}


def validate_ooc_current(observation: Mapping[str, Any], state: Mapping[str, Any]) -> None:
    ooc = _mapping(observation.get("ooc"))
    if observation.get("boundary") != "ooc" or type(ooc.get("schemaVersion")) is not int or ooc.get("schemaVersion") != 1:
        raise DriverError("inspector OOC observation has unsupported/malformed schema")
    screen = ooc.get("screen")
    current_screen = _text(state.get("screen_type", state.get("screenType"))).upper()
    if not isinstance(screen, str) or current_screen not in OOC_SCREENS.get(screen, {screen.upper() if isinstance(screen, str) else ""}):
        raise DriverError(f"inspector OOC screen mismatch: {screen!r} != {current_screen!r}")
    public = _mapping(ooc.get("publicState"))
    player = _mapping(state.get("player"))
    for key, aliases in {"act": ("act", "act_num"), "floor": ("floor", "floor_num"),
                         "hp": ("hp", "current_hp", "current_health"), "maxHp": ("maxHp", "max_hp", "max_health"),
                         "gold": ("gold",)}.items():
        for source in (state, player):
            found = next((source[name] for name in aliases if name in source), None)
            if found is not None:
                if key not in public or public[key] != found:
                    raise DriverError(f"inspector OOC {key} does not match MCP state")
                break
    live = ooc.get("liveChoices")
    if not isinstance(live, list) or any(not isinstance(choice, Mapping) for choice in live):
        raise DriverError("inspector OOC liveChoices is malformed")
    captured = ooc.get("mcpState")
    if not isinstance(captured, Mapping) or not captured:
        raise DriverError("inspector OOC has no MCP correlation snapshot")
    captured = normalize_game_state(captured)
    for key, expected in _without_readiness(captured).items():
        if key not in state or _without_readiness(state[key]) != expected:
            raise DriverError(f"inspector OOC MCP {key} does not match current state")
    if "choice_list" in state and captured.get("choice_list") != state["choice_list"]:
        raise DriverError("inspector OOC choices do not match MCP state")
    if not any(key in captured for key in ("screen_type", "screenType")):
        raise DriverError("inspector OOC MCP snapshot has no screen identity")




def _is_combat(screen: Mapping[str, Any]) -> bool:
    phase = _text(screen.get("room_phase", screen.get("roomPhase", ""))).upper()
    screen_type = _text(screen.get("screen_type", screen.get("screenType", ""))).upper()
    # Discovery/potion offers reuse CARD_REWARD inside combat. Room phase
    # keeps them aligned with the inspector's Silver boundary.
    return phase == "COMBAT" or (not phase and screen_type == "COMBAT")


def _has_uninitialized_combat_intent(screen: Mapping[str, Any], game: Mapping[str, Any] | None = None) -> bool:
    """DEBUG is AbstractMonster's construction sentinel, not a hidden intent."""
    if not _is_combat(screen):
        return False
    return any(_is_live_target(monster) and _mapping(monster).get("intent") == "DEBUG"
               for source in (screen, game or {}) for monster in _list(source.get("monsters")))


def _is_true_victory_room(screen: Mapping[str, Any]) -> bool:
    """Vanilla enters TrueVictoryRoom only after the Heart dies; its ending
    cutscene is NO_INTERACT and never becomes ready for a command."""
    return _text(screen.get("room_type", screen.get("roomType", ""))) == "TrueVictoryRoom"


def _is_terminal(screen: Mapping[str, Any]) -> bool:
    if _is_true_victory_room(screen):
        return True
    text = " ".join(_text(screen.get(key, "")).upper() for key in
                     ("screen_type", "screenType", "room_phase", "roomPhase", "outcome", "run_state"))
    return any(marker in text for marker in ("VICTORY", "DEATH", "GAME_OVER", "GAME OVER", "RUN_COMPLETE"))


def choose_deterministic_action(screen: Mapping[str, Any], candidates: Sequence[LegalAction]) -> LegalAction:
    """Choose from materialized candidates using a stable screen-specific policy."""
    if not candidates:
        raise DriverError("deterministic policy cannot choose from an empty candidate set")
    screen_type = _text(screen.get("screen_type", screen.get("screenType", ""))).upper()
    phase = _text(screen.get("room_phase", screen.get("roomPhase", ""))).upper()
    if phase == "COMBAT" or screen_type in {"NONE", "COMBAT"}:
        for tool in ("play_card", "use_potion", "end_turn"):
            match = next((candidate for candidate in candidates if candidate.mcp_tool == tool), None)
            if match:
                return match
    if screen_type == "COMBAT_REWARD":
        for tool in ("choose", "proceed"):
            match = next((candidate for candidate in candidates if candidate.mcp_tool == tool), None)
            if match:
                return match
    if "SHOP" in screen_type or phase == "SHOP":
        for tool in ("leave", "cancel", "proceed"):
            match = next((candidate for candidate in candidates if candidate.mcp_tool == tool), None)
            if match:
                return match
    for tool in ("choose", "select_cards", "confirm", "skip", "proceed", "continue_game", "start_game", "cancel"):
        match = next((candidate for candidate in candidates if candidate.mcp_tool == tool), None)
        if match:
            return match
    return candidates[0]


def boss_completion_proceed_action(screen: Mapping[str, Any], game: Mapping[str, Any],
                                  candidates: Sequence[LegalAction]) -> LegalAction | None:
    """Advance a verified Act 3 boss's or the Heart's empty completion surface."""
    act, floor = game.get("act", screen.get("act")), game.get("floor", screen.get("floor"))
    hp = game.get("current_hp", screen.get("current_hp"))
    ascension = game.get("ascension_level", game.get("ascension", screen.get("ascension_level")))
    # The Heart is Act 4's fourth room after the VictoryRoom: floor 56 at A20
    # (Act 3's second boss shifts it), floor 55 below (inferred, not seen live).
    heart = (type(act) is int and act == 4 and type(floor) is int and type(ascension) is int
             and 0 <= ascension <= 20 and floor == (56 if ascension == 20 else 55))
    if (not heart and (type(act) is not int or act != 3 or type(floor) is not int or floor not in (50, 51)
            or (floor == 51 and (type(ascension) is not int or ascension != 20)))
            or type(hp) is not int or hp <= 0
            or screen.get("screen_type") != "COMPLETE" or screen.get("screen_name") != "NONE"
            or screen.get("room_type") != "MonsterRoomBoss" or screen.get("room_phase") != "COMPLETE"
            or screen.get("ready_for_command") is not True
            or screen.get("in_game") is not True or screen.get("is_screen_up") is not False
            or screen.get("can_cancel") is not False or screen.get("can_proceed") is not True
            or screen.get("choice_list", []) != [] or len(candidates) != 1):
        return None
    if any(key in screen and screen[key] != value for key, value in
           (("act", act), ("floor", floor), ("current_hp", hp))):
        return None
    if any(key in game and game[key] != screen[key] for key in ("room_type", "room_phase")):
        return None
    action = candidates[0]
    return action if action.mcp_tool == "proceed" and action.mcp_arguments == {} else None


def victory_dialogue_action(screen: Mapping[str, Any], game: Mapping[str, Any],
                            candidates: Sequence[LegalAction]) -> LegalAction | None:
    """Advance the sole physical choice in vanilla's post-Act-3 story."""
    act, floor = game.get("act", screen.get("act")), game.get("floor", screen.get("floor"))
    ascension = game.get("ascension_level", game.get("ascension"))
    if (type(act) is not int or act != 3 or type(floor) is not int
            or type(ascension) is not int or not 0 <= ascension <= 20
            or floor != (52 if ascension == 20 else 51)
            or screen.get("floor") != floor or screen.get("screen_type") != "EVENT"
            or screen.get("room_type") != "VictoryRoom" or screen.get("room_phase") != "EVENT"
            or screen.get("ready_for_command") is not True or screen.get("in_game") is not True
            or screen.get("can_cancel") is not False or screen.get("can_proceed") is not False
            or len(_list(screen.get("choice_list"))) != 1 or len(candidates) != 1):
        return None
    state = _mapping(screen.get("screen_state"))
    options = _list(state.get("options"))
    if (state.get("event_id") != "Spire Heart" or len(options) != 1
            or _mapping(options[0]).get("choice_index") != 0
            or _mapping(options[0]).get("disabled") is not False):
        return None
    action = candidates[0]
    return action if action.mcp_tool == "choose" and action.mcp_arguments == {"choice_index": 1} else None


def card_reward_reveal_action(screen: Mapping[str, Any], game: Mapping[str, Any],
                              candidates: Sequence[LegalAction]) -> LegalAction | None:
    """Open one card group with public relic/key or constrained potion siblings."""
    if _text(screen.get("screen_type", screen.get("screenType"))).upper() != "COMBAT_REWARD":
        return None
    occurrences = _list(_mapping(game.get("screen_state", {})).get("rewards"))
    if not occurrences:
        return None
    choice_indexes = {
        candidate.mcp_arguments.get("choice_index")
        for candidate in candidates
        if candidate.mcp_tool == "choose"
        and type(candidate.mcp_arguments.get("choice_index")) is int
    }
    # The opened-card producer carries public sibling potions into MCTS
    # continuation. Unknown belt data cannot authorize this exception.
    belt = game.get("potions")
    belt_known = isinstance(belt, list) and bool(belt) and all(
        isinstance(potion, Mapping) and isinstance(potion.get("id"), str) and potion["id"]
        for potion in belt)
    free_slots = sum(potion["id"] == "Potion Slot" for potion in belt) if belt_known else None
    potion_rewards = sum(_text(_mapping(reward).get("reward_type", _mapping(reward).get("type", ""))).upper() == "POTION"
                         for reward in occurrences)
    sozu = any(_mapping(relic).get("id") == "Sozu" for relic in _list(game.get("relics")))
    constrained_potions = sozu or (free_slots is not None and potion_rewards > free_slots)
    # The advisor defers forced potion collection while a public relic is
    # pending (it may change the belt or pickup effects). Reveal the cards so
    # the provider can evaluate all siblings instead of waiting on each other.
    relic_pending = belt_known and any(index + 1 in choice_indexes
        and _text(_mapping(reward).get("reward_type", _mapping(reward).get("type", ""))).upper() == "RELIC"
        for index, reward in enumerate(occurrences))
    if not any(index + 1 in choice_indexes
               and _text(_mapping(reward).get("reward_type", _mapping(reward).get("type", ""))).upper() == "CARD"
               for index, reward in enumerate(occurrences)):
        return None
    for index, reward in enumerate(occurrences):
        kind = _text(_mapping(reward).get("reward_type", _mapping(reward).get("type", ""))).upper()
        if kind == "POTION" and (constrained_potions or relic_pending):
            continue
        if kind in {"GOLD", "STOLEN_GOLD", "POTION"} and index + 1 in choice_indexes:
            # Collect scalar gold and claimable potions first. Public relics
            # and keys remain explicit parent rewards after card selection.
            return None
    for index, reward in enumerate(occurrences):
        kind = _text(_mapping(reward).get("reward_type", _mapping(reward).get("type", ""))).upper()
        if kind == "CARD" and index + 1 in choice_indexes:
            return next((candidate for candidate in candidates
                         if candidate.mcp_tool == "choose"
                         and candidate.mcp_arguments == {"choice_index": index + 1}), None)
    return None
