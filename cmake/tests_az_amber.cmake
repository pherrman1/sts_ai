# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: Gen-2 (Amber self-play) C++ driver and encoder tests.

# Stage 0 throughput bench, part 2 (tools/az_bench/README.md): CPU positions per second of copy + step + enumerate +
# encode over threads. Smoke: one short run on the wire sample.
add_test(NAME az_bench_producer_smoke COMMAND $<TARGET_FILE:az-bench-producer>
         ${CMAKE_SOURCE_DIR}/tests/data/combat_net_wire_sample.jsonl --threads 2 --seconds 0.3 --games 4)
set_tests_properties(az_bench_producer_smoke PROPERTIES LABELS "core;smoke")

# Stage 0 bench, part 3: end-to-end producer (worker threads, request queue, batching) with a fake net (C++ only).
add_test(NAME az_bench_driver_smoke COMMAND $<TARGET_FILE:az-bench-driver>
         ${CMAKE_SOURCE_DIR}/tests/data/combat_net_wire_sample.jsonl --workers 2 --games 8 --batch 16 --seconds 0.5)
set_tests_properties(az_bench_driver_smoke PROPERTIES LABELS "core;smoke")

# Stage 1 self-play: whole-run driver (combat + out-of-combat Gumbel search, training samples) with a fake net.
add_test(NAME az_run_driver_smoke COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300)
set_tests_properties(az_run_driver_smoke PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_rng_fix COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300 --rng-fix)
set_tests_properties(az_run_driver_rng_fix PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_aux_fights COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300 --aux-fights)
set_tests_properties(az_run_driver_aux_fights PROPERTIES LABELS "core;smoke")
# A fight decided before its first decision (Neow's Lament + Mercury Hourglass: the monsters start at 1 HP and take 3 at
# the start of turn 1) is left as won, not counted as a no-legal-action stall (§842). Also runs the stall log (--stall-log).
add_test(NAME az_run_driver_fight_start_end COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 2 --runs 6 --fast
         --test-relic NEOWS_LAMENT --test-relic MERCURY_HOURGLASS --stall-log az_run_driver_fight_start_end.jsonl)
set_tests_properties(az_run_driver_fight_start_end PROPERTIES LABELS "core;smoke"
                     PASS_REGULAR_EXPRESSION "no_legal 0; fights ended at start [1-9]")
# Stall log write path (--stall-log): a 1-move fight cap makes every run stall, one record each.
add_test(NAME az_run_driver_stall_log COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 1 --runs 2 --fast
         --seed-base 1 --max-fight-moves 1 --stall-log az_run_driver_stall_log.jsonl)
set_tests_properties(az_run_driver_stall_log PROPERTIES LABELS "core;smoke"
                     PASS_REGULAR_EXPRESSION "stall log: [1-9][0-9]* records")
# The kill-switches folded 2026-11-30 (STS_AZ_FIGHT_START_END and nine more) fail closed when set, before any run starts.
add_test(NAME az_run_driver_removed_env COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 1 --runs 1 --fast)
set_tests_properties(az_run_driver_removed_env PROPERTIES LABELS "core;smoke" ENVIRONMENT "STS_AZ_FIGHT_START_END=0"
                     PASS_REGULAR_EXPRESSION "STS_AZ_FIGHT_START_END was removed 2026-11-30 \\(fix is unconditional\\); unset it")
# The three Silver wire queue switches folded 2026-11-30 (W4-P3) fail at RunDriver construction, not mid-run in a worker.
foreach(name STS_SILVER_MONSTER_REACTION_QUEUE STS_SILVER_HALF_DEAD_SET_MOVE_QUEUE STS_SILVER_HEX_DAZED_QUEUE)
  add_test(NAME az_run_driver_removed_env_${name} COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 1 --runs 1 --fast)
  set_tests_properties(az_run_driver_removed_env_${name} PROPERTIES LABELS "core;smoke" ENVIRONMENT "${name}=1"
                       PASS_REGULAR_EXPRESSION "${name} was removed 2026-11-30 \\(fix is unconditional\\); unset it")
