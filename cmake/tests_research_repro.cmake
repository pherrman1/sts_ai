# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: research reproduction tests (vwin refresh, learned stop, CTM calibration).

add_test(NAME vwin_refresh_policy_export
    COMMAND $<TARGET_FILE:one_combat> vwinrefreshpolicyspec ${CMAKE_CURRENT_BINARY_DIR}/vwin_policy_export.json)
set_tests_properties(vwin_refresh_policy_export PROPERTIES
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PASS_REGULAR_EXPRESSION "vwin policy export: PASS")
add_test(NAME vwin_refresh_producer_contract COMMAND $<TARGET_FILE:one_combat> vwinrefreshselftest)
set_tests_properties(vwin_refresh_producer_contract PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_compound_decision_contract
    COMMAND $<TARGET_FILE:one_combat> vwinrefreshcompoundselftest)
set_tests_properties(vwin_refresh_compound_decision_contract PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_decision_sink_contract
    COMMAND $<TARGET_FILE:one_combat> vwinrefreshdecisionsinkselftest)
set_tests_properties(vwin_refresh_decision_sink_contract PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME match_and_keep_boss_draft_oracle
    COMMAND $<TARGET_FILE:one_combat> matchandkeep_oracle_selftest)
set_tests_properties(match_and_keep_boss_draft_oracle PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME match_and_keep_curse_fix
    COMMAND $<TARGET_FILE:one_combat> matchandkeep_curse_selftest)
set_tests_properties(match_and_keep_curse_fix PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME act_fight_probe_all_ooc_root_state
    COMMAND $<TARGET_FILE:one_combat> actfightprobeallooc_rootstate_selftest)
set_tests_properties(act_fight_probe_all_ooc_root_state PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_match_and_keep_isolation
    COMMAND $<TARGET_FILE:one_combat> vwinrefreshmatchkeepselftest)
set_tests_properties(vwin_refresh_match_and_keep_isolation PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_reward_continuation
    COMMAND $<TARGET_FILE:one_combat> vwinrefreshcontinuationselftest)
set_tests_properties(vwin_refresh_reward_continuation PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_card_reward_classification
    COMMAND $<TARGET_FILE:one_combat> vwinrefreshrewardselftest)
set_tests_properties(vwin_refresh_card_reward_classification PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_fatal_runout_fight_count
    COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
        $<TARGET_FILE:one_combat> vwinrefreshfatalcountselftest 13000000 100)
set_tests_properties(vwin_refresh_fatal_runout_fight_count PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_rejects_vpath_override
    COMMAND ${CMAKE_COMMAND} -E env STS_VPATH=1
        $<TARGET_FILE:one_combat> vwinvpathguardselftest)
set_tests_properties(vwin_refresh_rejects_vpath_override PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_branch_parity
    COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
        $<TARGET_FILE:one_combat> vwinrefreshbranchselftest 4000598 100 0)
set_tests_properties(vwin_refresh_branch_parity PROPERTIES
    LABELS "core;research-repro" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_validator_selftest
    COMMAND python3 -m unittest tools.test_vwin_refresh_contract -q)
set_tests_properties(vwin_refresh_validator_selftest PROPERTIES
    LABELS "research-repro;tooling" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME vwin_refresh_corpus_selftest
    COMMAND python3 -m unittest tools.test_vwin_refresh_corpus -q)
set_tests_properties(vwin_refresh_corpus_selftest PROPERTIES
    LABELS "core;tooling" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME silver_learned_stop_selftest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/silver_learned_stop.py selftest)
set_tests_properties(silver_learned_stop_selftest PROPERTIES
    LABELS "research-repro;tooling")
# The invalid option aborts the process before any seed runs; `!` turns that
# into a pass (WILL_FAIL does not accept an abort).
add_test(NAME silver_learned_stop_rejects_small_boss_max
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash -c "! bash tools/seed_guard.sh $<TARGET_FILE:one_combat> bestbench 10000 1 0 46009000 /tmp/sls-invalid.csv")
set_tests_properties(silver_learned_stop_rejects_small_boss_max PROPERTIES
    ENVIRONMENT "STS_SILVER_ADAPTIVE=0;STS_SILVER_LEARNED_STOP=1;STS_SILVER_LEARNED_STOP_BOSS_MAX=5000"
    PASS_REGULAR_EXPRESSION "STS_SILVER_LEARNED_STOP_BOSS_MAX must be 0 or above 10000")
