import asyncio
import gzip
import json
import tempfile
import unittest
from pathlib import Path

from tests.live_game_driver_fixtures import FakeClient, combat_screen, inspector_file, ooc_inspector_file
from tools.live_game_actions import (
    CandidateEnumerationError, DriverError, IntegrationFailure, LegalAction, build_legal_actions,
    choose_deterministic_action, map_silver_action, normalize_game_state, state_identity, transition_identity,
    _is_combat, card_reward_reveal_action, boss_completion_proceed_action, victory_dialogue_action,
    hand_selection_transaction, grid_selection_transaction, _pile_display_only_change, _is_wheel_spin,
    _is_combat_end_turn, _is_smoke_bomb_use,
)
from tools.live_game_driver import Driver, main
from tools.live_game_inspector import InspectorSnapshot, InspectorReader, TraceWriter


class LiveGameDriverTest(unittest.TestCase):
    def test_transition_timeout_is_forwarded_and_preserved_for_reproduction(self):
        from contextlib import asynccontextmanager
        from unittest.mock import patch
        @asynccontextmanager
        async def connection(url):
            yield FakeClient({"screen_type": "GAME_OVER", "screen_state": {"victory": False}}, [])
        with tempfile.TemporaryDirectory() as directory, \
                patch("tools.live_game_driver.connected_mcp", connection), \
                patch("tools.live_game_driver.Driver", wraps=Driver) as factory:
            self.assertEqual(main(["--transition-timeout", "45", "--trace", str(Path(directory)/"trace")]), 0)
            self.assertEqual(factory.call_args.kwargs["poll_timeout"], 45)
            self.assertIn("--transition-timeout 45.0", factory.call_args.kwargs["reproduction_command"])

    def test_transition_timeout_rejects_unbounded_or_nonpositive_budgets(self):
        import contextlib, io
        for value in ("0", "-1", "nan", "inf"):
            with self.subTest(value=value), contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit) as error:
                    main(["--transition-timeout", value])
                self.assertEqual(error.exception.code, 2)

    def test_inspector_reader_waits_for_delayed_matching_response(self):
        async def delayed_write(path):
            await asyncio.sleep(0.02)
            path.write_text(json.dumps({"session": "s", "sequence": 1, "observationHash": "h",
                                        "observation": {"boundary": "combat", "combat": {
                                            "hand": [{"uuid": "strike-1"}],
                                            "monsters": [{"id": "Cultist", "hp": 20}]}},
                                        "response": {"ready": True, "session": "s", "sequence": 1,
                                                      "observationHash": "h", "advisor": {"evaluators": [
                                                          {"id": "silver_player_decision_v2", "status": "UNSUPPORTED",
                                                           "reason": "delayed-test"}]}}}))

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "latest.json"
            async def exercise():
                writer = asyncio.create_task(delayed_write(path))
                snapshot = await InspectorReader(path, timeout=0.2, poll_interval=0.001).read_for(
                    {"screen_type": "NONE", "room_phase": "COMBAT",
                     "hand": [{"uuid": "strike-1"}],
                     "monsters": [{"id": "Cultist", "current_hp": 20}]})
                await writer
                return snapshot

            snapshot = asyncio.run(exercise())
            self.assertEqual((snapshot.session, snapshot.sequence, snapshot.observation_hash), ("s", 1, "h"))

    def test_duplicate_cards_preserve_uuid_and_single_target(self):
        actions = [a for a in build_legal_actions(combat_screen(), ["play_card"])
                   if a.semantic.get("card_uuid", "").startswith("strike-")]
        self.assertEqual([a.mcp_arguments for a in actions], [{"card_index": 1, "target_index": 1}, {"card_index": 2, "target_index": 1}])
        self.assertEqual(choose_deterministic_action(combat_screen(), actions).semantic["card_uuid"], "strike-1")

    def test_nested_game_state_potions_are_candidates(self):
        nested = {"ready_for_command": True, "in_game": True, "game_state": {
            "potions": [{"id": "Fire Potion", "requires_target": True, "can_use": True}],
            "combat_state": {"monsters": [{"id": "Cultist", "current_hp": 10}]}}}
        self.assertEqual(normalize_game_state(nested)["potions"][0]["id"], "Fire Potion")
        actions = build_legal_actions({"screen_type": "NONE", "room_phase": "COMBAT"}, ["use_potion"], nested)
        self.assertEqual(actions[0].mcp_arguments, {"potion_slot": 1, "target_index": 1})

    def test_potion_candidates_require_advertised_legality(self):
        screen = {"screen_type": "NONE", "room_phase": "COMBAT", "potions": [
            {"id": "Block Potion", "can_discard": True},
            {"id": "Dexterity Potion", "can_use": True},
        ], "monsters": [{"name": "Cultist", "current_hp": 10}]}
        self.assertEqual([a.mcp_arguments for a in build_legal_actions(screen, ["use_potion"])], [{"potion_slot": 2}])
        self.assertEqual([a.mcp_arguments for a in build_legal_actions(screen, ["discard_potion"])], [{"potion_slot": 1}])

    def test_discard_targeted_potion_never_requires_a_monster(self):
        for monsters in ([], [{"id": "Cultist", "current_hp": 20}]):
            screen = {"screen_type": "COMBAT_REWARD", "potions": [
                {"id": "Fire Potion", "can_discard": True, "requires_target": True}],
                "monsters": monsters}
            actions = build_legal_actions(screen, ["discard_potion"])
            self.assertEqual([a.mcp_arguments for a in actions], [{"potion_slot": 1}])

    def test_hand_selection_transaction_preserves_uuid_order_and_stops_on_drift(self):
        import itertools
        contracts = (("FORETHOUGHT", "unique.ForethoughtAction", 99),
                     ("GAMBLE", "unique.GamblingChipAction", 99),
                     ("EXHAUST_MANY", "common.ExhaustAction", 3),
                     ("EXHAUST_MANY", "common.ExhaustAction", 5),
                     ("EXHAUST_MANY", "common.ExhaustAction", 99))
        for selected, (task, owner, count) in itertools.product(([], ["a", "c"], ["a", "b", "c"], list("abcde")), contracts):
            if len(selected) > count:
                continue
            for drift in (False, True):
                if not selected and drift:
                    continue
                with self.subTest(task=task, count=count, selected=selected, drift=drift), tempfile.TemporaryDirectory() as directory:
                    cards = [{"uuid": uuid, "id": "Strike_R"} for uuid in ("a", "b", "c", "d", "e")]
                    screen = dict(screen_type="HAND_SELECT", room_phase="COMBAT", ready_for_command=True,
                                  can_proceed=True, hand=list(cards), choice_list=["Strike"]*5,
                                  screen_state=dict(hand=list(cards), selected=[], max_cards=count, can_pick_zero=True))
                    observation = dict(combat=dict(hand=cards, cardSelect=dict(
                        task=task, origin="HAND_SELECT", canPickAnyNumber=True, canPickZero=True,
                        pickCount=count, selectedCount=0, selectedBits=0,
                        actionClass="com.megacrit.cardcrawl.actions." + owner,
                        liveChoices=[dict(uuid=c["uuid"], choiceIndex=i+1) for i,c in enumerate(cards)])))
                    action = hand_selection_transaction(dict(kind="card_select",cardUuids=selected), observation, screen)
                    class SelectingClient(FakeClient):
                        async def call(self, tool, arguments=None):
                            if tool == "choose":
                                self.calls.append((tool, arguments))
                                current = self.states[0]
                                index = arguments["choice_index"]-1
                                card = current["hand"].pop(index)
                                current["screen_state"]["hand"] = list(current["hand"])
                                current["screen_state"]["selected"].append(card)
                                current["choice_list"].pop(index)
                                if len(current["screen_state"]["selected"]) == count:
                                    current["choice_list"] = []
                                if drift:
                                    current["screen_state"]["selected"][0] = {"uuid": "unexpected"}
                                return {"success": True}
                            return await super().call(tool,arguments)
                    client = SelectingClient(screen,["choose","confirm","select_cards"])
                    driver = Driver(client,InspectorReader(inspector_file(directory)),TraceWriter(Path(directory)/"trace"))
                    async def exercise():
                        # A ready snapshot is owned by the caller, not the MCP response object.
                        import copy
                        first = copy.deepcopy(screen)
                        return await driver.execute_hand_selection_transaction(action,first,
                            {"tools":["choose","confirm"]},{})
                    if drift:
                        with self.assertRaises(IntegrationFailure):
                            asyncio.run(exercise())
                        self.assertFalse(any(tool=="confirm" for tool,_ in client.calls))
                    else:
                        asyncio.run(exercise())
                        calls=[(tool,args) for tool,args in client.calls if tool in {"choose","confirm","select_cards"}]
                        remaining=list("abcde")
                        expected=[]
                        for uuid in selected:
                            index=remaining.index(uuid)
                            expected.append(("choose",{"choice_index":index+1}))
                            remaining.pop(index)
                        self.assertEqual(calls,expected+[("confirm",{})])
                        self.assertEqual([card["uuid"] for card in client.states[0]["screen_state"]["selected"]],selected)
                    for bad in (["c","a"],["a","a"],["absent"]):
                        with self.assertRaises(IntegrationFailure):
                            hand_selection_transaction(dict(kind="card_select",cardUuids=bad),observation,screen)

    def test_hand_selection_transaction_rejects_wrong_owner_partial_or_excess_picks(self):
        import copy
        cards = [{"uuid": str(i), "id": "Strike_R"} for i in range(5)]
        screen = dict(screen_type="HAND_SELECT", room_phase="COMBAT", hand=cards, choice_list=["Strike"]*5,
                      screen_state=dict(hand=cards, selected=[], max_cards=3, can_pick_zero=True))
        selection = dict(task="EXHAUST_MANY", origin="HAND_SELECT", canPickAnyNumber=True, canPickZero=True,
                         pickCount=3, selectedCount=0, selectedBits=0,
                         actionClass="com.megacrit.cardcrawl.actions.common.ExhaustAction",
                         liveChoices=[dict(uuid=c["uuid"], choiceIndex=i+1) for i,c in enumerate(cards)])
        observation = dict(combat=dict(hand=cards, cardSelect=selection))
        wanted = dict(kind="card_select", cardUuids=["0", "2", "4"])
        hand_selection_transaction(wanted, observation, screen)
        source_owned = copy.deepcopy(observation)
        source_owned["combat"]["cardSelect"]["continuation"] = "source_card_actions"
        source_owned["combat"]["pendingActionQueue"] = [{"kind": 12, "amount": 0, "status": 0, "sourceMonster": False}]
        source_owned["combat"]["pendingCardQueue"] = []
        hand_selection_transaction(wanted, source_owned, screen)
        for field, value in (("pendingActionQueue", []), ("pendingActionQueue", None),
                             ("pendingCardQueue", None)):
            with self.subTest(queue=field, value=value), self.assertRaises(IntegrationFailure):
                changed = copy.deepcopy(source_owned)
                changed["combat"][field] = value
                hand_selection_transaction(wanted, changed, screen)
        for field, value in (("actionClass", "com.megacrit.cardcrawl.actions.unique.GamblingChipAction"),
                             ("selectedCount", 1), ("selectedBits", False), ("pickCount", 4),
                             ("canPickZero", False), ("canPickAnyNumber", False)):
            with self.subTest(field=field), self.assertRaises(IntegrationFailure):
                changed = copy.deepcopy(observation)
                changed["combat"]["cardSelect"][field] = value
                hand_selection_transaction(wanted, changed, screen)
        with self.assertRaises(IntegrationFailure):
            hand_selection_transaction(dict(kind="card_select",cardUuids=["0","1","2","3"]), observation, screen)
        screen["screen_state"]["max_cards"] = 5
        with self.assertRaises(IntegrationFailure):
            hand_selection_transaction(wanted, observation, screen)

    def test_liquid_memories_grid_pair_preserves_order_and_stops_on_drift(self):
        import copy
        for wanted in (["a", "c"], ["c", "a"]):
            for drift in (None, "selected", "cards", "limit", "closed", "command"):
                with self.subTest(wanted=wanted, drift=drift), tempfile.TemporaryDirectory() as directory:
                    cards = [{"uuid": uuid, "id": "Strike_R"} for uuid in ("c", "a", "b")]
                    screen = dict(screen_type="GRID", room_phase="COMBAT", ready_for_command=True,
                                  choice_list=["Strike"]*3, can_proceed=False,
                                  screen_state=dict(cards=cards, selected_cards=[], num_cards=2,
                                      any_number=False, for_upgrade=False, for_transform=False, for_purge=False, confirm_up=False))
                    selection = dict(task="LIQUID_MEMORIES_POTION", origin="GRID",
                                     actionClass="com.megacrit.cardcrawl.actions.common.BetterDiscardPileToHandAction",
                                     pickCount=2, selectedCount=0, selectedBits=0, canPickZero=False,
                                     canPickAnyNumber=False, setCostToZero=True, newCost=0, optional=False, continuation="none",
                                     liveChoices=[dict(uuid=c["uuid"],choiceIndex=i+1) for i,c in enumerate(cards)])
                    observation = dict(combat=dict(discard=list(reversed(cards)),cardSelect=selection))
                    if wanted[0] == "c":
                        selection["continuation"]="public_actions"
                        observation["combat"]["pendingActionQueue"]=[dict(kind="DRAW",amount=1)]
                    action = grid_selection_transaction(dict(kind="grid_card_select",cardUuids=wanted),observation,screen)
                    class SelectingGridClient(FakeClient):
                        async def call(self, tool, arguments=None):
                            if tool == "choose":
                                self.calls.append((tool,arguments))
                                current = self.states[0]
                                state = current["screen_state"]
                                state["selected_cards"].append(state["cards"][arguments["choice_index"]-1])
                                if len(state["selected_cards"]) == 2:
                                    current["screen_type"] = "NONE"
                                elif drift == "selected": state["selected_cards"] = [{"uuid":"unexpected"}]
                                elif drift == "cards": state["cards"] = list(reversed(state["cards"]))
                                elif drift == "limit": state["num_cards"] = 1
                                elif drift == "closed": current["screen_type"] = "NONE"
                                elif drift == "command": self.commands = []
                                return {"success":True}
                            return await super().call(tool,arguments)
                    client = SelectingGridClient(copy.deepcopy(screen),["choose"])
                    driver = Driver(client,InspectorReader(inspector_file(directory)),TraceWriter(Path(directory)/"trace"))
                    async def exercise():
                        return await driver.execute_grid_selection_transaction(action,copy.deepcopy(screen),{"tools":["choose"]},{})
                    if drift:
                        with self.assertRaises(DriverError): asyncio.run(exercise())
                        self.assertEqual(len([c for c in client.calls if c[0]=="choose"]),1)
                    else:
                        asyncio.run(exercise())
                        self.assertEqual([c for c in client.calls if c[0] in {"choose","confirm","proceed"}],
                                         [("choose",{"choice_index":"cab".index(uuid)+1}) for uuid in wanted])
                    for bad in (["a"],["a","a"],["a","absent"],[]):
                        with self.assertRaises(IntegrationFailure):
                            grid_selection_transaction(dict(kind="grid_card_select",cardUuids=bad),observation,screen)
                    for key,bad in (("actionClass","unknown"),("pickCount",1),("selectedCount",1),
                                    ("optional",True),("newCost",1),("continuation","end_turn")):
                        changed=copy.deepcopy(observation);changed["combat"]["cardSelect"][key]=bad
                        with self.assertRaises(IntegrationFailure):
                            grid_selection_transaction(dict(kind="grid_card_select",cardUuids=wanted),changed,screen)

    def test_start_game_requires_character_and_none_is_not_combat(self):
        with self.assertRaises(CandidateEnumerationError):
            build_legal_actions({"screen_type": "MAIN_MENU"}, ["start_game"])
        self.assertEqual(build_legal_actions({"screen_type": "MAIN_MENU", "character": "IRONCLAD"}, ["start_game"])[0].mcp_arguments,
                         {"character": "IRONCLAD"})
        self.assertFalse(_is_combat({"screen_type": "NONE"}))
        self.assertTrue(_is_combat({"screen_type": "NONE", "room_phase": "COMBAT"}))

    def test_selected_live_action_maps_duplicate_uuid(self):
        actions = build_legal_actions(combat_screen(), ["play_card"])
        self.assertEqual(map_silver_action({"kind": "card", "cardUuid": "strike-2", "targetIndex": 1}, actions).mcp_arguments,
                         {"card_index": 2, "target_index": 1})
        with self.assertRaises(IntegrationFailure):
            map_silver_action({"kind": "card", "cardUuid": "wrong", "targetIndex": 1}, actions)

    def test_untargeted_potion_listed_per_monster_maps_once(self):
        # MCP lists Explosive Potion once per monster although it has no target.
        screen = {"screen_type": "NONE", "room_phase": "COMBAT", "potions": [
            {"id": "Fire Potion", "can_use": True, "requires_target": True},
            {"id": "Explosive Potion", "can_use": True, "requires_target": True}],
            "monsters": [{"id": "FuzzyLouseNormal", "current_hp": 10}, {"id": "FuzzyLouseDefensive", "current_hp": 12}]}
        actions = build_legal_actions(screen, ["use_potion"])
        chosen = map_silver_action({"kind": "potion", "potionSlot": 2, "discard": False}, actions)
        self.assertEqual(chosen.mcp_arguments, {"potion_slot": 2, "target_index": 1})
        self.assertEqual(map_silver_action({"kind": "potion", "potionSlot": 1, "discard": False, "targetIndex": 2},
                                           actions).mcp_arguments, {"potion_slot": 1, "target_index": 2})

    def test_selected_live_action_ambiguous_and_label_only_fail(self):
        candidates = [LegalAction("a0", "same", "play_card", {}, {"kind": "card", "card_uuid": "x"}),
                      LegalAction("a1", "same", "play_card", {}, {"kind": "card", "card_uuid": "x"})]
        with self.assertRaises(IntegrationFailure):
            map_silver_action({"kind": "card", "cardUuid": "x"}, candidates)
        with self.assertRaises(IntegrationFailure):
            map_silver_action("same", candidates)

    def test_silver_ok_does_not_fallback_when_mapping_missing(self):
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient(combat_screen(session="s", sequence=1, observationHash="h"), ["play_card"])
            path = inspector_file(directory, "OK", selectedAction="diagnostic-only")
            driver = Driver(client, InspectorReader(path, timeout=.01), TraceWriter(Path(directory) / "trace"), dry_run=True)
            with self.assertRaises(IntegrationFailure):
                asyncio.run(driver.step(0))
            self.assertFalse(any(call[0] == "play_card" for call in client.calls))

    def test_unsupported_combat_chooses_first_card_then_end_turn(self):
        cards = build_legal_actions(combat_screen(), ["play_card", "end_turn"])
        self.assertEqual(choose_deterministic_action(combat_screen(), cards).mcp_tool, "play_card")
        self.assertEqual(choose_deterministic_action(combat_screen(hand=[]), build_legal_actions(combat_screen(hand=[]), ["play_card", "end_turn"])).mcp_tool, "end_turn")

    def test_strict_unsupported_stops_before_mutation(self):
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient(combat_screen(), ["play_card"])
            driver = Driver(client, InspectorReader(inspector_file(directory), timeout=.01), TraceWriter(Path(directory) / "trace"), strict_silver=True, dry_run=False)
            with self.assertRaises(DriverError):
                asyncio.run(driver.step(0))
            self.assertFalse(any(call[0] == "play_card" for call in client.calls))

    def test_unknown_hand_selection_in_monster_and_event_combat_falls_back_once(self):
        fixture = Path(__file__).parent / "fixtures/live_combat_boundaries/fresh-a0.jsonl.failure.json.gz"
        with gzip.open(fixture, "rt") as stream:
            recorded_screen = json.load(stream)["screen"]
        for room_type in ("MonsterRoom", "EventRoom"):
            with self.subTest(room_type=room_type), tempfile.TemporaryDirectory() as directory:
                screen = {**recorded_screen, "room_type": room_type}
                self.assertTrue(screen["screen_state"]["can_pick_zero"])
                client = FakeClient(screen, ["choose", "confirm"])
                path = inspector_file(directory, reason="silver_unmapped_selection_task")
                raw = json.loads(path.read_text())
                raw["observation"]["combat"] = {"hand": screen["hand"], "cardSelect": {
                    "task": "", "canPickZero": True}}
                path.write_text(json.dumps(raw))
                trace = Path(directory) / "trace"
                driver = Driver(client, InspectorReader(path), TraceWriter(trace), max_steps=1)
                asyncio.run(driver.run())
                self.assertEqual([(tool, args) for tool, args in client.calls
                                  if tool in {"choose", "confirm"}], [("choose", {"choice_index": 1})])
                self.assertEqual(driver.counters["silver_unsupported"], 1)
                self.assertEqual(driver.counters["deterministic_fallback_combat"], 1)
                self.assertEqual(driver.counters["ooc_v4_unsupported"], 0)
                row = json.loads(trace.read_text().splitlines()[0])
                self.assertEqual(row["inspector_boundary"], "combat")
                self.assertEqual(row["fallback_reason"], "silver_unsupported:silver_unmapped_selection_task")

    def test_parity_trace_records_observation_rng_and_post_screen(self):
        fixture = Path(__file__).parent / "fixtures/live_combat_boundaries/fresh-a0.jsonl.failure.json.gz"
        with gzip.open(fixture, "rt") as stream:
            screen = {**json.load(stream)["screen"], "room_type": "MonsterRoom"}
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient(screen, ["choose", "confirm"])
            path = inspector_file(directory, reason="silver_unmapped_selection_task", tree={"nodes": [1, 2]})
            raw = json.loads(path.read_text())
            raw["observation"]["combat"] = {"hand": screen["hand"], "cardSelect": {"task": "", "canPickZero": True}}
            raw["debugRng"] = {"schema": "sts_java_rng_v1", "available": True, "streams": {}, "drawPileUuids": []}
            path.write_text(json.dumps(raw))
            trace = Path(directory) / "trace"
            driver = Driver(client, InspectorReader(path), TraceWriter(trace), max_steps=1, parity_trace=True)
            asyncio.run(driver.run())
            row = json.loads(trace.read_text().splitlines()[0])
            self.assertEqual(row["live_observation"], raw["observation"])
            self.assertEqual(row["preRng"], raw["debugRng"])
            self.assertEqual(set(row["post_screen_kind"]), {"combat", "terminal", "outcome", "screen_type"})
            self.assertNotIn("tree", row["silver_evaluator"])
            self.assertEqual(row["silver_evaluator"]["reason"], "silver_unmapped_selection_task")

    def test_policy_is_deterministic(self):
        screen = {"screen_type": "CARD_REWARD", "choice_list": ["Bash"], "ready_for_command": True}
        actions = build_legal_actions(screen, ["proceed", "choose"])
        self.assertEqual(choose_deterministic_action(screen, actions).id, choose_deterministic_action(screen, actions).id)

    def test_reward_collects_before_proceed(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Gold"], "ready_for_command": True}
        actions = build_legal_actions(screen, ["proceed", "choose"])
        self.assertEqual(choose_deterministic_action(screen, actions).mcp_tool, "choose")

    def test_card_reveal_waits_for_parent_rewards(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Gold", "Anchor", "Card"],
                  "ready_for_command": True}
        game = {"screen_state": {"rewards": [
            {"reward_type": "GOLD"}, {"reward_type": "RELIC"}, {"reward_type": "CARD"}]}}
        candidates = build_legal_actions(screen, ["choose"])
        self.assertIsNone(card_reward_reveal_action(screen, game, candidates))
        without_gold = [candidate for candidate in candidates if candidate.mcp_arguments != {"choice_index": 1}]
        self.assertEqual(card_reward_reveal_action(screen, game, without_gold).mcp_arguments,
                         {"choice_index": 3})
        card_only = [candidate for candidate in candidates if candidate.mcp_arguments == {"choice_index": 3}]
        self.assertEqual(card_reward_reveal_action(screen, game, card_only).mcp_arguments,
                         {"choice_index": 3})

    def test_full_belt_card_reveal_preserves_parent_potion(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Speed Potion", "Card"], "ready_for_command": True}
        game = {"screen_state": {"rewards": [{"reward_type": "POTION"}, {"reward_type": "CARD"}]},
                "potions": [{"id": "Fire Potion", "can_discard": True}] * 3}
        candidates = build_legal_actions(screen, ["choose", "discard_potion"], game)
        self.assertEqual(card_reward_reveal_action(screen, game, candidates).mcp_arguments, {"choice_index": 2})
        game["potions"][0] = {"id": "Potion Slot"}
        self.assertIsNone(card_reward_reveal_action(screen, game, candidates))
        game.pop("potions")
        self.assertIsNone(card_reward_reveal_action(screen, game, candidates))
        game["potions"] = [{"id": "Potion Slot"}] * 3
        game["relics"] = [{"id": "Sozu"}]
        self.assertEqual(card_reward_reveal_action(screen, game, candidates).mcp_arguments, {"choice_index": 2})
        game.pop("relics")
        game["potions"] = [{"id": "Potion Slot"}, {"id": "Fire Potion"}, {"id": "Fire Potion"}]
        game["screen_state"]["rewards"].insert(1, {"reward_type": "POTION"})
        screen["choice_list"] = ["Speed Potion", "Weak Potion", "Card"]
        candidates = build_legal_actions(screen, ["choose"], game)
        self.assertEqual(card_reward_reveal_action(screen, game, candidates).mcp_arguments, {"choice_index": 3})

    def test_card_reveal_breaks_public_relic_potion_ordering_deadlock(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Preserved Insect", "Fairy in a Bottle", "card"],
                  "ready_for_command": True}
        game = {"screen_state": {"rewards": [{"reward_type": "RELIC"}, {"reward_type": "POTION"}, {"reward_type": "CARD"}]},
                "potions": [{"id": "Potion Slot"}] * 3}
        candidates = build_legal_actions(screen, ["choose", "proceed"], game)
        self.assertEqual(card_reward_reveal_action(screen, game, candidates).mcp_arguments, {"choice_index": 3})
        # Without the relic, the existing qualified forced-potion path applies.
        without_relic = [c for c in candidates if c.mcp_arguments != {"choice_index": 1}]
        self.assertIsNone(card_reward_reveal_action(screen, game, without_relic))
        game.pop("potions")
        self.assertIsNone(card_reward_reveal_action(screen, game, candidates))

    def test_multiple_card_groups_reveal_first_undeclined_physical_occurrence(self):
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Gold", "Card", "Card", "Card"],
                  "ready_for_command": True}
        game = {"screen_state": {"rewards": [{"reward_type": kind} for kind in ("GOLD","CARD","CARD","CARD")]}}
        candidates = build_legal_actions(screen, ["choose", "proceed"])
        self.assertIsNone(card_reward_reveal_action(screen, game, candidates))
        remaining = [c for c in candidates if c.mcp_arguments.get("choice_index") != 1]
        for index in (2, 3, 4):
            self.assertEqual(card_reward_reveal_action(screen, game, remaining).mcp_arguments, {"choice_index": index})
            remaining = [c for c in remaining if c.mcp_arguments.get("choice_index") != index]
        self.assertIsNone(card_reward_reveal_action(screen, game, remaining))

    def test_strict_declined_card_returns_to_parent_potion_decision(self):
        with tempfile.TemporaryDirectory() as directory:
            screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Speed Potion", "Card"], "ready_for_command": True}
            game = {"screen_state": {"rewards": [{"reward_type": "POTION"}, {"reward_type": "CARD"}]},
                    "potions": [{"id": "Fire Potion", "can_discard": True}] * 3}
            client = FakeClient(screen, ["choose", "discard_potion"], game_state=game)
            path = ooc_inspector_file(directory, screen, "OK", selectedLiveAction={"kind": "discard_potion", "potionSlot": 1})
            raw = json.loads(path.read_text())
            raw["observation"]["ooc"]["screen"] = "combat_reward"
            raw["observation"]["ooc"]["rewardOccurrences"] = [{"index": 0, "type": "POTION", "identity": "p1"},
                                                               {"index": 1, "type": "CARD", "identity": "c1"}]
            path.write_text(json.dumps(raw))
            driver = Driver(client, InspectorReader(path, timeout=.01, poll_interval=.001),
                            TraceWriter(Path(directory) / "trace"), max_steps=1, strict_ooc=True)
            driver.declined_rewards.add(("s", "c1"))
            asyncio.run(driver.run())
            self.assertIn(("discard_potion", {"potion_slot": 1}), client.calls)
            self.assertFalse(any(tool == "choose" for tool, _ in client.calls))

    def test_out_of_combat_discard_is_executable_though_unadvertised(self):
        # MCPTheSpire never lists discard_potion, yet executes it out of combat.
        game = {"potions": [{"id": "FairyPotion", "can_discard": True}, {"id": "Potion Slot"}]}
        commands = {"available_tools": [{"tool": "choose"}, {"tool": "proceed"}], "room_phase": "COMPLETE"}
        screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Blood Potion"], "ready_for_command": True}
        self.assertEqual([a.mcp_arguments for a in build_legal_actions(screen, commands, game)
                          if a.mcp_tool == "discard_potion"], [{"potion_slot": 1}])
        self.assertNotIn("discard_potion", [a.mcp_tool for a in build_legal_actions(
            screen, {**commands, "room_phase": "COMBAT"}, game)])
        self.assertNotIn("discard_potion", [a.mcp_tool for a in build_legal_actions(
            screen, {key: value for key, value in commands.items() if key != "room_phase"}, game)])
        shop = {"screen_type": "SHOP_SCREEN", "ready_for_command": True}
        self.assertIn("discard_potion", [a.mcp_tool for a in build_legal_actions(shop, commands, game)])
        game["potions"][0]["can_discard"] = False
        self.assertNotIn("discard_potion", [a.mcp_tool for a in build_legal_actions(screen, commands, game)])

    def test_in_combat_discard_before_entropic_brew_maps(self):
        # Seed 111194466 floor 11: Silver chose "Discard Swift Potion" ahead
        # of Entropic Brew; MCP executes the discard but never lists it.
        import os
        from unittest import mock
        game = {"potions": [{"id": "Swift Potion", "can_use": True, "can_discard": True},
                            {"id": "EntropicBrew", "can_use": True, "can_discard": True}]}
        screen = combat_screen()
        commands = {"available_tools": [{"tool": "play_card"}, {"tool": "use_potion"}, {"tool": "end_turn"}],
                    "room_phase": "COMBAT"}
        selected = {"discard": True, "kind": "potion", "potionSlot": 1}
        actions = build_legal_actions(screen, commands, game)
        chosen = map_silver_action(selected, actions)
        self.assertEqual((chosen.mcp_tool, chosen.mcp_arguments), ("discard_potion", {"potion_slot": 1}))
        self.assertEqual(map_silver_action({**selected, "discard": False}, actions).mcp_tool, "use_potion")
        self.assertNotEqual(choose_deterministic_action(screen, actions).mcp_tool, "discard_potion")
        # Without an advertised use_potion (e.g. a screen up) the surface stays exact.
        self.assertNotIn("discard_potion", [a.mcp_tool for a in build_legal_actions(
            screen, {**commands, "available_tools": [{"tool": "end_turn"}]}, game)])
        with mock.patch.dict(os.environ, {"STS_LIVE_COMBAT_POTION_DISCARD": "0"}):
            with self.assertRaises(IntegrationFailure):
                map_silver_action(selected, build_legal_actions(screen, commands, game))

    def test_unadvertised_discard_leaves_single_action_navigators_alone(self):
        fairy = [{"id": "FairyPotion", "can_discard": True}]
        boss = {"screen_type": "COMPLETE", "screen_name": "NONE", "room_type": "MonsterRoomBoss",
                "room_phase": "COMPLETE", "ready_for_command": True, "in_game": True,
                "is_screen_up": False, "can_cancel": False, "can_proceed": True,
                "current_hp": 33, "floor": 50}
        game = {"act": 3, "floor": 50, "current_hp": 33, "potions": fairy}
        candidates = build_legal_actions(boss, {"available_tools": [{"tool": "proceed"}],
                                                "room_phase": "COMPLETE"}, game)
        self.assertIsNotNone(boss_completion_proceed_action(boss, game, candidates))
        story = {"screen_type": "EVENT", "room_type": "VictoryRoom", "room_phase": "EVENT",
                 "ready_for_command": True, "in_game": True, "can_cancel": False, "can_proceed": False,
                 "floor": 51, "choice_list": ["[Continue]"], "screen_state": {"event_id": "Spire Heart",
                 "options": [{"choice_index": 0, "disabled": False}]}}
        game = {"act": 3, "floor": 51, "ascension_level": 0, "potions": fairy}
        candidates = build_legal_actions(story, {"available_tools": [{"tool": "choose"}],
                                                 "room_phase": "EVENT"}, game)
        self.assertIsNotNone(victory_dialogue_action(story, game, candidates))

    def test_strict_full_belt_reward_discards_without_advertised_command(self):
        with tempfile.TemporaryDirectory() as directory:
            screen = {"screen_type": "COMBAT_REWARD", "choice_list": ["Blood Potion"], "ready_for_command": True}
            game = {"screen_state": {"rewards": [{"reward_type": "POTION"}]},
                    "potions": [{"id": "FairyPotion", "can_discard": True}] * 2}
            client = FakeClient(screen, ["choose", "proceed"], game_state=game, room_phase="COMPLETE",
                                unadvertised=["discard_potion"])
            path = ooc_inspector_file(directory, screen, "OK", selectedLiveAction={"kind": "discard_potion", "potionSlot": 1})
            raw = json.loads(path.read_text())
            raw["observation"]["ooc"]["screen"] = "combat_reward"
            raw["observation"]["ooc"]["rewardOccurrences"] = [{"index": 0, "type": "POTION", "identity": "p1"}]
            path.write_text(json.dumps(raw))
            driver = Driver(client, InspectorReader(path, timeout=.01, poll_interval=.001),
                            TraceWriter(Path(directory) / "trace"), max_steps=1, strict_ooc=True)
            asyncio.run(driver.run())
            self.assertIn(("discard_potion", {"potion_slot": 1}), client.calls)

    def test_shop_leaves(self):
        screen = {"screen_type": "SHOP_SCREEN", "ready_for_command": True}
        actions = build_legal_actions(screen, ["cancel", "proceed"])
        self.assertEqual(choose_deterministic_action(screen, actions).mcp_tool, "cancel")

    def test_shop_fallback_does_not_buy_prismatic_shard(self):
        screen = {"screen_type": "SHOP_SCREEN", "ready_for_command": True}
        actions = [
            LegalAction("choose", "Buy Prismatic Shard", "choose", {"choice_index": 1},
                        {"kind": "choose", "choice": "PRISMATIC_SHARD"}),
            LegalAction("cancel", "Leave shop", "cancel", {}, {"kind": "cancel"}),
        ]
        self.assertEqual(choose_deterministic_action(screen, actions).mcp_tool, "cancel")

    def test_state_identity_ignores_readiness(self):
        self.assertEqual(state_identity({"step": 1, "ready_for_command": True}), state_identity({"step": 1, "ready_for_command": False}))
        self.assertNotEqual(transition_identity({"screen_type": "NONE"}, {"player": {"block": 0}}),
                            transition_identity({"screen_type": "NONE"}, {"player": {"block": 5}}))

    def test_combat_pile_display_reset_preserves_intrinsic_state(self):
        from copy import deepcopy
        screen = {"screen_type": "NONE", "room_phase": "COMBAT", "ready_for_command": True}
        first = {"cost": 1, "damage": 6, "has_target": True, "id": "Strike_R",
                 "is_playable": True, "name": "Strike", "type": "ATTACK", "uuid": "strike-1"}
        moving = {**first, "uuid": "strike-2", "damage": 4, "base_damage": 6}
        piles = {"discard_pile": [first, moving], "draw_pile": [], "exhaust_pile": [],
                 "hand": [{**first, "uuid": "in-hand"}], "player": {"energy": 1, "current_hp": 81}}
        # Full MCP reads retain combat_state and its flattened pile aliases.
        before = {**deepcopy(piles), "combat_state": deepcopy(piles), "current_hp": 81}
        after = deepcopy(before)
        for container in (after, after["combat_state"]):
            container["discard_pile"][1]["damage"] = 6
            del container["discard_pile"][1]["base_damage"]
        baseline = transition_identity(screen, before)
        self.assertEqual(baseline, transition_identity(screen, after))
        self.assertEqual(before["discard_pile"][1]["damage"], 4)  # normalization is pure
        for field, value in (("damage", 9), ("cost", 0), ("uuid", "different"), ("id", "Bash")):
            changed = deepcopy(after)
            changed["discard_pile"][1][field] = value
            self.assertNotEqual(baseline, transition_identity(screen, changed), field)
        for change in ("hand", "hp", "energy", "order", "exhaust", "ambiguous_zero"):
            changed = deepcopy(before)
            if change == "hand":
                changed["hand"][0]["damage"] = 4
                changed["hand"][0]["base_damage"] = 6
            elif change == "hp": changed["current_hp"] = 80
            elif change == "energy": changed["player"]["energy"] = 0
            elif change == "order": changed["discard_pile"].reverse()
            elif change == "exhaust": changed["exhaust_pile"] = [moving]
            else: changed["discard_pile"][1]["damage"] = 0
            self.assertNotEqual(baseline, transition_identity(screen, changed), change)
        self.assertNotEqual(transition_identity({"screen_type": "MAP"}, before),
                            transition_identity({"screen_type": "MAP"}, after))

    def test_draw_discard_cached_block_and_magic_resets(self):
        for pile in ("draw_pile", "discard_pile", "exhaust_pile"):
            for stat in ("block", "magic_number"):
                with self.subTest(pile=pile, stat=stat):
                    before = {pile: [{"id": "test", "uuid": "physical", stat: 4, "base_" + stat: 6}]}
                    after = {pile: [{"id": "test", "uuid": "physical", stat: 6}]}
                    self.assertEqual(transition_identity(combat_screen(), before), transition_identity(combat_screen(), after))

    def test_exhaust_pile_cached_display_reset_and_null_base(self):
        # Overnight 2026-10-19: exhaust_pile[k].damage 10 vs 4, base_damage 4 vs null.
        for after_base in ({}, {"base_damage": None}):
            with self.subTest(after_base=after_base):
                before = {"exhaust_pile": [{"id": "Anger", "uuid": "a", "damage": 10, "base_damage": 4}]}
                after = {"exhaust_pile": [{"id": "Anger", "uuid": "a", "damage": 4, **after_base}]}
                self.assertEqual(transition_identity(combat_screen(), before),
                                 transition_identity(combat_screen(), after))
        base = {"exhaust_pile": [{"id": "Anger", "uuid": "a", "damage": 4}]}
        for field, value in (("damage", 9), ("uuid", "b"), ("id", "Bash"), ("cost", 0)):
            changed = {"exhaust_pile": [{**base["exhaust_pile"][0], field: value}]}
            self.assertNotEqual(transition_identity(combat_screen(), base),
                                transition_identity(combat_screen(), changed), field)
        # A null base cannot vouch for a different displayed value.
        self.assertNotEqual(
            transition_identity(combat_screen(), {"exhaust_pile": [{"uuid": "a", "damage": 10, "base_damage": None}]}),
            transition_identity(combat_screen(), base))
        # Hand display values stay strict.
        self.assertNotEqual(
            transition_identity(combat_screen(), {"hand": [{"uuid": "a", "damage": 10, "base_damage": 4}]}),
            transition_identity(combat_screen(), {"hand": [{"uuid": "a", "damage": 4}]}))

    def test_negative_base_marks_absent_pile_stat(self):
        # Overnight 2026-10-19 samples: Java's -1 base with a derived display value.
        cases = (
            ("exhaust_pile", {"id": "Bandage Up", "uuid": "b", "cost": 0},
             {"base_damage": -1, "damage": 2}),
            ("discard_pile", {"id": "Defend_R", "uuid": "d", "cost": 1, "block": 5},
             {"base_damage": -1, "damage": 5}),
            ("exhaust_pile", {"id": "Strike_R", "uuid": "s", "cost": 1, "damage": 6},
             {"base_block": -1, "block": 1, "base_damage": 6, "damage": 9}),
        )
        for pile, card, display in cases:
            with self.subTest(card=card["id"]):
                self.assertEqual(transition_identity(combat_screen(), {pile: [card]}),
                                 transition_identity(combat_screen(), {pile: [{**card, **display}]}))
        # Hand values and pile costs stay strict.
        self.assertNotEqual(
            transition_identity(combat_screen(), {"hand": [{"uuid": "h", "base_damage": -1, "damage": 2}]}),
            transition_identity(combat_screen(), {"hand": [{"uuid": "h"}]}))
        self.assertNotEqual(
            transition_identity(combat_screen(), {"exhaust_pile": [{"uuid": "p", "cost": 0}]}),
            transition_identity(combat_screen(), {"exhaust_pile": [{"uuid": "p", "cost": 1}]}))

    def test_exhaust_pile_cached_stat_appearance_is_display_only(self):
        screen = combat_screen()
        before = {"exhaust_pile": [{"id": "Anger", "uuid": "a", "cost": 0}], "current_hp": 80}
        after = {"exhaust_pile": [{"id": "Anger", "uuid": "a", "cost": 0, "damage": 6}], "current_hp": 80}
        self.assertNotEqual(transition_identity(screen, before), transition_identity(screen, after))
        self.assertTrue(_pile_display_only_change(screen, before, screen, after))
        self.assertFalse(_pile_display_only_change(screen, before, screen, {**after, "current_hp": 79}))

    def test_exhausted_card_settling_cost_and_stats_is_display_only(self):
        # Problem 82 (seed 111200502): Corruption exhausted a skill that showed
        # its hand cost 0 and Frail block, then settled to Snecko cost and base stats.
        import os
        from unittest import mock
        screen = combat_screen()
        cases = (({"id": "Shockwave", "uuid": "w", "cost": 0}, {"id": "Shockwave", "uuid": "w", "cost": 3}),
                 ({"id": "Shrug It Off", "uuid": "s", "cost": 0, "block": 8, "base_block": 8},
                  {"id": "Shrug It Off", "uuid": "s", "cost": 2, "block": 11}),
                 ({"id": "Defend_R", "uuid": "d", "cost": 0, "block": 3, "damage": 1},
                  {"id": "Defend_R", "uuid": "d", "cost": 1, "block": 5}),
                 ({"id": "Pummel", "uuid": "p", "cost": 0, "is_playable": True, "damage": 6, "base_damage": 2},
                  {"id": "Pummel", "uuid": "p", "cost": 1, "is_playable": False, "damage": 2}))
        for old, new in cases:
            with self.subTest(card=old["id"]):
                before = {"exhaust_pile": [old], "current_hp": 66}
                after = {"exhaust_pile": [new], "current_hp": 66}
                self.assertTrue(_pile_display_only_change(screen, before, screen, after))
                self.assertFalse(_pile_display_only_change(screen, before, screen, {**after, "current_hp": 65}))
                other = {"exhaust_pile": [{**new, "uuid": "x"}], "current_hp": 66}
                self.assertFalse(_pile_display_only_change(screen, before, screen, other))
                upgraded = {"exhaust_pile": [{**new, "upgrades": 1}], "current_hp": 66}
                self.assertFalse(_pile_display_only_change(screen, before, screen, upgraded))
                self.assertFalse(_pile_display_only_change(
                    screen, {"hand": [old]}, screen, {"hand": [new]}))
                with mock.patch.dict(os.environ, {"STS_LIVE_PILE_SETTLING_REFRESH": "0"}):
                    self.assertFalse(_pile_display_only_change(screen, before, screen, after))

    def test_inspector_compares_full_live_monsters_and_ignores_dead_slots(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "latest.json"
            path.write_text(json.dumps({"session": "s", "sequence": 1, "observationHash": "h",
                                        "observation": {"boundary": "combat", "combat": {"monsters": [
                                            {"id": 7, "hp": 20}, {"id": 8, "hp": 0, "dead": True}]}},
                                        "response": {"ready": True, "session": "s", "sequence": 1,
                                                      "observationHash": "h", "advisor": {"evaluators": []}}}))
            snapshot = InspectorSnapshot.load(path)
            snapshot.validate_current({"session": "s", "sequence": 1, "observationHash": "h",
                                       "monsters": [{"id": 7, "curHp": 20}],
                                       "screen_monsters": [{"name": "Cultist", "current_hp": 20}]})

    def test_ooc_correlation_prefers_game_state_run_stats(self):
        import os
        from unittest import mock
        from tools.live_game_driver import ooc_inspector_state, validate_ooc_current
        # Seed 111200523 Transmogrifier: Ceramic Fish +9 gold, get_screen kept 229.
        screen = {"screen_type": "EVENT", "gold": 229, "choice_list": ["pray", "leave"]}
        game_state = {"screen_type": "EVENT", "gold": 238, "floor": 30, "choice_list": ["pray", "leave"]}
        observation = {"boundary": "ooc", "ooc": {"schemaVersion": 1, "screen": "event",
                       "publicState": {"gold": 238, "floor": 30}, "liveChoices": [], "mcpState": game_state}}
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop("STS_LIVE_OOC_GAME_STATE_STATS", None)
            validate_ooc_current(observation, ooc_inspector_state(game_state, screen))
            with self.assertRaisesRegex(DriverError, "inspector OOC gold does not match"):
                validate_ooc_current({**observation, "ooc": {**observation["ooc"], "publicState": {"gold": 229, "floor": 30}}},
                                     ooc_inspector_state(game_state, screen))
        with mock.patch.dict(os.environ, {"STS_LIVE_OOC_GAME_STATE_STATS": "0"}):
            self.assertEqual(ooc_inspector_state(game_state, screen)["gold"], 229)
            with self.assertRaisesRegex(DriverError, "inspector OOC gold does not match"):
                validate_ooc_current(observation, ooc_inspector_state(game_state, screen))

    def test_inspector_correlates_the_awakened_one_rebirth_window(self):
        import os
        from unittest import mock
        def snapshot(directory: str, monsters: list[dict]) -> InspectorSnapshot:
            path = Path(directory) / "latest.json"
            path.write_text(json.dumps({"session": "s", "sequence": 1, "observationHash": "h",
                                        "observation": {"boundary": "combat", "combat": {"hand": [], "monsters": monsters}},
                                        "response": {"ready": True, "session": "s", "sequence": 1,
                                                      "observationHash": "h", "advisor": {"evaluators": []}}}))
            return InspectorSnapshot.load(path)
        rebirth = [{"id": "AwakenedOne", "hp": 0, "halfDead": True},
                   {"id": "Cultist", "hp": 0, "dead": True}, {"id": "Cultist", "hp": 0, "dead": True}]
        mcp = {"hand": [], "monsters": []}
        with tempfile.TemporaryDirectory() as directory:
            snapshot(directory, rebirth).validate_current(mcp)
            stale = snapshot(directory, [{"id": "AwakenedOne", "hp": 12}, *rebirth[1:]])
            with self.assertRaisesRegex(DriverError, "cannot correlate"):
                stale.validate_current(mcp)
            with mock.patch.dict(os.environ, {"STS_LIVE_REBIRTH_CORRELATION": "0"}):
                with self.assertRaisesRegex(DriverError, "cannot correlate"):
                    snapshot(directory, rebirth).validate_current(mcp)

    def test_transient_ready_state_waits_for_advance(self):
        with tempfile.TemporaryDirectory() as directory:
            states = [
                {"screen_type": "CARD_REWARD", "choice_list": ["Bash"], "ready_for_command": True},
                {"screen_type": "CARD_REWARD", "choice_list": ["Bash"], "ready_for_command": False},
                {"screen_type": "CARD_REWARD", "choice_list": ["Bash", "Gold"], "ready_for_command": True},
            ]
            client = FakeClient([states[0], *states], ["choose"])
            driver = Driver(client, InspectorReader(ooc_inspector_file(directory, states[0])), TraceWriter(Path(directory) / "trace"), poll_timeout=.2, poll_interval=.001)
            self.assertTrue(asyncio.run(driver.step(0)))
            self.assertEqual(client.calls[-1][0], "get_available_commands")

    def test_debug_spawn_intent_waits_before_inspector_and_action(self):
        with tempfile.TemporaryDirectory() as directory:
            debug = combat_screen(session="s", sequence=1, observationHash="h", monsters=[
                {"id": "JawWorm", "name": "Jaw Worm", "current_hp": 41, "intent": "DEBUG", "is_gone": False}])
            ready = {**debug, "monsters": [{**debug["monsters"][0], "intent": "ATTACK", "move": {"damage": 11}}]}
            client = FakeClient([debug, ready], ["play_card"])
            reader = InspectorReader(inspector_file(directory), timeout=.01)
            original = reader.read_for
            reads = []
            async def verified_read(state, previous=None):
                reads.append(state)
                self.assertEqual(state["monsters"][0]["intent"], "ATTACK")
                self.assertFalse(any(tool == "play_card" for tool, _ in client.calls))
                return await original(state, previous)
            reader.read_for = verified_read
            driver = Driver(client, reader, TraceWriter(Path(directory) / "trace"),
                            max_steps=1, poll_timeout=.05, poll_interval=.001)
            asyncio.run(driver.run())
            self.assertEqual(len(reads), 1)
            self.assertEqual(sum(tool == "play_card" for tool, _ in client.calls), 1)
            self.assertEqual([tool for tool, _ in client.calls][:2], ["get_screen_state", "get_screen_state"])

    def test_only_active_debug_intents_delay_readiness(self):
        for intent, monster_fields in (("NONE", {}), ("UNKNOWN", {}), ("DEBUG", {"is_gone": True}),
                                       ("DEBUG", {"current_hp": 0}), ("DEBUG", {"half_dead": True})):
            with self.subTest(intent=intent, fields=monster_fields), tempfile.TemporaryDirectory() as directory:
                screen = combat_screen(monsters=[{"current_hp": 41, "intent": intent, **monster_fields}])
                client = FakeClient(screen, ["end_turn"])
                driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                                TraceWriter(Path(directory) / "trace"), poll_timeout=.01, poll_interval=.001)
                actual, _ = asyncio.run(driver.read_ready_state())
                self.assertEqual(actual, screen)
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient(combat_screen(monsters=[{"current_hp": 41, "intent": "DEBUG"}]), ["end_turn"])
            driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                            TraceWriter(Path(directory) / "trace"), poll_timeout=.005, poll_interval=.001)
            with self.assertRaises(DriverError):
                asyncio.run(driver.run())
            self.assertFalse(any(tool == "end_turn" for tool, _ in client.calls))

    def test_full_game_debug_intent_also_waits_before_returning_snapshot(self):
        with tempfile.TemporaryDirectory() as directory:
            screen = combat_screen(monsters=[{"current_hp": 41, "intent": "ATTACK"}])
            client = FakeClient(screen, ["end_turn"], game_state={})
            original = client.call
            reads = []
            async def call(tool, arguments=None):
                if tool == "get_game_state":
                    reads.append(tool)
                    return {"monsters": [{"current_hp": 41, "intent": "DEBUG" if len(reads) == 1 else "ATTACK"}]}
                return await original(tool, arguments)
            client.call = call
            driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                            TraceWriter(Path(directory) / "trace"), poll_timeout=.05, poll_interval=.001)
            _, _, game = asyncio.run(driver.read_ready_snapshot())
            self.assertEqual(game["monsters"][0]["intent"], "ATTACK")
            self.assertEqual(len(reads), 2)
            self.assertFalse(any(tool == "end_turn" for tool, _ in client.calls))

    def test_wait_ready_timeout_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient({"screen_type": "CARD_REWARD", "choice_list": ["Bash"], "ready_for_command": False}, ["choose"])
            driver = Driver(client, InspectorReader(Path(directory) / "missing"), TraceWriter(Path(directory) / "trace"), dry_run=True, poll_timeout=.01, poll_interval=.001)
            with self.assertRaises(DriverError):
                asyncio.run(driver.step(0))

    def test_wheel_spin_waits_for_the_animation(self):
        # Overnight 2026-10-19: MCP's Wheel screen is unchanged for ~9 s after Spin.
        spin = {"screen_type": "EVENT", "choice_list": ["spin"], "ready_for_command": True,
                "screen_state": {"event_id": "Wheel of Change", "options": [{"label": "spin"}]}}
        action = LegalAction("a0", "Choose 1: spin", "choose", {"choice_index": 1},
                             {"choice": "spin", "choice_index": 1, "kind": "choice"})
        self.assertTrue(_is_wheel_spin(spin, action))
        self.assertFalse(_is_wheel_spin({**spin, "screen_state": {"event_id": "Transmorgrifier"}}, action))
        self.assertFalse(_is_wheel_spin(spin, LegalAction("a0", "Play", "choose", {"choice_index": 1},
                                                          {"choice": "[Play]", "kind": "choice"})))
        complete = {**spin, "choice_list": ["[Leave]"]}
        with tempfile.TemporaryDirectory() as directory:
            for extra, advances in ((0.0, False), (1.0, True)):
                client = FakeClient([spin] * 60 + [complete], ["choose"])
                driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                                TraceWriter(Path(directory) / "trace"), poll_timeout=.02, poll_interval=.002)
                if advances:
                    post, _ = asyncio.run(driver.wait_for_ready_advance(transition_identity(spin), extra))
                    self.assertEqual(post["choice_list"], ["[Leave]"])
                else:
                    with self.assertRaises(DriverError):
                        asyncio.run(driver.wait_for_ready_advance(transition_identity(spin), extra))

    def test_smoke_bomb_waits_until_combat_is_left(self):
        # Overnight 2026-10-19 (#18): MCP stays ready in NONE/COMBAT while the
        # player runs off; that window is not a decision (the inspector skips it).
        combat = {"screen_type": "NONE", "room_phase": "COMBAT", "ready_for_command": True,
                  "potions": [{"id": "SmokeBomb", "can_use": True}, {"id": "Fire Potion", "can_use": True}]}
        smoke = LegalAction("a0", "Use Potion SmokeBomb slot 1", "use_potion", {"potion_slot": 1},
                            {"kind": "potion", "potion_slot": 1, "discard": False})
        fire = LegalAction("a1", "Use Potion Fire Potion slot 2", "use_potion", {"potion_slot": 2},
                           {"kind": "potion", "potion_slot": 2, "discard": False})
        self.assertTrue(_is_smoke_bomb_use(combat, {}, smoke))
        self.assertTrue(_is_smoke_bomb_use({**combat, "potions": [{"name": "Smoke Bomb"}]}, {}, smoke))
        self.assertFalse(_is_smoke_bomb_use(combat, {}, fire))
        self.assertFalse(_is_smoke_bomb_use({**combat, "room_phase": "COMPLETE", "screen_type": "COMBAT_REWARD"}, {}, smoke))
        self.assertFalse(_is_smoke_bomb_use({**combat, "potions": []}, {}, smoke))
        escaping = {**combat, "potions": [{"id": "Potion Slot"}, {"id": "Fire Potion", "can_use": True}]}
        reward = {"screen_type": "COMBAT_REWARD", "room_phase": "COMPLETE", "ready_for_command": True,
                  "choice_list": []}
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient([escaping] * 5 + [reward], ["proceed"])
            driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                            TraceWriter(Path(directory) / "trace"), poll_timeout=.5, poll_interval=.001)
            post, _ = asyncio.run(driver.wait_for_ready_advance(transition_identity(combat), leave_combat=True))
            self.assertEqual(post["screen_type"], "COMBAT_REWARD")
            # Without the escape wait the in-flight combat state is accepted.
            client = FakeClient([escaping] * 5 + [reward], ["proceed"])
            driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                            TraceWriter(Path(directory) / "trace"), poll_timeout=.5, poll_interval=.001)
            post, _ = asyncio.run(driver.wait_for_ready_advance(transition_identity(combat)))
            self.assertEqual(post["room_phase"], "COMBAT")
            # A Smoke Bomb that never leaves combat still fails closed.
            client = FakeClient([escaping], ["proceed"])
            driver = Driver(client, InspectorReader(Path(directory) / "missing"),
                            TraceWriter(Path(directory) / "trace"), poll_timeout=.02, poll_interval=.001)
            with self.assertRaises(DriverError):
                asyncio.run(driver.wait_for_ready_advance(transition_identity(combat), leave_combat=True))

    def test_end_turn_waits_while_the_monster_turn_progresses(self):
        # Overnight 2026-10-19: The Collector's turn exceeded the 8 s post-action wait.
        before = combat_screen()
        end_turn = LegalAction("a0", "End turn", "end_turn", {}, {"kind": "end_turn"})
        self.assertTrue(_is_combat_end_turn(before, end_turn))
        self.assertFalse(_is_combat_end_turn({**before, "room_phase": "EVENT"}, end_turn))
        self.assertFalse(_is_combat_end_turn(before, LegalAction("a0", "Play", "play_card", {}, {"kind": "card"})))
        busy = {**before, "ready_for_command": False}
        done = {**before, "turn": 2}
        moving = [{**busy, "player_hp": 80 - index} for index in range(60)]
        with tempfile.TemporaryDirectory() as directory:
            def driver(states):
                return Driver(FakeClient(states + [done], ["end_turn"]), InspectorReader(Path(directory) / "missing"),
                              TraceWriter(Path(directory) / "trace"), poll_timeout=.02, poll_interval=.002)
            # A changing screen extends the wait past poll + extra, up to the cap.
            post, _ = asyncio.run(driver(moving).wait_for_ready_advance(transition_identity(before), .01, 10.0))
            self.assertEqual(post["turn"], 2)
            # An unchanged screen still fails after poll + extra (a real hang).
            with self.assertRaises(DriverError):
                asyncio.run(driver([busy] * 60).wait_for_ready_advance(transition_identity(before), .01, 10.0))
            # Without a progress cap a changing screen does not extend the wait.
            with self.assertRaises(DriverError):
                asyncio.run(driver(moving).wait_for_ready_advance(transition_identity(before), .01))
            # The cap bounds a screen that keeps changing forever.
            with self.assertRaises(DriverError):
                asyncio.run(driver(moving * 10).wait_for_ready_advance(transition_identity(before), .01, .05))

    def test_dry_run_never_mutates(self):
        with tempfile.TemporaryDirectory() as directory:
            client = FakeClient({"screen_type": "CARD_REWARD", "choice_list": ["Bash"], "ready_for_command": True}, ["choose"])
            path = Path(directory) / "trace"
            driver = Driver(client, InspectorReader(ooc_inspector_file(directory, client.states[0])), TraceWriter(path), dry_run=True)
            self.assertFalse(asyncio.run(driver.step(0)))
            self.assertFalse(any(call[0] == "choose" for call in client.calls))
            self.assertTrue(json.loads(path.read_text())["dry_run"])

    def test_inspector_identity_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            path = inspector_file(directory)
            snapshot = InspectorSnapshot.load(path)
            with self.assertRaises(DriverError):
                snapshot.validate_current({"session": "s", "sequence": 2, "observationHash": "h"})

    def test_trace_redacts_secret_named_fields(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "trace"
            TraceWriter(path).write({"api_key": "secret", "result": "secret"})
            self.assertIn('[REDACTED]', path.read_text())


if __name__ == "__main__":
    unittest.main()