endforeach()
# The engine's STS_*_FIX kill-switches folded 2026-11-30 fail closed the same way, even when set to the old default.
add_test(NAME az_run_driver_removed_engine_fix_env COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 1 --runs 1 --fast)
set_tests_properties(az_run_driver_removed_engine_fix_env PROPERTIES LABELS "core;smoke"
                     ENVIRONMENT "STS_CURL_UP_LETHAL_FIX=1"
                     PASS_REGULAR_EXPRESSION "STS_CURL_UP_LETHAL_FIX was removed 2026-11-30 \\(fix is unconditional\\); unset it")
# Death log (--death-log, diagnostic, default off): one record per finished run.
add_test(NAME az_run_driver_death_log COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300 --death-log az_run_driver_death_log.jsonl)
set_tests_properties(az_run_driver_death_log PROPERTIES LABELS "core;smoke"
                     PASS_REGULAR_EXPRESSION "death log: 6 records")
add_test(NAME az_run_driver_aux_fights_compact COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300 --aux-fights --compact-samples)
set_tests_properties(az_run_driver_aux_fights_compact PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_enemy_tokens COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300 --enemy-tokens --aux-fights --compact-samples)
set_tests_properties(az_run_driver_enemy_tokens PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_explore COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 24 --fast
         --seed-base 1 --seconds 300 --explore-c 0.5 --pick-target 0.2 --test-hp 300)
set_tests_properties(az_run_driver_explore PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_explore_amber COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 24 --fast
         --seed-base 1 --seconds 300 --explore-amber --pick-target 0.2 --test-hp 300)
set_tests_properties(az_run_driver_explore_amber PROPERTIES LABELS "core;smoke")
# --explore-per-offer (2026-11-19): the pick-rate target counts the runs that offered the item; exploration still acts
add_test(NAME az_run_driver_explore_per_offer COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 24 --fast
         --seed-base 1 --seconds 300 --explore-amber --explore-per-offer --pick-target 0.5 --test-hp 300)
set_tests_properties(az_run_driver_explore_per_offer PROPERTIES LABELS "core;smoke")
# --explore-gap-search / --explore-deck-only (2026-11-19, default off): gap in the search's root score; cards, relics
# and potions only (the driver checks the per-class counters partition the totals and that no option is tried)
add_test(NAME az_run_driver_explore_variants COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 24 --fast
         --seed-base 1 --seconds 300 --explore-amber --explore-per-offer --explore-gap-search --explore-deck-only
         --pick-target 0.5 --test-hp 300)
set_tests_properties(az_run_driver_explore_variants PROPERTIES LABELS "core;smoke")
# --explore-clean-keys (2026-11-21, default off): pick-rate items without shop slot / price / affordability
add_test(NAME az_run_driver_explore_clean_keys COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 24 --fast
         --seed-base 1 --seconds 300 --explore-amber --explore-clean-keys --pick-target 0.2 --test-hp 300)
set_tests_properties(az_run_driver_explore_clean_keys PROPERTIES LABELS "core;smoke")
# --utility amber2 (2026-11-20): Amber Eye's later utility (P(win) + 0.25 H out of combat, F + 0.5 H in combat);
# the fake net passes outcome distributions
add_test(NAME az_run_driver_utility_amber2 COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 12 --fast
         --seed-base 1 --seconds 300 --utility amber2 --test-hp 300)
set_tests_properties(az_run_driver_utility_amber2 PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_utility_amber2_root COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 12
         --fast --seed-base 1 --seconds 300 --utility amber2-root --test-hp 300)
set_tests_properties(az_run_driver_utility_amber2_root PROPERTIES LABELS "core;smoke")
# amber2-root keeps the floor (per-state amber2 collapses with --cross-combat on a fake net: 2.98 vs 4.56 at 300 runs).
add_test(NAME az_run_driver_amber2_root_floor COMMAND ${CMAKE_COMMAND}
         -DDRIVER=$<TARGET_FILE:az-run-driver>
         "-DARGS=--workers;4;--games;4;--runs;300;--seed-base;778000;--seconds;800;--utility;amber2-root;--cross-combat;--sim-help;--q-rescale;--c-scale;0.1;--asc;0"
         -DMIN_FLOOR=4.0 -P ${CMAKE_SOURCE_DIR}/cmake/CheckMeanFloor.cmake)
