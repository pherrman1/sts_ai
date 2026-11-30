// Whole-combat teacher contract: effective Silver leaf / OOC policy specifications and loadWholeCombatTeacher.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

// One canonical battle-start row per completed fight. GameContext labels and
// diagnostics are captured after exitBattle returns, i.e. after regainControl
// has entered the reward screen and normal afterBattle effects have run.

nlohmann::json effectiveSilverLeafSpecification() {
    const auto leaf = search::nativeSilverLeafSettings();
    nlohmann::json table = leaf.rolloutCardTable;
    if (leaf.rolloutCardTable == "file") {
        const char *path = std::getenv("STS_SILVER_ROLLOUT_CARD_TABLE");
        table = {{"path", path ? path : ""}, {"sha256", path ? fileSha256(path) : ""}};
    }
    nlohmann::json spec = {{"final_fight_leaf", leaf.finalFightLeaf}, {"no_loss_potion_credit", leaf.noLossPotionCredit},
            {"relic_heal_leaf", leaf.relicHealLeaf}, {"a20_boss_heal_fix", leaf.a20BossHealFix},
            {"escape_penalty", {leaf.escapePenalty, leaf.eliteEscapePenalty}},
            {"rollout_card_table", table}, {"rollout_uniform", leaf.rolloutUniform},
            {"rollouts_per_leaf", leaf.rolloutsPerLeaf}, {"rollout_zero_cost_cap", leaf.rolloutZeroCostCap}};
    // Recorded only when not the default 1000, so teacher files written before
    // STS_SILVER_ROLLOUT_ACTION_CAP existed still match.
    if (leaf.rolloutActionCap != 1000) spec["rollout_action_cap"] = leaf.rolloutActionCap;
    // Recorded only when on (ADR-0046 default), so =0 specifications match earlier ones.
    if (!leaf.rolloutRootTable.empty())
        spec["rollout_root_table"] = {{"path", leaf.rolloutRootTable}, {"sha256", fileSha256(leaf.rolloutRootTable)}};
    // Recorded only when on (ADR-0050 default with a root prior), so earlier specifications match.
    if (leaf.priorPlayoutBossElite) spec["prior_playout_rooms"] = leaf.priorPlayoutElite ? "boss,elite" : "boss";
    // Recorded only when on (ADR-0060 default under the learned stop), so earlier specifications match with =0.
    if (leaf.act4Strong) spec["act4_strong"] = true;
    // Recorded only when on (STS_SILVER_LEAF_HEAD, default off).
    if (!leaf.leafHead.empty())
        spec["leaf_head"] = {{"path", leaf.leafHead}, {"sha256", fileSha256(leaf.leafHead)},
                             {"trunk", {{"path", leaf.leafHeadTrunk}, {"sha256", fileSha256(leaf.leafHeadTrunk)}}},
                             {"blend", leaf.leafHeadBlend}, {"turn_penalty", leaf.leafHeadTurnPenalty}};
    // Recorded only when on, so earlier leaf head specifications match.
    if (!leaf.leafHead.empty() && leaf.leafHeadWinCap) spec["leaf_head"]["win_cap"] = true;
    // Recorded only when on (STS_SILVER_PRICE_TABLE_LEAF, research, default off).
    if (auto table = one_combat::silverPriceTableLeafSpecification(); !table.is_null()) {
        table["trees_sha256"] = fileSha256(table["trees"].get<std::string>());
        table["vocab_sha256"] = fileSha256(table["vocab"].get<std::string>());
        spec["price_table_leaf"] = table;
    }
    return spec;
}

