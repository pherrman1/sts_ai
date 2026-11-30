# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# unit-test (apps/test.cpp dispatcher) and small offline test executables.

# "test" is reserved by CTest, so the manual dispatcher target is unit-test
# with OUTPUT_NAME "test" to keep the build/test binary path stable.
add_executable(unit-test apps/test.cpp
    apps/test_ooc_reward_continuation.cpp apps/test_ooc_semantic.cpp
    apps/test_ooc_semantic_pipeline.cpp
    apps/unit_tests/card_pile_tests.cpp apps/unit_tests/java_parity_tests.cpp
    apps/unit_tests/ooc_semantic_smith_tests.cpp apps/unit_tests/silver_search_tests.cpp
    apps/unit_tests/silver_wire_tests.cpp apps/unit_tests/simulator_fidelity_tests.cpp
    apps/unit_tests/test_support.cpp
    apps/one_combat/combat_predictor_input.cpp
    apps/one_combat/combat_transition.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
set_target_properties(unit-test PROPERTIES OUTPUT_NAME test)
target_include_directories(unit-test PUBLIC include)
target_link_directories(unit-test PUBLIC json::nlohmann_json)
target_include_directories(unit-test PUBLIC json/include)

add_executable(combat-predictor-input-test
    apps/combat_predictor_input_test.cpp
    apps/one_combat/combat_predictor_input.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(combat-predictor-input-test PUBLIC include json/include)

# Offline generic planner test: no simulator or production policy dependency.
add_executable(ooc-mcts-test apps/ooc_mcts_test.cpp src/sim/search/OocMctsPlanner.cpp)
target_include_directories(ooc-mcts-test PRIVATE include)