set_tests_properties(az_run_driver_amber2_root_floor PROPERTIES LABELS "core;smoke")
# Savescum (RunConfig::savescum): the search's child of every played action is the real next decision state
# (fingerprint incl. RNG states and draw order), with and without the Amber search rules.
add_test(NAME az_run_driver_savescum COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --savescum --seed-base 31 --seconds 300)
set_tests_properties(az_run_driver_savescum PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_savescum_amber COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --savescum --chance-on-reveal --cross-combat --sim-help --seed-base 37 --seconds 300)
set_tests_properties(az_run_driver_savescum_amber PROPERTIES LABELS "core;smoke")
# Evaluation cache of the stage 1 driver is exact: same moves and samples with and without it (hash fake net).
add_test(NAME az_eval_cache COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast)
set_tests_properties(az_eval_cache PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_amber COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast --utility amber)
set_tests_properties(az_eval_cache_amber PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_ema COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast --ema 0.9)
set_tests_properties(az_eval_cache_ema PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_ema_amber COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast --utility amber --ema 0.9)
set_tests_properties(az_eval_cache_ema_amber PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_ema_all COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast --ema 0.9 --ema-all)
set_tests_properties(az_eval_cache_ema_all PROPERTIES LABELS "core;smoke")
# Parallel search nodes (RunConfig::parallelNodes): waves of several evaluations per run; the games do not depend on
# how the answers are batched (and, as without it, not on the evaluation cache).
add_test(NAME az_parallel_nodes COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast --parallel-nodes 4)
set_tests_properties(az_parallel_nodes PROPERTIES LABELS "core;smoke")
add_test(NAME az_parallel_nodes_amber COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
         --parallel-nodes 4 --amber-search --utility amber --ema 0.9 --compact)
set_tests_properties(az_parallel_nodes_amber PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_parallel_nodes COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6
         --seed-base 1 --seconds 300 --parallel-nodes 4 --savescum --utility amber2-root)
set_tests_properties(az_run_driver_parallel_nodes PROPERTIES LABELS "core;smoke")
# Packed tokens (only live tokens to the GPU) carry the same rows as the [R][T] layout.
add_test(NAME az_pack_packed_tokens COMMAND $<TARGET_FILE:az-pack-test>)
set_tests_properties(az_pack_packed_tokens PROPERTIES LABELS "core;smoke")
# Utility AMBER (Amber Eye's H from a per-floor HP head) and the keyless act 3 victory fix (2026-11-17, default off):
# the formula / terminal / label unit test, and driver runs whose per-floor labels are checked (--test-hp 300 reaches
# late floors).
add_test(NAME az_utility_test COMMAND $<TARGET_FILE:az-utility-test>)
set_tests_properties(az_utility_test PROPERTIES LABELS "core;smoke")
# Amber Eye exploration (2026-11-17, default off): the per-item c bisection (amberExploreC).
add_test(NAME az_explore_amber_test COMMAND $<TARGET_FILE:az-explore-amber-test>)
set_tests_properties(az_explore_amber_test PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_amber COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 12 --fast
         --seed-base 1 --seconds 300 --utility amber --test-hp 300)
set_tests_properties(az_run_driver_amber PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_keyless COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300 --keyless-hp)
set_tests_properties(az_run_driver_keyless PROPERTIES LABELS "core;smoke")
# Search flags (no Gumbel noise on fast moves, Gumbel MuZero completed-Q rescale): the transform's arithmetic, and
# full runs with both flags on give valid samples.
# Amber Eye search rules (--chance-on-reveal, --cross-combat, --sim-help; 2026-11-17): each alone and together, with
# high test HP so runs reach fights won inside the search; the main checks each rule acts when on and is inert off.
foreach(rule chance-on-reveal cross-combat sim-help)
    add_test(NAME az_run_driver_${rule} COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
        --test-hp 900 --${rule})
    set_tests_properties(az_run_driver_${rule} PROPERTIES LABELS "core;smoke")
endforeach()
add_test(NAME az_run_driver_amber_search COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
    --test-hp 900 --chance-on-reveal --cross-combat --sim-help --max-pending 0)