# ADR-0051: STS_SILVER_LEARNED_STOP_MODEL selects a compiled stop model by id; A20
# whole-run modes default to learned stopping even with a sims argument.
add_test(NAME silver_learned_stop_rejects_unknown_model
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash -c "! bash tools/seed_guard.sh $<TARGET_FILE:one_combat> bestbench 10000 1 20 46009000 /tmp/sls-invalid.csv")
set_tests_properties(silver_learned_stop_rejects_unknown_model PROPERTIES
    ENVIRONMENT "STS_SILVER_LEARNED_STOP_MODEL=gbt-000000000000"
    PASS_REGULAR_EXPRESSION "\\[A20 default: Silver learned stopping.*STS_SILVER_LEARNED_STOP_MODEL must be gbt-0cac7cc64364 or gbt-770201c31f7b")
add_test(NAME silver_learned_stop_no_default_below_a20
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash -c "! bash tools/seed_guard.sh $<TARGET_FILE:one_combat> bestbench 10000 1 0 46009000 /tmp/sls-invalid.csv")
set_tests_properties(silver_learned_stop_no_default_below_a20 PROPERTIES
    ENVIRONMENT "STS_SILVER_LEARNED_STOP=1;STS_SILVER_LEARNED_STOP_MODEL=gbt-000000000000"
    PASS_REGULAR_EXPRESSION "STS_SILVER_LEARNED_STOP_MODEL must be"
    FAIL_REGULAR_EXPRESSION "A20 default")
add_test(NAME silver_learned_stop_a20_zero_keeps_flat
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash -c "! bash tools/seed_guard.sh $<TARGET_FILE:one_combat> bestbench 10000 1 20 46009000 /tmp/sls-invalid.csv")
set_tests_properties(silver_learned_stop_a20_zero_keeps_flat PROPERTIES
    ENVIRONMENT "STS_SILVER_LEARNED_STOP=0;STS_SILVER_LEARNED_STOP_BOSS_FALLBACK=1"
    PASS_REGULAR_EXPRESSION "STS_SILVER_LEARNED_STOP_BOSS_FALLBACK"
    FAIL_REGULAR_EXPRESSION "A20 default")
add_test(NAME silver_learned_stop_rejects_boss_fallback_without_learned_stop
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash -c "! bash tools/seed_guard.sh $<TARGET_FILE:one_combat> bestbench 10000 1 0 46009000 /tmp/sls-invalid.csv")
set_tests_properties(silver_learned_stop_rejects_boss_fallback_without_learned_stop PROPERTIES
    ENVIRONMENT "STS_SILVER_ADAPTIVE=0;STS_SILVER_LEARNED_STOP_BOSS_FALLBACK=1"
    PASS_REGULAR_EXPRESSION "STS_SILVER_LEARNED_STOP_BOSS_FALLBACK requires STS_SILVER_LEARNED_STOP=1")
add_test(NAME silver_gold_weight_rejects_negative
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash -c "! bash tools/seed_guard.sh $<TARGET_FILE:one_combat> bestbench 10000 1 0 46009000 /tmp/sgw-invalid.csv")
set_tests_properties(silver_gold_weight_rejects_negative PROPERTIES
    ENVIRONMENT "STS_SILVER_ADAPTIVE=0;STS_SILVER_GOLD_WEIGHT=-1"
    PASS_REGULAR_EXPRESSION "STS_SILVER_GOLD_WEIGHT must be a number in \\[0, 100\\]")
# strategicgen2 aborts if a Tier-B label branch leaves t_curPath cleared before
# the main-trajectory policy step (the branch evaluator resets it on return).
add_test(NAME strategicgen2_policy_keeps_path
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash tools/seed_guard.sh $<TARGET_FILE:one_combat> strategicgen2 1 20 0
        ${CMAKE_BINARY_DIR}/strategicgen2_policy_keeps_path.csv 74000000)
set_tests_properties(strategicgen2_policy_keeps_path PROPERTIES
    ENVIRONMENT "OMP_NUM_THREADS=1;STRATEGIC_BRANCH_FIGHTS=1;STRATEGIC_BRANCH_SIMS=10"
    LABELS "integration;smoke")
# strategicmarggen aborts if Pass 2 replays the source policy without the
# snapshot's path (the Pass 2 source rerun and each branch clear t_curPath).
add_test(NAME strategicmarggen_replay_keeps_path
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash tools/seed_guard.sh $<TARGET_FILE:one_combat> strategicmarggen 1 20 1 2
        ${CMAKE_BINARY_DIR}/strategicmarggen_replay_keeps_path.csv 74000001)
set_tests_properties(strategicmarggen_replay_keeps_path PROPERTIES
    ENVIRONMENT "OMP_NUM_THREADS=1;STRATEGIC_BRANCH_FIGHTS=1;STRATEGIC_BRANCH_SIMS=10"
    LABELS "integration;smoke")
