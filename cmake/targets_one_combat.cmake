# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# one_combat, the live advisor and their gen-1 test and probe executables.

add_executable(native_ooc_card_win_rank_test tests/native_ooc_card_win_rank_test.cpp
    apps/one_combat/ooc_native_fallback.cpp apps/one_combat/run_features.cpp
    apps/one_combat/compact_tree.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(native_ooc_card_win_rank_test PRIVATE include json/include apps)

add_executable(native_ooc_shop_features_test tests/native_ooc_shop_features_test.cpp
    apps/one_combat/ooc_native_fallback.cpp apps/one_combat/run_features.cpp
    apps/one_combat/compact_tree.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(native_ooc_shop_features_test PRIVATE include json/include apps)

add_executable(test_ooc_public_futures apps/test_ooc_public_futures.cpp
    apps/one_combat/ooc_native_fallback.cpp apps/one_combat/run_features.cpp
    apps/one_combat/compact_tree.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(test_ooc_public_futures PRIVATE include json/include apps)

add_executable(one_combat apps/one_combat.cpp apps/combat_model_diagnostics.cpp
    apps/one_combat/training_provenance.cpp
    apps/one_combat/bestbench.cpp
    apps/one_combat/ooc_counterfactual.cpp
    apps/one_combat/act_fight_probe.cpp
    apps/one_combat/strategic_gate.cpp
    apps/one_combat/card_cf_maps.cpp
    apps/one_combat/ooc_leaf_capture.cpp
    apps/one_combat/ooc_leaf_capture_sink.cpp
    apps/one_combat/screen_leaf_snapshot.cpp
    apps/one_combat/screen_leaf_continuations.cpp
    apps/one_combat/screen_leaf_net.cpp
    apps/one_combat/screen_leaf_gbm.cpp
    apps/one_combat/heart_leaf.cpp
    apps/one_combat/run_features.cpp apps/one_combat/compact_tree.cpp
    apps/one_combat/combat_predictor_input.cpp
    apps/one_combat/combat_transition.cpp
    apps/one_combat/e2c_capture.cpp
    apps/one_combat/ooc_mcts_adapter.cpp
    apps/one_combat/ooc_mcts_live_config.cpp
    apps/one_combat/ooc_mcts_leaf_probe.cpp
    apps/one_combat/ooc_mcts_policy_step.cpp
    apps/one_combat/ooc_mcts_adapter_selftest.cpp
    apps/one_combat/ooc_selective_silver_audit.cpp
    apps/one_combat/ooc_selective_silver_sampler.cpp
    apps/one_combat/ooc_native_fallback.cpp
    apps/one_combat/combat_transition_near_full.cpp
    apps/one_combat/combat_transition_runtime.cpp
    apps/one_combat/ctm_calibration.cpp apps/one_combat/ctm_manifests.cpp apps/one_combat/combat_transition_samplers.cpp
    apps/one_combat/combat_transition_native_contract.cpp
    apps/one_combat/ooc_policy.cpp
    apps/one_combat/ooc_v4_encoding.cpp
    apps/one_combat/run_driver.cpp
    apps/one_combat/a4_perturb.cpp
    apps/one_combat/ooc_tree_rules.cpp
    apps/one_combat/heart_outcome_capture.cpp
    apps/one_combat/expert_replay.cpp
    apps/one_combat/heart1_features.cpp
    apps/one_combat/heart1_kernels.cpp
    apps/one_combat/heart1_net.cpp
    apps/one_combat/heart1_runtime.cpp
    apps/one_combat/heart1_commands.cpp
    apps/one_combat/silver_price_table.cpp
    apps/one_combat/heart1_record_invariance.cpp
    apps/one_combat/rollout_student.cpp
    apps/one_combat/differential_state.cpp
    apps/one_combat/differential_replay_native.cpp
    apps/one_combat/run_trace.cpp
    apps/one_combat/semantic_pilot.cpp
    apps/one_combat/datasets/teacher_spec.cpp
    apps/one_combat/datasets/whole_combat_gen.cpp
    apps/one_combat/datasets/vwin_collector.cpp
    apps/one_combat/datasets/combat_eval_gen.cpp
    apps/one_combat/datasets/vwin_refresh.cpp
    apps/one_combat/datasets/vwin_refresh_selftests.cpp
    apps/one_combat/datasets/boss_research_347.cpp
    apps/one_combat/datasets/ctm_silver_compare.cpp
    apps/one_combat/datasets/ctm_transition_gen.cpp
    apps/one_combat/datasets/active_lizard_gen.cpp
    apps/one_combat/datasets/endgame_root_gen.cpp
    apps/one_combat/ritual_writhing_setup.cpp
    apps/one_combat/silver_synth_gen.cpp
    apps/one_combat/silver_synth_replay.cpp
    apps/one_combat/turn_plan.cpp
    apps/one_combat/ctm_offline_score.cpp
    apps/one_combat/fight_replay.cpp
    apps/one_combat/fight_end_pairs.cpp
    apps/one_combat/strategic_gen.cpp
    apps/one_combat/ooc_checkpoint_policy.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(one_combat PUBLIC include)
target_include_directories(one_combat PUBLIC json/include)
target_include_directories(one_combat PRIVATE apps)
link_ctm_crypto(one_combat)
target_link_options(one_combat PRIVATE -Wl,--gc-sections)

# Offline full-state transport for frozen #379 replay; no generated game seeds.
add_executable(screen_leaf_snapshot_test
    apps/one_combat/screen_leaf_snapshot.cpp
    apps/one_combat/screen_leaf_snapshot_test.cpp)
target_include_directories(screen_leaf_snapshot_test PRIVATE include json/include apps/one_combat)
add_executable(screen_leaf_gbm_test
    apps/one_combat/screen_leaf_gbm.cpp
    apps/one_combat/screen_leaf_gbm_test.cpp
    apps/one_combat/compact_tree.cpp)
target_include_directories(screen_leaf_gbm_test PRIVATE include json/include apps/one_combat)
add_executable(silver_price_table_test tests/silver_price_table_test.cpp
    apps/one_combat/silver_price_table.cpp apps/one_combat/compact_tree.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(silver_price_table_test PRIVATE include json/include apps apps/one_combat)
add_executable(heart_leaf_test tests/heart_leaf_test.cpp
    apps/one_combat/heart_leaf.cpp apps/one_combat/run_features.cpp apps/one_combat/compact_tree.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(heart_leaf_test PRIVATE include json/include apps)
link_ctm_crypto(heart_leaf_test)
add_executable(screen_leaf_continuations_test
    apps/one_combat/screen_leaf_snapshot.cpp
    apps/one_combat/screen_leaf_continuations.cpp
    apps/one_combat/screen_leaf_continuations_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(screen_leaf_continuations_test PRIVATE include json/include apps/one_combat)

add_executable(combat_parity_probe apps/combat_parity_probe.cpp
    apps/one_combat/combat_parity.cpp
    apps/one_combat/live_silver_importer.cpp
    apps/one_combat/live_silver_importer_flags.cpp
    apps/one_combat/live_silver_importer_legacy.cpp
    apps/one_combat/live_silver_importer_runic_dome.cpp
    apps/one_combat/live_silver_mapping.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(combat_parity_probe PRIVATE include json/include apps)
target_link_options(combat_parity_probe PRIVATE -Wl,--gc-sections)
add_executable(combat_parity_projection_test tests/combat_parity_projection_test.cpp
    apps/one_combat/combat_parity.cpp
    apps/one_combat/live_silver_importer.cpp
    apps/one_combat/live_silver_importer_flags.cpp
    apps/one_combat/live_silver_importer_legacy.cpp
    apps/one_combat/live_silver_importer_runic_dome.cpp
    apps/one_combat/live_silver_mapping.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(combat_parity_projection_test PRIVATE include json/include apps)
target_link_options(combat_parity_projection_test PRIVATE -Wl,--gc-sections)

# Read-only newline-delimited JSON endpoint for the private live-model
# inspector.  Keep it separate from the simulator driver until a proven
# Java-game importer can construct the native observation contracts.
add_executable(one_combat_advisor
    apps/one_combat/advisor_stdio.cpp
    apps/one_combat/advisor_protocol.cpp
    apps/one_combat/live_silver_importer.cpp
    apps/one_combat/live_silver_importer_flags.cpp
    apps/one_combat/live_silver_importer_legacy.cpp
    apps/one_combat/live_silver_importer_runic_dome.cpp
    apps/one_combat/live_silver_mapping.cpp
    apps/one_combat/native_silver_advisor.cpp)
target_include_directories(one_combat_advisor PUBLIC json/include)
target_sources(one_combat_advisor PRIVATE
    apps/one_combat/live_ooc_state.cpp
    apps/one_combat/differential_state.cpp
    apps/one_combat/live_ooc_policy.cpp
    apps/one_combat/heart1_features.cpp
    apps/one_combat/heart1_kernels.cpp
    apps/one_combat/heart1_net.cpp
    apps/one_combat/heart1_runtime.cpp
    apps/one_combat/heart1_commands.cpp
    apps/one_combat/heart_leaf.cpp
    apps/one_combat/ooc_v4_encoding.cpp
    apps/one_combat/run_features.cpp
    apps/one_combat/live_ooc_importer.cpp
    apps/one_combat/ooc_mcts_adapter.cpp
    apps/one_combat/ooc_mcts_live_config.cpp
    apps/one_combat/ooc_mcts_leaf_probe.cpp
    apps/one_combat/ooc_mcts_policy_step.cpp
    apps/one_combat/ooc_mcts_adapter_selftest.cpp
    apps/one_combat/ooc_tree_rules.cpp
    apps/one_combat/ooc_native_fallback.cpp
    apps/one_combat/ooc_checkpoint_policy.cpp
    apps/one_combat/compact_tree.cpp
    apps/one_combat/combat_predictor_input.cpp
    apps/one_combat/combat_transition.cpp
    apps/one_combat/combat_transition_near_full.cpp
    apps/one_combat/combat_transition_runtime.cpp
    apps/one_combat/ctm_calibration.cpp apps/one_combat/ctm_manifests.cpp apps/one_combat/combat_transition_samplers.cpp
    apps/one_combat/combat_transition_native_contract.cpp)
target_link_libraries(one_combat_advisor PRIVATE sts_core_objects)
link_ctm_crypto(one_combat_advisor)
target_link_options(one_combat_advisor PRIVATE -Wl,--gc-sections)
target_compile_definitions(one_combat_advisor PRIVATE STS_LIVE_ADVISOR=1)

add_executable(test_live_ooc_policy apps/test_live_ooc_policy.cpp
    apps/one_combat/heart1_features.cpp apps/one_combat/heart1_kernels.cpp apps/one_combat/heart1_net.cpp
    apps/one_combat/heart1_runtime.cpp apps/one_combat/heart1_commands.cpp apps/one_combat/heart_leaf.cpp
    apps/one_combat/live_ooc_policy.cpp apps/one_combat/ooc_v4_encoding.cpp
    apps/one_combat/ooc_checkpoint_policy.cpp
    apps/one_combat/run_features.cpp apps/one_combat/ooc_mcts_adapter.cpp apps/one_combat/ooc_tree_rules.cpp
    apps/one_combat/ooc_mcts_live_config.cpp
    apps/one_combat/ooc_mcts_leaf_probe.cpp
    apps/one_combat/ooc_mcts_policy_step.cpp
    apps/one_combat/ooc_mcts_adapter_selftest.cpp
    apps/one_combat/ooc_native_fallback.cpp
    apps/one_combat/compact_tree.cpp apps/one_combat/combat_predictor_input.cpp
    apps/one_combat/combat_transition.cpp apps/one_combat/combat_transition_near_full.cpp
    apps/one_combat/combat_transition_runtime.cpp apps/one_combat/combat_transition_native_contract.cpp
    apps/one_combat/ctm_calibration.cpp apps/one_combat/ctm_manifests.cpp apps/one_combat/combat_transition_samplers.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(test_live_ooc_policy PRIVATE include json/include apps)
link_ctm_crypto(test_live_ooc_policy)
target_compile_definitions(test_live_ooc_policy PRIVATE STS_LIVE_ADVISOR=1)

add_executable(live_ooc_parity_test apps/live_ooc_parity_test.cpp
    apps/one_combat/heart1_features.cpp apps/one_combat/heart1_kernels.cpp apps/one_combat/heart1_net.cpp
    apps/one_combat/heart1_runtime.cpp apps/one_combat/heart1_commands.cpp apps/one_combat/heart_leaf.cpp
    apps/one_combat/live_ooc_state.cpp apps/one_combat/live_ooc_policy.cpp
    apps/one_combat/ooc_checkpoint_policy.cpp
    apps/one_combat/ooc_v4_encoding.cpp apps/one_combat/run_features.cpp
    apps/one_combat/ooc_mcts_adapter.cpp apps/one_combat/ooc_tree_rules.cpp apps/one_combat/compact_tree.cpp
    apps/one_combat/ooc_mcts_live_config.cpp
    apps/one_combat/ooc_mcts_leaf_probe.cpp
    apps/one_combat/ooc_mcts_policy_step.cpp
    apps/one_combat/ooc_mcts_adapter_selftest.cpp
    apps/one_combat/ooc_native_fallback.cpp
    apps/one_combat/combat_predictor_input.cpp apps/one_combat/combat_transition.cpp
    apps/one_combat/combat_transition_near_full.cpp apps/one_combat/combat_transition_runtime.cpp
    apps/one_combat/ctm_calibration.cpp apps/one_combat/ctm_manifests.cpp apps/one_combat/combat_transition_samplers.cpp
    apps/one_combat/combat_transition_native_contract.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(live_ooc_parity_test PRIVATE include json/include apps)
link_ctm_crypto(live_ooc_parity_test)
target_compile_definitions(live_ooc_parity_test PRIVATE STS_LIVE_ADVISOR=1)

add_executable(live_ctm_importer_test apps/live_ctm_importer_test.cpp
    apps/one_combat/live_ooc_importer.cpp
    apps/one_combat/combat_predictor_input.cpp
    apps/one_combat/combat_transition.cpp
    apps/one_combat/combat_transition_near_full.cpp
    apps/one_combat/combat_transition_runtime.cpp
    apps/one_combat/ctm_calibration.cpp apps/one_combat/ctm_manifests.cpp apps/one_combat/combat_transition_samplers.cpp
    apps/one_combat/combat_transition_native_contract.cpp
    apps/one_combat/compact_tree.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(live_ctm_importer_test PRIVATE include json/include)
link_ctm_crypto(live_ctm_importer_test)

add_executable(live_silver_importer_test apps/live_silver_importer_test.cpp
    apps/live_silver_importer_tests/support.cpp
    apps/live_silver_importer_tests/captured_fixtures.cpp
    apps/live_silver_importer_tests/card_misc_and_runic_dome.cpp
    apps/live_silver_importer_tests/multi_monster.cpp
    apps/live_silver_importer_tests/search_and_mechanics.cpp
    apps/live_silver_importer_tests/card_selection.cpp
    apps/live_silver_importer_tests/headbutt_grid.cpp
    apps/live_silver_importer_tests/successor_reuse.cpp
    apps/live_silver_importer_tests/generic_import.cpp
    apps/one_combat/live_silver_importer.cpp apps/one_combat/live_silver_mapping.cpp
    apps/one_combat/live_silver_importer_flags.cpp apps/one_combat/live_silver_importer_legacy.cpp
    apps/one_combat/live_silver_importer_runic_dome.cpp
    apps/one_combat/native_silver_advisor.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(live_silver_importer_test PRIVATE include json/include apps)
target_link_options(live_silver_importer_test PRIVATE -Wl,--gc-sections)

add_executable(ritual_dagger_persistence_test apps/ritual_dagger_persistence_test.cpp
    apps/one_combat/combat_transition.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(ritual_dagger_persistence_test PRIVATE include json/include apps)

add_executable(ritual_writhing_setup_test apps/test_ritual_writhing_setup.cpp
    apps/one_combat/ritual_writhing_setup.cpp apps/one_combat/combat_transition.cpp
    apps/one_combat/combat_predictor_input.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(ritual_writhing_setup_test PRIVATE include json/include apps)

add_executable(ritual_dagger_eligibility_test apps/test_ritual_dagger_eligibility.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(ritual_dagger_eligibility_test PRIVATE include json/include)

add_executable(one_combat_feature_test apps/one_combat_feature_test.cpp
    apps/one_combat/run_features.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(one_combat_feature_test PUBLIC include)
target_include_directories(one_combat_feature_test PUBLIC json/include)

add_executable(one_combat_tree_test apps/one_combat_tree_test.cpp
    apps/one_combat/compact_tree.cpp apps/one_combat/run_features.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(one_combat_tree_test PUBLIC include json/include)

add_executable(ooc_tok_net_fast_test apps/ooc_tok_net_fast_test.cpp)
target_include_directories(ooc_tok_net_fast_test PRIVATE apps)

add_executable(parity_test apps/parity_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(parity_test PUBLIC include)
target_include_directories(parity_test PUBLIC json/include)

# Captured-state probability probe; no gameplay or default integration.
add_executable(combat_transition_runtime_probe tests/combat_transition_runtime_probe.cpp
    apps/one_combat/combat_transition_near_full.cpp
    apps/one_combat/combat_transition_runtime.cpp
    apps/one_combat/ctm_calibration.cpp apps/one_combat/ctm_manifests.cpp apps/one_combat/combat_transition_samplers.cpp
    apps/one_combat/combat_transition_native_contract.cpp
    apps/one_combat/combat_predictor_input.cpp apps/one_combat/combat_transition.cpp
    apps/one_combat/compact_tree.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(combat_transition_runtime_probe PRIVATE include json/include)
link_ctm_crypto(combat_transition_runtime_probe)
