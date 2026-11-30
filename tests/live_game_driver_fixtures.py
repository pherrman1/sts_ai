"""Shared fakes and inspector-file builders for the live_game_driver test modules."""

import json
from pathlib import Path


def combat_screen(**extra):
    return {"screen_type": "NONE", "room_phase": "COMBAT", "ready_for_command": True,
            "hand": [
                {"id": "Strike_R", "name": "Strike", "uuid": "strike-1", "has_target": True},
                {"id": "Strike_R", "name": "Strike", "uuid": "strike-2", "has_target": True},
                {"id": "Defend_R", "name": "Defend", "uuid": "defend-1", "has_target": False},
            ], "monsters": [{"id": "Cultist", "current_hp": 20}, {"id": "JawWorm", "current_hp": 0}], **extra}


class FakeClient:
    def __init__(self, states, commands, game_state=None, room_phase=None, unadvertised=()):
        self.states = list(states) if isinstance(states, list) else [states]
        self.commands = commands
        self.game_state = game_state
        self.room_phase = room_phase
        self.unadvertised = tuple(unadvertised)
        self.tool_names = {"get_screen_state", "get_available_commands", *commands, *self.unadvertised}
        if game_state is not None:
            self.tool_names.add("get_game_state")
        self.calls = []

    async def call(self, tool, arguments=None):
        self.calls.append((tool, arguments or {}))
        if tool == "get_screen_state":
            return self.states.pop(0) if len(self.states) > 1 else self.states[0]
        if tool == "get_available_commands":
            commands = {"ready_for_command": True, "available_tools": [{"tool": name} for name in self.commands]}
            if self.room_phase is not None:
                commands["room_phase"] = self.room_phase
            return commands
        if tool == "get_game_state":
            return self.game_state
        if tool in self.commands or tool in self.unadvertised:
            if len(self.states) == 1:
                self.states[0] = {**self.states[0], "step": self.states[0].get("step", 0) + 1}
            return {"success": True}
        raise AssertionError(tool)


def inspector_file(directory, status="UNSUPPORTED", **fields):
    path = Path(directory) / "latest.json"
    evaluator = {"id": "silver_player_decision_v2", "status": status, "reason": "test", **fields}
    path.write_text(json.dumps({"session": "s", "sequence": 1, "observationHash": "h",
                                "observation": {"boundary": "combat"},
                                "response": {"ready": True, "session": "s", "sequence": 1,
                                              "observationHash": "h", "advisor": {"evaluators": [evaluator]}}}))
    return path


def ooc_inspector_file(directory, screen, status="UNSUPPORTED", **fields):
    path = Path(directory) / "latest.json"
    selected = fields.pop("selectedLiveAction", {"kind": "choose", "choiceIndex": 1})
    evaluator = {"id": "live_ooc_decision_v1", "policy": "mcts_ctm", "status": status,
                 "reason": "fixture", "selectedSemanticKey": "choice:1",
                 "selectedLiveAction": selected, "latencyMicros": 12, "scorerLatencyMicros": 5,
                 "candidateSummaries": [{"semanticKey": "choice:1", "q": 1.0, "visits": 1,
                                          "visitShare": 1.0, "prior": 1.0, "liveAction": selected}], **fields}
    path.write_text(json.dumps({"session": "s", "sequence": 1, "observationHash": "h",
        "observation": {"boundary": "ooc", "ooc": {"schemaVersion": 1,
            "screen": {"CARD_REWARD": "card_reward", "MAP": "map", "SHOP_ROOM": "shop_room",
                       "SHOP_SCREEN": "shop"}.get(screen.get("screen_type"), "event"),
            "publicState": {}, "liveChoices": [], "mcpState": screen}},
        "response": {"ready": True, "session": "s", "sequence": 1, "observationHash": "h",
                     "advisor": {"evaluators": [evaluator]}}}))
    return path
