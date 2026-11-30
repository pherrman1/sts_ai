#!/usr/bin/env python3
"""Drive a live Slay the Spire run through MCPTheSpire.

The MCP server is the only game-control boundary. Silver supplies structured
combat actions and the native policy provider supplies structured OOC actions.
Only explicit UNSUPPORTED results may use the deterministic fallback.
"""

from __future__ import annotations

import argparse
import asyncio
import hashlib
import itertools
import json
import os
import math
import shlex
import subprocess
from collections import Counter, deque
import sys
import time
from contextlib import asynccontextmanager
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, AsyncIterator, Mapping, Sequence

try:
    from tools.differential_trace import DifferentialTraceError, DifferentialTraceWriter, RNG_KEY
except ModuleNotFoundError:  # direct invocation: python tools/live_game_driver.py
    from differential_trace import DifferentialTraceError, DifferentialTraceWriter, RNG_KEY

# Re-exported: every name below was defined in this module before the split.
try:
    from tools.live_game_actions import (
        DEFAULT_MCP_URL, DEFAULT_INSPECTOR, DEFAULT_TRACE_DIR, READ_TOOLS, EXPECTED_TOOLS, ACTION_TOOLS,
        MAX_CANDIDATES, SILVER_END_TURN_FINGERPRINT, DriverError, CandidateEnumerationError,
        IntegrationFailure, _mapping, _first_mapping, _list, _text, _tool_names, POTION_REFILL_SCREENS,
        _effective_tool_names, _unwrap_mcp_result, _exception_text, _compact, _without_readiness,
        state_identity, _DISPLAY_RESET_PILES, _canonical_combat_piles, WHEEL_SPIN_EXTRA_SECONDS,
        _is_wheel_spin, SMOKE_BOMB_EXTRA_SECONDS, _is_smoke_bomb_use, MONSTER_TURN_EXTRA_SECONDS,
        MONSTER_TURN_PROGRESS_CAP_SECONDS, _is_combat_end_turn, transition_identity, _ABSENT,
        ooc_game_state_stats_fix, _OOC_RUN_STAT_KEYS, ooc_inspector_state, rebirth_correlation_fix,
        pile_settling_fix, _PILE_SETTLING_KEYS, _pile_display_only_change, _ready, normalize_game_state,
        _is_live_target, _card_uuid, _card_name, _choice_label, LegalAction, _append, _selection_arguments,
        build_legal_actions, _semantic_match, hand_selection_transaction, validate_hand_selection_screen,
        grid_selection_transaction, validate_grid_selection_screen, map_silver_action, map_ooc_action,
        OOC_SCREENS, validate_ooc_current, _is_combat, _has_uninitialized_combat_intent,
        _is_true_victory_room, _is_terminal, choose_deterministic_action, boss_completion_proceed_action,
        victory_dialogue_action, card_reward_reveal_action,
    )
except ModuleNotFoundError as error:  # direct invocation: python tools/live_game_driver.py
    if error.name not in ("tools", "tools.live_game_actions"):
        raise
    from live_game_actions import (
        DEFAULT_MCP_URL, DEFAULT_INSPECTOR, DEFAULT_TRACE_DIR, READ_TOOLS, EXPECTED_TOOLS, ACTION_TOOLS,
        MAX_CANDIDATES, SILVER_END_TURN_FINGERPRINT, DriverError, CandidateEnumerationError,
        IntegrationFailure, _mapping, _first_mapping, _list, _text, _tool_names, POTION_REFILL_SCREENS,
        _effective_tool_names, _unwrap_mcp_result, _exception_text, _compact, _without_readiness,
        state_identity, _DISPLAY_RESET_PILES, _canonical_combat_piles, WHEEL_SPIN_EXTRA_SECONDS,
        _is_wheel_spin, SMOKE_BOMB_EXTRA_SECONDS, _is_smoke_bomb_use, MONSTER_TURN_EXTRA_SECONDS,
        MONSTER_TURN_PROGRESS_CAP_SECONDS, _is_combat_end_turn, transition_identity, _ABSENT,
        ooc_game_state_stats_fix, _OOC_RUN_STAT_KEYS, ooc_inspector_state, rebirth_correlation_fix,
        pile_settling_fix, _PILE_SETTLING_KEYS, _pile_display_only_change, _ready, normalize_game_state,
        _is_live_target, _card_uuid, _card_name, _choice_label, LegalAction, _append, _selection_arguments,
        build_legal_actions, _semantic_match, hand_selection_transaction, validate_hand_selection_screen,
        grid_selection_transaction, validate_grid_selection_screen, map_silver_action, map_ooc_action,
        OOC_SCREENS, validate_ooc_current, _is_combat, _has_uninitialized_combat_intent,
        _is_true_victory_room, _is_terminal, choose_deterministic_action, boss_completion_proceed_action,
        victory_dialogue_action, card_reward_reveal_action,
    )
try:
    from tools.live_game_inspector import (
        InspectorSnapshot, InspectorReader, TraceWriter, DifferentialDriverTraceWriter,
    )
except ModuleNotFoundError as error:  # direct invocation: python tools/live_game_driver.py
    if error.name not in ("tools", "tools.live_game_inspector"):
        raise
    from live_game_inspector import (
        InspectorSnapshot, InspectorReader, TraceWriter, DifferentialDriverTraceWriter,
    )


class McpGameClient:
    def __init__(self, session: Any):
        self.session = session
        self.tool_names: set[str] = set()

    async def initialize(self) -> set[str]:
        result = await self.session.list_tools()
        raw_tools = getattr(result, "tools", result.get("tools", []) if isinstance(result, Mapping) else [])
        self.tool_names = {str(getattr(tool, "name", _mapping(tool).get("name"))) for tool in raw_tools}
        self.tool_names.discard("None")
        missing = READ_TOOLS - self.tool_names
        if missing:
            raise DriverError(f"MCPTheSpire missing required read tools: {sorted(missing)}")
        if not self.tool_names & ACTION_TOOLS:
            raise DriverError("MCPTheSpire exposes no supported control tools")
        return self.tool_names

    async def call(self, tool: str, arguments: Mapping[str, Any] | None = None) -> Any:
        if tool not in self.tool_names:
            raise DriverError(f"MCP tool is not available: {tool}")
        try:
            result = await self.session.call_tool(tool, arguments=dict(arguments or {}))
        except Exception as error:
            raise DriverError(f"MCP call {tool} failed: {error}") from error
        return _unwrap_mcp_result(result)