nlohmann::json effectiveOocPolicySpecification() {
    nlohmann::json models = nlohmann::json::array();
    auto addModel = [&](const char *role, const std::string &path) {
        if (!path.empty())
            models.push_back({{"role", role}, {"path", path}, {"sha256", fileSha256(path)}});
    };
    if (g_floorNet.ok) addModel("floor", g_floorNet.path);
    if (g_winNet.ok) addModel("win", g_winNet.path);
    if (g_oocStrategicNet.ok) addModel("ooc_strategic", g_oocStrategicNet.path);
    if (g_oocStrategicTokNet.ok) addModel("ooc_strategic_tok", g_oocStrategicTokNet.path);
    if (g_oocMapRoute && g_cpsiNet.loaded()) addModel("cpsi", g_cpsiNet.path);
    if (g_actFightProbeAllOoc && g_actFightProbePredict && g_actFightProbePredictNet.loaded())
        addModel("act_fight_probe_predict", g_actFightProbePredictNet.path);
    nlohmann::json policy = {
        {"schema_version", "runFullRunOOC_policy_v1"},
        {"policy_chain", "runFullRunOOC"},
        {"restV", false},
        {"shopV", true},
        {"native_ooc", g_nativeOoc},
        {"flags", {
            {"collect_keys", g_collectKeys},
            {"ooc_action_nn", g_oocActionNN},
            {"act_fight_probe_all_ooc", g_actFightProbeAllOoc},
            {"ooc_map_route", g_oocMapRoute},
            {"ooc_strategic_map", g_oocStrategicMap},
            {"path_v", g_pathV},
            {"event_v", g_eventV},
            {"ooc_strategic_event", g_oocStrategicEvent},
            {"ooc_strategic_card", g_oocStrategicNet.ok || g_oocStrategicTokNet.ok},
            {"ooc_strategic_tok", g_oocStrategicTok != 0},
            {"ooc_strategic_shop", g_oocStrategicShop},
            {"ooc_shop_beam", g_oocShopBeam},
            {"ooc_strategic_rest", g_oocStrategicRest},
            {"ooc_strategic_q", g_oocStrategicQ},
            {"ooc_strategic_score_policy", g_oocStrategicScorePolicy},
            {"rest_win", g_restWin},
            {"ooc_strategic_boss_relic", g_oocStrategicBossRelic},
            {"boss_relic_v", g_bossRelicV != 0},
            {"ooc_strategic_treasure", g_oocStrategicTreasure},
            {"neow_v", g_neowV != 0},
            {"card_win", g_cardWin},
            {"card_nn", g_cardNN},
            {"card_action", g_cardAction},
            {"shop_win", g_shopWin},
            {"boss_v", g_bossV != 0},
            {"boss_draft", g_bossDraft != 0},
            {"act_fight_probe_draft", g_actFightProbeDraft},
            {"act_fight_probe_all_ooc", g_actFightProbeAllOoc},
            {"act_fight_probe_predict", g_actFightProbePredict},
            {"act_fight_probe_encounter_nn", g_actFightProbeEncounterNN},
            {"act_fight_probe_gate_regret", g_oocStrategicGateRegret},
        }},
        {"parameters", {
            {"card_skip_threshold", g_cardSkipThresh},
            {"card_win_skip", g_cardWinSkip},
            {"card_nn_weight", g_cardNNW},
            {"card_nn_skip", g_cardNNSkip},
            {"shop_beam_width", g_oocShopBeamWidth},
            {"shop_beam_depth", g_oocShopBeamDepth},
            {"shop_beam_budget", g_oocShopBeamBudget},
            {"strategic_margin", g_oocStrategicMargin},
            {"strategic_margin_card", g_oocStrategicMarginCard},
            {"strategic_margin_rest", g_oocStrategicMarginRest},
            {"strategic_margin_event", g_oocStrategicMarginEvent},
            {"strategic_margin_shop", g_oocStrategicMarginShop},
            {"strategic_margin_treasure", g_oocStrategicMarginTreasure},
            {"strategic_margin_boss_relic", g_oocStrategicMarginBossRelic},
            {"strategic_margin_map", g_oocStrategicMarginMap},
            {"strategic_gate", g_oocStrategicGateRegret ? "regret" : "margin"},
            {"strategic_gate_eps", g_oocStrategicGateEps},
            {"map_route_horizon", g_oocMapRouteHorizon},
            {"boss_draft_rows", g_bossDraftRows},
            {"boss_draft_fights", g_bossDraftN},
            {"boss_draft_sims", g_bossDraftSims},
            {"boss_draft_futures", g_bossDraftFutures},
            {"boss_v_weight", g_bossVW},
            {"act_fight_probe_sims", g_actFightProbeSims},
            {"act_fight_probe_futures", g_actFightProbeFutures},
            {"act_fight_probe_checkpoint_sims", g_actFightProbeCheckpointSims},
            {"act_fight_probe_floor_decay", g_actFightProbeFloorDecay},
            {"act_fight_probe_max_checkpoints", g_actFightProbeMaxCheckpoints},
            {"act_fight_probe_term_win", g_actFightProbeTermWin},
            {"act_fight_probe_margin", g_actFightProbeMargin},
            {"act_fight_probe_predict_win_threshold", g_actFightProbePredictWinThreshold},
            {"stop_after_act", g_stopAfterAct},
        }},
        {"model_artifacts", std::move(models)},
    };
    // Bind effective policy controls into teacher identity checks. The default
    // removal correction is included unless explicitly disabled.
    if (const int count = one_combat::nativeOocPublicFutureCount(); count > 0)
        policy["parameters"]["native_ooc_public_futures"] = count;
    if (one_combat::nativeOocShopDeckSizeFixEnabled())
        policy["flags"]["native_ooc_shop_deck_size_fix"] = true;
    if (sts::search::oocSkipOptionalRecallEnabled())
        policy["flags"]["skip_optional_recall"] = true;
    if (sts::search::oocSkipFullHpRestEnabled())
        policy["flags"]["skip_full_hp_rest"] = true;
    if (sts::search::oocRemoveLowObtainWeightEnabled())
        policy["flags"]["remove_low_obtain_weight"] = true;
    if (one_combat::nativeOocCardWinRankEnabled())
        policy["flags"]["native_ooc_card_win_rank"] = true;
    if (sts::search::potionRewardSwapEnabled())
        policy["flags"]["potion_reward_swap"] = true;
    // The shop-rules and engine-fidelity fixes are unconditional since
    // 2026-11-30; the keys stay so teacher identities keep matching.
    policy["flags"]["shop_rules_fix"] = true;
    policy["flags"]["engine_fidelity_fix"] = true;
    if (one_combat::heart1::enabled()) {
        const char *weights = std::getenv("STS_OOC_HEART1");
        policy["flags"]["ooc_heart1"] = true;
        policy["model_artifacts"].push_back({{"role", "ooc_heart1"}, {"path", weights},
                                             {"sha256", fileSha256(weights)}});
    }
    // Added only when active so identities frozen before these keys still match.
    if (auto mcts = one_combat::liveOocMctsSpecification(); !mcts.is_null()) {
        // Hash every control value that names a file (candidate manifests, models).
        nlohmann::json hashes = nlohmann::json::object();
        for (const auto &[key, value] : mcts["environment"].items()) {
            const std::string path = value.get<std::string>();
            std::error_code ec;
            if (!path.empty() && std::filesystem::is_regular_file(path, ec))
                hashes[key] = fileSha256(path);
        }
        mcts["artifact_sha256"] = std::move(hashes);
        policy["ooc_mcts"] = std::move(mcts);
    }
    if (g_forceRelic != RelicId::INVALID)
        policy["parameters"]["force_relic"] = relicEnumNames[static_cast<int>(g_forceRelic)];
    return policy;
}

