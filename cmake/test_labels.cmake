# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest label lists. Must stay after every test definition (if(TEST ...), batched LABELS).

set_tests_properties(combat_transition_fixture_contract
    PROPERTIES DEPENDS combat_transition_native_fixture)
set_tests_properties(paired_analysis_selftest sprt_gate_selftest py_compile_parity_test py_compile_analyze_ooc_factor check_replay_selftest vnettest_selftest winnettest_selftest battlecontext_roundtrip designer_in_spire cardqueue_overflow keys_collect issue_fixes thorns_retaliation awakened_one_stage2 darkling_victory poison_lose_hp time_eater_exhaust simhealth_gamble_empty_hand gamblers_brew_legality simhealth_selection_failure training_integrity e2c_observer_scope export_win_model_selftest runwin_e2c_native_parity
    runwin_e2c_production_native_parity e2c_runwin_projection_parity PROPERTIES ENVIRONMENT "PYTHONPYCACHEPREFIX=${CMAKE_BINARY_DIR}/pycache")

# Labels provide fast, intention-revealing local tiers while the unfiltered
# linux-gcc-test preset remains the authoritative full CTest suite.
set_tests_properties(battlecontext_roundtrip designer_in_spire cardqueue_overflow keys_collect
    issue_fixes relic_reward_sapphire thorns_retaliation awakened_one_stage2 darkling_victory
    poison_lose_hp time_eater_exhaust simhealth_gamble_empty_hand gamblers_brew_legality
    simhealth_selection_failure battle_equality card_pile card_pile_engine violence_large_draw_pile
    stasis_large_pile
    silver_searcher silver_wire_state
    training_integrity PROPERTIES LABELS "core")
set_tests_properties(vnettest_selftest winnettest_selftest
    e2c_observer_scope combat_knowledge silver_semantic_action runic_dome_lifecycle
    runwin_e2c_native_parity runwin_e2c_production_native_parity
    e2c_runwin_projection_parity PROPERTIES LABELS "integration")
set_tests_properties(py_compile_parity_test py_compile_analyze_ooc_factor
    check_replay_selftest check_benchmark_canary_selftest export_win_model_selftest sprt_gate_selftest
    PROPERTIES LABELS "tooling")
set_property(TEST paired_analysis_selftest check_replay_selftest
    battlecontext_roundtrip issue_fixes APPEND PROPERTY LABELS "smoke")

# Tests that import torch, xgboost, scipy or sklearn. Cloud containers lack these packages, so run
# `ctest -LE needs-ml-python` there; a failure in the rest is then a real failure.
set(STS_ML_PYTHON_TESTS
    az_py_selfplay_replay
    az_py_selfplay_targets
    az_py_selfplay_report
    az_py_selfplay_dashboard
    export_win_model_selftest
    ctm_exposure_cohorts_selftest
    ctm_hp_domain_selftest
    ctm_escape_selftest
    combat_transition_attention_ablation_selftest
    combat_transition_shared_encoder_distill_selftest
    combat_transition_potion_trajectory_selftest
    combat_transition_near_full_downstream_selftest
    combat_transition_near_full_sampler_selftest
    ctm_research_candidate_loader
    ctm_escape_runtime
    ctm_writhing_ritual_runtime
)
foreach(t IN LISTS STS_ML_PYTHON_TESTS)
    if(TEST ${t})
        set_property(TEST ${t} APPEND PROPERTY LABELS needs-ml-python)
    endif()
endforeach()

# Tier labels for entries registered above without one (outside core|smoke on purpose: the CI gate stays as is).
set(STS_INTEGRATION_LABEL_TESTS
    forced_boss_relic forced_decision a4_perturb live_silver_importer one_combat_tree_parity
    one_combat_feature_regression ironclad_card_coverage persistent_latent_damage silver_rollout_limit
    silver_learned_stop_rejects_small_boss_max silver_learned_stop_rejects_unknown_model
    silver_learned_stop_no_default_below_a20 silver_learned_stop_a20_zero_keeps_flat
    silver_learned_stop_rejects_boss_fallback_without_learned_stop silver_gold_weight_rejects_negative
    combat_transition_oracle combat_predictor_input combat_transition_native_fixture
    combat_transition_active_lizard_fixture combat_transition_fixture_contract)
set(STS_TOOLING_LABEL_TESTS
    py_compile_silver_az_mlp silver_param_screen_400_seed_guard_rejects_zero
    silver_stop_replay_seed_guard_rejects_zero vwin_refresh_seed_guard_accepts_positive
    vwin_refresh_seed_guard_rejects_zero)
set(STS_RESEARCH_REPRO_LABEL_TESTS
    screen_leaf_snapshot screen_leaf_gbm_features heart_leaf_features screen_leaf_continuations
    vwin_refresh_policy_export silver_param_screen_400_rejects_non_exact_budget
    silver_stop_replay_rejects_non_exact_budget vwin_refresh_rejects_negative_seed_start
    combat_predictor_input_contract combat_transition_contract strategic_tok_state_cache_order_selftest
    combat_transition_model_experiment_selftest ctm_pins_selftest ctm_input_encoding_selftest
    ctm_capabilities_selftest ctm_lizard_selftest ctm_exposure_cohorts_selftest ctm_hp_domain_selftest
    ctm_escape_selftest combat_transition_rng_audit_selftest combat_transition_surrogate_selftest
    combat_transition_attention_ablation_selftest combat_transition_frozen_composition_selftest
    combat_transition_potion_decoder_selftest combat_transition_stochastic_hp_selftest
    combat_transition_shared_encoder_distill_selftest combat_transition_relic_trajectory_selftest
    combat_transition_composed_selftest combat_transition_gold_selftest
    combat_transition_final_support_selftest)
foreach(label IN ITEMS integration tooling research-repro)
    string(TOUPPER "${label}" var)
    string(REPLACE "-" "_" var "${var}")
    foreach(t IN LISTS STS_${var}_LABEL_TESTS)
        if(TEST ${t})
            set_property(TEST ${t} APPEND PROPERTY LABELS ${label})
        endif()
    endforeach()
endforeach()

# az-fast: the Gen-2 (Amber self-play) stack without real self-play, i.e. every az_* / amber_* entry (C++ driver
# and encoder tests on fake nets, az_py_* above). `ctest -L az-fast`. Real self-play (tests/test_selfplay.py,
# test_selfplay_search.py, test_selfplay_ops.py) is not registered in CTest.
# Every entry must carry a tier label (core, smoke, integration, tooling or research-repro).
get_property(sts_all_tests DIRECTORY PROPERTY TESTS)
foreach(t IN LISTS sts_all_tests)
    if(t MATCHES "^(az|amber)_")
        set_property(TEST ${t} APPEND PROPERTY LABELS az-fast)
    endif()
    get_property(labels TEST ${t} PROPERTY LABELS)
    if(NOT labels MATCHES "(^|;)(core|smoke|integration|tooling|research-repro)(;|$)")
        message(WARNING "CTest entry ${t} has no tier label (core, smoke, integration, tooling, research-repro)")
    endif()
endforeach()
