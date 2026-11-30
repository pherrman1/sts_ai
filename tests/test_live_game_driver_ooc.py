import asyncio
import json
import tempfile
import unittest
from pathlib import Path

from tests.live_game_driver_fixtures import FakeClient, combat_screen, inspector_file, ooc_inspector_file
from tools.live_game_actions import (
    DriverError, IntegrationFailure, build_legal_actions, map_ooc_action, _is_combat, _is_terminal,
    card_reward_reveal_action, boss_completion_proceed_action, victory_dialogue_action,
)
from tools.live_game_driver import Driver, main, _terminal_outcome
from tools.live_game_inspector import InspectorSnapshot, InspectorReader, TraceWriter


class OocDriverTest(unittest.TestCase):
    def test_empty_rewards_sole_action_has_no_search_samples(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": [], "can_proceed": True,
                  "room_phase": "COMPLETE", "ready_for_command": True}
        for defect in (None, "marker", "multiple", "visits", "budget", "distribution", "action", "semantics", "share"):
            with self.subTest(defect=defect), tempfile.TemporaryDirectory() as directory:
                action = {"kind": "proceed"}
                candidate = {"semanticKey": "sole:proceed", "q": 0, "visits": 0,
                             "visitShare": 0, "prior": 1, "liveAction": action}
                path = ooc_inspector_file(directory, screen, "OK", selectedSemanticKey="sole:proceed",
                    selectedLiveAction=action, candidateSummaries=[candidate], mode="native_pass_through",
                    valueSemantics="forced_no_search", model={"selection": "sole_legal_action", "simulations": 0,
                                                               "configuredSimulations": 512})
                raw = json.loads(path.read_text())
                raw["observation"]["ooc"]["screen"] = "combat_reward"
                evaluator = raw["response"]["advisor"]["evaluators"][0]
                if defect == "marker": evaluator["model"].pop("selection")
                elif defect == "multiple": evaluator["candidateSummaries"].append({**candidate, "semanticKey": "other"})
                elif defect == "visits": evaluator["candidateSummaries"][0]["visits"] = 1
                elif defect == "budget": evaluator["model"]["simulations"] = 512
                elif defect == "distribution": evaluator["valueDistribution"] = {"count": 0}
                elif defect == "action": evaluator["selectedLiveAction"] = {"kind": "skip"}
                elif defect == "semantics": evaluator["valueSemantics"] = "mean_backed_up_value_0_1"
                elif defect == "share": evaluator["candidateSummaries"][0]["visitShare"] = 1
                path.write_text(json.dumps(raw))
                if defect is not None:
                    with self.assertRaises(DriverError): InspectorSnapshot.load(path).ooc_evaluator("mcts_ctm")
                    continue
                client = FakeClient(screen, ["proceed"])
                driver = Driver(client, InspectorReader(path, timeout=.01, poll_interval=.001),
                                TraceWriter(Path(directory) / "trace"), max_steps=1)
                driver.strict_ooc = True
                asyncio.run(driver.run())
                self.assertEqual([call for call in client.calls if call[0] == "proceed"], [("proceed", {})])
                self.assertEqual(driver.counters["deterministic_fallback_ooc"], 0)

    def test_startup_waits_for_menu_without_fixed_delay_or_mutation(self):
        with tempfile.TemporaryDirectory() as directory:
            menu = {"screen_type": "MAIN_MENU", "in_game": False, "ready_for_command": False}
            client = FakeClient([menu, {**menu, "ready_for_command": True}], ["continue_game"])
            driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                            TraceWriter(Path(directory) / "trace"), poll_timeout=.0001,
                            poll_interval=.001, startup_timeout=.1)
            screen, commands = asyncio.run(driver.read_ready_state())
            self.assertTrue(screen["ready_for_command"])
            self.assertEqual(sum(tool == "get_screen_state" for tool, _ in client.calls), 2)
            self.assertFalse(any(tool == "continue_game" for tool, _ in client.calls))

    def screen(self):
        return {"screen_type": "CARD_REWARD", "choice_list": ["Bash", "Bash"], "ready_for_command": True}

    def make(self, directory, status="OK", **fields):
        client = FakeClient(self.screen(), ["choose", "skip"])
        path = ooc_inspector_file(directory, self.screen(), status, **fields)
        driver = Driver(client, InspectorReader(path, timeout=.01, poll_interval=.001),
                        TraceWriter(Path(directory) / "trace"), max_steps=1)
        return driver, client, path

    def test_ok_exact_duplicate_occurrence_never_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, _ = self.make(directory, selectedLiveAction={"kind": "choose", "choiceIndex": 2})
            asyncio.run(driver.run())
            self.assertEqual([call for call in client.calls if call[0] == "choose"], [("choose", {"choice_index": 2})])
            summary = driver.summary()
            self.assertEqual(summary["outcome"], "max_steps")
            self.assertEqual(summary["counters"]["ooc_v4_ok"], 1)
            self.assertEqual(summary["counters"]["deterministic_fallback_ooc"], 0)
            self.assertEqual(summary["latency"]["ooc_v4_micros"]["p95"], 12)
            self.assertEqual(summary["latency"]["ooc_scorer_micros"]["p95"], 5)
            self.assertEqual(summary["latency"]["driver_step_micros"]["count"], 1)

    def test_explicit_unsupported_fallback_and_reason_count(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, _ = self.make(directory, "UNSUPPORTED")
            asyncio.run(driver.run())
            self.assertEqual(driver.counters["ooc_v4_unsupported"], 1)
            self.assertEqual(driver.counters["deterministic_fallback_ooc"], 1)
            self.assertEqual(driver.unsupported["ooc_v4:fixture"], 1)
            self.assertEqual(driver.summary()["latency"]["ooc_v4_micros"]["count"], 0)
            self.assertEqual(driver.summary()["latency"]["ooc_scorer_micros"]["count"], 0)
            decision = json.loads(driver.trace.path.read_text().splitlines()[0])
            self.assertEqual(decision["ooc_v4_latency_micros"], 12)
            self.assertEqual(decision["ooc_scorer_latency_micros"], 5)

    def test_card_reward_fallback_preserves_hidden_card_open(self):
        with tempfile.TemporaryDirectory() as directory:
            screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["card"],
                      "ready_for_command": True}
            path = ooc_inspector_file(directory, screen, "UNSUPPORTED")
            raw = json.loads(path.read_text())
            raw["observation"]["ooc"]["screen"] = "combat_reward"
            raw["observation"]["ooc"]["rewardOccurrences"] = [
                {"index": 0, "type": "CARD", "identity": "card-1"}]
            raw["observation"]["ooc"]["liveChoices"] = [
                {"liveAction": {"kind": "proceed"},
                 "nativeAction": {"kind": "skip", "index": 0, "group": 0}}]
            path.write_text(json.dumps(raw))
            snapshot = InspectorSnapshot.load(path)
            driver = Driver(FakeClient(screen, ["choose", "proceed"]), InspectorReader(path),
                            TraceWriter(Path(directory) / "trace"))
            action, _ = driver.fallback_action(
                screen, {}, build_legal_actions(screen, ["choose", "proceed"]), snapshot)
            self.assertEqual(action.mcp_arguments, {"choice_index": 1})

    def test_full_potion_fallback_filters_only_potion_and_preserves_card(self):
        with tempfile.TemporaryDirectory() as directory:
            screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["add potion", "card"],
                      "ready_for_command": True}
            path = ooc_inspector_file(directory, screen, "UNSUPPORTED")
            raw = json.loads(path.read_text())
            ooc = raw["observation"]["ooc"]
            ooc["screen"] = "combat_reward"
            ooc["publicState"] = {"potionCapacity": 3,
                                   "potions": ["LiquidMemories", "ColorlessPotion", "StrengthPotion"]}
            ooc["rewardOccurrences"] = [
                {"index": 0, "type": "POTION", "identity": "potion-1"},
                {"index": 1, "type": "CARD", "identity": "card-1"}]
            ooc["liveChoices"] = [
                {"liveAction": {"kind": "proceed"},
                 "nativeAction": {"kind": "skip", "index": 0, "group": 0}}]
            path.write_text(json.dumps(raw))
            snapshot = InspectorSnapshot.load(path)
            driver = Driver(FakeClient(screen, ["choose", "proceed"]), InspectorReader(path),
                            TraceWriter(Path(directory) / "trace"))
            actions = build_legal_actions(screen, ["choose", "proceed"])
            action, _ = driver.fallback_action(screen, {}, actions, snapshot)
            self.assertEqual(action.mcp_arguments, {"choice_index": 2})

    def test_mixed_reward_unsupported_fallback_collects_gold_before_card(self):
        with tempfile.TemporaryDirectory() as directory:
            screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Gold", "Anchor", "Card"],
                      "ready_for_command": True}
            client = FakeClient(screen, ["choose"], game_state={"screen_state": {"rewards": [
                {"reward_type": "GOLD"}, {"reward_type": "RELIC"}, {"reward_type": "CARD"}]}})
            path = ooc_inspector_file(directory, screen, "UNSUPPORTED")
            raw = json.loads(path.read_text())
            ooc = raw["observation"]["ooc"]
            ooc["screen"] = "combat_reward"
            ooc["rewardOccurrences"] = [
                {"index": 0, "type": "GOLD", "identity": "gold-1"},
                {"index": 1, "type": "RELIC", "identity": "relic-1"},
                {"index": 2, "type": "CARD", "identity": "card-1"}]
            path.write_text(json.dumps(raw))
            driver = Driver(client, InspectorReader(path, timeout=.01, poll_interval=.001),
                            TraceWriter(Path(directory) / "trace"), max_steps=1)
            asyncio.run(driver.run())
            self.assertEqual([call for call in client.calls if call[0] == "choose"],
                             [("choose", {"choice_index": 1})])

    def test_mixed_key_reward_does_not_precede_card_reveal(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Gold", "Emerald Key", "Card"],
                  "ready_for_command": True}
        game = {"screen_state": {"rewards": [
            {"reward_type": "GOLD"}, {"reward_type": "EMERALD_KEY"}, {"reward_type": "CARD"}]}}
        candidates = build_legal_actions(screen, ["choose"])
        self.assertIsNone(card_reward_reveal_action(screen, game, candidates))
        self.assertEqual(card_reward_reveal_action(screen, game, candidates[1:]).mcp_arguments,
                         {"choice_index": 3})

    def test_stolen_gold_reward_precedes_card_reveal(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Stolen Gold", "Card"],
                  "ready_for_command": True}
        game = {"screen_state": {"rewards": [
            {"reward_type": "STOLEN_GOLD"}, {"reward_type": "CARD"}]}}
        candidates = build_legal_actions(screen, ["choose"])
        self.assertIsNone(card_reward_reveal_action(screen, game, candidates))
        self.assertEqual(card_reward_reveal_action(screen, game, candidates[1:]).mcp_arguments,
                         {"choice_index": 2})

    def test_strict_unsupported_failure_packet_no_mutation(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, _ = self.make(directory, "UNSUPPORTED")
            driver.strict_ooc = True
            with self.assertRaises(DriverError):
                asyncio.run(driver.run())
            self.assertFalse(any(tool in {"choose", "skip"} for tool, _ in client.calls))
            packet = json.loads(driver.failure_path.read_text())
            self.assertEqual(packet["schemaVersion"], 1)
            self.assertEqual(packet["inspector"]["sequence"], 1)
            self.assertEqual(packet["decision"]["ooc_evaluator"]["status"], "UNSUPPORTED")
            self.assertEqual(packet["summary"]["steps"], 0)
            self.assertFalse(list(Path(directory).glob("*.tmp-*")))

    def test_stale_malformed_missing_policy_errors_never_mutate(self):
        for corruption in ("stale_choices", "stale_sequence", "policy", "missing", "nonfinite", "wrong_boundary"):
            with self.subTest(corruption=corruption), tempfile.TemporaryDirectory() as directory:
                driver, client, path = self.make(directory)
                raw = json.loads(path.read_text())
                evaluator = raw["response"]["advisor"]["evaluators"][0]
                if corruption == "stale_choices":
                    raw["observation"]["ooc"]["mcpState"]["choice_list"] = ["Other"]
                elif corruption == "stale_sequence":
                    driver.previous_inspector = ("s", 1)
                elif corruption == "policy":
                    evaluator["policy"] = "other"
                elif corruption == "missing":
                    evaluator.pop("selectedLiveAction")
                elif corruption == "nonfinite":
                    evaluator["candidateSummaries"][0]["q"] = float("nan")
                else:
                    raw["observation"]["boundary"] = "combat"
                path.write_text(json.dumps(raw))
                with self.assertRaises(DriverError):
                    asyncio.run(driver.run())
                self.assertFalse(any(tool in {"choose", "skip"} for tool, _ in client.calls))
                packet = json.loads(driver.failure_path.read_text())
                self.assertEqual(packet["summary"]["outcome"], "error")
                self.assertIsNotNone(packet["inspector_snapshot"])

    def test_in_combat_card_reward_consumes_silver_boundary(self):
        with tempfile.TemporaryDirectory() as directory:
            screen = {**self.screen(), "room_phase": "COMBAT",
                      "session": "s", "sequence": 1, "observationHash": "h"}
            self.assertTrue(_is_combat(screen))
            for kind in ("NONE", "GRID", "HAND_SELECT"):
                self.assertTrue(_is_combat({**screen, "screen_type": kind}))
            client = FakeClient(screen, ["choose"])
            path = inspector_file(directory, "UNSUPPORTED", reason="silver_unmapped_selection_task")
            driver = Driver(client, InspectorReader(path), TraceWriter(Path(directory) / "trace"), max_steps=1)
            asyncio.run(driver.run())
            self.assertEqual(driver.counters["silver_unsupported"], 1)
            self.assertEqual(driver.counters["ooc_v4_unsupported"], 0)
            self.assertEqual([(t, a) for t, a in client.calls if t == "choose"],
                             [("choose", {"choice_index": 1})])

    def test_top_level_advisor_error_reports_root_cause_without_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, path = self.make(directory)
            raw = json.loads(path.read_text())
            raw["response"]["advisor"] = {"kind": "error", "status": "ERROR", "code": "UNSUPPORTED",
                                          "message": "encounter identity is not canonical"}
            path.write_text(json.dumps(raw))
            with self.assertRaisesRegex(DriverError, "advisor error UNSUPPORTED: encounter identity"):
                asyncio.run(driver.run())
            with self.assertRaisesRegex(DriverError, "advisor error UNSUPPORTED: encounter identity"):
                InspectorSnapshot.load(path).silver_evaluator()
            self.assertFalse(any(tool in {"choose", "skip"} for tool, _ in client.calls))
            self.assertEqual(driver.counters["deterministic_fallback_ooc"], 0)
            self.assertIn("encounter identity", json.loads(driver.failure_path.read_text())["reason"])

    def test_zero_multiple_or_malformed_mapping_stops(self):
        candidates = build_legal_actions(self.screen(), ["choose", "skip"])
        for selected, actions in [({"kind": "choose", "choiceIndex": 3}, candidates),
                                  ({"kind": "choose", "choiceIndex": 1}, candidates + candidates),
                                  ({"kind": "choose", "choiceIndex": True}, candidates),
                                  ({"kind": "skip", "ignored": 1}, candidates),
                                  ({"kind": "choose", "label": "Bash"}, candidates)]:
            with self.subTest(selected=selected), self.assertRaises(IntegrationFailure):
                map_ooc_action(selected, actions)

    def test_mapping_failure_record_has_candidates_and_no_call(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, _ = self.make(directory, selectedLiveAction={"kind": "choose", "choiceIndex": 5})
            with self.assertRaises(IntegrationFailure):
                asyncio.run(driver.run())
            packet = json.loads(driver.failure_path.read_text())
            self.assertEqual(packet["decision"]["mapping_match_count"], 0)
            self.assertEqual(packet["summary"]["counters"]["mapping_failures"], 1)
            self.assertFalse(any(tool == "choose" for tool, _ in client.calls))

    def test_boss_relic_cancel_maps_to_mcp_skip(self):
        # Live-canary problem 71 (seed 111200468, Act 1 floor 17): the advisor
        # skipped the boss relic ({"kind": "cancel"}) but MCP offers only "skip".
        actions = build_legal_actions({"screen_type": "BOSS_REWARD"}, ["choose", "skip"])
        candidate = map_ooc_action({"kind": "cancel"}, actions, "BOSS_REWARD")
        self.assertEqual((candidate.mcp_tool, candidate.mcp_arguments), ("skip", {}))
        for screen_type in ("CARD_REWARD", "SHOP", ""):
            with self.subTest(screen_type=screen_type), self.assertRaises(IntegrationFailure):
                map_ooc_action({"kind": "cancel"}, actions, screen_type)
        both = build_legal_actions({"screen_type": "BOSS_REWARD"}, ["choose", "skip", "cancel"])
        self.assertEqual(map_ooc_action({"kind": "cancel"}, both, "BOSS_REWARD").mcp_tool, "cancel")

    def test_map_coordinates_resolve_exact_visible_candidate(self):
        screen = {"screen_type": "MAP", "choice_list": [{"x": 1, "y": 2}, {"x": 3, "y": 2}]}
        actions = build_legal_actions(screen, ["choose"])
        self.assertEqual(map_ooc_action({"kind": "map", "x": 3, "y": 2}, actions).mcp_arguments, {"choice_index": 2})
        with self.assertRaises(IntegrationFailure):
            map_ooc_action({"kind": "map", "x": 9, "y": 2}, actions)

    def test_single_screen_compound_and_controls(self):
        for kind in ("skip", "proceed", "cancel", "confirm"):
            candidate = map_ooc_action({"kind": kind}, build_legal_actions({}, [kind]))
            self.assertEqual(candidate.mcp_tool, kind)
            self.assertEqual(candidate.mcp_arguments, {})
        with tempfile.TemporaryDirectory() as directory:
            driver, client, _ = self.make(directory)
            driver.max_steps = 1
            asyncio.run(driver.run())
            self.assertEqual(len([tool for tool, _ in client.calls if tool in {"choose", "skip"}]), 1)

    def test_summary_uses_actual_top_level_mcp_hp_shape(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, _, _ = self.make(directory)
            driver.last_screen = {"screen_type": "MAP", "current_hp": 81,
                                  "max_hp": 81, "floor": 1, "gold": 99}
            driver.last_game = {"act": 1}
            summary = driver.summary()
            self.assertEqual(summary["hp"], 81)
            self.assertEqual(summary["floor"], 1)
            self.assertEqual(summary["act"], 1)
            driver.last_screen = {"current_health": 42}
            self.assertEqual(driver.summary()["hp"], 42)

    def test_terminal_and_zero_limit_exit_cleanly_without_advisor(self):
        for terminal in ("DEATH", "VICTORY", "RUN_COMPLETE"):
            with self.subTest(terminal=terminal), tempfile.TemporaryDirectory() as directory:
                client = FakeClient({"screen_type": terminal, "ready_for_command": False}, [])
                trace = TraceWriter(Path(directory) / "trace")
                driver = Driver(client, InspectorReader(Path(directory) / "missing"), trace)
                asyncio.run(driver.run())
                self.assertEqual(driver.steps, 0)
                self.assertNotEqual(driver.outcome, "error")
                self.assertIsNone(driver.failure_path)
                self.assertEqual(json.loads(trace.path.read_text())["record_type"], "summary")
        with tempfile.TemporaryDirectory() as directory:
            driver, client, _ = self.make(directory)
            driver.max_steps = 0
            asyncio.run(driver.run())
            self.assertEqual(driver.outcome, "max_steps")
            self.assertFalse(client.calls)

    def test_actual_game_over_boolean_distinguishes_death_and_victory(self):
        for victory in (False, True):
            with self.subTest(victory=victory), tempfile.TemporaryDirectory() as directory:
                screen = {"screen_type": "GAME_OVER", "screen_state": {"victory": victory, "score": 116},
                          "screen_name": "VICTORY" if victory else "DEATH", "ready_for_command": True}
                client = FakeClient(screen, ["proceed"])
                driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                                TraceWriter(Path(directory) / "trace"))
                asyncio.run(driver.run())
                self.assertEqual(driver.outcome, "victory" if victory else "death")
                self.assertFalse(any(tool == "proceed" for tool, _ in client.calls))
                self.assertIsNone(driver.failure_path)

    def test_save_controls_never_destroy_existing_run(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, _, _ = self.make(directory)
            menu = {"screen_type": "MAIN_MENU"}
            commands = {"available_tools": ["start_game", "continue_game"]}
            self.assertEqual(driver.menu_action(menu, commands).mcp_tool, "continue_game")
            driver.new_run = True
            with self.assertRaises(DriverError):
                driver.menu_action(menu, commands)
            with self.assertRaises(DriverError):
                driver.menu_action(self.screen(), {"available_tools": ["choose"]})
            driver.character, driver.ascension, driver.seed = "IRONCLAD", 7, "abc"
            self.assertEqual(driver.menu_action(menu, {"available_tools": ["start_game"]}).mcp_arguments,
                             {"character": "IRONCLAD", "ascension": 7, "seed": "abc"})
            driver.new_run, driver.character = False, None
            with self.assertRaises(DriverError):
                driver.menu_action(menu, {"available_tools": ["start_game"]})

    def test_state_change_during_advisor_wait_stops_before_mutation(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, _ = self.make(directory)
            client.states = [self.screen(), {**self.screen(), "choice_list": ["Other"]}]
            with self.assertRaisesRegex(DriverError, "changed while awaiting"):
                asyncio.run(driver.run())
            self.assertFalse(any(tool in {"choose", "skip"} for tool, _ in client.calls))
            self.assertIsNotNone(driver.failure_path)

    def test_cached_pile_stat_appearance_restarts_decision_before_clicking(self):
        import os
        from unittest import mock
        # Settling cost/stat values of the same pile card refresh too (problem
        # 82); STS_LIVE_PILE_SETTLING_REFRESH=0 restores the legacy transient.
        settling = {"cost", "zero", "positive_change"}
        for case in ("display", "hp", "hand", "cost", "uuid", "zero", "positive_change", "oscillating",
                     "cost_legacy", "zero_legacy", "positive_change_legacy"):
            legacy = case.endswith("_legacy")
            drift = case.removesuffix("_legacy")
            with self.subTest(drift=case), tempfile.TemporaryDirectory() as directory, \
                    mock.patch.dict(os.environ, {"STS_LIVE_PILE_SETTLING_REFRESH": "0" if legacy else "1"}):
                from copy import deepcopy
                screen = combat_screen(session="s", sequence=1, observationHash="h")
                before = {"current_hp": 80, "discard_pile": [
                    {"id": "Anger", "uuid": "anger-copy", "cost": 0}]}
                after = deepcopy(before)
                after["discard_pile"][0]["damage"] = 6
                if drift == "hp": after["current_hp"] = 79
                if drift == "hand": after["hand"] = [{"uuid": "another-card"}]
                if drift in {"cost", "uuid"}: after["discard_pile"][0][drift] = "changed"
                if drift == "zero": after["discard_pile"][0]["damage"] = 0
                if drift == "positive_change":
                    before["discard_pile"][0]["damage"] = 6
                    after["discard_pile"][0]["damage"] = 9
                client = FakeClient(screen, ["play_card"], game_state=before)
                original = client.call
                reads = []
                async def call(tool, arguments=None):
                    if tool == "get_game_state":
                        reads.append(tool)
                        if drift == "oscillating":
                            return deepcopy(before if len(reads) % 2 else after)
                        return deepcopy(before if len(reads) == 1 else after)
                    return await original(tool, arguments)
                client.call = call
                reader = InspectorReader(inspector_file(directory, "OK", selectedLiveAction={
                    "kind": "card", "cardUuid": "strike-1", "targetIndex": 1}), timeout=.02)
                original_read = reader.read_for
                advisor_reads = []
                async def read_for(state, previous=None):
                    advisor_reads.append(state)
                    self.assertFalse(any(tool == "play_card" for tool, _ in client.calls))
                    return await original_read(state, previous)
                reader.read_for = read_for
                trace = TraceWriter(Path(directory) / "trace")
                driver = Driver(client, reader, trace, strict_silver=True, max_steps=1,
                                poll_interval=.001, poll_timeout=.05)
                if drift == "display" or (drift in settling and not legacy):
                    asyncio.run(driver.run())
                    self.assertEqual(len(advisor_reads), 2)
                    self.assertEqual(sum(tool == "play_card" for tool, _ in client.calls), 1)
                    rows = [json.loads(line) for line in trace.path.read_text().splitlines()]
                    self.assertEqual(rows[0]["decision_source"], "combat_display_refresh")
                    self.assertNotIn("executed_mcp_tool", rows[0])
                    self.assertEqual(driver.counters["silver_ok"], 1)
                else:
                    with self.assertRaisesRegex(DriverError, "changed while awaiting"):
                        asyncio.run(driver.run())
                    self.assertFalse(any(tool == "play_card" for tool, _ in client.calls))
                    self.assertEqual(len(advisor_reads), 4 if drift == "oscillating" else 1)

    def test_missing_ooc_snapshot_cannot_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, path = self.make(directory)
            path.unlink()
            with self.assertRaises(DriverError):
                asyncio.run(driver.run())
            self.assertEqual(driver.counters["deterministic_fallback_ooc"], 0)
            self.assertFalse(any(tool in {"choose", "skip"} for tool, _ in client.calls))

    def test_dry_run_idle_menu_inspects_without_selecting_or_starting(self):
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient({"screen_type": "MAIN_MENU", "ready_for_command": True}, ["start_game"])
            trace = TraceWriter(Path(directory) / "trace")
            driver = Driver(client, InspectorReader(Path(directory) / "missing"), trace,
                            dry_run=True, max_steps=1)
            asyncio.run(driver.run())
            rows = [json.loads(line) for line in trace.path.read_text().splitlines()]
            self.assertEqual(rows[0]["decision_source"], "menu_inspection")
            self.assertEqual(rows[0]["screen"]["screen_type"], "MAIN_MENU")
            self.assertEqual(rows[0]["available_commands"]["available_tools"], [{"tool": "start_game"}])
            self.assertNotIn("executed_mcp_tool", rows[0])
            self.assertNotIn("selected_candidate", rows[0])
            self.assertEqual(rows[-1]["outcome"], "dry_run")
            self.assertEqual(driver.steps, 0)
            self.assertFalse(any(tool == "start_game" for tool, _ in client.calls))
            # The probe exception must not authorize an actual implicit start.
            driver.dry_run = False
            with self.assertRaisesRegex(DriverError, "starting requires"):
                asyncio.run(driver.step(0))
            self.assertFalse(any(tool == "start_game" for tool, _ in client.calls))

    def test_start_and_continue_each_execute_only_one_mcp_command(self):
        for command in ("start_game", "continue_game"):
            with self.subTest(command=command), tempfile.TemporaryDirectory() as directory:
                client = FakeClient({"screen_type": "MAIN_MENU", "ready_for_command": True}, [command])
                driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                                TraceWriter(Path(directory) / "trace"), max_steps=1,
                                new_run=command == "start_game", ascension=3, seed="123")
                asyncio.run(driver.run())
                mutations = [(tool, args) for tool, args in client.calls if tool == command]
                self.assertEqual(len(mutations), 1)
                if command == "start_game":
                    self.assertEqual(mutations[0][1], {"character": "IRONCLAD", "ascension": 3, "seed": "123"})
                self.assertEqual(driver.summary()["outcome"], "max_steps")

    def test_differential_run_control_needs_no_native_decision(self):
        for command in ("start_game", "continue_game"):
            with self.subTest(command=command), tempfile.TemporaryDirectory() as directory:
                client = FakeClient({"screen_type": "MAIN_MENU", "ready_for_command": True}, [command])
                driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                                TraceWriter(Path(directory) / "trace"), max_steps=1, differential_trace=True,
                                new_run=command == "start_game", ascension=3, seed="123")
                asyncio.run(driver.run())
                mutations = [(tool, args) for tool, args in client.calls if tool == command]
                self.assertEqual(len(mutations), 1)
                if command == "start_game":
                    self.assertEqual(mutations[0][1], {"character": "IRONCLAD", "ascension": 3, "seed": "123"})
                self.assertEqual(driver.summary()["outcome"], "max_steps")

    def test_strict_completed_act_three_boss_proceeds_without_policy(self):
        screen = {"screen_type": "COMPLETE", "screen_name": "NONE", "room_type": "MonsterRoomBoss",
                  "room_phase": "COMPLETE", "ready_for_command": True, "in_game": True,
                  "is_screen_up": False, "can_cancel": False, "can_proceed": True,
                  "current_hp": 33, "max_hp": 68, "floor": 50}
        victory = {"screen_type": "GAME_OVER", "screen_state": {"victory": True},
                   "ready_for_command": True, "current_hp": 33}
        class CompletionClient(FakeClient):
            async def call(self, tool, arguments=None):
                if tool == "proceed":
                    self.calls.append((tool, arguments or {})); self.states = [victory]
                    return {"success": True}
                return await super().call(tool, arguments)
        with tempfile.TemporaryDirectory() as directory:
            client = CompletionClient(screen, ["proceed"], game_state={"act": 3, "floor": 50, "current_hp": 33})
            reader = InspectorReader(Path(directory) / "absent")
            async def no_policy(*args, **kwargs):
                raise AssertionError("completed boss navigation asked a policy")
            reader.read_for = no_policy
            trace = TraceWriter(Path(directory) / "trace")
            driver = Driver(client, reader, trace, strict_silver=True, strict_ooc=True, max_steps=2)
            asyncio.run(driver.run())
            self.assertEqual(driver.outcome, "victory")
            self.assertEqual([tool for tool, _ in client.calls if tool == "proceed"], ["proceed"])
            self.assertEqual(list(trace.recent)[0]["decision_source"], "boss_completion")
            self.assertEqual(driver.counters["deterministic_fallback_ooc"], 0)

    def test_boss_completion_navigation_rejects_other_surfaces(self):
        screen = {"screen_type": "COMPLETE", "screen_name": "NONE", "room_type": "MonsterRoomBoss",
                  "room_phase": "COMPLETE", "ready_for_command": True, "in_game": True,
                  "is_screen_up": False, "can_cancel": False, "can_proceed": True,
                  "current_hp": 33, "floor": 50}
        game = {"act": 3, "floor": 50, "current_hp": 33}
        candidates = build_legal_actions(screen, ["proceed"], game)
        self.assertIsNotNone(boss_completion_proceed_action(screen, game, candidates))
        for ascension in (None, 0, 19, 20):
            second_boss = boss_completion_proceed_action({**screen, "floor": 51},
                    {**game, "floor": 51, "ascension_level": ascension}, candidates)
            self.assertEqual(second_boss is not None, ascension == 20)
        for key, value in [("screen_type", "NONE"), ("room_type", "MonsterRoom"),
                           ("room_phase", "COMBAT"), ("ready_for_command", False),
                           ("can_cancel", True), ("can_proceed", False), ("is_screen_up", True),
                           ("choice_list", ["reward"]), ("choice_list", None), ("floor", 49)]:
            with self.subTest(key=key, value=value):
                self.assertIsNone(boss_completion_proceed_action({**screen, key: value}, game, candidates))
        for update in ({"act": 2}, {"act": 4}, {"current_hp": 0}, {"current_hp": 34}, {"floor": 51}):
            self.assertIsNone(boss_completion_proceed_action(screen, {**game, **update}, candidates))
        self.assertIsNone(boss_completion_proceed_action(screen, game, candidates + candidates))

    def test_heart_completion_ends_in_true_victory_cutscene(self):
        # Live-canary problem 60 (seed 111200449): after the Heart's Proceed
        # the game sits in TrueVictoryRoom's NO_INTERACT ending cutscene and
        # is never ready for a command; the save is already deleted.
        screen = {"screen_type": "COMPLETE", "screen_name": "NONE", "room_type": "MonsterRoomBoss",
                  "room_phase": "COMPLETE", "ready_for_command": True, "in_game": True,
                  "is_screen_up": False, "can_cancel": False, "can_proceed": True,
                  "current_hp": 11, "max_hp": 102, "floor": 56}
        cutscene = {"screen_type": "NONE", "screen_name": "NO_INTERACT", "room_type": "TrueVictoryRoom",
                    "room_phase": "COMPLETE", "ready_for_command": False, "in_game": True,
                    "current_hp": 11, "floor": 57}
        self.assertTrue(_is_terminal(cutscene))
        self.assertEqual(_terminal_outcome(cutscene), "victory")
        self.assertFalse(_is_terminal({**cutscene, "room_type": "VictoryRoom"}))
        class CompletionClient(FakeClient):
            async def call(self, tool, arguments=None):
                if tool == "proceed":
                    self.calls.append((tool, arguments or {})); self.states = [cutscene]
                    return {"success": True}
                return await super().call(tool, arguments)
        with tempfile.TemporaryDirectory() as directory:
            client = CompletionClient(screen, ["proceed"],
                                      game_state={"act": 4, "floor": 56, "current_hp": 11, "ascension_level": 20})
            reader = InspectorReader(Path(directory) / "absent")
            async def no_policy(*args, **kwargs):
                raise AssertionError("completed Heart navigation asked a policy")
            reader.read_for = no_policy
            trace = TraceWriter(Path(directory) / "trace")
            driver = Driver(client, reader, trace, strict_silver=True, strict_ooc=True, max_steps=3)
            asyncio.run(driver.run())
            self.assertEqual(driver.outcome, "victory")
            self.assertEqual([tool for tool, _ in client.calls if tool == "proceed"], ["proceed"])

    def test_heart_completion_navigation_proceeds_only_on_the_heart_floor(self):
        # Live-canary problem 52 (seed 111200440): after the Heart kill the
        # completed MonsterRoomBoss exposes only Proceed, then VICTORY.
        screen = {"screen_type": "COMPLETE", "screen_name": "NONE", "room_type": "MonsterRoomBoss",
                  "room_phase": "COMPLETE", "ready_for_command": True, "in_game": True,
                  "is_screen_up": False, "can_cancel": False, "can_proceed": True,
                  "current_hp": 65, "floor": 56}
        game = {"act": 4, "floor": 56, "current_hp": 65, "ascension_level": 20}
        candidates = build_legal_actions(screen, ["proceed"], game)
        self.assertIsNotNone(boss_completion_proceed_action(screen, game, candidates))
        below = {**game, "floor": 55, "ascension_level": 19}
        self.assertIsNotNone(boss_completion_proceed_action({**screen, "floor": 55}, below, candidates))
        for update in ({"floor": 55}, {"ascension_level": 19}, {"ascension_level": None},
                       {"floor": 57}, {"act": 5}, {"current_hp": 0}):
            with self.subTest(update=update):
                floor = update.get("floor", screen["floor"])
                self.assertIsNone(boss_completion_proceed_action({**screen, "floor": floor},
                                                                 {**game, **update}, candidates))
        for key, value in [("room_type", "MonsterRoomElite"), ("can_proceed", False), ("can_cancel", True)]:
            self.assertIsNone(boss_completion_proceed_action({**screen, key: value}, game, candidates))

    def test_differential_boss_completion_keeps_native_boundary(self):
        screen = {"screen_type": "COMPLETE", "screen_name": "NONE", "room_type": "MonsterRoomBoss",
                  "room_phase": "COMPLETE", "ready_for_command": True, "in_game": True,
                  "is_screen_up": False, "can_cancel": False, "can_proceed": True,
                  "current_hp": 33, "floor": 50}
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient(screen, ["proceed"], game_state={"act": 3, "floor": 50})
            reader = InspectorReader(Path(directory) / "absent")
            async def native_boundary(*args, **kwargs):
                raise DriverError("native completion boundary")
            reader.read_for = native_boundary
            driver = Driver(client, reader, TraceWriter(Path(directory) / "trace"), differential_trace=True)
            with self.assertRaisesRegex(DriverError, "native completion boundary"):
                asyncio.run(driver.run())
            self.assertFalse(any(tool == "proceed" for tool, _ in client.calls))

    def test_victory_dialogue_requires_exact_public_story_surface(self):
        screen = {"screen_type": "EVENT", "room_type": "VictoryRoom", "room_phase": "EVENT",
                  "ready_for_command": True, "in_game": True, "can_cancel": False, "can_proceed": False,
                  "floor": 51, "choice_list": ["[Continue]"], "screen_state": {"event_id": "Spire Heart",
                  "options": [{"choice_index": 0, "disabled": False}]}}
        game = {"act": 3, "floor": 51, "ascension_level": 0}
        candidates = build_legal_actions(screen, ["choose"], game)
        self.assertIsNotNone(victory_dialogue_action(screen, game, candidates))
        self.assertIsNotNone(victory_dialogue_action({**screen, "floor": 52},
                {**game, "floor": 52, "ascension_level": 20}, candidates))
        for key, value in [("room_type", "EventRoom"), ("can_cancel", True), ("floor", 50),
                           ("ready_for_command", False), ("choice_list", ["Continue", "Leave"])]:
            self.assertIsNone(victory_dialogue_action({**screen, key: value}, game, candidates))
        for state in ({"event_id": "MindBloom", "options": screen["screen_state"]["options"]},
                      {"event_id": "Spire Heart", "options": [{"choice_index": 1, "disabled": False}]},
                      {"event_id": "Spire Heart", "options": [{"choice_index": 0, "disabled": True}]}):
            self.assertIsNone(victory_dialogue_action({**screen, "screen_state": state}, game, candidates))

    def test_strict_victory_story_advances_without_a_policy(self):
        screen = {"screen_type": "EVENT", "room_type": "VictoryRoom", "room_phase": "EVENT",
                  "ready_for_command": True, "in_game": True, "can_cancel": False, "can_proceed": False,
                  "floor": 51, "choice_list": ["[Continue]"], "screen_state": {"event_id": "Spire Heart",
                  "options": [{"choice_index": 0, "disabled": False}]}}
        class StoryClient(FakeClient):
            async def call(self, tool, arguments=None):
                if tool == "choose":
                    self.calls.append((tool, arguments or {}))
                    self.states = [{"screen_type": "GAME_OVER", "screen_state": {"victory": True},
                                    "ready_for_command": True}]
                    return {"success": True}
                return await super().call(tool, arguments)
        with tempfile.TemporaryDirectory() as directory:
            client = StoryClient(screen, ["choose"], game_state={"act": 3, "floor": 51, "ascension_level": 0})
            reader = InspectorReader(Path(directory) / "absent")
            async def no_policy(*args, **kwargs):
                raise AssertionError("victory story asked a policy")
            reader.read_for = no_policy
            trace = TraceWriter(Path(directory) / "trace")
            driver = Driver(client, reader, trace, strict_ooc=True, strict_silver=True)
            asyncio.run(driver.run())
            self.assertEqual(driver.outcome, "victory")
            self.assertEqual(list(trace.recent)[0]["decision_source"], "victory_dialogue")
            self.assertEqual(driver.counters["deterministic_fallback_ooc"], 0)

    def test_actual_shop_room_alias_and_enter_once_then_leave(self):
        with tempfile.TemporaryDirectory() as directory:
            room = {"screen_type": "SHOP_ROOM", "screen_name": "NONE", "room_type": "ShopRoom",
                    "room_phase": "COMPLETE", "choice_list": ["shop"], "current_hp": 86,
                    "max_hp": 88, "floor": 4, "gold": 154, "ready_for_command": True,
                    "can_cancel": False, "can_proceed": True, "in_game": True}
            shop = {**room, "screen_type": "SHOP_SCREEN", "choice_list": ["offer"],
                    "can_cancel": True, "can_proceed": False}
            states = [room, shop, {**shop, "gold": 129, "choice_list": []},
                      {**room, "gold": 129}, {"screen_type": "RUN_COMPLETE"}]
            command_sets = [["choose", "proceed"], ["choose", "cancel"], ["cancel"], ["choose", "proceed"], []]
            selections = [None, {"kind": "choose", "choiceIndex": 1}, {"kind": "cancel"}, None]
            class ShopClient(FakeClient):
                def __init__(self):
                    super().__init__(room, command_sets[0], game_state={"act": 1})
                    self.index = 0
                    self.tool_names |= {"cancel"}
                async def call(self, tool, arguments=None):
                    self.calls.append((tool, arguments or {}))
                    if tool == "get_screen_state": return states[self.index]
                    if tool == "get_game_state": return {"act": 1}
                    if tool == "get_available_commands": return {"available_tools": command_sets[self.index]}
                    self.index += 1
                    return {"success": True}
            client = ShopClient()
            reader = InspectorReader(Path(directory) / "latest.json", timeout=.01)
            original = reader.read_for
            async def capture(state, previous=None):
                selected = selections[client.index]
                path = ooc_inspector_file(directory, states[client.index], "OK" if selected else "UNSUPPORTED",
                                          **({"selectedLiveAction": selected} if selected else {}))
                raw = json.loads(path.read_text())
                raw["sequence"] = raw["response"]["sequence"] = client.index + 1
                raw["observation"]["ooc"]["publicState"] = {"act": 1, "floor": 4,
                    "hp": 86, "maxHp": 88, "gold": states[client.index]["gold"]}
                path.write_text(json.dumps(raw))
                return await original(state, previous)
            reader.read_for = capture
            driver = Driver(client, reader, TraceWriter(Path(directory) / "trace"), strict_ooc=True)
            asyncio.run(driver.run())
            mutations = [(tool, arguments) for tool, arguments in client.calls if tool in {"choose", "cancel", "proceed"}]
            self.assertEqual(mutations, [("choose", {"choice_index": 1}), ("choose", {"choice_index": 1}),
                                         ("cancel", {}), ("proceed", {})])
            self.assertEqual(driver.entered_shop_rooms, {(1, 4)})
            self.assertEqual(driver.counters["ooc_v4_ok"], 2)
            self.assertEqual(driver.counters["deterministic_fallback_ooc"], 0)
            self.assertEqual(driver.counters["ooc_v4_unsupported"], 0)

    def test_shop_entry_is_not_recorded_on_dry_run_or_failed_call(self):
        for dry_run in (True, False):
            with self.subTest(dry_run=dry_run), tempfile.TemporaryDirectory() as directory:
                screen = {"screen_type": "SHOP_ROOM", "floor": 4, "choice_list": ["shop"], "ready_for_command": True}
                client = FakeClient(screen, ["choose", "proceed"], game_state={"act": 1})
                original = client.call
                async def call(tool, arguments=None):
                    if tool == "choose":
                        client.calls.append((tool, arguments or {}))
                        return {"success": False, "error": "fixture"}
                    return await original(tool, arguments)
                client.call = call
                path = ooc_inspector_file(directory, screen)
                raw = json.loads(path.read_text())
                raw["observation"]["ooc"]["publicState"] = {"act": 1, "floor": 4}
                path.write_text(json.dumps(raw))
                driver = Driver(client, InspectorReader(path), TraceWriter(Path(directory) / "trace"), dry_run=dry_run)
                if dry_run:
                    asyncio.run(driver.run())
                    self.assertFalse(any(tool == "choose" for tool, _ in client.calls))
                else:
                    with self.assertRaisesRegex(DriverError, "MCP action failed"):
                        asyncio.run(driver.run())
                self.assertEqual(driver.entered_shop_rooms, set())

    def test_strict_shop_navigation_rejects_ambiguous_or_nonmerchant_choices(self):
        for choices in (["shop", "buy"], ["purchase"], []):
            with self.subTest(choices=choices), tempfile.TemporaryDirectory() as directory:
                screen = {"screen_type": "SHOP_ROOM", "floor": 4,
                          "choice_list": choices, "ready_for_command": True}
                client = FakeClient(screen, ["choose", "proceed"], game_state={"act": 1})
                driver = Driver(client, InspectorReader(Path(directory) / "absent.json"),
                                TraceWriter(Path(directory) / "trace"), strict_ooc=True)
                with self.assertRaisesRegex(IntegrationFailure, "exact single shop entry"):
                    asyncio.run(driver.run())
                self.assertFalse(any(tool in {"choose", "proceed"} for tool, _ in client.calls))
                self.assertEqual(driver.entered_shop_rooms, set())

    def test_skipped_reward_is_not_reopened_and_distinct_identical_group_survives(self):
        with tempfile.TemporaryDirectory() as directory:
            parent = {"screen_type": "COMBAT_REWARD", "choice_list": ["card", "card"], "ready_for_command": True}
            card = self.screen()
            states = [parent, card, parent, card, parent, {"screen_type": "RUN_COMPLETE"}]
            command_sets = [["choose", "proceed"], ["choose", "skip"], ["choose", "proceed"],
                            ["choose", "skip"], ["choose", "proceed"], []]
            class RewardClient(FakeClient):
                def __init__(self):
                    super().__init__(parent, ["choose", "skip", "proceed"])
                    self.index = 0
                async def call(self, tool, arguments=None):
                    self.calls.append((tool, arguments or {}))
                    if tool == "get_screen_state": return states[self.index]
                    if tool == "get_available_commands": return {"available_tools": command_sets[self.index]}
                    self.index += 1
                    return {"success": True}
            client = RewardClient()
            reader = InspectorReader(Path(directory) / "latest.json", timeout=.01)
            original = reader.read_for
            async def capture(state, previous=None):
                is_card = client.index in (1, 3)
                path = ooc_inspector_file(directory, states[client.index], "OK" if is_card else "UNSUPPORTED",
                                          selectedLiveAction={"kind": "skip"})
                raw = json.loads(path.read_text())
                raw["sequence"] = raw["response"]["sequence"] = client.index + 1
                ooc = raw["observation"]["ooc"]
                ooc["screen"] = "card_reward" if is_card else "combat_reward"
                if is_card:
                    ooc["rewardIdentity"] = "a" if client.index == 1 else "b"
                else:
                    ooc["rewardOccurrences"] = [{"index": 0, "type": "CARD", "identity": "a"},
                                                {"index": 1, "type": "CARD", "identity": "b"}]
                path.write_text(json.dumps(raw))
                return await original(state, previous)
            reader.read_for = capture
            driver = Driver(client, reader, TraceWriter(Path(directory) / "trace"))
            asyncio.run(driver.run())
            self.assertEqual([(t, a) for t, a in client.calls if t in {"choose", "skip", "proceed"}],
                             [("choose", {"choice_index": 1}), ("skip", {}),
                              ("choose", {"choice_index": 2}), ("skip", {}), ("proceed", {})])
            self.assertEqual(driver.declined_rewards, {("s", "a"), ("s", "b")})
            # Reward-list indices may shift; identity, not the old index, binds a skip.
            path = ooc_inspector_file(directory, parent)
            raw = json.loads(path.read_text())
            raw["observation"]["ooc"]["rewardOccurrences"] = [
                {"index": 0, "identity": "fresh"}, {"index": 1, "identity": "a"}]
            path.write_text(json.dumps(raw))
            action, _ = driver.fallback_action(parent, {}, build_legal_actions(parent, ["choose", "proceed"]),
                                                InspectorSnapshot.load(path))
            self.assertEqual(action.mcp_arguments, {"choice_index": 1})

    def test_skip_is_not_recorded_on_dry_run_or_failed_call(self):
        for dry_run in (True, False):
            with self.subTest(dry_run=dry_run), tempfile.TemporaryDirectory() as directory:
                driver, client, path = self.make(directory, selectedLiveAction={"kind": "skip"})
                raw = json.loads(path.read_text())
                raw["observation"]["ooc"]["rewardIdentity"] = "reward-a"
                path.write_text(json.dumps(raw))
                driver.dry_run = dry_run
                original = client.call
                async def call(tool, arguments=None):
                    if tool == "skip": return {"success": False, "error": "fixture"}
                    return await original(tool, arguments)
                client.call = call
                if dry_run: asyncio.run(driver.run())
                else:
                    with self.assertRaisesRegex(DriverError, "MCP action failed"):
                        asyncio.run(driver.run())
                self.assertFalse(driver.declined_rewards)
                self.assertFalse(driver.ooc_actions_seen)

    def test_repeated_ooc_state_action_stops_before_second_mutation(self):
        with tempfile.TemporaryDirectory() as directory:
            driver, client, path = self.make(directory)
            asyncio.run(driver.step(0))
            # A round trip returns to the original screen with a fresh observation.
            client.states = [self.screen()]
            raw = json.loads(path.read_text())
            raw["sequence"] = raw["response"]["sequence"] = 2
            path.write_text(json.dumps(raw))
            driver.max_steps = None
            with self.assertRaisesRegex(DriverError, "repeated OOC state/action cycle"):
                asyncio.run(driver.run())
            self.assertEqual(sum(tool == "choose" for tool, _ in client.calls), 1)
            packet = json.loads(driver.failure_path.read_text())
            self.assertNotIn("executed_mcp_tool", packet["decision"])
            self.assertEqual(packet["summary"]["outcome"], "error")

    def test_failure_reproduction_preserves_endpoint_policy_and_strict_flags(self):
        from contextlib import asynccontextmanager, redirect_stderr
        from unittest.mock import patch
        import io
        import shlex
        with tempfile.TemporaryDirectory() as directory:
            _, client, original = self.make(directory, "UNSUPPORTED")
            path = Path(directory) / "inspector snapshot's $(literal).json"
            original.rename(path)
            endpoint = "http://127.0.0.1:8181/mcp?mode=debug&name=two words"
            @asynccontextmanager
            async def connection(url):
                self.assertEqual(url, endpoint)
                yield client
            trace = str(Path(directory) / "failure-trace")
            with patch("tools.live_game_driver.connected_mcp", connection), redirect_stderr(io.StringIO()):
                code = main(["--mcp-url", endpoint, "--inspector", str(path), "--trace", trace,
                             "--inspector-timeout", "1.25", "--max-steps", "7", "--continue-run",
                             "--strict-ooc", "--strict-silver", "--ooc-policy", "v4_q"])
            self.assertEqual(code, 2)
            packet = json.loads(Path(trace + ".failure.json").read_text())
            command = packet["reproduction_command"]
            tokens = shlex.split(command)
            for flag, expected in (("--mcp-url", endpoint), ("--inspector", str(path)),
                                   ("--inspector-timeout", "1.25"), ("--max-steps", "7"),
                                   ("--ooc-policy", "v4_q")):
                self.assertEqual(tokens[tokens.index(flag) + 1], expected)
            for flag in ("--continue-run", "--run-until-error", "--strict-ooc", "--strict-silver"):
                self.assertIn(flag, tokens)
            self.assertNotIn("--new-run", tokens)
            self.assertIn(shlex.quote(str(path)), command)
            self.assertFalse(any(tool in {"choose", "skip"} for tool, _ in client.calls))

    def test_strict_modes_are_the_default_and_can_be_turned_off(self):
        from unittest.mock import patch
        seen = []
        def capture(coroutine):
            seen.append(coroutine.cr_frame.f_locals["args"])
            coroutine.close()
            return 0
        with patch("tools.live_game_driver.asyncio.run", capture):
            main([])
            main(["--no-strict-ooc", "--no-strict-silver"])
        self.assertEqual([(a.strict_ooc, a.strict_silver) for a in seen], [(True, True), (False, False)])

    def test_process_failure_returns_nonzero_and_packet(self):
        from contextlib import asynccontextmanager, redirect_stderr
        from unittest.mock import patch
        import io
        with tempfile.TemporaryDirectory() as directory:
            driver, client, path = self.make(directory)
            raw = json.loads(path.read_text())
            raw["observation"]["ooc"]["mcpState"]["choice_list"] = ["stale"]
            path.write_text(json.dumps(raw))
            @asynccontextmanager
            async def connection(url):
                yield client
            stderr = io.StringIO()
            trace = str(Path(directory) / "process-trace")
            with patch("tools.live_game_driver.connected_mcp", connection), redirect_stderr(stderr):
                code = main(["--inspector", str(path), "--trace", trace, "--inspector-timeout", ".001", "--max-steps", "1"])
            self.assertNotEqual(code, 0)
            self.assertTrue(Path(trace + ".failure.json").exists())
            self.assertIn("LIVE_DRIVER_ERROR type=DriverError step=0", stderr.getvalue())
            self.assertFalse(any(tool in {"choose", "skip"} for tool, _ in client.calls))


if __name__ == "__main__":
    unittest.main()