# strategicmarggen Pass 2 must reproduce Pass 1: each source replay reaches the
# source run's post-decision state (agent RNG restored per snapshot) and each
# stored state row matches its snapshot (row built before the snapshot move).
add_test(NAME strategicmarggen_replay_matches_source
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND bash tools/seed_guard.sh $<TARGET_FILE:one_combat> strategicmarggen 1 20 0 200
        ${CMAKE_BINARY_DIR}/strategicmarggen_replay_matches_source.csv 74000001)
set_tests_properties(strategicmarggen_replay_matches_source PROPERTIES
    ENVIRONMENT "OMP_NUM_THREADS=1"
    PASS_REGULAR_EXPRESSION "source replay checks [1-9][0-9]*, replay mismatches 0, stateRow mismatches 0"
    LABELS "integration;smoke")
add_test(NAME vwin_refresh_seed_guard_accepts_positive
    COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh guard-only
        $<TARGET_FILE:one_combat> vwinrefreshgen 128 10000 0 /tmp/vwin 13000000 teacher.json 1)
add_test(NAME vwin_refresh_seed_guard_rejects_zero
    COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh guard-only
        $<TARGET_FILE:one_combat> vwinrefreshgen 0 10000 0 /tmp/vwin 13000000 teacher.json 1)
set_tests_properties(vwin_refresh_seed_guard_rejects_zero PROPERTIES WILL_FAIL TRUE)
add_test(NAME vwin_refresh_rejects_negative_seed_start
    COMMAND bash ${CMAKE_SOURCE_DIR}/tools/seed_guard.sh
        $<TARGET_FILE:one_combat> vwinrefreshgen 1 10000 0 /tmp/vwin-invalid-offset -1 teacher.json 1)
set_tests_properties(vwin_refresh_rejects_negative_seed_start PROPERTIES WILL_FAIL TRUE)
add_test(NAME ooc_policy_parity
    COMMAND $<TARGET_FILE:one_combat> oocpolicyparity 4000598 100 0)
set_tests_properties(ooc_policy_parity PROPERTIES
    LABELS "core;research-repro"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME teacher_schema_compat COMMAND $<TARGET_FILE:one_combat> teacher_schema_compat)
set_tests_properties(teacher_schema_compat PROPERTIES
    LABELS "core;research-repro"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME learned_stop_teacher_contract COMMAND $<TARGET_FILE:one_combat> learnedstopteacherselftest)
set_tests_properties(learned_stop_teacher_contract PROPERTIES
    LABELS "core;research-repro"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_offline_score_rows COMMAND $<TARGET_FILE:one_combat> ctmscoreselftest)
set_tests_properties(ctm_offline_score_rows PROPERTIES
    LABELS "core;research-repro"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ooc_learned_stop_parity COMMAND $<TARGET_FILE:one_combat> ooclearnedstoptest
    tests/fixtures/ooc_learned_stop_parity.jsonl models/candidates/ooc_learned_stop_trees.txt)
set_tests_properties(ooc_learned_stop_parity PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "integration" PASS_REGULAR_EXPRESSION "ooclearnedstoptest rows=256 mismatched=0 ")
add_test(NAME ctm_act4_survival_parity COMMAND $<TARGET_FILE:one_combat> ctmact4survivaltest
    tests/fixtures/ctm_act4_survival_parity.jsonl)
