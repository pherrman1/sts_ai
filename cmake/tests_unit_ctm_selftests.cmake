# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: more unit-test subcommands, runwin/e2c parity and CTM Python selftests.

set_tests_properties(ooc_semantic_producer PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_test(NAME ooc_semantic_smith COMMAND $<TARGET_FILE:unit-test> ooc_semantic_smith)
set_tests_properties(ooc_semantic ooc_semantic_pipeline ooc_semantic_producer ooc_semantic_smith ooc_reward_continuation
    PROPERTIES LABELS "core;integration")
add_test(NAME relic_reward_sapphire COMMAND $<TARGET_FILE:unit-test> relic_reward_sapphire)
add_test(NAME thorns_retaliation COMMAND $<TARGET_FILE:unit-test> thorns_retaliation)
add_test(NAME awakened_one_stage2 COMMAND $<TARGET_FILE:unit-test> awakened_one_stage2)
add_test(NAME darkling_victory COMMAND $<TARGET_FILE:unit-test> darkling_victory)
add_test(NAME poison_lose_hp COMMAND $<TARGET_FILE:unit-test> poison_lose_hp)
add_test(NAME time_eater_exhaust COMMAND $<TARGET_FILE:unit-test> time_eater_exhaust)
add_test(NAME simhealth_gamble_empty_hand COMMAND $<TARGET_FILE:unit-test> simhealth_gamble_empty_hand)
add_test(NAME gamblers_brew_legality COMMAND $<TARGET_FILE:unit-test> gamblers_brew_legality)
add_test(NAME simhealth_selection_failure COMMAND $<TARGET_FILE:unit-test> simhealth_selection_failure)
add_test(NAME training_integrity COMMAND $<TARGET_FILE:unit-test> training_integrity)
add_test(NAME e2c_observer_scope COMMAND $<TARGET_FILE:unit-test> e2c_observer_scope)
add_test(NAME combat_knowledge COMMAND $<TARGET_FILE:unit-test> combat_knowledge)
add_test(NAME persistent_latent_damage COMMAND $<TARGET_FILE:unit-test> persistent_latent_damage)
add_test(NAME battle_equality COMMAND $<TARGET_FILE:unit-test> battle_equality)
add_test(NAME card_pile COMMAND $<TARGET_FILE:unit-test> card_pile)
add_test(NAME card_pile_engine COMMAND $<TARGET_FILE:unit-test> card_pile_engine)
add_test(NAME violence_large_draw_pile COMMAND $<TARGET_FILE:unit-test> violence_large_draw_pile)
add_test(NAME stasis_large_pile COMMAND $<TARGET_FILE:unit-test> stasis_large_pile)
add_test(NAME silver_searcher COMMAND $<TARGET_FILE:unit-test> silver_searcher)
add_test(NAME silver_rollout_limit COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:unit-test> silver_rollout_limit)
add_test(NAME silver_wire_state COMMAND $<TARGET_FILE:unit-test> silver_wire_state)
add_test(NAME silver_semantic_action COMMAND $<TARGET_FILE:unit-test> silver_semantic_action)
# tests/agent modules are run by tools/agent/verify_changed.py when their tool changes (CI does not run
# them); only tests/agent/test_baseline_build.py is registered here (az_py_baseline_build, label az-fast).
add_test(NAME runic_dome_lifecycle COMMAND $<TARGET_FILE:runic-dome-lifecycle-test>)
add_test(NAME check_benchmark_canary_selftest COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/agent/check_benchmark_canary.py --self-test)
add_test(NAME export_win_model_selftest COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_export_win_model_selftest.py)
add_test(NAME runwin_e2c_native_parity COMMAND ${CMAKE_COMMAND} -E env
    STS_NATIVE_OOC=0
    STS_RUNWIN_SHADOW_MODEL=${CMAKE_SOURCE_DIR}/tools/runwin_e2c_synthetic.txt
    $<TARGET_FILE:one_combat> runwinparity ${CMAKE_SOURCE_DIR}/tools/runwin_e2c_synthetic_parity.csv)
add_test(NAME runwin_e2c_production_native_parity COMMAND ${CMAKE_COMMAND} -E env
    STS_NATIVE_OOC=0
    STS_RUNWIN_SHADOW_MODEL=${CMAKE_SOURCE_DIR}/models/v_runwin_e2c_v2.txt
    $<TARGET_FILE:one_combat> runwinparity ${CMAKE_SOURCE_DIR}/tests/data/v_runwin_e2c_v2_parity.csv)
add_test(NAME e2c_runwin_projection_parity COMMAND ${CMAKE_COMMAND} -E env
    STS_NATIVE_OOC=0
    $<TARGET_FILE:one_combat> e2cprojectiontest)
add_test(NAME combat_transition_oracle COMMAND $<TARGET_FILE:unit-test> combat_transition_oracle)
add_test(NAME combat_predictor_input COMMAND $<TARGET_FILE:combat-predictor-input-test>)
add_test(NAME combat_predictor_input_contract
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_predictor_input_contract.py -q)
add_test(NAME combat_transition_contract
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_contract.py)
add_test(NAME strategic_tok_state_cache_order_selftest
    COMMAND python3 -m unittest tools.test_strategic_tok_state_cache)
set_tests_properties(strategic_tok_state_cache_order_selftest PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME combat_transition_model_experiment_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_model_experiment.py)
add_test(NAME ctm_pins_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_ctm_pins.py)
add_test(NAME ctm_exposure_cohorts_selftest COMMAND python3 -m unittest tools.test_ctm_exposure_cohorts)
set_tests_properties(ctm_exposure_cohorts_selftest PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_input_encoding_selftest COMMAND python3 -m unittest tools.test_ctm_input_encoding)
set_tests_properties(ctm_input_encoding_selftest PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_hp_domain_selftest COMMAND python3 -m unittest tools.test_ctm_hp_domain)
set_tests_properties(ctm_hp_domain_selftest PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_escape_selftest COMMAND python3 -m unittest tools.test_ctm_escape)
set_tests_properties(ctm_escape_selftest PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_capabilities_selftest COMMAND python3 -m unittest tools.test_ctm_capabilities)
set_tests_properties(ctm_capabilities_selftest PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_lizard_selftest COMMAND python3 -m unittest tools.test_ctm_lizard)
set_tests_properties(ctm_lizard_selftest PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME combat_transition_rng_audit_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_rng_audit.py)
add_test(NAME combat_transition_surrogate_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_surrogate.py)
add_test(NAME combat_transition_attention_ablation_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_attention_ablation.py)
add_test(NAME combat_transition_frozen_composition_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_frozen_composition.py)
add_test(NAME combat_transition_potion_decoder_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_potion_decoder.py)
add_test(NAME combat_transition_stochastic_hp_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_stochastic_hp.py)
add_test(NAME combat_transition_shared_encoder_distill_selftest
    COMMAND python3 -m unittest tools.test_combat_transition_shared_encoder_distill)
set_tests_properties(combat_transition_shared_encoder_distill_selftest PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME combat_transition_relic_trajectory_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_relic_trajectory.py)
add_test(NAME combat_transition_composed_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_composed.py)
add_test(NAME combat_transition_gold_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/test_combat_transition_gold.py)
add_test(NAME combat_transition_sparse_events_selftest
    COMMAND python3 -m unittest tools.test_combat_transition_sparse_events)
add_test(NAME combat_transition_brew_selftest
    COMMAND python3 -m unittest tools.test_combat_transition_brew)
add_test(NAME combat_transition_potion_trajectory_selftest
    COMMAND python3 -m unittest tools.test_combat_transition_potion_trajectory)
add_test(NAME combat_transition_near_full_downstream_selftest
    COMMAND python3 -m unittest tools.test_combat_transition_near_full_downstream)
add_test(NAME combat_transition_near_full_sampler_selftest
    COMMAND python3 -m unittest tools.test_combat_transition_near_full_sampler)
set_tests_properties(combat_transition_sparse_events_selftest combat_transition_brew_selftest combat_transition_potion_trajectory_selftest combat_transition_near_full_downstream_selftest combat_transition_near_full_sampler_selftest
    PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "research-repro")
add_test(NAME combat_transition_native_fixture
    COMMAND $<TARGET_FILE:one_combat> combattransitionselftest
        ${CMAKE_CURRENT_BINARY_DIR}/combat_transition_fixture.jsonl
        ${CMAKE_CURRENT_BINARY_DIR}/combat_transition_fixture.manifest.json)
add_test(NAME combat_transition_active_lizard_fixture
    COMMAND $<TARGET_FILE:one_combat> combattransitionlizardselftest)
set_tests_properties(combat_transition_active_lizard_fixture PROPERTIES
    ENVIRONMENT "STS_NATIVE_OOC=0")
add_test(NAME combat_transition_fixture_contract
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/combat_transition_contract.py
        ${CMAKE_CURRENT_BINARY_DIR}/combat_transition_fixture.manifest.json)
set_tests_properties(combat_transition_native_fixture
    PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
