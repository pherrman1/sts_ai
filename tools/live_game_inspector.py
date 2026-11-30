"""Live-game inspector snapshot reader and driver trace writers.

Moved verbatim from tools/live_game_driver.py, which re-exports every name defined here.
"""

from __future__ import annotations

import asyncio
import json
import math
import os
import time
from collections import deque
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Mapping

try:
    from tools.differential_trace import DifferentialTraceError, DifferentialTraceWriter
except ModuleNotFoundError:  # direct invocation: python tools/live_game_driver.py
    from differential_trace import DifferentialTraceError, DifferentialTraceWriter
try:
    from tools.live_game_actions import (
        DriverError, _card_uuid, _is_combat, _list, _mapping, _text, rebirth_correlation_fix,
        validate_ooc_current,
    )
except ModuleNotFoundError as error:  # direct invocation: python tools/live_game_driver.py
    if error.name not in ("tools", "tools.live_game_actions"):
        raise
    from live_game_actions import (
        DriverError, _card_uuid, _is_combat, _list, _mapping, _text, rebirth_correlation_fix,
        validate_ooc_current,
    )


@dataclass(frozen=True)
class InspectorSnapshot:
    raw: Mapping[str, Any]
    session: str
    sequence: int
    observation_hash: str
    response: Mapping[str, Any]
    advisor: Mapping[str, Any]

    @classmethod
    def load(cls, path: Path) -> "InspectorSnapshot":
        try:
            raw = json.loads(path.read_text())
        except FileNotFoundError as error:
            raise DriverError(f"inspector snapshot is unavailable: {path}") from error
        except (OSError, json.JSONDecodeError) as error:
            raise DriverError(f"malformed inspector snapshot {path}: {error}") from error
        if not isinstance(raw, Mapping):
            raise DriverError(f"malformed inspector snapshot {path}: top level is not an object")
        response = _mapping(raw.get("response"))
        if response.get("ready") is not True:
            raise DriverError(f"inspector snapshot is not ready: {response.get('status', 'unknown')}")
        session, sequence, observation_hash = _text(raw.get("session")), raw.get("sequence"), _text(raw.get("observationHash"))
        if not session or type(sequence) is not int or sequence < 0 or not observation_hash:
            raise DriverError("inspector snapshot has incomplete observation identity")
        if (_text(response.get("session")) != session or response.get("sequence") != sequence
                or _text(response.get("observationHash")) != observation_hash):
            raise DriverError("inspector response identity does not match its observation")
        advisor = _mapping(response.get("advisor"))
        if not advisor:
            raise DriverError("inspector snapshot is ready but contains no advisor response")
        return cls(raw, session, sequence, observation_hash, response, advisor)

    def validate_current(self, state: Mapping[str, Any]) -> None:
        for key, expected in (("session", self.session), ("sequence", self.sequence), ("observationHash", self.observation_hash)):
            if key in state and state[key] != expected:
                raise DriverError(f"inspector {key} does not match MCP state: {state[key]!r} != {expected!r}")
        observation = _mapping(self.raw.get("observation"))
        if state.get("_expected_boundary") and observation.get("boundary") != state["_expected_boundary"]:
            raise DriverError("inspector observation boundary does not match the current decision")
        if observation.get("boundary") == "ooc" or (not _is_combat(state) and _text(state.get("screen_type")) not in {"", "NONE", "COMBAT"}):
            validate_ooc_current(observation, state)
            return
        if observation.get("boundary") not in (None, "combat"):
            raise DriverError(f"inspector observation boundary is not combat: {observation.get('boundary')!r}")
        screen_type = _text(state.get("screen_type", state.get("screenType", ""))).upper()
        phase = _text(state.get("room_phase", state.get("roomPhase", ""))).upper()
        if screen_type not in {"", "NONE", "COMBAT"} and phase != "COMBAT":
            raise DriverError(f"inspector combat observation does not correspond to screen {screen_type!r}")
        silver_root = _mapping(observation.get("silverRoot"))
        combat = _mapping(silver_root.get("combat", observation.get("combat")))
        raw_hand, current_hand = _list(combat.get("hand")), _list(state.get("hand"))
        compared = False
        if raw_hand and current_hand:
            raw_uuids = {_card_uuid(_mapping(card)) for card in raw_hand}
            current_uuids = {_card_uuid(_mapping(card)) for card in current_hand}
            if raw_uuids and current_uuids and raw_uuids != current_uuids:
                raise DriverError("inspector hand identity does not match MCP state")
            compared = bool(raw_uuids and current_uuids)
        raw_monsters, current_monsters = _list(combat.get("monsters")), _list(state.get("monsters"))
        def active(monster: Any) -> bool:
            item = _mapping(monster)
            hp = item.get("current_hp", item.get("curHp", item.get("hp")))
            return not (item.get("dead") or item.get("is_gone") or item.get("isGone")
                        or item.get("half_dead") or item.get("halfDead")
                        or (isinstance(hp, (int, float)) and hp <= 0))
        if raw_monsters and current_monsters:
            def monster_key(monster: Any) -> Any:
                item = _mapping(monster)
                return item.get("id", item.get("name"))
            raw_summary = sorted((monster_key(monster), _mapping(monster).get("hp", _mapping(monster).get("curHp")))
                                 for monster in raw_monsters if active(monster))
            current_summary = sorted((monster_key(monster), _mapping(monster).get("current_hp", _mapping(monster).get("curHp", _mapping(monster).get("hp"))))
                                    for monster in current_monsters if active(monster))
            comparable = all(key is not None for key, _ in raw_summary + current_summary)
            if comparable and raw_summary != current_summary:
                raise DriverError("inspector monster identity/state does not match MCP state")
            compared = comparable
        elif raw_monsters and not current_monsters and not raw_hand and not current_hand and rebirth_correlation_fix():
            # MCP lists no monsters while every one is dead or halfDead (Awakened
            # One between phases, problem 85); the inspector agrees when none is active.
            compared = not any(active(monster) for monster in raw_monsters)
        if not any(key in state for key in ("session", "sequence", "observationHash")) and not compared:
            raise DriverError("cannot correlate inspector observation with MCP-visible state")

    def reject_advisor_error(self) -> None:
        if (self.advisor.get("kind") == "error" or self.advisor.get("status") == "ERROR"
                or self.response.get("status") == "ERROR"):
            raise DriverError(f"advisor error {self.advisor.get('code', 'ERROR')}: "
                              f"{self.advisor.get('message', self.response.get('reason', 'unspecified'))}")

    def silver_evaluator(self) -> Mapping[str, Any]:
        self.reject_advisor_error()
        for evaluator in _list(self.advisor.get("evaluators")):
            if _mapping(evaluator).get("id") == "silver_player_decision_v2":
                return _mapping(evaluator)
        if self.advisor.get("silverStatus") is not None:
            return self.advisor
        raise DriverError("advisor response contains no silver_player_decision_v2 evaluator")


    def ooc_evaluator(self, policy: str) -> Mapping[str, Any]:
        self.reject_advisor_error()
        matches = [e for e in _list(self.advisor.get("evaluators"))
                   if isinstance(e, Mapping) and e.get("id") == "live_ooc_decision_v1"]
        if len(matches) != 1:
            raise DriverError(f"advisor must contain exactly one live_ooc_decision_v1 evaluator, got {len(matches)}")
        evaluator = matches[0]
        if evaluator.get("policy") != policy:
            raise DriverError(f"OOC evaluator policy mismatch: {evaluator.get('policy')!r} != {policy!r}")
        if not isinstance(evaluator.get("status"), str) or evaluator["status"] not in {"OK", "UNSUPPORTED"}:
            raise DriverError("malformed OOC evaluator status")
        if evaluator["status"] == "UNSUPPORTED" and not isinstance(evaluator.get("reason"), str):
            raise DriverError("OOC UNSUPPORTED evaluator requires a reason")
        if evaluator["status"] == "OK":
            if not isinstance(evaluator.get("selectedSemanticKey"), str) or not evaluator["selectedSemanticKey"]:
                raise DriverError("OOC OK evaluator has no selected semantic identity")
            summaries = evaluator.get("candidateSummaries")
            if not isinstance(summaries, list) or not summaries:
                raise DriverError("OOC OK evaluator has no candidate summaries")
            keys = []
            require_mcts_stats = policy == "mcts_ctm"
            singleton_no_search = require_mcts_stats and _mapping(evaluator.get("model")).get("selection") == "sole_legal_action"
            if singleton_no_search:
                model = _mapping(evaluator.get("model"))
                candidate = _mapping(summaries[0])
                if (evaluator.get("mode") != "native_pass_through" or len(summaries) != 1
                        or evaluator.get("valueSemantics") != "forced_no_search"
                        or model.get("selection") != "sole_legal_action"
                        or type(model.get("simulations")) is not int or model["simulations"] != 0
                        or type(candidate.get("visits")) is not int or candidate["visits"] != 0
                        or candidate.get("visitShare") != 0 or candidate.get("q") != 0
                        or candidate.get("prior") != 1
                        or "valueDistribution" in evaluator or "endpointHpDistribution" in evaluator
                        or "valueDistribution" in candidate or "endpointHp" in candidate):
                    raise DriverError("malformed OOC sole-action no-search contract")
            total_visits = 0
            total_share = 0.0
            for candidate in summaries:
                if not isinstance(candidate, Mapping) or not isinstance(candidate.get("semanticKey"), str):
                    raise DriverError("malformed OOC candidate summary")
                q = candidate.get("q")
                if type(q) not in (int, float) or not math.isfinite(q):
                    raise DriverError("OOC candidate has a non-finite/missing score")
                visits = candidate.get("visits")
                share = candidate.get("visitShare")
                prior = candidate.get("prior")
                if require_mcts_stats and (type(visits) is not int or visits < 0 or type(share) not in (int, float) \
                        or not math.isfinite(share) or share < 0 \
                        or type(prior) not in (int, float) or not math.isfinite(prior) or prior < 0):
                    raise DriverError("OOC candidate has malformed MCTS statistics")
                if require_mcts_stats and share > 1.0 + 1e-9:
                    raise DriverError("OOC candidate visit share exceeds one")
                if require_mcts_stats:
                    total_visits += visits
                    total_share += float(share)
                keys.append(candidate["semanticKey"])
            if len(keys) != len(set(keys)) or keys.count(evaluator["selectedSemanticKey"]) != 1:
                raise DriverError("ambiguous/missing OOC selected semantic candidate")
            selected = summaries[keys.index(evaluator["selectedSemanticKey"])]
            if require_mcts_stats:
                max_visits = max(candidate["visits"] for candidate in summaries)
                if selected["visits"] != max_visits:
                    raise DriverError("OOC selected candidate is not the visit winner")
            if require_mcts_stats and not singleton_no_search and (total_visits <= 0 or abs(total_share - 1.0) > 1e-6):
                raise DriverError("OOC MCTS root visits/shares do not form a complete root distribution")
            if selected.get("liveAction") != evaluator.get("selectedLiveAction"):
                raise DriverError("OOC selected action disagrees with candidate summary")
        return evaluator


