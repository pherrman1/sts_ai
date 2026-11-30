# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# Gen-2 (Amber self-play) bench, run-driver and encoder test executables.

add_executable(az-bench-producer apps/az_bench_producer.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-bench-producer PRIVATE include json/include)
find_package(Threads REQUIRED)
target_link_libraries(az-bench-producer PRIVATE Threads::Threads)

add_executable(az-bench-driver apps/az_bench/az_bench_driver.cpp apps/az_bench/az_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-bench-driver PRIVATE include json/include apps/az_bench)
target_link_libraries(az-bench-driver PRIVATE Threads::Threads)

add_executable(az-run-driver apps/az_bench/az_run_driver_main.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-run-driver PRIVATE include json/include apps/az_bench)
target_link_libraries(az-run-driver PRIVATE Threads::Threads)
add_executable(az-eval-cache-test apps/az_bench/az_eval_cache_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-eval-cache-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-eval-cache-test PRIVATE Threads::Threads)
add_executable(az-pack-test apps/az_bench/az_pack_test.cpp)
target_include_directories(az-pack-test PRIVATE include apps/az_bench)
target_link_libraries(az-pack-test PRIVATE Threads::Threads)
add_executable(az-utility-test apps/az_bench/az_utility_test.cpp)
target_include_directories(az-utility-test PRIVATE include json/include apps/az_bench)
add_executable(az-explore-amber-test apps/az_bench/az_explore_amber_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-explore-amber-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-explore-amber-test PRIVATE Threads::Threads)
# Behaviour-identity probe of the run driver (live / bench / leaf configurations, row-hash fake net); run by
# tools/agent/behaviour_identity.py (tiers A2-*), not by CTest.
add_executable(az-identity apps/az_bench/az_identity_main.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-identity PRIVATE include json/include apps/az_bench)
target_link_libraries(az-identity PRIVATE Threads::Threads)
add_executable(az-singing-bowl-test apps/az_bench/az_singing_bowl_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-singing-bowl-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-singing-bowl-test PRIVATE Threads::Threads)
add_executable(az-ooc-potion-test apps/az_bench/az_ooc_potion_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-ooc-potion-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-ooc-potion-test PRIVATE Threads::Threads)
add_executable(az-force-keys-test apps/az_bench/az_force_keys_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-force-keys-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-force-keys-test PRIVATE Threads::Threads)
add_executable(az-force-rewards-test apps/az_bench/az_force_rewards_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-force-rewards-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-force-rewards-test PRIVATE Threads::Threads)
add_executable(az-force-potions-canon-test apps/az_bench/az_force_potions_canon_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-force-potions-canon-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-force-potions-canon-test PRIVATE Threads::Threads)
add_executable(az-merge-cards-test apps/az_bench/az_merge_cards_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-merge-cards-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-merge-cards-test PRIVATE Threads::Threads)
add_executable(az-fair-view-test apps/az_bench/az_fair_view_test.cpp apps/az_bench/az_run_driver.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(az-fair-view-test PRIVATE include json/include apps/az_bench)
target_link_libraries(az-fair-view-test PRIVATE Threads::Threads)

add_executable(amber_encoder_test tests/amber_encoder_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(amber_encoder_test PRIVATE include json/include)

add_executable(amber_game_encoder_test tests/amber_game_encoder_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(amber_game_encoder_test PRIVATE include json/include)

add_executable(amber_chance_rule_test tests/amber_chance_rule_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(amber_chance_rule_test PRIVATE include json/include)
