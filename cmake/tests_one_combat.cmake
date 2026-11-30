# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: one_combat selftests, live advisor and importer, Python tooling tests.

add_test(NAME native_ooc_card_win_rank COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:native_ooc_card_win_rank_test>)
set_tests_properties(native_ooc_card_win_rank PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME native_ooc_shop_features COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:native_ooc_shop_features_test>)
set_tests_properties(native_ooc_shop_features PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME ooc_public_futures COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:test_ooc_public_futures>)
set_tests_properties(ooc_public_futures PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")

add_test(NAME heart_outcome_capture COMMAND one_combat heartoutcomeselftest)
add_test(NAME forced_boss_relic COMMAND one_combat forcebossrelicselftest)
add_test(NAME forced_decision COMMAND one_combat forcedecisionselftest)
add_test(NAME a4_perturb COMMAND one_combat a4perturbselftest)
add_test(NAME fight_end_pairs COMMAND one_combat fightendpairselftest)
set_tests_properties(fight_end_pairs PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME heart1_public_record_invariance COMMAND one_combat heart1recordselftest)
add_test(NAME heart1_ppo COMMAND one_combat heart1pposelftest)
set_tests_properties(heart_outcome_capture PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
set_tests_properties(heart1_public_record_invariance PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
set_tests_properties(heart1_ppo PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME heart1_ppo_python COMMAND python3 -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR}/tests -p test_heart1_ppo.py)
set_tests_properties(heart1_ppo_python PROPERTIES LABELS "core;smoke")
add_test(NAME ppo_signals_python COMMAND python3 -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR}/tests -p test_ppo_signals.py)
set_tests_properties(ppo_signals_python PROPERTIES LABELS "core;smoke")
add_test(NAME ppo_decision_sources_python COMMAND python3 -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR}/tests -p test_ppo_decision_sources.py)
set_tests_properties(ppo_decision_sources_python PROPERTIES LABELS "core;smoke")
add_test(NAME critic_ceiling_python COMMAND python3 -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR}/tests -p test_critic_ceiling.py)
set_tests_properties(critic_ceiling_python PROPERTIES LABELS "core;smoke")
add_test(NAME combat_net_wire_python COMMAND python3 -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR}/tests -p test_combat_net_wire.py)
set_tests_properties(combat_net_wire_python PROPERTIES LABELS "core;smoke")
add_test(NAME combat_net_pack_python COMMAND python3 -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR}/tests -p test_combat_net_pack.py)
set_tests_properties(combat_net_pack_python PROPERTIES LABELS "core;smoke")
add_test(NAME screen_leaf_snapshot COMMAND screen_leaf_snapshot_test)
add_test(NAME screen_leaf_gbm_features COMMAND screen_leaf_gbm_test)
add_test(NAME silver_price_table COMMAND silver_price_table_test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(silver_price_table PROPERTIES LABELS "core")
# STS_SILVER_PRICE_TABLE_LEAF unset / =0 gives main's act4replay rows; =a746 runs.
add_test(NAME silver_price_table_off_identity
    COMMAND bash ${CMAKE_SOURCE_DIR}/tests/silver_price_table_off_identity.sh $<TARGET_FILE:one_combat>
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(silver_price_table_off_identity PROPERTIES LABELS "core")
add_test(NAME silver_stalemate_flags_log
    COMMAND bash ${CMAKE_SOURCE_DIR}/tests/silver_stalemate_flags_log.sh $<TARGET_FILE:one_combat>
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(silver_stalemate_flags_log PROPERTIES LABELS "core")
add_test(NAME silver_risk_veto_flag_log
    COMMAND bash ${CMAKE_SOURCE_DIR}/tests/silver_risk_veto_flag_log.sh $<TARGET_FILE:one_combat>
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(silver_risk_veto_flag_log PROPERTIES LABELS "core")
add_test(NAME heart_leaf_features COMMAND heart_leaf_test)
add_test(NAME screen_leaf_continuations
    COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh $<TARGET_FILE:screen_leaf_continuations_test>)

# Offline exact one-step combat parity against recorded live game steps.
add_test(NAME combat_parity COMMAND python3 -m unittest tests.test_combat_parity)
set_tests_properties(combat_parity PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "COMBAT_PARITY_PROBE=$<TARGET_FILE:combat_parity_probe>" LABELS "core;smoke")
add_test(NAME combat_parity_projection COMMAND combat_parity_projection_test)
set_tests_properties(combat_parity_projection PROPERTIES LABELS "core;smoke")
add_test(NAME live_advisor_protocol COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/live_advisor_protocol.py $<TARGET_FILE:one_combat_advisor>
    ${CMAKE_SOURCE_DIR}/selfplay/models/combat_transition_near_full_except_smoke_v2.native)
set_tests_properties(live_advisor_protocol PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME amber_probe COMMAND python3 -m unittest tests.test_amber_probe)
set_tests_properties(amber_probe PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
add_test(NAME live_game_runtime COMMAND python3 -m unittest tests.test_live_game_runtime)
set_tests_properties(live_game_runtime PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
add_test(NAME render_ooc_mcts COMMAND python3 -m unittest tests.test_render_ooc_mcts)
set_tests_properties(render_ooc_mcts PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
add_test(NAME workflow_tools COMMAND python3 -m unittest tests.test_workflow_tools)
set_tests_properties(workflow_tools PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
add_test(NAME heart1_capture_provenance COMMAND python3 -m unittest tests.test_heart1_capture_provenance)
set_tests_properties(heart1_capture_provenance PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
find_program(STS_NODE_EXECUTABLE node)
if(STS_NODE_EXECUTABLE)
    add_test(NAME ooc_graph_logic COMMAND ${STS_NODE_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_ooc_graph_logic.js)
    set_tests_properties(ooc_graph_logic PROPERTIES
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
endif()
add_test(NAME live_ooc_policy COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:test_live_ooc_policy> ${CMAKE_SOURCE_DIR}/selfplay/models/ooc_strategic_tok_final.native)
set_tests_properties(live_ooc_policy PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME live_ooc_parity COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:live_ooc_parity_test>
    ${CMAKE_SOURCE_DIR}/selfplay/models/ooc_strategic_tok_final.native
    ${CMAKE_CURRENT_BINARY_DIR}/live_ooc_parity_fixtures.jsonl
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_act3_entry.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_act1_boss_card_reward.json)
set_tests_properties(live_ooc_parity PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")

add_test(NAME live_ooc_protocol COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/live_ooc_protocol.py
    $<TARGET_FILE:one_combat_advisor> $<TARGET_FILE:live_ooc_parity_test>
    ${CMAKE_SOURCE_DIR}/selfplay/models/ooc_strategic_tok_final.native
    ${CMAKE_SOURCE_DIR}/selfplay/models/combat_transition_near_full_except_smoke_v2.native
    ${CMAKE_SOURCE_DIR}/models/v_win_trees.txt)
set_tests_properties(live_ooc_protocol PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME live_game_driver COMMAND python3 -m unittest tests.test_live_game_driver)
add_test(NAME live_game_driver_ooc COMMAND python3 -m unittest tests.test_live_game_driver_ooc)
add_test(NAME differential_trace COMMAND python3 -m unittest tests.test_differential_trace)
add_test(NAME native_differential_replay COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/native_differential_replay.py $<TARGET_FILE:one_combat>)
set_tests_properties(live_game_driver PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
set_tests_properties(live_game_driver_ooc PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
set_tests_properties(differential_trace PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "tooling;smoke")
set_tests_properties(native_differential_replay PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME live_ctm_importer
    COMMAND $<TARGET_FILE:live_ctm_importer_test>
    ${CMAKE_SOURCE_DIR}/selfplay/models/combat_transition_near_full_except_smoke_v2.native)
set_tests_properties(live_ctm_importer PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME live_silver_importer COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:live_silver_importer_test>
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_slime_boss_split.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_guardian_a20_phases.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_runic_dome_two_thieves_turn1.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_runic_dome_three_byrds_turn1.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_runic_dome_writhing_mass_headbutt_turn2.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_shield_spear_back_attack_turn1.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_runic_dome_byrd_headbutt_grounded.json
    ${CMAKE_SOURCE_DIR}/tests/fixtures/live_automaton_stasis_headbutt_return.json)
add_test(NAME ritual_dagger_persistence COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:ritual_dagger_persistence_test>)
set_tests_properties(ritual_dagger_persistence PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME ritual_writhing_setup COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:ritual_writhing_setup_test>)
set_tests_properties(ritual_writhing_setup PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME ritual_dagger_eligibility COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:ritual_dagger_eligibility_test>)
set_tests_properties(ritual_dagger_eligibility PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME one_combat_tree_parity COMMAND $<TARGET_FILE:one_combat_tree_test>
    ${CMAKE_SOURCE_DIR}/models/v_win_trees.txt ${CMAKE_SOURCE_DIR}/models/v_rich_trees.txt
    ${CMAKE_SOURCE_DIR}/models/v_runwin_e2c_v2.txt)