set_tests_properties(az_run_driver_amber_search PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_amber_search COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --amber-search)
set_tests_properties(az_eval_cache_amber_search PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_ema_hp COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --amber-search --ema 0.9 --ema-hp)
set_tests_properties(az_eval_cache_ema_hp PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_ema_hp_amber COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --utility amber --amber-search --ema 0.9 --ema-hp --compact)
set_tests_properties(az_eval_cache_ema_hp_amber PROPERTIES LABELS "core;smoke")
# A net row with a NaN floor HP distribution: skipped in the EMA chain (counted), the targets stay well-formed.
add_test(NAME az_eval_cache_ema_hp_nan COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --utility amber --amber-search --ema 0.9 --ema-hp --hp-nan-every 7)
set_tests_properties(az_eval_cache_ema_hp_nan PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_ema_hp_parallel COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --utility amber --amber-search --ema 0.9 --ema-hp --parallel-nodes 4)
set_tests_properties(az_eval_cache_ema_hp_parallel PROPERTIES LABELS "core;smoke")
# RunConfig::rootTarget 1 (policy) / 2 (pick): the same moves and samples as the tree reading, other targets.
add_test(NAME az_eval_cache_root_target_policy COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --utility amber --amber-search --ema 0.9 --ema-hp --parallel-nodes 4 --root-target 1)
set_tests_properties(az_eval_cache_root_target_policy PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_root_target_pick COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --utility amber --amber-search --ema 0.9 --ema-hp --root-target 2)
set_tests_properties(az_eval_cache_root_target_pick PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_amber_search_ema COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
    --amber-search --ema 0.9)
set_tests_properties(az_eval_cache_amber_search_ema PROPERTIES LABELS "core;smoke")
# Compact sample storage (RunConfig::compactSamples): the same runs and samples, token for token, as copied samples.
add_test(NAME az_eval_cache_compact COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 6 --seed-base 1 --fast
    --utility amber --amber-search --ema 0.9 --compact)
set_tests_properties(az_eval_cache_compact PROPERTIES LABELS "core;smoke")
add_test(NAME az_eval_cache_gen COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
         --amber-search --cache-cap 16 --cache-gen)
set_tests_properties(az_eval_cache_gen PROPERTIES LABELS "core;smoke")
add_test(NAME az_lazy_leaf_state COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
         --amber-search --lazy)
set_tests_properties(az_lazy_leaf_state PROPERTIES LABELS "core;smoke")
add_test(NAME az_lazy_leaf_state_parallel COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
         --amber-search --lazy --parallel-nodes 4 --ema 0.9 --ema-hp)
set_tests_properties(az_lazy_leaf_state_parallel PROPERTIES LABELS "core;smoke")
add_test(NAME az_leaf_rollout COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
         --utility amber --amber-search --leaf-rollout 0.5)
set_tests_properties(az_leaf_rollout PROPERTIES LABELS "core;smoke")
add_test(NAME az_leaf_rollout_parallel COMMAND $<TARGET_FILE:az-eval-cache-test> --runs 3 --seed-base 1 --fast
         --amber-search --parallel-nodes 4 --ema 0.9 --ema-hp --leaf-rollout 0.5)
set_tests_properties(az_leaf_rollout_parallel PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_compact COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
    --test-hp 900 --utility amber --chance-on-reveal --cross-combat --sim-help --max-pending 0 --compact-samples)
set_tests_properties(az_run_driver_compact PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_qtransform COMMAND $<TARGET_FILE:az-run-driver> --self-test-q)
set_tests_properties(az_run_driver_qtransform PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_search_flags COMMAND $<TARGET_FILE:az-run-driver> --workers 2 --games 3 --runs 6 --fast
         --seed-base 1 --seconds 300 --no-fast-noise --q-rescale --c-scale 0.1)
set_tests_properties(az_run_driver_search_flags PROPERTIES LABELS "core;smoke")
# Singing Bowl in the run driver's out-of-combat action list (azbench::appendSingingBowlActions).
add_test(NAME az_singing_bowl_test COMMAND $<TARGET_FILE:az-singing-bowl-test>)
set_tests_properties(az_singing_bowl_test PROPERTIES LABELS "core;smoke")
# Out-of-combat potion discards and drinks in the run driver's action list (appendPotionReplacementDiscards, appendOocPotionDrinks).
add_test(NAME az_ooc_potion_test COMMAND $<TARGET_FILE:az-ooc-potion-test>)
set_tests_properties(az_ooc_potion_test PROPERTIES LABELS "core;smoke")
# Heart-key backstops during the curriculum (--force-keys; 2026-11-18, default off): the ADR-0063 restriction of the
# out-of-combat actions on synthetic states, and whole runs (one worker: deterministic) in which the backstops act and
# no run passes the Act-3 boss without the three keys (the same runs without the flag have a keyless Act-3 end).
add_test(NAME az_force_keys_test COMMAND $<TARGET_FILE:az-force-keys-test>)
set_tests_properties(az_force_keys_test PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_force_keys COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 4 --runs 12 --fast
    --seed-base 1 --seconds 300 --test-hp 5000 --max-fight-moves 2000 --force-keys)
