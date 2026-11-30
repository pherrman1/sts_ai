# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: engine oracle, search and combat-net parity tests.

add_test(NAME combat_infinity_oracle COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:combat-infinity-oracle> --fixtures)
set_tests_properties(combat_infinity_oracle PROPERTIES LABELS "core;research-repro")
add_test(NAME run_goal COMMAND $<TARGET_FILE:run_goal_test>)
set_tests_properties(run_goal PROPERTIES LABELS "core;smoke")

# predictPolicyMlp stays bit-identical to the plain reference loops (Silver
# prior playouts take its argmax).
add_test(NAME policy_mlp_exact COMMAND $<TARGET_FILE:policy_mlp_exact_test>
         ${CMAKE_SOURCE_DIR}/models/combat_policy_mlp_g7f_E.txt)
set_tests_properties(policy_mlp_exact PROPERTIES LABELS "core;smoke")

# The exact prior-playout pick cache (#1051) returns the uncached prior's argmax on real playout states.
add_test(NAME prior_pick_cache COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:prior_pick_cache_test> ${CMAKE_SOURCE_DIR}/models/combat_policy_mlp_g7f_E.txt)
set_tests_properties(prior_pick_cache PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")

# Native combat net (combat plan stage 3): the encoder matches tools/combat_net's Python encoder and the forward pass
# matches PyTorch on a fixture (tools/combat_net/make_native_fixture.py).
add_test(NAME combat_tok_net_parity COMMAND $<TARGET_FILE:combat-tok-net-tool> check
         ${CMAKE_SOURCE_DIR}/tests/data/combat_tok_net_tiny.ctn ${CMAKE_SOURCE_DIR}/tests/data/combat_tok_net_fixture.json)
set_tests_properties(combat_tok_net_parity PROPERTIES LABELS "core;smoke")
# The same with the per-edge Q head (value-net-as-leaf V1; make_native_fixture.py --q-head).
add_test(NAME combat_tok_net_q_parity COMMAND $<TARGET_FILE:combat-tok-net-tool> check
         ${CMAKE_SOURCE_DIR}/tests/data/combat_tok_net_tiny_q.ctn ${CMAKE_SOURCE_DIR}/tests/data/combat_tok_net_q_fixture.json)
set_tests_properties(combat_tok_net_q_parity PROPERTIES LABELS "core;smoke")
