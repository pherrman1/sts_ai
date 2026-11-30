# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# pybind11 Python modules (slaythespire, az_bench_native, az_bench_live).

# The pybind11 module needs CPython development headers (python3-dev). Core
# targets (one_combat, unit-test) must not depend on them, so the
# module is skipped with a warning when headers are absent.
find_package(Python COMPONENTS Interpreter Development.Module QUIET)
if(Python_Development.Module_FOUND)
    add_subdirectory(pybind11)
    # Keep native executables on non-PIC objects: Release throughput is
    # materially slower when their LTO inputs are compiled with -fPIC. The
    # shared Python module gets a dedicated hidden/PIC object collection.
    add_library(sts_core_pic_objects OBJECT ${sts_lightspeed_SOURCES})
    set_target_properties(sts_core_pic_objects PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    target_include_directories(sts_core_pic_objects PUBLIC include)
    target_include_directories(sts_core_pic_objects PUBLIC json/include)
    pybind11_add_module(slaythespire
        bindings/slaythespire.cpp
        bindings/bindings-util.cpp
        $<TARGET_OBJECTS:sts_core_pic_objects>)
    target_include_directories(slaythespire PUBLIC include)
    target_include_directories(slaythespire PUBLIC json/single_include)
    target_include_directories(slaythespire PUBLIC bindings)
    # Stage 0 bench, part 3: the end-to-end producer for a Python / GPU net (tools/az_bench/e2e_bench.py).
    pybind11_add_module(az_bench_native
        apps/az_bench/az_bench_module.cpp
        apps/az_bench/az_driver.cpp
        apps/az_bench/az_run_driver.cpp
        $<TARGET_OBJECTS:sts_core_pic_objects>)
    target_include_directories(az_bench_native PRIVATE include json/include apps/az_bench)
    # The same module with the live out-of-combat importer (GameState.from_live; decision explainability advisor,
    # tools/az_bench/amber_advisor.py). Built only on request (cmake --build ... --target az_bench_live), so the
    # self-play module and its build time stay as they are.
    pybind11_add_module(az_bench_live EXCLUDE_FROM_ALL
        apps/az_bench/az_bench_module.cpp
        apps/az_bench/az_driver.cpp
        apps/az_bench/az_run_driver.cpp
        apps/one_combat/live_ooc_state.cpp
        apps/one_combat/live_ooc_importer.cpp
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
        apps/one_combat/combat_transition_native_contract.cpp
        $<TARGET_OBJECTS:sts_core_pic_objects>)
    target_include_directories(az_bench_live PRIVATE include json/include apps/az_bench apps)
    target_compile_definitions(az_bench_live PRIVATE STS_AZ_LIVE_IMPORT=1 STS_LIVE_ADVISOR=1
                               AZ_BENCH_MODULE_NAME=az_bench_live)
    link_ctm_crypto(az_bench_live)
else()
    message(WARNING "Python development headers not found; skipping the slaythespire pybind11 module")
endif()