set_tests_properties(ctm_act4_survival_parity PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_ACT4_SURVIVAL_MODEL=models/candidates/ctm_act4_survival_trees.txt"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# ADR-0048: unset, the pathb-a20 stack uses the bundled model; =0 restores the CTM head, so parity must fail. The
# ADR-0058 calibration is off here: the test checks the Act-4 model alone.
add_test(NAME ctm_act4_survival_default COMMAND $<TARGET_FILE:one_combat> ctmact4survivaltest
    tests/fixtures/ctm_act4_survival_parity.jsonl)
set_tests_properties(ctm_act4_survival_default PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT_MODIFICATION "STS_CTM_ACT4_SURVIVAL_MODEL=unset:;STS_CTM_CALIBRATION=set:0"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_act4_survival_off COMMAND $<TARGET_FILE:one_combat> ctmact4survivaltest
    tests/fixtures/ctm_act4_survival_parity.jsonl)
set_tests_properties(ctm_act4_survival_off PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_ACT4_SURVIVAL_MODEL=0"
    WILL_FAIL TRUE
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# STS_CTM_CALIBRATION: parity with tools/ctm_calibration.py. Unset applies the built-in A20 stack's own table (also
# under a research manifest with the same content), but not with STS_CTM_ACT4_SURVIVAL_MODEL set; =0 keeps the CTM's
# scores. Each stack has its own fixture. These five check the §470 stack with the ADR-0058 table
# (STS_CTM_A20_HP_FINETUNE=0); the ctm_calibration_ft_hp_* ones below check the ADR-0059 default.
add_test(NAME ctm_calibration_parity COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_parity.jsonl on)
set_tests_properties(ctm_calibration_parity PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_CALIBRATION=models/candidates/ctm_calibration_pathb_a20_v1.json;STS_CTM_A20_HP_FINETUNE=0"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=on "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_default COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_parity.jsonl on)
set_tests_properties(ctm_calibration_default PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_A20_HP_FINETUNE=0"
    ENVIRONMENT_MODIFICATION "STS_CTM_CALIBRATION=unset:;STS_CTM_ACT4_SURVIVAL_MODEL=unset:"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=on "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_default_research_manifest COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_parity.jsonl on)
set_tests_properties(ctm_calibration_default_research_manifest PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_A20_HP_FINETUNE=0;STS_CTM_RESEARCH_CANDIDATE_MANIFEST=docs/experiments/evidence/ctm_a20_boss_calib_470_20261014/candidate-pathb-a20-lizard-boss470.json;STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256=00bb4da6eb9b3117feb0579356436a96f7315ea28a8f3d1f29fd10b827c254ea"
    ENVIRONMENT_MODIFICATION "STS_CTM_CALIBRATION=unset:;STS_CTM_ACT4_SURVIVAL_MODEL=unset:"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=on "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_default_act4_set COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_parity.jsonl off)
set_tests_properties(ctm_calibration_default_act4_set PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_A20_HP_FINETUNE=0;STS_CTM_ACT4_SURVIVAL_MODEL=models/candidates/ctm_act4_survival_trees.txt"
    ENVIRONMENT_MODIFICATION "STS_CTM_CALIBRATION=unset:"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=off "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_off COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_parity.jsonl off)
set_tests_properties(ctm_calibration_off PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_CALIBRATION=0;STS_CTM_A20_HP_FINETUNE=0"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=off "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# ADR-0059: unset (or 1), the built-in A20 stack is the §672 HP-head fine-tune with its own table.
add_test(NAME ctm_calibration_ft_hp_parity COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_ft_hp_parity.jsonl on)
set_tests_properties(ctm_calibration_ft_hp_parity PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_CALIBRATION=models/candidates/ctm_calibration_pathb_a20_ft_hp_v1.json;STS_CTM_A20_HP_FINETUNE=1"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=on "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_ft_hp_default COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_ft_hp_parity.jsonl on)
set_tests_properties(ctm_calibration_ft_hp_default PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT_MODIFICATION "STS_CTM_CALIBRATION=unset:;STS_CTM_ACT4_SURVIVAL_MODEL=unset:;STS_CTM_A20_HP_FINETUNE=unset:"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=on "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_ft_hp_default_research_manifest COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_ft_hp_parity.jsonl on)
set_tests_properties(ctm_calibration_ft_hp_default_research_manifest PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_RESEARCH_CANDIDATE_MANIFEST=models/candidates/ctm_finetune_hp_pathb_a20_v1.manifest.json;STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256=31bb21f7ace7e3cd440136cf0799dbae1e0fbc2964d00bfa7bac8e21124e0a5c"
    ENVIRONMENT_MODIFICATION "STS_CTM_CALIBRATION=unset:;STS_CTM_ACT4_SURVIVAL_MODEL=unset:;STS_CTM_A20_HP_FINETUNE=unset:"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=on "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_ft_hp_default_act4_set COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_ft_hp_parity.jsonl off)
set_tests_properties(ctm_calibration_ft_hp_default_act4_set PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_ACT4_SURVIVAL_MODEL=models/candidates/ctm_act4_survival_trees.txt"
    ENVIRONMENT_MODIFICATION "STS_CTM_CALIBRATION=unset:;STS_CTM_A20_HP_FINETUNE=unset:"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=off "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ctm_calibration_ft_hp_off COMMAND $<TARGET_FILE:one_combat> ctmcalibrationtest
    tests/fixtures/ctm_calibration_ft_hp_parity.jsonl off)
set_tests_properties(ctm_calibration_ft_hp_off PROPERTIES
    LABELS "core;research-repro"
    ENVIRONMENT "STS_CTM_CALIBRATION=0"
    ENVIRONMENT_MODIFICATION "STS_CTM_A20_HP_FINETUNE=unset:"
    PASS_REGULAR_EXPRESSION "ctmcalibrationtest PASS mode=off "
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