class InspectorReader:
    # OOC MCTS may legitimately take tens of seconds; do not classify a
    # healthy unchanged screen as stale while the advisor is still working.
    # MCP transition/readiness timeouts are configured independently by the
    # live-game client and are intentionally not changed here.
    def __init__(self, path: Path, timeout: float = 120.0, poll_interval: float = 0.1):
        self.path, self.timeout, self.poll_interval = path, timeout, poll_interval

    async def read_for(self, state: Mapping[str, Any], previous: tuple[str, int] | None = None) -> InspectorSnapshot:
        deadline, last_error = time.monotonic() + self.timeout, None
        while time.monotonic() < deadline:
            try:
                snapshot = InspectorSnapshot.load(self.path)
                snapshot.validate_current(state)
                if previous and snapshot.session == previous[0] and snapshot.sequence <= previous[1]:
                    raise DriverError("inspector sequence did not advance after the prior action")
                return snapshot
            except DriverError as error:
                last_error = error
            await asyncio.sleep(self.poll_interval)
        raise DriverError(f"no fresh inspector response for current state: {last_error}")


class TraceWriter:
    def __init__(self, path: Path):
        self.path = path
        self.recent: deque[dict[str, Any]] = deque(maxlen=20)
        self.path.parent.mkdir(parents=True, exist_ok=True)

    def _sanitize(self, value: Any) -> Any:
        if isinstance(value, float) and not math.isfinite(value):
            return str(value)
        if isinstance(value, Mapping):
            return {str(key): ("[REDACTED]" if "api_key" in str(key).lower() or "secret" in str(key).lower()
                               else self._sanitize(item)) for key, item in value.items()}
        if isinstance(value, list):
            return [self._sanitize(item) for item in value]
        return value

    def write(self, row: Mapping[str, Any]) -> None:
        self.recent.append(self._sanitize(dict(row)))
        with self.path.open("a", encoding="utf-8") as handle:
            handle.write(json.dumps(self._sanitize(dict(row)), sort_keys=True, default=str) + "\n")


    def write_failure(self, packet: Mapping[str, Any]) -> Path:
        path = Path(str(self.path) + ".failure.json")
        temporary = path.with_name(path.name + f".tmp-{os.getpid()}")
        try:
            with temporary.open("w", encoding="utf-8") as handle:
                json.dump(self._sanitize(dict(packet)), handle, sort_keys=True, indent=2, default=str)
                handle.write("\n")
                handle.flush()
                os.fsync(handle.fileno())
            os.replace(temporary, path)
        finally:
            temporary.unlink(missing_ok=True)
        return path


