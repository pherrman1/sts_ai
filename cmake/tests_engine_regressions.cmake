# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: engine regression tests.

# SELECT_MANY order for the Amber encoders (amberBalanceMultiSelect): the first 96 masks reach every hand index; STS_AZ_MULTISELECT_BALANCED=0 restores the engine order.
add_test(NAME multiselect_order COMMAND multiselect_order_test)
set_tests_properties(multiselect_order PROPERTIES LABELS "core;smoke")
add_test(NAME multiselect_order_ascending COMMAND multiselect_order_test)
set_tests_properties(multiselect_order_ascending PROPERTIES LABELS "core;smoke" ENVIRONMENT "STS_AZ_MULTISELECT_BALANCED=0")
add_test(NAME hidden_layout_resample COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:hidden_layout_resample_test> 200)
set_tests_properties(hidden_layout_resample PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME rest_recall_filter COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:rest_recall_filter_test>)
set_tests_properties(rest_recall_filter PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME neow_transform_curse COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:neow_transform_curse_test>)
set_tests_properties(neow_transform_curse PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME engine_fidelity_fix COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:engine_fidelity_fix_test>)
set_tests_properties(engine_fidelity_fix PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME dead_target_debuff_fix COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:dead_target_debuff_fix_test>)
set_tests_properties(dead_target_debuff_fix PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME curl_up_lethal COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:curl_up_lethal_test>)
set_tests_properties(curl_up_lethal PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME combat_turn_cap COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:combat_turn_cap_test>)
set_tests_properties(combat_turn_cap PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME exhaust_empty_hand COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:exhaust_empty_hand_test>)
set_tests_properties(exhaust_empty_hand PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME blood_for_blood_copy_cost COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:blood_for_blood_copy_cost_test>)
set_tests_properties(blood_for_blood_copy_cost PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME true_grit_single_card_rng COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:true_grit_single_card_rng_test>)
set_tests_properties(true_grit_single_card_rng PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME anger_copy_cost COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:anger_copy_cost_test>)
set_tests_properties(anger_copy_cost PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME corruption_hand_cost COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:corruption_hand_cost_test>)
set_tests_properties(corruption_hand_cost PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME upgrade_cost_delta COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:upgrade_cost_delta_test>)
set_tests_properties(upgrade_cost_delta PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME byrd_grounded_flight COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:byrd_grounded_flight_test>)
set_tests_properties(byrd_grounded_flight PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME half_dead_power_reset COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:half_dead_power_reset_test>)
set_tests_properties(half_dead_power_reset PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME strike_count COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:strike_count_test>)
set_tests_properties(strike_count PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME pile_cost_reset COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:pile_cost_reset_test>)
set_tests_properties(pile_cost_reset PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME panache COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:panache_test>)
set_tests_properties(panache PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME dead_monster_block COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:dead_monster_block_test>)
set_tests_properties(dead_monster_block PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME monster_power_saturate COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:monster_power_saturate_test>)
set_tests_properties(monster_power_saturate PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME mugger_death_rng COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:mugger_death_rng_test>)
set_tests_properties(mugger_death_rng PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME rng_fix COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:rng_fix_test>)
set_tests_properties(rng_fix PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME slime_split_rng COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:slime_split_rng_test>)
set_tests_properties(slime_split_rng PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME dying_attacker COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:dying_attacker_test>)
set_tests_properties(dying_attacker PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME blood_potion_heal COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:blood_potion_heal_test>)
set_tests_properties(blood_potion_heal PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME post_victory_heal COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:post_victory_heal_test>)
set_tests_properties(post_victory_heal PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME empty_pile_loss COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:empty_pile_loss_test>)
set_tests_properties(empty_pile_loss PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME thorns_blocked_hit COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:thorns_blocked_hit_test>)
set_tests_properties(thorns_blocked_hit PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME hand_upgrade_all COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:hand_upgrade_all_test>)
set_tests_properties(hand_upgrade_all PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME mayhem_after_draw COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:mayhem_after_draw_test>)
set_tests_properties(mayhem_after_draw PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME slime_split_monster_count COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:slime_split_monster_count_test>)
set_tests_properties(slime_split_monster_count PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME curiosity_power_play COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:curiosity_power_play_test>)
set_tests_properties(curiosity_power_play PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME unplayable_autoplay COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:unplayable_autoplay_test>)
set_tests_properties(unplayable_autoplay PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME purge_copy_can_use COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:purge_copy_can_use_test>)
set_tests_properties(purge_copy_can_use PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME lagavulin_wake_metallicize COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:lagavulin_wake_metallicize_test>)
set_tests_properties(lagavulin_wake_metallicize PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME magnetism_start_of_turn COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:magnetism_start_of_turn_test>)
set_tests_properties(magnetism_start_of_turn PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME active_power_features COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:active_power_features_test>)
set_tests_properties(active_power_features PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME potion_reward_swap COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:potion_reward_swap_test>)
set_tests_properties(potion_reward_swap PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME shop_rules_fix COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:shop_rules_fix_test>)
set_tests_properties(shop_rules_fix PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME full_hp_rest_filter COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:full_hp_rest_filter_test>)
set_tests_properties(full_hp_rest_filter PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
add_test(NAME deck_obtain_raw COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:deck_obtain_raw_test>)
set_tests_properties(deck_obtain_raw PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME matryoshka_counter COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:matryoshka_counter_test>)
set_tests_properties(matryoshka_counter PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME old_coin_gold COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:old_coin_gold_test>)
set_tests_properties(old_coin_gold PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME vampires_strike_tag COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:vampires_strike_tag_test>)
set_tests_properties(vampires_strike_tag PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME screenless_relic_pool COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:screenless_relic_pool_test>)
set_tests_properties(screenless_relic_pool PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME gold_reward_idol COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:gold_reward_idol_test>)
set_tests_properties(gold_reward_idol PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME ooc_relic_minor_fix COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:ooc_relic_minor_fix_test>)
set_tests_properties(ooc_relic_minor_fix PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "core;smoke")
add_test(NAME remove_obtain_weight COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
    $<TARGET_FILE:remove_obtain_weight_test>)
set_tests_properties(remove_obtain_weight PROPERTIES
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} LABELS "integration;smoke")