@asynccontextmanager
async def connected_mcp(url: str) -> AsyncIterator[McpGameClient]:
    try:
        from mcp import ClientSession
        from mcp.client.streamable_http import streamable_http_client
    except ImportError as error:
        raise DriverError("live-driver extra is missing the official mcp SDK") from error
    try:
        async with streamable_http_client(url) as (read_stream, write_stream):
            async with ClientSession(read_stream, write_stream) as session:
                await session.initialize()
                client = McpGameClient(session)
                await client.initialize()
                yield client
    except DriverError:
        raise
    except Exception as error:
        raise DriverError(f"cannot connect to MCPTheSpire at {url}: {_exception_text(error)}") from error




def _latency_summary(values: Sequence[float]) -> dict[str, Any]:
    ordered = sorted(values)
    if not ordered:
        return {"count": 0, "mean": None, "p50": None, "p95": None, "max": None}
    def percentile(fraction: float) -> float:
        position = fraction * (len(ordered) - 1)
        lo, hi = math.floor(position), math.ceil(position)
        return ordered[lo] + (ordered[hi] - ordered[lo]) * (position - lo)
    return {"count": len(ordered), "mean": sum(ordered) / len(ordered),
            "p50": percentile(.5), "p95": percentile(.95), "max": ordered[-1]}


def _differential_identity(action: LegalAction, evaluator: Mapping[str, Any] | None,
                           combat: bool) -> str | None:
    """Extract the existing canonical provider identity without changing policy."""
    if combat:
        fingerprint = action.silver_fingerprint
        return "silver:" + fingerprint if isinstance(fingerprint, str) and fingerprint else None
    evaluator = evaluator or {}
    selected = evaluator.get("selectedLiveAction")
    for candidate in _list(evaluator.get("candidateSummaries")):
        if isinstance(candidate, Mapping) and candidate.get("liveAction") == selected:
            key = candidate.get("semanticKey")
            if isinstance(key, str) and key:
                return key
    semantic = action.semantic
    if semantic.get("kind") == "map" and isinstance(semantic.get("x"), int) and isinstance(semantic.get("y"), int):
        return f"map:x={semantic['x']}:y={semantic['y']}"
    key = semantic.get("semanticKey") or semantic.get("key")
    return key if isinstance(key, str) and key else None


def _differential_evaluator_contract(evaluator: Mapping[str, Any], combat: bool) -> tuple[Any, list[dict[str, str]], str]:
    state = evaluator.get("differentialState")
    if not isinstance(state, Mapping):
        raise DriverError("advisor evaluator has no canonical differentialState")
    if combat:
        raw = evaluator.get("legalActions")
        selected = evaluator.get("selectedAction")
        if not isinstance(raw, list) or not raw or not all(isinstance(v, str) and v for v in raw):
            raise DriverError("Silver evaluator has no complete canonical legal-action set")
        if not isinstance(selected, str) or raw.count(selected) != 1:
            raise DriverError("Silver selected action is absent or ambiguous in legalActions")
        return state, [{"fingerprint": value} for value in raw], "silver:" + selected
    summaries = evaluator.get("candidateSummaries")
    selected = evaluator.get("selectedSemanticKey")
    if not isinstance(summaries, list) or not summaries:
        raise DriverError("OOC evaluator has no complete canonical candidate summaries")
    keys = [item.get("semanticKey") for item in summaries if isinstance(item, Mapping)]
    if len(keys) != len(summaries) or not all(isinstance(v, str) and v for v in keys):
        raise DriverError("OOC evaluator contains a candidate without semantic identity")
    if not isinstance(selected, str) or keys.count(selected) != 1 or len(keys) != len(set(keys)):
        raise DriverError("OOC selected action is absent or ambiguous in canonical candidates")
    return state, [{"semanticKey": value} for value in keys], selected


def _git_identity() -> dict[str, str]:
    result = {}
    for key, ref in (("head", "HEAD"), ("baseline", "origin/main")):
        try:
            proc = subprocess.run(["git", "rev-parse", ref], cwd=Path(__file__).resolve().parents[1],
                                  text=True, capture_output=True, timeout=2, check=False)
            if proc.returncode == 0:
                result[key] = proc.stdout.strip()
        except (OSError, subprocess.TimeoutExpired):
            pass
    return result