class DifferentialDriverTraceWriter(TraceWriter):
    """Adapt the existing driver rows to the versioned differential JSONL schema."""

    def __init__(self, path: Path, *, provenance: Mapping[str, Any] | None = None):
        super().__init__(path)
        self.differential = DifferentialTraceWriter(path, provenance=provenance)

    def write(self, row: Mapping[str, Any]) -> None:
        self.recent.append(self._sanitize(dict(row)))
        if row.get("record_type") == "summary":
            self.differential.write_summary(row)
            return
        if row.get("decision_source") == "run_control" and not row.get("differential_error"):
            return
        boundary = "combat" if row.get("inspector_boundary") == "combat" else "ooc"
        try:
            if row.get("differential_error") or row.get("differential_unsupported"):
                raise DifferentialTraceError(row.get("differential_error") or row["differential_unsupported"])
            self.differential.write_decision(row, boundary=boundary)
        except DifferentialTraceError as error:
            # Preserve the exact captured row and stop native replay rather
            # than inventing an identity for an unsupported boundary.
            self.differential._write({
                "record_type": "decision", "schema": "sts_differential_trace",
                "schemaVersion": 1, "traceId": self.differential.run_id,
                "decisionIndex": row.get("step"), "boundary": boundary,
                "traceError": {"category": ("TRACE_OR_SCHEMA_ERROR" if row.get("differential_error")
                                             else "UNSUPPORTED_BOUNDARY"),
                               "reason": row.get("differential_unsupported", str(error))},
                "rawDriverRow": row,
            })

    def write_failure(self, packet: Mapping[str, Any]) -> Path:
        # Retain the boundary even if the MCP command succeeded but its
        # post-action inspector read failed before the normal row was written.
        decision = dict(_mapping(packet.get("decision")))
        decision["differential_error"] = packet.get("reason", "capture_failed")
        self.write(decision)
        return super().write_failure(packet)
