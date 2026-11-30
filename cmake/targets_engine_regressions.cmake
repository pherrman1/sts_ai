# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# Engine regression test executables (one per tests/*_test.cpp).

add_executable(multiselect_order_test tests/multiselect_order_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(multiselect_order_test PRIVATE include json/include)

# Action-enumeration audit (2026-11-19): engine-valid actions vs the self-play driver's enumeration, out of combat
# (getAllActionsInState) and in combat (SilverSearcher::enumerateActions); report-only (fixed test seeds).
add_executable(action_enumeration_audit_test tests/action_enumeration_audit_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(action_enumeration_audit_test PRIVATE include json/include)

add_executable(hidden_layout_resample_test tests/hidden_layout_resample_test.cpp $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(hidden_layout_resample_test PRIVATE include json/include)

add_executable(rest_recall_filter_test tests/rest_recall_filter_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(rest_recall_filter_test PRIVATE include json/include)

add_executable(neow_transform_curse_test tests/neow_transform_curse_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(neow_transform_curse_test PRIVATE include json/include)

add_executable(engine_fidelity_fix_test tests/engine_fidelity_fix_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(engine_fidelity_fix_test PRIVATE include json/include)

add_executable(dead_target_debuff_fix_test tests/dead_target_debuff_fix_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(dead_target_debuff_fix_test PRIVATE include json/include)

add_executable(curl_up_lethal_test tests/curl_up_lethal_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(curl_up_lethal_test PRIVATE include json/include)

add_executable(combat_turn_cap_test tests/combat_turn_cap_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(combat_turn_cap_test PRIVATE include json/include)

add_executable(exhaust_empty_hand_test tests/exhaust_empty_hand_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(exhaust_empty_hand_test PRIVATE include json/include)

add_executable(blood_for_blood_copy_cost_test tests/blood_for_blood_copy_cost_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(blood_for_blood_copy_cost_test PRIVATE include json/include)

add_executable(true_grit_single_card_rng_test tests/true_grit_single_card_rng_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(true_grit_single_card_rng_test PRIVATE include json/include)

add_executable(anger_copy_cost_test tests/anger_copy_cost_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(anger_copy_cost_test PRIVATE include json/include)

add_executable(corruption_hand_cost_test tests/corruption_hand_cost_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(corruption_hand_cost_test PRIVATE include json/include)

add_executable(upgrade_cost_delta_test tests/upgrade_cost_delta_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(upgrade_cost_delta_test PRIVATE include json/include)

add_executable(byrd_grounded_flight_test tests/byrd_grounded_flight_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(byrd_grounded_flight_test PRIVATE include json/include)

add_executable(half_dead_power_reset_test tests/half_dead_power_reset_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(half_dead_power_reset_test PRIVATE include json/include)

add_executable(strike_count_test tests/strike_count_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(strike_count_test PRIVATE include json/include)

add_executable(pile_cost_reset_test tests/pile_cost_reset_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(pile_cost_reset_test PRIVATE include json/include)

add_executable(panache_test tests/panache_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(panache_test PRIVATE include json/include)

add_executable(dead_monster_block_test tests/dead_monster_block_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(dead_monster_block_test PRIVATE include json/include)

add_executable(monster_power_saturate_test tests/monster_power_saturate_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(monster_power_saturate_test PRIVATE include json/include)

add_executable(mugger_death_rng_test tests/mugger_death_rng_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(mugger_death_rng_test PRIVATE include json/include)

add_executable(rng_fix_test tests/rng_fix_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(rng_fix_test PRIVATE include json/include)

add_executable(slime_split_rng_test tests/slime_split_rng_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(slime_split_rng_test PRIVATE include json/include)

add_executable(dying_attacker_test tests/dying_attacker_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(dying_attacker_test PRIVATE include json/include)

add_executable(blood_potion_heal_test tests/blood_potion_heal_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(blood_potion_heal_test PRIVATE include json/include)

add_executable(post_victory_heal_test tests/post_victory_heal_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(post_victory_heal_test PRIVATE include json/include)

add_executable(empty_pile_loss_test tests/empty_pile_loss_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(empty_pile_loss_test PRIVATE include json/include)

add_executable(thorns_blocked_hit_test tests/thorns_blocked_hit_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(thorns_blocked_hit_test PRIVATE include json/include)

add_executable(hand_upgrade_all_test tests/hand_upgrade_all_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(hand_upgrade_all_test PRIVATE include json/include)

add_executable(mayhem_after_draw_test tests/mayhem_after_draw_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(mayhem_after_draw_test PRIVATE include json/include)

add_executable(slime_split_monster_count_test tests/slime_split_monster_count_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(slime_split_monster_count_test PRIVATE include json/include)

add_executable(curiosity_power_play_test tests/curiosity_power_play_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(curiosity_power_play_test PRIVATE include json/include)

add_executable(unplayable_autoplay_test tests/unplayable_autoplay_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(unplayable_autoplay_test PRIVATE include json/include)

add_executable(purge_copy_can_use_test tests/purge_copy_can_use_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(purge_copy_can_use_test PRIVATE include json/include)

add_executable(lagavulin_wake_metallicize_test tests/lagavulin_wake_metallicize_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(lagavulin_wake_metallicize_test PRIVATE include json/include)

add_executable(magnetism_start_of_turn_test tests/magnetism_start_of_turn_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(magnetism_start_of_turn_test PRIVATE include json/include)

add_executable(active_power_features_test tests/active_power_features_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(active_power_features_test PRIVATE include json/include)

add_executable(potion_reward_swap_test tests/potion_reward_swap_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(potion_reward_swap_test PRIVATE include json/include)

add_executable(shop_rules_fix_test tests/shop_rules_fix_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(shop_rules_fix_test PRIVATE include json/include)

add_executable(full_hp_rest_filter_test tests/full_hp_rest_filter_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(full_hp_rest_filter_test PRIVATE include json/include)

add_executable(deck_obtain_raw_test tests/deck_obtain_raw_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(deck_obtain_raw_test PRIVATE include json/include)

add_executable(matryoshka_counter_test tests/matryoshka_counter_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(matryoshka_counter_test PRIVATE include json/include)

add_executable(old_coin_gold_test tests/old_coin_gold_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(old_coin_gold_test PRIVATE include json/include)

add_executable(vampires_strike_tag_test tests/vampires_strike_tag_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(vampires_strike_tag_test PRIVATE include json/include)

add_executable(screenless_relic_pool_test tests/screenless_relic_pool_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(screenless_relic_pool_test PRIVATE include json/include)

add_executable(gold_reward_idol_test tests/gold_reward_idol_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(gold_reward_idol_test PRIVATE include json/include)

add_executable(ooc_relic_minor_fix_test tests/ooc_relic_minor_fix_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(ooc_relic_minor_fix_test PRIVATE include json/include)

add_executable(remove_obtain_weight_test tests/remove_obtain_weight_test.cpp
    $<TARGET_OBJECTS:sts_core_objects>)
target_include_directories(remove_obtain_weight_test PRIVATE include json/include)