class Driver:
    def __init__(self, client: McpGameClient, inspector: InspectorReader, trace: TraceWriter, *,
                 dry_run: bool = False, strict_silver: bool = False, strict_ooc: bool = False,
                 ooc_policy: str = "mcts", max_steps: int | None = None,
                 new_run: bool = False, continue_run: bool = False, character: str | None = None,
                 ascension: int | None = None, seed: str | None = None,
                 differential_trace: bool = False, capture_hidden_rng: bool = False,
                 parity_trace: bool = False,
                 poll_timeout: float = 8.0, poll_interval: float = 0.1,
                 startup_timeout: float = 45.0,
                 reproduction_command: str | None = None):
        self.client, self.inspector, self.trace = client, inspector, trace
        self.dry_run, self.strict_silver, self.max_steps = dry_run, strict_silver, max_steps
        self.strict_ooc, self.ooc_policy = strict_ooc, {"v4": "v4_q", "mcts": "mcts_ctm"}.get(ooc_policy, ooc_policy)
        self.new_run, self.continue_run, self.character = new_run, continue_run, character
        self.ascension, self.seed = ascension, seed
        self.differential_trace = differential_trace
        # The parity probe replays each combat step from the raw observation
        # plus hidden RNG; it records without changing any decision.
        self.parity_trace = parity_trace
        self.capture_hidden_rng = capture_hidden_rng or parity_trace
        self.poll_timeout, self.poll_interval = poll_timeout, poll_interval
        self.startup_timeout = startup_timeout
        self.reproduction_command = reproduction_command or "uv run --extra live-driver python tools/live_game_driver.py --continue-run --run-until-error"
        self.previous_inspector: tuple[str, int] | None = None
        self.entered_shop_rooms: set[tuple[int, int]] = set()
        self.declined_rewards: set[tuple[str, str]] = set()
        self.ooc_actions_seen: set[tuple[str, str, str]] = set()
        self.counters: Counter[str] = Counter({name: 0 for name in (
            "silver_ok", "silver_unsupported", "ooc_v4_ok", "ooc_v4_unsupported",
            "deterministic_fallback_combat", "deterministic_fallback_ooc", "mapping_failures")})
        self.unsupported: Counter[str] = Counter()
        self.latencies: dict[str, list[float]] = {"ooc_v4_micros": [], "ooc_scorer_micros": [], "driver_step_micros": []}
        self.started = time.monotonic()
        self.steps = 0
        self.outcome = "unknown"
        self.last_screen: Mapping[str, Any] = {}
        self.last_game: Mapping[str, Any] = {}
        self.context: dict[str, Any] = {}
        self.failure_path: Path | None = None
        self.identity = _git_identity()

    async def read_screen(self) -> Mapping[str, Any]:
        screen = await self.client.call("get_screen_state")
        if not isinstance(screen, Mapping):
            raise DriverError(f"MCP screen state is not an object: {screen!r}")
        return screen

    async def read_game_state(self) -> dict[str, Any]:
        if "get_game_state" not in self.client.tool_names:
            return {}
        value = await self.client.call("get_game_state")
        return normalize_game_state(value)

    async def read_ready_state(self) -> tuple[Mapping[str, Any], Any]:
        started, last = time.monotonic(), {}
        budget = self.poll_timeout
        deadline = started + budget
        while time.monotonic() < deadline:
            screen = await self.read_screen()
            last = screen
            self.last_screen = screen
            if self.steps == 0 and screen.get("in_game") is False:
                budget = max(self.poll_timeout, self.startup_timeout)
                deadline = started + budget
            if _is_terminal(screen):
                return screen, {}
            if _ready(screen) and not _has_uninitialized_combat_intent(screen):
                commands = await self.client.call("get_available_commands")
                if _ready(commands):
                    return screen, commands
            await asyncio.sleep(self.poll_interval)
        raise DriverError(f"MCP state was not ready for a command within {budget:.1f}s: {last!r}")

    async def read_ready_snapshot(self) -> tuple[Mapping[str, Any], Any, dict[str, Any]]:
        deadline = time.monotonic() + self.poll_timeout
        while time.monotonic() < deadline:
            screen, commands = await self.read_ready_state()
            game = await self.read_game_state()
            self.last_game = game
            if not _has_uninitialized_combat_intent(screen, game):
                return screen, commands, game
            await asyncio.sleep(self.poll_interval)
        raise DriverError("MCP combat monster intent remained DEBUG before the decision boundary")

    async def wait_for_ready_advance(self, before: str, extra_seconds: float = 0.0,
                                     progress_cap_seconds: float = 0.0,
                                     leave_combat: bool = False) -> tuple[Mapping[str, Any], dict[str, Any]]:
        started, last, seen = time.monotonic(), {}, None
        deadline = started + self.poll_timeout + extra_seconds
        cap = started + self.poll_timeout + max(extra_seconds, progress_cap_seconds)
        while time.monotonic() < deadline:
            screen = await self.read_screen()
            last = screen
            if progress_cap_seconds:
                observed = json.dumps(_without_readiness(screen), sort_keys=True, default=str)
                if seen is not None and observed != seen:
                    deadline = max(deadline, min(time.monotonic() + self.poll_timeout, cap))
                seen = observed
            if _is_terminal(screen):
                return screen, await self.read_game_state()
            if _ready(screen):
                commands = await self.client.call("get_available_commands")
                game_state = await self.read_game_state()
                if (_ready(commands) and not _has_uninitialized_combat_intent(screen, game_state)
                        and not (leave_combat and _is_combat(screen))
                        and transition_identity(screen, game_state) != before):
                    return screen, game_state
            await asyncio.sleep(self.poll_interval)
        raise DriverError("post-action MCP state did not become ready and advance within "
                          f"{time.monotonic() - started:.1f}s: {last!r}")

    def menu_action(self, screen: Mapping[str, Any], commands: Any) -> LegalAction | None:
        names = _tool_names(commands)
        if not ({"continue_game", "start_game"} & set(names)):
            if self.new_run and self.steps == 0:
                raise DriverError("--new-run cannot replace a currently live run")
            return None
        if "continue_game" in names:
            if self.new_run:
                raise DriverError("--new-run refuses to replace an existing save; continue it first")
            return LegalAction("run-control", "Continue saved run", "continue_game", {}, {"kind": "continue_game"})
        if self.continue_run:
            raise DriverError("--continue-run requested but MCP advertises no saved run")
        if not (self.new_run or self.character):
            raise DriverError("main menu has no save; starting requires --new-run or --character")
        arguments: dict[str, Any] = {"character": self.character or "IRONCLAD"}
        if self.ascension is not None:
            arguments["ascension"] = self.ascension
        if self.seed is not None:
            arguments["seed"] = self.seed
        return LegalAction("run-control", "Start requested run", "start_game", arguments, {"kind": "start_game"})

    def fallback_action(self, screen: Mapping[str, Any], game: Mapping[str, Any],
                        candidates: Sequence[LegalAction], snapshot: InspectorSnapshot | None = None) -> tuple[LegalAction, tuple[int, int] | None]:
        if screen.get("screen_type") == "COMBAT_REWARD" and snapshot is not None:
            ooc = _mapping(_mapping(snapshot.raw.get("observation")).get("ooc"))
            occurrences = _list(ooc.get("rewardOccurrences"))
            declined_indexes = {item.get("index") + 1 for item in occurrences
                                if isinstance(item, Mapping) and type(item.get("index")) is int
                                and isinstance(item.get("identity"), str)
                                and (snapshot.session, item.get("identity")) in self.declined_rewards}
            candidates = [candidate for candidate in candidates
                          if not (candidate.mcp_tool == "choose"
                                  and candidate.mcp_arguments.get("choice_index") in declined_indexes)]
            # MCP can advertise a potion reward even when the inventory is
            # full, but the inspector deliberately omits that primitive
            # because this boundary has no discard command.  Only suppress
            # that specifically identified potion occurrence.  Unopened card
            # rewards are also absent from liveChoices by design, but remain
            # valid raw MCP fallback actions that open the hidden card group.
            live_choices = _list(ooc.get("liveChoices"))
            public = _mapping(ooc.get("publicState"))
            capacity = public.get("potionCapacity")
            potions = _list(public.get("potions"))
            occupied = sum(
                _text(_mapping(potion).get("id", potion)).lower()
                not in {"", "potion slot", "empty", "none"}
                for potion in potions)
            full_potions = type(capacity) is int and occupied >= capacity
            if full_potions and live_choices:
                live_choice_indexes = {
                    hint.get("choiceIndex")
                    for choice in live_choices
                    for hint in [_mapping(_mapping(choice).get("liveAction"))]
                    if hint.get("kind") == "choose" and type(hint.get("choiceIndex")) is int
                }
                absent_potions = {
                    item.get("index") + 1
                    for item in occurrences
                    if isinstance(item, Mapping)
                    and type(item.get("index")) is int
                    and _text(item.get("type")).upper() == "POTION"
                    and item.get("index") + 1 not in live_choice_indexes
                }
                candidates = [candidate for candidate in candidates
                              if not (candidate.mcp_tool == "choose"
                                      and candidate.mcp_arguments.get("choice_index") in absent_potions)]
            reward_order = ("GOLD", "STOLEN_GOLD", "RELIC", "POTION", "CARD")
            for reward_type in reward_order:
                for item in occurrences:
                    if _text(item.get("type")).upper() != reward_type:
                        continue
                    choice_index = item.get("index") + 1 if type(item.get("index")) is int else None
                    match = next((candidate for candidate in candidates
                                  if candidate.mcp_tool == "choose"
                                  and candidate.mcp_arguments.get("choice_index") == choice_index), None)
                    if match is not None:
                        return match, None
        if _text(screen.get("screen_type", screen.get("screenType"))).upper() != "SHOP_ROOM":
            return choose_deterministic_action(screen, candidates), None
        return self.shop_navigation_action(screen, game, candidates)

    def shop_navigation_action(self, screen: Mapping[str, Any], game: Mapping[str, Any],
                               candidates: Sequence[LegalAction]) -> tuple[LegalAction, tuple[int, int] | None]:
        # Opening the merchant reveals inventory without spending resources.
        # After the shop policy cancels, proceed once rather than re-entering.
        # Neither transition evaluates or purchases an item.
        labels = _list(screen.get("choice_list"))
        if len(labels) != 1 or _choice_label(labels[0]).strip().lower() != "shop":
            raise IntegrationFailure("SHOP_ROOM navigation requires the exact single shop entry")
        act, floor = game.get("act", screen.get("act")), screen.get("floor", game.get("floor"))
        if type(act) is not int or type(floor) is not int:
            raise DriverError("SHOP_ROOM navigation requires exact act/floor identity")
        room = (act, floor)
        entering = room not in self.entered_shop_rooms
        tool, arguments = ("choose", {"choice_index": 1}) if entering else ("proceed", {})
        matches = [candidate for candidate in candidates
                   if candidate.mcp_tool == tool and candidate.mcp_arguments == arguments]
        if len(matches) != 1 or (entering and sum(candidate.mcp_tool == "choose" for candidate in candidates) != 1):
            raise IntegrationFailure("SHOP_ROOM navigation does not match the single merchant entry/proceed surface")
        return matches[0], room if entering else None

    async def execute_hand_selection_transaction(self, action: LegalAction, screen: Mapping[str, Any],
                                              commands: Mapping[str, Any], game: Mapping[str, Any]) -> Mapping[str, Any]:
        original = action.semantic["original_hand"]
        wanted = action.mcp_arguments["card_uuids"]
        pick_count = action.semantic["pick_count"]
        remaining = list(original)
        selected: list[str] = []
        calls = []
        self.context["transaction_calls"] = calls
        for uuid in wanted:
            validate_hand_selection_screen(screen, remaining, selected, pick_count)
            if "choose" not in _tool_names(commands):
                raise DriverError("Hand selection choose command is no longer advertised")
            index = remaining.index(uuid)
            before = transition_identity(screen, game)
            arguments = {"choice_index": index + 1}
            result = await self.client.call("choose", arguments)
            calls.append({"tool": "choose", "arguments": arguments, "result": result})
            if _mapping(result).get("success") is False or _mapping(result).get("error"):
                raise DriverError("Hand selection failed; transaction stopped")
            remaining.pop(index)
            selected.append(uuid)
            await self.wait_for_ready_advance(before)
            screen, commands, game = await self.read_ready_snapshot()
        validate_hand_selection_screen(screen, remaining, selected, pick_count)
        confirm = next((tool for tool in ("confirm", "proceed") if tool in _tool_names(commands)), None)
        if confirm is None or screen.get("can_proceed") is not True:
            raise DriverError("Hand selection confirmation is not advertised")
        result = await self.client.call(confirm, {})
        calls.append({"tool": confirm, "arguments": {}, "result": result})
        return result

    async def execute_grid_selection_transaction(self, action: LegalAction, screen: Mapping[str, Any],
                                                 commands: Mapping[str, Any], game: Mapping[str, Any]) -> Mapping[str, Any]:
        offered = action.semantic["offered"]
        selected: list[str] = []
        calls = []
        self.context["transaction_calls"] = calls
        for uuid in action.mcp_arguments["card_uuids"]:
            validate_grid_selection_screen(screen, offered, selected)
            if "choose" not in _tool_names(commands):
                raise DriverError("Liquid Memories choose command is no longer advertised")
            before = transition_identity(screen, game)
            arguments = {"choice_index": offered.index(uuid) + 1}
            result = await self.client.call("choose", arguments)
            calls.append({"tool": "choose", "arguments": arguments, "result": result})
            if _mapping(result).get("success") is False or _mapping(result).get("error"):
                raise DriverError("Liquid Memories selection failed; transaction stopped")
            selected.append(uuid)
            if len(selected) < 2:
                await self.wait_for_ready_advance(before)
                screen, commands, game = await self.read_ready_snapshot()
        # The second selection closes this mandatory grid automatically.
        return result

    async def step(self, step: int, _display_refreshes: int = 0) -> bool:
        started = time.monotonic()
        previous_inspector = self.previous_inspector
        self.context = {"step": step, "timestamp": datetime.now(timezone.utc).isoformat()}
        row = self.context
        screen, commands, game_state = await self.read_ready_snapshot()
        self.last_screen, self.last_game = screen, game_state
        if _is_terminal(screen):
            self.outcome = _terminal_outcome(screen)
            return False
        if (self.dry_run and not (self.new_run or self.continue_run or self.character)
                and _text(screen.get("screen_type", screen.get("screenType"))).upper() == "MAIN_MENU"
                and "start_game" in _tool_names(commands) and "continue_game" not in _tool_names(commands)):
            # Launcher probes inspect an idle menu without selecting or starting
            # a run. The normal mutating path still requires explicit intent.
            self.outcome = "dry_run"
            row.update({"dry_run": True, "decision_source": "menu_inspection",
                        "screen_type": screen.get("screen_type", screen.get("screenType")),
                        "screen": screen, "available_commands": commands,
                        "state_identity": transition_identity(screen, game_state),
                        "legal_candidates": []})
            self.trace.write(row)
            return False
        action = self.menu_action(screen, commands)
        snapshot = None
        evaluator = None
        shop_entry_key = None
        shop_navigation = False
        boss_completion = False
        victory_dialogue = False
        candidates = [action] if action else build_legal_actions(screen, commands, game_state)
        if not candidates:
            raise DriverError("no legal candidates for a non-terminal screen")
        if action is None and not self.differential_trace:
            action = boss_completion_proceed_action(screen, game_state, candidates)
            boss_completion = action is not None
            if action is None:
                action = victory_dialogue_action(screen, game_state, candidates)
                victory_dialogue = action is not None
        # The differential native schema has no inventory-reveal transition;
        # keep its existing explicit unsupported boundary before any click.
        if (action is None and not self.differential_trace
                and _text(screen.get("screen_type", screen.get("screenType"))).upper() == "SHOP_ROOM"):
            action, shop_entry_key = self.shop_navigation_action(screen, game_state, candidates)
            shop_navigation = True
        reveal_card = False
        if action is None:
            reveal_candidates = candidates
            if self.declined_rewards and screen.get("screen_type") == "COMBAT_REWARD":
                snapshot = await self.inspector.read_for({**ooc_inspector_state(game_state, screen), "_expected_boundary": "ooc"}, self.previous_inspector)
                ooc = _mapping(_mapping(snapshot.raw.get("observation")).get("ooc"))
                declined_indexes = {item["index"] + 1 for item in _list(ooc.get("rewardOccurrences"))
                    if isinstance(item, Mapping) and type(item.get("index")) is int
                    and (snapshot.session, item.get("identity")) in self.declined_rewards}
                reveal_candidates = [candidate for candidate in candidates
                    if not (candidate.mcp_tool == "choose" and candidate.mcp_arguments.get("choice_index") in declined_indexes)]
            reveal = card_reward_reveal_action(screen, game_state, reveal_candidates)
            if reveal is not None:
                action = reveal
                reveal_card = True
        row.update({"screen_type": screen.get("screen_type", screen.get("screenType")),
                    "seed": self.seed, "act": game_state.get("act", screen.get("act")),
                    "floor": game_state.get("floor", screen.get("floor")),
                    "state_identity": transition_identity(screen, game_state),
                    "legal_candidates": [candidate.trace() for candidate in candidates]})
        if self.differential_trace:
            row["pre_action_state"] = {"screen": screen, "game_state": game_state}
        if action:
            row["decision_source"] = ("victory_dialogue" if victory_dialogue else
                                      "boss_completion" if boss_completion else
                                      "shop_navigation" if shop_navigation else
                                      "card_reward_reveal" if reveal_card else "run_control")
            if shop_entry_key is not None:
                row["shop_entry_room"] = list(shop_entry_key)
        else:
            combat = _is_combat(screen)
            inspector_state = {**({**game_state, **screen} if combat else ooc_inspector_state(game_state, screen)),
                               "_expected_boundary": "combat" if combat else "ooc"}
            if combat and _list(game_state.get("monsters")):
                inspector_state["monsters"] = game_state["monsters"]
            advisor_started = time.monotonic()
            if snapshot is None:
                snapshot = await self.inspector.read_for(inspector_state, self.previous_inspector)
            row.update({"inspector_session": snapshot.session, "inspector_sequence": snapshot.sequence,
                        "inspector_observationHash": snapshot.observation_hash,
                        "inspector_boundary": _mapping(snapshot.raw.get("observation")).get("boundary"),
                        "inspector_wait_micros": (time.monotonic() - advisor_started) * 1e6,
                        "advisor_latency_micros": snapshot.response.get("latencyMicros")})
            if self.differential_trace:
                row["runtime_provenance"] = snapshot.raw.get("runtime")
            if self.parity_trace:
                row["live_observation"] = snapshot.raw.get("observation")
                row["runtime_provenance"] = snapshot.raw.get("runtime")
            evaluator = snapshot.silver_evaluator() if combat else snapshot.ooc_evaluator(self.ooc_policy)
            row["ooc_policy"] = None if combat else evaluator.get("policy")
            if not combat:
                plan = _mapping(evaluator.get("compoundPlan"))
                row["ooc_selection_mode"] = (plan.get("selectionMode")
                    if plan.get("status") == "APPLIED" else "policy")
            prefix = "silver" if combat else "ooc_v4"
            status = _text(evaluator.get("status", evaluator.get("silverStatus"))).upper()
            stored = evaluator
            if self.parity_trace and combat:
                # The Silver search tree is ~85 MB per combat row and the
                # parity probe never reads it.
                stored = {key: value for key, value in evaluator.items() if key != "tree"}
            row.update({"silver_evaluator" if combat else "ooc_evaluator": stored,
                        f"{prefix}_status": status, "selectedLiveAction": evaluator.get("selectedLiveAction")})
            if self.differential_trace and status == "OK":
                row["live_observation"] = snapshot.raw.get("observation")
                state, legal, identity = _differential_evaluator_contract(evaluator, combat)
                row["pre_action_state"] = state
                row["differential_legal_actions"] = legal
                row["semantic_action_identity"] = identity
            if self.capture_hidden_rng:
                debug_rng = evaluator.get(RNG_KEY)
                if debug_rng is None:
                    debug_rng = snapshot.raw.get(RNG_KEY)
                row["preRng"] = debug_rng if isinstance(debug_rng, Mapping) else {
                    "available": False, "reason": "live inspector did not publish debugRng"}
            if status == "OK":
                try:
                    selected = evaluator.get("selectedLiveAction")
                    if combat and _mapping(selected).get("kind") == "card_select" and screen.get("screen_type") == "HAND_SELECT":
                        action = hand_selection_transaction(selected, _mapping(snapshot.raw.get("observation")), screen)
                    elif combat and _mapping(selected).get("kind") == "grid_card_select":
                        action = grid_selection_transaction(selected, _mapping(snapshot.raw.get("observation")), screen)
                    else:
                        action = (map_silver_action(selected, candidates) if combat else
                                  map_ooc_action(selected, candidates, _text(screen.get("screen_type"))))
                except IntegrationFailure as error:
                    self.counters["mapping_failures"] += 1
                    row.update({"mapping_candidates": error.matches, "mapping_match_count": len(error.matches)})
                    raise
                self.counters[f"{prefix}_ok"] += 1
                row.update({"decision_source": prefix, "mapping_candidates": [action.trace()], "mapping_match_count": 1})
            elif status == "UNSUPPORTED":
                reason = _text(evaluator.get("reason", evaluator.get("silverReason", "unknown")))
                self.counters[f"{prefix}_unsupported"] += 1
                self.unsupported[f"{prefix}:{reason}"] += 1
                if self.differential_trace:
                    row["differential_unsupported"] = f"{prefix}:{reason}"
                    self.outcome = "unsupported_boundary"
                    self.trace.write(row)
                    return False
                if (self.strict_silver if combat else self.strict_ooc):
                    raise DriverError(f"{prefix} explicitly unsupported: {reason}")
                action, shop_entry_key = self.fallback_action(screen, game_state, candidates, snapshot)
                if shop_entry_key is not None:
                    row["shop_entry_room"] = list(shop_entry_key)
                self.counters["deterministic_fallback_combat" if combat else "deterministic_fallback_ooc"] += 1
                row.update({"decision_source": "deterministic_fallback", "fallback_reason": f"{prefix}_unsupported:{reason}"})
            else:
                raise DriverError(f"unexpected {prefix} advisor status: {status!r}")
            if not combat:
                row["ooc_scorer_latency_micros"] = evaluator.get("scorerLatencyMicros")
            latency = evaluator.get("latencyMicros")
            if type(latency) in (int, float) and math.isfinite(latency) and latency >= 0:
                row[f"{prefix}_latency_micros"] = latency
                if not combat and status == "OK":
                    self.latencies["ooc_v4_micros"].append(latency)
            scorer_latency = evaluator.get("scorerLatencyMicros")
            if (not combat and status == "OK" and type(scorer_latency) in (int, float)
                    and math.isfinite(scorer_latency) and scorer_latency >= 0):
                self.latencies["ooc_scorer_micros"].append(scorer_latency)
            self.previous_inspector = (snapshot.session, snapshot.sequence)
        row.update({"selected_candidate": action.id, "selected_candidate_trace": action.trace(),
                    "selected_mcp_tool": action.mcp_tool,
                    "selected_mcp_arguments": action.mcp_arguments})
        if self.differential_trace and row.get("decision_source") != "run_control":
            row["semantic_action_identity"] = row.get("semantic_action_identity") or _differential_identity(
                action, evaluator, _is_combat(screen))
            if row["semantic_action_identity"] is None:
                row["differential_unsupported"] = "no_native_replayable_semantic_identity"
                self.outcome = "unsupported_boundary"
                self.trace.write(row)
                return False
        cycle_state = transition_identity(screen, game_state)
        if snapshot is not None and screen.get("screen_type") in {"CARD_REWARD", "COMBAT_REWARD"}:
            ooc = _mapping(_mapping(snapshot.raw.get("observation")).get("ooc"))
            # Identical visible offers can belong to distinct physical rewards.
            cycle_state += json.dumps([snapshot.session, ooc.get("rewardIdentity"),
                                       ooc.get("rewardOccurrences")], sort_keys=True)
        cycle_key = (cycle_state, action.mcp_tool,
                     json.dumps(action.mcp_arguments, sort_keys=True))
        if not _is_combat(screen) and cycle_key in self.ooc_actions_seen:
            raise DriverError("repeated OOC state/action cycle; no further action executed")
        if self.dry_run:
            row["dry_run"] = True
            self.outcome = "dry_run"
            self.trace.write(row)
            return False
        # Advisor work is asynchronous: re-read immediately before mutation so
        # an old, internally consistent response cannot act on a changed screen.
        current_screen, current_commands, current_game = await self.read_ready_snapshot()
        if transition_identity(current_screen, current_game) != transition_identity(screen, game_state):
            row["observed_state"] = {"screen": screen, "game_state": game_state}
            row["pre_action_state"] = {"screen": current_screen, "game_state": current_game}
            if (not self.differential_trace and row.get("decision_source") == "silver"
                    and _display_refreshes < 3
                    and _pile_display_only_change(screen, game_state, current_screen, current_game)):
                # No action occurred. Discard this decision and correlate/map a
                # fresh snapshot; do not weaken the pre-click state identity.
                self.previous_inspector = previous_inspector
                self.counters["silver_ok"] -= 1
                self.counters["combat_display_refreshes"] += 1
                row.update(decision_source="combat_display_refresh", display_refresh=_display_refreshes + 1)
                self.trace.write(row)
                await asyncio.sleep(self.poll_interval)
                return await self.step(step, _display_refreshes + 1)
            raise DriverError("MCP state changed while awaiting the advisor; no action executed")
        if action.mcp_tool not in {"select_cards_transaction", "select_grid_transaction"} and action.mcp_tool not in _effective_tool_names(current_commands, current_game, current_screen):
            raise DriverError("selected MCP command is no longer advertised; no action executed")
        call_started = time.monotonic()
        row.update({"executed_mcp_tool": action.mcp_tool,
                    "executed_mcp_arguments": action.mcp_arguments})
        if action.mcp_tool == "select_cards_transaction":
            row["mcp_result"] = await self.execute_hand_selection_transaction(action, current_screen, current_commands, current_game)
        elif action.mcp_tool == "select_grid_transaction":
            row["mcp_result"] = await self.execute_grid_selection_transaction(action, current_screen, current_commands, current_game)
        else:
            row["mcp_result"] = await self.client.call(action.mcp_tool, action.mcp_arguments)
        row["mcp_action_micros"] = (time.monotonic() - call_started) * 1e6
        if _mapping(row["mcp_result"]).get("success") is False or _mapping(row["mcp_result"]).get("error"):
            raise DriverError(f"MCP action failed: {row['mcp_result']!r}")
        if shop_entry_key is not None:
            self.entered_shop_rooms.add(shop_entry_key)
        if not _is_combat(screen):
            self.ooc_actions_seen.add(cycle_key)
        if screen.get("screen_type") == "CARD_REWARD" and action.mcp_tool == "skip":
            ooc = _mapping(_mapping(snapshot.raw.get("observation")).get("ooc"))
            reward_identity = ooc.get("rewardIdentity")
            if isinstance(reward_identity, str) and reward_identity:
                self.declined_rewards.add((snapshot.session, reward_identity))
                row["declined_reward_identity"] = reward_identity
        self.steps += 1
        smoke_bomb = _is_smoke_bomb_use(screen, game_state, action)
        extra, progress_cap = ((MONSTER_TURN_EXTRA_SECONDS, MONSTER_TURN_PROGRESS_CAP_SECONDS)
                               if _is_combat_end_turn(screen, action) else
                               (WHEEL_SPIN_EXTRA_SECONDS if _is_wheel_spin(screen, action)
                                else SMOKE_BOMB_EXTRA_SECONDS if smoke_bomb else 0.0, 0.0))
        wait_started = time.monotonic()
        post, post_game_state = await self.wait_for_ready_advance(
            transition_identity(screen, game_state), extra, progress_cap, leave_combat=smoke_bomb)
        row["post_action_wait_micros"] = (time.monotonic() - wait_started) * 1e6
        row.update({"post_action_state": ({"screen": post, "game_state": post_game_state}
                                          if self.differential_trace else
                                          _compact({"screen": post, "game_state": post_game_state})),
                    "post_action_identity": transition_identity(post, post_game_state),
                    **({"post_screen_kind": {"combat": _is_combat(post), "terminal": _is_terminal(post),
                                             "outcome": _terminal_outcome(post) if _is_terminal(post) else None,
                                             "screen_type": post.get("screen_type", post.get("screenType"))}}
                       if self.parity_trace else {}),
                    "driver_step_micros": (time.monotonic() - started) * 1e6})
        if (self.differential_trace and row.get("decision_source") != "run_control"
                and _is_terminal(post)):
            row["differential_unsupported"] = "terminal_state_unqualified"
            self.outcome = "unsupported_boundary"
            self.last_screen, self.last_game = post, post_game_state
            self.trace.write(row)
            return False
        if (self.differential_trace and row.get("decision_source") != "run_control"
                and not _is_terminal(post)):
            post_combat = _is_combat(post)
            post_inspector_state = {**({**post_game_state, **post} if post_combat
                                       else ooc_inspector_state(post_game_state, post)),
                                    "_expected_boundary": "combat" if post_combat else "ooc"}
            if post_combat and _list(post_game_state.get("monsters")):
                post_inspector_state["monsters"] = post_game_state["monsters"]
            post_snapshot = await self.inspector.read_for(post_inspector_state, self.previous_inspector)
            post_evaluator = (post_snapshot.silver_evaluator() if post_combat
                              else post_snapshot.ooc_evaluator(self.ooc_policy))
            post_state = post_evaluator.get("differentialState")
            if not isinstance(post_state, Mapping):
                raise DriverError("post-action advisor evaluator has no canonical differentialState")
            row["post_action_state"] = post_state
            if self.capture_hidden_rng:
                post_rng = post_snapshot.raw.get(RNG_KEY)
                row["postRng"] = post_rng if isinstance(post_rng, Mapping) else {
                    "available": False, "reason": "live inspector did not publish post-action debugRng"}
        self.latencies["driver_step_micros"].append(row["driver_step_micros"])
        self.last_screen, self.last_game = post, post_game_state
        self.trace.write(row)
        if _is_terminal(post):
            self.outcome = _terminal_outcome(post)
            return False
        return True

    def summary(self) -> dict[str, Any]:
        state = {**self.last_game, **self.last_screen}
        player = _mapping(state.get("player"))
        return {"record_type": "summary", "outcome": self.outcome, "steps": self.steps,
                "act": state.get("act", state.get("act_num")), "floor": state.get("floor", state.get("floor_num")),
                "hp": player.get("current_hp", player.get("current_health", player.get("hp",
                    state.get("current_hp", state.get("current_health", state.get("hp")))))),
                "combat_decisions": self.counters["silver_ok"] + self.counters["deterministic_fallback_combat"],
                "ooc_decisions": self.counters["ooc_v4_ok"] + self.counters["deterministic_fallback_ooc"],
                "counters": dict(self.counters), "unsupported_reasons": dict(self.unsupported),
                "wall_seconds": time.monotonic() - self.started,
                "latency": {name: _latency_summary(values) for name, values in self.latencies.items()}}

    def write_failure(self, error: BaseException) -> Path:
        self.outcome = "error"
        packet = {"schema": "live_driver_failure", "schemaVersion": 1,
                  "timestamp": datetime.now(timezone.utc).isoformat(), "driver": self.identity,
                  "step": self.context.get("step", self.steps), "screen": self.last_screen,
                  "game_state": self.last_game, "mcp_state_identity": transition_identity(self.last_screen, self.last_game),
                  "inspector": {"session": self.context.get("inspector_session"),
                                "sequence": self.context.get("inspector_sequence"),
                                "observationHash": self.context.get("inspector_observationHash"),
                                "boundary": self.context.get("inspector_boundary")},
                  "decision": self.context, "error_class": type(error).__name__, "reason": _exception_text(error),
                  "recent_trace": list(self.trace.recent), "trace_path": str(self.trace.path),
                  "reproduction_command": self.reproduction_command, "summary": self.summary()}
        # Include the rejected asynchronous snapshot for stale/malformed errors,
        # even when correlation failed before a decision could be formed.
        try:
            packet["inspector_snapshot"] = json.loads(self.inspector.path.read_text())
        except (OSError, ValueError):
            packet["inspector_snapshot"] = None
        self.failure_path = self.trace.write_failure(packet)
        return self.failure_path

    async def run(self) -> None:
        step = 0
        try:
            while self.max_steps is None or step < self.max_steps:
                if not await self.step(step):
                    break
                step += 1
            else:
                self.outcome = "max_steps"
        except Exception as error:
            self.write_failure(error)
            raise
        finally:
            self.trace.write(self.summary())


