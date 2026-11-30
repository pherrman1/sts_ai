# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# Core engine object libraries and standalone engine tools.

add_library(sts_core_objects OBJECT ${sts_lightspeed_SOURCES})
target_include_directories(sts_core_objects PUBLIC include)
target_include_directories(sts_core_objects PUBLIC json/include)

# Real live Runic-Dome lifecycle coverage: the observer is configured before
# battle init and exercises monster turns, chained rerolls, and intent query.
add_executable(runic-dome-lifecycle-test apps/runic_dome_lifecycle_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
set_target_properties(runic-dome-lifecycle-test PROPERTIES OUTPUT_NAME runic_dome_lifecycle_test)
target_include_directories(runic-dome-lifecycle-test PRIVATE include json/include)
target_link_options(runic-dome-lifecycle-test PRIVATE -Wl,--gc-sections)

# Same-turn infinity oracle: research executable, no production linkage.
add_executable(combat-infinity-oracle apps/combat_infinity_oracle.cpp $<TARGET_OBJECTS:sts_core_objects>)
set_target_properties(combat-infinity-oracle PROPERTIES OUTPUT_NAME combat_infinity_oracle)
target_include_directories(combat-infinity-oracle PRIVATE include json/include)

# Default-off observer neutrality: live combat core only.
add_executable(combat-knowledge-neutrality-test apps/combat_knowledge_neutrality_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
set_target_properties(combat-knowledge-neutrality-test PROPERTIES OUTPUT_NAME combat_knowledge_neutrality_test)
target_include_directories(combat-knowledge-neutrality-test PRIVATE include json/include)
target_link_options(combat-knowledge-neutrality-test PRIVATE -Wl,--gc-sections)

add_executable(expert-seed-probe apps/expert_seed_probe.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(expert-seed-probe PUBLIC include)
target_include_directories(expert-seed-probe PUBLIC json/include)

add_executable(expert-replay-probe apps/expert_replay_probe.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(expert-replay-probe PUBLIC include)
target_include_directories(expert-replay-probe PUBLIC json/include)

add_executable(run_goal_test tests/run_goal_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(run_goal_test PRIVATE include json/include)

add_executable(policy_mlp_exact_test tests/policy_mlp_exact_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(policy_mlp_exact_test PRIVATE include json/include)

add_executable(prior_pick_cache_test tests/prior_pick_cache_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(prior_pick_cache_test PRIVATE include json/include)

add_executable(combat-tok-net-tool apps/combat_tok_net_tool.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(combat-tok-net-tool PRIVATE include json/include)

# Research tooling: exact expectimax baseline for native Silver on small
# combats. Its own copy of the engine is compiled with STS_EXACT_CHANCE (exact
# chance enumeration hooks, include/game/ExactChance.h); no other target sees
# the define. Not built by default.
add_library(sts_core_exact_objects OBJECT EXCLUDE_FROM_ALL ${sts_lightspeed_SOURCES})
target_include_directories(sts_core_exact_objects PUBLIC include json/include)
target_compile_definitions(sts_core_exact_objects PUBLIC STS_EXACT_CHANCE)
add_executable(exact_combat_solver EXCLUDE_FROM_ALL apps/exact_combat_solver.cpp apps/exact_solver/exact_solver.cpp
    apps/exact_solver/exact_roots.cpp $<TARGET_OBJECTS:sts_core_exact_objects>)
target_include_directories(exact_combat_solver PRIVATE include json/include)
target_compile_definitions(exact_combat_solver PRIVATE STS_EXACT_CHANCE)
link_ctm_crypto(exact_combat_solver)