set_tests_properties(az_run_driver_force_keys PROPERTIES LABELS "core;smoke")
# Forced reward choices (--force-rewards; 2026-11-19, default off): the chest / reward-relic restriction on synthetic
# states, and whole runs (one worker, Amber's simulator help) in which relics are forced and no chest stays closed.
add_test(NAME az_force_rewards_test COMMAND $<TARGET_FILE:az-force-rewards-test>)
set_tests_properties(az_force_rewards_test PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_force_rewards COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 4 --runs 12 --fast
    --seed-base 1 --seconds 300 --test-hp 5000 --max-fight-moves 2000 --sim-help --force-rewards)
set_tests_properties(az_run_driver_force_rewards PROPERTIES LABELS "core;smoke")
# Reward potions (--force-potions) and duplicate card selections (--ooc-canon; 2026-11-20, both default off): the
# restrictions on synthetic states, and whole runs (one worker, Amber's simulator help) in which both act.
add_test(NAME az_force_potions_canon_test COMMAND $<TARGET_FILE:az-force-potions-canon-test>)
set_tests_properties(az_force_potions_canon_test PROPERTIES LABELS "core;smoke")
add_test(NAME az_run_driver_force_potions_canon COMMAND $<TARGET_FILE:az-run-driver> --workers 1 --games 4 --runs 12
    --fast --seed-base 1 --seconds 300 --test-hp 5000 --max-fight-moves 2000 --sim-help --force-rewards --force-potions
    --ooc-canon)
set_tests_properties(az_run_driver_force_potions_canon PROPERTIES LABELS "core;smoke")
# Card stacks (search::amberMergeCards) over whole-run driver states: same cards and counts, references follow.
add_test(NAME az_merge_cards COMMAND $<TARGET_FILE:az-merge-cards-test> --runs 6 --seed-base 1 --test-hp 300)
set_tests_properties(az_merge_cards PROPERTIES LABELS "core;smoke")
# Fair play of the stage 1 driver's combat view (ADR-0002): fights differing only in hidden draw order (and, under
# Runic Dome, rolled intents) give identical net inputs and identical search paths.
add_test(NAME az_fair_view COMMAND $<TARGET_FILE:az-fair-view-test> --fights 40)
set_tests_properties(az_fair_view PROPERTIES LABELS "core;smoke")

# Native Amber-token combat encoder (stage 0 of the self-play loop assessment): every wire-encoded field reaches the
# tokens, determinism, capacity cut counting and live action src / tgt, on the wire sample.
add_test(NAME amber_encoder COMMAND $<TARGET_FILE:amber_encoder_test>
         ${CMAKE_SOURCE_DIR}/tests/data/combat_net_wire_sample.jsonl)
set_tests_properties(amber_encoder PROPERTIES LABELS "core;smoke")

# Out-of-combat Amber encoder (stage 1 self-play loop): random-legal whole A20 runs with battles skipped (fixed test
# seeds 1..200, no evaluation), every screen and action type, live src / tgt, distinct tuples, determinism, and
# byte-identical tokens after scrambling private state.
add_test(NAME amber_game_encoder COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:amber_game_encoder_test> 200)
set_tests_properties(amber_game_encoder PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
# The same with the raised MAP limit (selfplay.py --map-tokens 48, STS_AZ_MAP_TOKENS).
add_test(NAME amber_game_encoder_map48 COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:amber_game_encoder_test> 200)
set_tests_properties(amber_game_encoder_map48 PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke"
    ENVIRONMENT "STS_AZ_MAP_TOKENS=48")

# Amber Eye's out-of-combat chance rule (stage 1 --chance-on-reveal): a step the detector calls deterministic has the
# same public result under resampled hidden state (random-legal A20 runs, battles skipped, fixed test seeds 1..60).
add_test(NAME amber_chance_rule COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:amber_chance_rule_test> 60)
set_tests_properties(amber_chance_rule PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