def _terminal_outcome(screen: Mapping[str, Any]) -> str:
    victory = _mapping(screen.get("screen_state")).get("victory")
    if type(victory) is bool:
        return "victory" if victory else "death"
    if _is_true_victory_room(screen):
        return "victory"
    text = " ".join(_text(screen.get(key, "")).upper() for key in
                    ("screen_type", "screenType", "screen_name", "outcome", "run_state"))
    return "victory" if "VICTORY" in text else "death" if "DEATH" in text else "run_complete"


def _default_trace_path() -> Path:
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    return DEFAULT_TRACE_DIR / f"trace-{stamp}.jsonl"


def _reproduction_command(args: argparse.Namespace) -> str:
    command = ["uv", "run", "--extra", "live-driver", "python", "tools/live_game_driver.py",
               "--continue-run", "--run-until-error", "--mcp-url", args.mcp_url,
               "--inspector", args.inspector, "--inspector-timeout", str(args.inspector_timeout),
               "--startup-timeout", str(args.startup_timeout),
               "--transition-timeout", str(args.transition_timeout),
               "--ooc-policy", args.ooc_policy]
    for option in ("strict_silver", "strict_ooc"):
        command.append(("--" if getattr(args, option) else "--no-") + option.replace("_", "-"))
    if args.parity_trace:
        command.append("--parity-trace")
    if args.dry_run:
        command.append("--dry-run")
    if args.max_steps is not None:
        command.extend(["--max-steps", str(args.max_steps)])
    return shlex.join(command)