WholeCombatTeacher loadWholeCombatTeacher(const std::string &path, int sims,
                                                 bool allowStaleProvenance,
                                                 bool requireOocPolicy,
                                                 bool allowLearnedStop) {
    std::ifstream in(path); if (!in) throw std::runtime_error("wholecombatgen: cannot open teacher " + path);
    nlohmann::json t; in >> t;
    auto req = [&](const char *key) { if (!t.contains(key) || !t[key].is_string() || t[key].get<std::string>().empty()) throw std::runtime_error(std::string("wholecombatgen: teacher missing ")+key); return t[key].get<std::string>(); };
    const std::string id=req("teacher_id"), gitSha=req("git_sha"), exeSha=req("executable_sha256");
    if (id.find_first_of(",\r\n") != std::string::npos) throw std::runtime_error("wholecombatgen: teacher_id is not CSV-safe");
    if (gitSha.size()!=40 || (!allowStaleProvenance && gitSha!=trainingExecutableGitSha())) throw std::runtime_error("wholecombatgen: teacher git_sha mismatch");
    if (exeSha.size()!=64 || (!allowStaleProvenance && exeSha!=fileSha256(g_mainBinaryPath))) throw std::runtime_error("wholecombatgen: executable SHA256 mismatch");
    if (req("combat_backend")=="silver_uct") throw std::runtime_error("wholecombatgen: vendored silver_uct teachers were retired with the vendored Silver model (ADR-0022); freeze a native_silver teacher");
    if (req("combat_backend")!="native_silver" || req("rng_regime")!="project_fair") throw std::runtime_error("wholecombatgen: teacher backend/RNG mismatch");
    if (!t.contains("search_configuration") || !t["search_configuration"].is_object()) throw std::runtime_error("wholecombatgen: missing search_configuration");
    const auto &s=t["search_configuration"];
    const char *binaryObjective = std::getenv("STS_SILVER_FINAL_BOSS_BINARY");
    const bool binaryObjectiveEnabled = binaryObjective && std::string(binaryObjective) == "1";
    if (s.value("final_boss_binary", false) != binaryObjectiveEnabled)
        throw std::runtime_error("wholecombatgen: final-boss objective differs from teacher");
    // ADR-0035 leaf terms default on. A teacher that records a term must match the
    // effective option; older teachers do not record them and are not checked.
    const auto leafOption = [](const char *name, bool fallback) {
        const char *raw = std::getenv(name);
        return raw ? std::string(raw) == "1" : fallback;
    };
    for (const auto &[field, name, fallback] : {std::tuple<const char *, const char *, bool>
             {"final_fight_leaf", "STS_SILVER_FINAL_FIGHT_LEAF", !binaryObjectiveEnabled},
             {"no_loss_potion_credit", "STS_SILVER_NO_LOSS_POTION_CREDIT", true},
             {"relic_heal_leaf", "STS_SILVER_RELIC_HEAL_LEAF", true},
             {"a20_boss_heal_fix", "STS_SILVER_A20_BOSS_HEAL_FIX", true}})
        if (s.contains(field) && s[field].get<bool>() != leafOption(name, fallback))
            throw std::runtime_error(std::string("wholecombatgen: ") + field + " differs from teacher");
    // A teacher that records the full effective leaf block (escape penalty and rollout
    // card table included, ADR-0036/0040) must match it exactly.
    if (s.contains("silver_leaf") && s["silver_leaf"] != effectiveSilverLeafSpecification())
        throw std::runtime_error("wholecombatgen: Silver leaf settings differ from teacher: teacher "
            + s["silver_leaf"].dump() + ", effective " + effectiveSilverLeafSpecification().dump());
    // Budget policy: absent/"flat_exact" is the frozen exact-10k contract.
    // "learned_stop" (ADR-0026 production Silver) is accepted only by callers
    // that opt in; it pins the compiled stop model and threshold.
    const std::string budgetPolicy=s.value("budget_policy",std::string{"flat_exact"});
    const bool learnedStopTeacher=budgetPolicy=="learned_stop";
    if (!learnedStopTeacher && budgetPolicy!="flat_exact") throw std::runtime_error("wholecombatgen: unknown budget_policy "+budgetPolicy);
    if (learnedStopTeacher && !allowLearnedStop) throw std::runtime_error("wholecombatgen: this mode accepts only the frozen exact-10k teacher");
    if (s.value("simulation_budgets",std::vector<int>{})!=std::vector<int>{10000} || sims!=10000
        || s.value("exploration_parameter",-1.0)!=25.0 || s.value("exploration_parameter_chance",-1.0)!=25.0
        || s.value("chance_widening_c",-1.0)!=3.7028 || s.value("chance_widening_alpha",-1.0)!=0.52389
        || s.value("end_turn_widening_c",-1.0)!=3.7028 || s.value("end_turn_widening_alpha",-1.0)!=0.52389
        || s.value("reuse_cap_mode",std::string{})!="allocated" || s.value("reuse_cap",-1)!=32768
        || s.value("sequential_halving",true) || s.value("pruning",true) || s.value("learned_visit_puct",true)
        || s.value("direct_learned_leaf",true) || s.value("adaptive",true))
        throw std::runtime_error(learnedStopTeacher ? "wholecombatgen: not the learned-stop ordinary Silver contract"
                                                    : "wholecombatgen: not the frozen exact-10k ordinary Silver contract");
    if (learnedStopTeacher) {
        if (s.value("learned_stop_model",std::string{})!=search::nativeSilverStopModelId()
            || s.value("learned_stop_threshold",-1.0)!=search::nativeSilverLearnedStopThreshold())
            throw std::runtime_error("wholecombatgen: learned-stop model/threshold mismatch with the selected stop model (STS_SILVER_LEARNED_STOP_MODEL)");
        if (!search::nativeSilverLearnedStopEnabled() || search::nativeSilverAdaptiveEnabled()
            || search::nativeSilverExactRootBudgets() || search::nativeSilverSearchesSingletonRoots()
            || search::nativeSilverLearnedStopBossFallback()
            || search::nativeSilverLearnedStopBossMax()!=0)
            throw std::runtime_error("wholecombatgen: effective Silver is not plain learned stopping");
    } else if (search::nativeSilverLearnedStopEnabled()) {
        throw std::runtime_error("wholecombatgen: exact-10k teacher with learned stopping enabled");
    }
    if (search::nativeSilverReuseCap() != 32768)
        throw std::runtime_error("wholecombatgen: production reuse cap mismatch with frozen 32k teacher");
    if (search::nativeSilverAct4HeartBudget() != 40000)
        throw std::runtime_error("wholecombatgen: Act-4 Heart budget mismatch with the frozen teacher (40000)");
    if (!t.contains("environment") || !t["environment"].is_object()) throw std::runtime_error("wholecombatgen: missing environment");
    for (const auto &[name, expected] : t["environment"].items()) {
        if (allowStaleProvenance && name == "STS_EXECUTABLE_GIT_SHA") continue;
        const char *actual=std::getenv(name.c_str());
        if (!expected.is_string() || !actual || expected.get<std::string>()!=actual)
            throw std::runtime_error("wholecombatgen: environment mismatch for "+name);
    }
    std::map<std::string,std::string> required={{"STS_FAIR","1"},{"STS_SEARCHER3","0"},{"STS_SILVER_SEARCH","1"},{"STS_SILVER_EXACT_ROOT_BUDGETS","1"},{"STS_SILVER_REUSE_CAP_MODE","allocated"},{"STS_SILVER_ADAPTIVE","0"},{"STS_SILVER_VNET_LEAF_DIRECT","0"}};
    if (learnedStopTeacher) { required["STS_SILVER_EXACT_ROOT_BUDGETS"]="0"; required["STS_SILVER_LEARNED_STOP"]="1"; }
    for (const auto &[name,value]:required) if (!t["environment"].contains(name) || t["environment"][name]!=value) throw std::runtime_error("wholecombatgen: frozen environment missing "+name+"="+value);
    if (!t.contains("model_artifacts") || !t["model_artifacts"].is_array()) throw std::runtime_error("wholecombatgen: model_artifacts must be an array");
    for (const auto &a:t["model_artifacts"]) { const std::string role=a.value("role",std::string{}), p=a.value("path",std::string{}), h=a.value("sha256",std::string{}); if(role.empty()||p.empty()||h.size()!=64||fileSha256(p)!=h) throw std::runtime_error("wholecombatgen: artifact hash mismatch for "+role); }
    if (requireOocPolicy && (!t.contains("ooc_policy") || t["ooc_policy"] != effectiveOocPolicySpecification()))
        throw std::runtime_error("wholecombatgen: effective OOC policy configuration/artifacts mismatch");
    return {id,std::move(t)};
}
