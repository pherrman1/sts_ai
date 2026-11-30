# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: OOC MCTS and CTM runtime integration tests.

add_test(NAME ooc_mcts_adapter COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:one_combat> oocmctsselftest)
# Run-level loss accounting of runFullRunOOC on one seed with substitute combat backends (UNDECIDED exit
# recorded as the death; a throwing backend becomes CombatAbort with the partial result).
add_test(NAME run_driver_loss_accounting COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:one_combat> rundriverlossselftest 1 0)
set_tests_properties(run_driver_loss_accounting PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
set_tests_properties(ooc_mcts_adapter PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration" ENVIRONMENT "STS_NATIVE_OOC=1;STS_OOC_STRATEGIC_TOK_NN=${CMAKE_SOURCE_DIR}/selfplay/models/ooc_strategic_tok_final.native")
add_test(NAME arm_c_rollout_startup COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/test_arm_c_rollout_startup.py $<TARGET_FILE:one_combat>)
set_tests_properties(arm_c_rollout_startup PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration")
add_test(NAME ooc_leaf_capture_startup COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/test_ooc_leaf_capture_startup.py $<TARGET_FILE:one_combat>)
set_tests_properties(ooc_leaf_capture_startup PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration")
add_test(NAME ooc_real_learned_stop_guard COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/test_ooc_real_learned_stop_guard.py $<TARGET_FILE:one_combat>)
set_tests_properties(ooc_real_learned_stop_guard PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration")
add_test(NAME ooc_leaf_calibration_default COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/test_ooc_leaf_calibration_default.py $<TARGET_FILE:one_combat>)
set_tests_properties(ooc_leaf_calibration_default PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration")
add_test(NAME ooc_leaf_replay COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:one_combat> oocleafreplayselftest)
set_tests_properties(ooc_leaf_replay PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration" ENVIRONMENT "STS_NATIVE_OOC=1;OMP_NUM_THREADS=1")
add_test(NAME ooc_leaf_replay_startup COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/test_ooc_leaf_replay_startup.py $<TARGET_FILE:one_combat>)
set_tests_properties(ooc_leaf_replay_startup PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration")
add_test(NAME ooc_leaf_stability COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:one_combat> oocleafstabilityselftest)
set_tests_properties(ooc_leaf_stability PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration" ENVIRONMENT "STS_NATIVE_OOC=1;OMP_NUM_THREADS=1")
add_test(NAME ooc_leaf_stability_startup COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/test_ooc_leaf_stability_startup.py $<TARGET_FILE:one_combat>)
set_tests_properties(ooc_leaf_stability_startup PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration")
add_test(NAME ctm_ritual_kill_budget COMMAND $<TARGET_FILE:combat_transition_runtime_probe>
    --ritual-kill-budget-selftest
    ${CMAKE_SOURCE_DIR}/selfplay/models/combat_transition_near_full_except_smoke_v2.native)
set_tests_properties(ctm_ritual_kill_budget PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME combat_transition_native_contract COMMAND python3 -m unittest
    tests.test_combat_transition_native_contract -v)
set_tests_properties(combat_transition_native_contract PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME combat_transition_runtime_loader COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/check_combat_transition_runtime_loader.py
    $<TARGET_FILE:combat_transition_runtime_probe>)
set_tests_properties(combat_transition_runtime_loader PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME ctm_encoder_memo_parity COMMAND $<TARGET_FILE:combat_transition_runtime_probe> --encoder-memo-parity
    ${CMAKE_SOURCE_DIR}/selfplay/models/combat_transition_deepsets_pathb_r2.native
    ${CMAKE_SOURCE_DIR}/selfplay/models/combat_transition_deepsets_lizard_t2.native
    ${CMAKE_SOURCE_DIR}/tests/fixtures/combat_transition_near_full.jsonl)
set_tests_properties(ctm_encoder_memo_parity PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME ctm_research_candidate_loader COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/check_ctm_research_candidate.py
    $<TARGET_FILE:combat_transition_runtime_probe>)
set_tests_properties(ctm_research_candidate_loader PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME ctm_input_encoding COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/check_ctm_input_encoding.py
    $<TARGET_FILE:combat_transition_runtime_probe>)
set_tests_properties(ctm_input_encoding PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME ctm_escape_runtime COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/check_ctm_escape_runtime.py
    $<TARGET_FILE:combat_transition_runtime_probe>)
set_tests_properties(ctm_escape_runtime PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME ctm_writhing_ritual_runtime COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/check_ctm_writhing_ritual_runtime.py
    $<TARGET_FILE:combat_transition_runtime_probe>)
set_tests_properties(ctm_writhing_ritual_runtime PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME ctm_candidate_tool COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/check_ctm_candidate.py
    $<TARGET_FILE:combat_transition_runtime_probe>)
set_tests_properties(ctm_candidate_tool PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")
add_test(NAME ctm_lizard_runtime COMMAND python3
    ${CMAKE_SOURCE_DIR}/tests/check_ctm_lizard_runtime.py
    $<TARGET_FILE:combat_transition_runtime_probe>)
set_tests_properties(ctm_lizard_runtime PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")

add_test(NAME vwin_override COMMAND python3
    ${CMAKE_SOURCE_DIR}/tools/test_vwin_override.py $<TARGET_FILE:one_combat>)
set_tests_properties(vwin_override PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")

add_test(NAME ooc_mcts_live_startup COMMAND python3
    ${CMAKE_SOURCE_DIR}/tools/verify/ooc_mcts_live_startup.py $<TARGET_FILE:one_combat>
    --artifact ${CMAKE_SOURCE_DIR}/selfplay/models/combat_transition_near_full_except_smoke_v2.native)
set_tests_properties(ooc_mcts_live_startup PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration")

add_test(NAME combat_transition_final_support_selftest COMMAND python3 -m unittest tools.test_combat_transition_final_support)
set_tests_properties(combat_transition_final_support_selftest PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME combat_transition_near_full_artifact COMMAND python3 -m unittest tests.test_combat_transition_near_full_artifact)
set_tests_properties(combat_transition_near_full_artifact PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    ENVIRONMENT "STS_COMBAT_TRANSITION_PROBE=$<TARGET_FILE:combat_transition_runtime_probe>" LABELS "integration")

# The strategic generators play the deployed OOC policy step (§431): their main
# trajectory must end where bestbench ends on the same seed.
add_test(NAME generator_policy_parity
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash tools/check_generator_policy_parity.sh $<TARGET_FILE:one_combat> 74008999 20 0
        ${CMAKE_BINARY_DIR}/generator_policy_parity)
set_tests_properties(generator_policy_parity PROPERTIES
    PASS_REGULAR_EXPRESSION "GENERATOR_POLICY_PARITY: PASS" LABELS "integration;smoke")

add_test(NAME ooc_selective_silver_sampler COMMAND $<TARGET_FILE:one_combat> oocselectivesilverselftest)
set_tests_properties(ooc_selective_silver_sampler PROPERTIES LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ooc_selective_seed_guard_rejects_zero COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh $<TARGET_FILE:one_combat> oocselectivesilvergen 0 97151001 /tmp/audit-unused-plan /tmp/audit-unused-output)
set_tests_properties(ooc_selective_seed_guard_rejects_zero PROPERTIES WILL_FAIL TRUE LABELS "core;research-repro")