async def async_main(args: argparse.Namespace) -> int:
    trace_path = Path(args.trace) if args.trace else _default_trace_path()
    trace = (DifferentialDriverTraceWriter(
        trace_path,
        provenance={"driver": _git_identity(), "character": args.character,
                    "ascension": args.ascension, "seed": args.seed,
                    "oocPolicy": "mcts_ctm" if args.ooc_policy in {"mcts", "mcts_ctm"} else "v4_q",
                    "captureHiddenRng": args.capture_hidden_rng})
             if args.differential_trace else TraceWriter(trace_path))
    inspector = InspectorReader(Path(args.inspector), timeout=args.inspector_timeout)
    driver = None
    reproduction = _reproduction_command(args)
    try:
        async with connected_mcp(args.mcp_url) as client:
            driver = Driver(client, inspector, trace, dry_run=args.dry_run,
                            strict_silver=args.strict_silver, strict_ooc=args.strict_ooc,
                            ooc_policy=args.ooc_policy, max_steps=args.max_steps,
                            new_run=args.new_run, continue_run=args.continue_run,
                            character=args.character, ascension=args.ascension, seed=args.seed,
                            differential_trace=args.differential_trace,
                            capture_hidden_rng=args.capture_hidden_rng,
                            parity_trace=args.parity_trace,
                            startup_timeout=args.startup_timeout,
                            poll_timeout=args.transition_timeout,
                            reproduction_command=reproduction)
            await driver.run()
    except Exception as error:
        if driver is not None:
            failure = driver.failure_path or driver.write_failure(error)
            step = driver.context.get("step", driver.steps)
        else:
            step = 0
            failure = trace.write_failure({"schema": "live_driver_failure", "schemaVersion": 1,
                "timestamp": datetime.now(timezone.utc).isoformat(), "step": 0,
                "error_class": type(error).__name__, "reason": _exception_text(error),
                "trace_path": str(trace_path), "driver": _git_identity(), "recent_trace": [],
                "reproduction_command": reproduction})
        print(f"LIVE_DRIVER_ERROR type={type(error).__name__} step={step} trace={shlex.quote(str(trace_path))} failure={shlex.quote(str(failure))}", file=sys.stderr)
        return 2
    print(f"trace: {trace_path}")
    return 0


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mcp-url", default=os.environ.get("STS_MCP_URL", DEFAULT_MCP_URL))
    parser.add_argument("--inspector", default=os.environ.get("STS_INSPECTOR_PATH", str(DEFAULT_INSPECTOR)))
    parser.add_argument("--trace", help="JSONL trace path (default: ~/.cache/sts-live-driver/)")
    parser.add_argument("--differential-trace", action="store_true",
                        help="write the versioned Java/native differential JSONL schema")
    parser.add_argument("--capture-hidden-rng", action="store_true",
                        help="debug-only RNG tuples; never included in public observations")
    parser.add_argument("--parity-trace", action="store_true",
                        help="record raw combat observations and hidden RNG for tools/combat_parity.py")
    parser.add_argument("--max-steps", type=int)
    parser.add_argument("--run-until-error", action="store_true", help="continue until terminal outcome or integration error")
    parser.add_argument("--dry-run", action="store_true")
    # Strict by default: an unsupported advisor answer stops the run instead of
    # playing the deterministic first-choice fallback (live-bridge audit, finding 4).
    # --no-strict-silver / --no-strict-ooc restore the fallback.
    parser.add_argument("--strict-silver", action=argparse.BooleanOptionalAction, default=True)
    parser.add_argument("--strict-ooc", action=argparse.BooleanOptionalAction, default=True)
    parser.add_argument("--ooc-policy", choices=("mcts", "mcts_ctm", "v4", "v4_q"), default="mcts")
    run = parser.add_mutually_exclusive_group()
    run.add_argument("--new-run", action="store_true")
    run.add_argument("--continue-run", action="store_true")
    parser.add_argument("--character", choices=("IRONCLAD", "SILENT", "DEFECT", "WATCHER"))
    parser.add_argument("--ascension", type=int)
    parser.add_argument("--seed")
    parser.add_argument("--inspector-timeout", type=float, default=120.0,
                        help="fresh inspector response budget; OOC MCTS may take tens of seconds")
    parser.add_argument("--startup-timeout", type=float, default=45.0,
                        help="initial menu readiness budget; starts immediately when ready")
    parser.add_argument("--transition-timeout", type=float, default=8.0,
                        help="MCP readiness/post-action transition budget, separate from advisor search")
    args = parser.parse_args(argv)
    if args.max_steps is not None and args.max_steps < 0:
        parser.error("--max-steps must be nonnegative")
    if args.ascension is not None and not 0 <= args.ascension <= 20:
        parser.error("--ascension must be between 0 and 20")
    if not math.isfinite(args.transition_timeout) or args.transition_timeout <= 0:
        parser.error("--transition-timeout must be finite and positive")
    return asyncio.run(async_main(args))


if __name__ == "__main__":
    raise SystemExit(main())
