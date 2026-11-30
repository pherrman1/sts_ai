// V-win refresh selftests.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

int vwinRefreshSelfTest() {
    auto require = [](bool ok, const char *message) {
        if (!ok) throw std::runtime_error(std::string("vwin refresh selftest: ") + message);
    };
    // Exercise the production decision log and reservoir, using real semantic
    // options: treasure must not evict an unrelated selector at K=1.
    VwinCollector typeCapture;
    typeCapture.sourceSeed = 0x334006;
    typeCapture.allowSampling = true;
    typeCapture.samplesPerType = 1;
    PathHistory typePath;
    auto recordType = [&](const GameContext &gc) {
        bool supported = false, complete = false;
        std::string error;
        const auto options = vwinOptions(gc, supported, complete, error);
        require(supported && complete && !options.empty(), "type fixture enumerates options");
        return vwinBeginDecision(typeCapture, gc, typePath, options,
                                 vwinScreenDecisionType(gc), options.front().key,
                                 supported, complete, error);
    };
    GameContext treasure(CharacterClass::IRONCLAD, typeCapture.sourceSeed, 0);
    treasure.screenState = ScreenState::TREASURE_ROOM;
    treasure.curRoom = Room::TREASURE;
    const auto treasureRow = recordType(treasure);
    GameContext selector(CharacterClass::IRONCLAD, typeCapture.sourceSeed, 0);
    selector.curRoom = Room::EVENT;
    selector.openCardSelectScreen(CardSelectScreenType::REMOVE, 1);
    const auto selectorRow = recordType(selector);
    const bool treasureTypes = typeCapture.decisions[treasureRow].type == "TREASURE"
        && typeCapture.decisions[treasureRow].candidateKeys.size() == 2
        && typeCapture.decisions[selectorRow].type == "OTHER_SELECTOR"
        && typeCapture.eligibleByType["TREASURE"] == 1
        && typeCapture.eligibleByType["OTHER_SELECTOR"] == 1
        && typeCapture.sampled["TREASURE"].size() == 1
        && typeCapture.sampled["OTHER_SELECTOR"].size() == 1;
    bool finalMapTypes = true;
    for (int act = 1; act <= 3; ++act) {
        GameContext bossMap(CharacterClass::IRONCLAD, typeCapture.sourceSeed, 0);
        bossMap.act = act;
        bossMap.screenState = ScreenState::MAP_SCREEN;
        bossMap.curRoom = Room::REST;
        bossMap.curMapNodeY = 14;
        const auto row = recordType(bossMap);
        finalMapTypes = finalMapTypes && typeCapture.decisions[row].type == "MAP"
            && typeCapture.decisions[row].candidateKeys.size() == 1;
    }
    require(typeCapture.eligibleByType.count("REST") == 0
                && typeCapture.eligibleByType.count("MAP") == 0,
            "singleton boss links do not enter a sampling pool");
    // Report both regressions if both labels are wrong.
    std::string typeFailures;
    if (!treasureTypes) typeFailures += "TREASURE and OTHER_SELECTOR must have separate K=1 pools; ";
    if (!finalMapTypes) typeFailures += "row-14 boss links must be logged as MAP in all three acts; ";
    require(typeFailures.empty(), typeFailures.c_str());

    const auto effectivePolicy = effectiveOocPolicySpecification();
    require(vwinTeacherNativeOocEnabled(effectivePolicy),
            "teacher native_ooc binding reads the top-level policy field");
    const auto &policyFlags = effectivePolicy.at("flags");
    require(!vwinTeacherFlagEnabled(policyFlags, "path_v")
            && !vwinTeacherFlagEnabled(policyFlags, "event_v"),
            "teacher policy guard reads integer-valued path/event flags");
    std::vector<VwinOption> options;
    for (int i = 0; i < 12; ++i)
        options.push_back({"option:" + std::to_string(i), static_cast<std::uint32_t>(i),
                           true, std::nullopt});
    const std::string chosen = "option:8";
    const auto cappedA = vwinLimitOptions(options, chosen, 13000000, 17);
    std::reverse(options.begin(), options.end());
    const auto cappedB = vwinLimitOptions(options, chosen, 13000000, 17);
    require(cappedA.size() == 6 && cappedB.size() == 6, "option cap is exactly six");
    require(std::any_of(cappedA.begin(), cappedA.end(), [&](const auto &option) {
        return option.key == chosen;
    }), "option cap retains chosen option");
    std::vector<std::string> keysA, keysB;
    for (const auto &option : cappedA) keysA.push_back(option.key);
    for (const auto &option : cappedB) keysB.push_back(option.key);
    std::sort(keysA.begin(), keysA.end());
    std::sort(keysB.begin(), keysB.end());
    require(keysA == keysB, "option cap is input-order independent");
    require(vwinLimitOptions({options[0], options[1]}, options[0].key, 1, 1).size() == 2,
            "option cap preserves small option sets");
    {
        nlohmann::json request = {{"schemaVersion", "ooc_cf_target_v1"},
            {"sourceSeed", 0x334006}, {"act", 3}, {"floor", 48},
            {"screen", "REST"}, {"optionKeys", nlohmann::json::array()}};
        const auto target = vwinParseCfTarget(request, 0x334006, true);
        require(target.act == 3 && target.floor == 48 && target.decisionIdx == -1,
                "target preflight accepts exact REST location");
        bool rejected = false;
        try { (void)vwinParseCfTarget(request, 0x334006, false); }
        catch (const std::exception &) { rejected = true; }
        require(rejected, "positive futures require frozen preflight identity");
        request["decisionIdx"] = 71;
        request["publicStateSha256"] = std::string(64, 'a');
        request["preflightReceiptPath"] = "fixture.target.json";
        request["preflightReceiptSha256"] = std::string(64, 'b');
        request["optionKeys"] = {options.front().key};
        require(vwinParseCfTarget(request, 0x334006, false).decisionIdx == 71,
                "target production request binds observer identity");
        request["optionKeys"] = {options.front().key, options.front().key};
        rejected = false;
        try { (void)vwinParseCfTarget(request, 0x334006, false); }
        catch (const std::exception &) { rejected = true; }
        require(rejected, "target rejects duplicate requested keys");
        const auto retained = vwinCfTargetOptions(options, chosen, {options.front().key}, false);
        require(retained.size() == 2
            && std::any_of(retained.begin(), retained.end(), [&](const auto &o) { return o.key == chosen; }),
            "target keeps actual baseline and named alternative exactly");
        require(vwinCfTargetOptions(options, chosen, {}, true).size() == options.size(),
                "target preflight inventory is not truncated to six");
        std::vector<std::string> all;
        for (const auto &option : options) all.push_back(option.key);
        require(vwinCfTargetOptions(options, chosen, all, false).size() == options.size(),
                "explicit target keys are not truncated to six");
        rejected = false;
        try { (void)vwinCfTargetOptions(options, chosen, {"missing:semantic:key"}, false); }
        catch (const std::exception &) { rejected = true; }
        require(rejected, "target rejects absent named alternative");

        VwinCollector capture;
        capture.sourceSeed = 0x334006;
        capture.allowSampling = true; capture.samplesPerType = 1;
        capture.cfOptionCapV2 = true; capture.cfTarget = target;
        GameContext rest(CharacterClass::IRONCLAD, capture.sourceSeed, 0);
        rest.act = 3; rest.floorNum = 48; rest.screenState = ScreenState::REST_ROOM;
        rest.curRoom = Room::REST;
        bool supported = false, complete = false; std::string error;
        const auto legal = vwinOptions(rest, supported, complete, error);
        require(supported && complete && legal.size() >= 2, "target REST fixture has semantic siblings");
        auto offTarget = rest; offTarget.floorNum = 47;
        (void)vwinBeginDecision(capture, offTarget, typePath, legal, "REST", legal.front().key,
                                supported, complete, error);
        require(capture.sampled.empty(), "non-target rest ignored without entering reservoir");
        (void)vwinBeginDecision(capture, rest, typePath, legal, "REST", legal.front().key,
                                supported, complete, error);
        require(capture.sampled.at("REST").size() == 1 && capture.reservoirRng.empty(),
                "exact target captured without reservoir RNG");
        auto &sample = capture.sampled.at("REST").front();
        const auto publicState = vwinCfPublicTargetState(sample);
        sample.pre->seed ^= 99;
        sample.pre->monsterRng.seed0 ^= 123;
        std::reverse(sample.pre->monsterList.begin(), sample.pre->monsterList.end());
        std::reverse(sample.pre->eliteMonsterList.begin(), sample.pre->eliteMonsterList.end());
        require(publicState == vwinCfPublicTargetState(sample),
                "target public-state receipt excludes true seed/RNG/future fields");
        ++sample.pre->gold;
        require(publicState != vwinCfPublicTargetState(sample),
                "target public-state receipt detects visible-state mismatch");
        rejected = false;
        try {
            (void)vwinBeginDecision(capture, rest, typePath, legal, "REST", legal.front().key,
                                    supported, complete, error);
        } catch (const std::exception &) { rejected = true; }
        require(rejected, "target rejects ambiguous repeated matching screen");
    }
    require(vwinSha256("vwin-refresh-selftest").size() == 64,
            "SHA256 identity has 64 lowercase hex characters");
    auto reservoirSelections = [](std::uint64_t seed) {
        const auto digest = vwinSha256("vwin-refresh-334-v1:" + std::to_string(seed) + ":MAP");
        const auto initial = std::stoull(digest.substr(0, 16), nullptr, 16);
        std::mt19937_64 rng(initial);
        std::vector<int> reservoir;
        constexpr int capacity = 5;
        for (int seen = 1; seen <= 257; ++seen) {
            const auto slot = vwinReservoirSlot(rng, seen, capacity, reservoir.size());
            if (!slot) continue;
            if (*slot == reservoir.size()) reservoir.push_back(seen);
            else reservoir[*slot] = seen;
        }
        std::sort(reservoir.begin(), reservoir.end());
        return reservoir;
    };
    for (const std::uint64_t seed : {13000000ULL, 13000001ULL})
        require(reservoirSelections(seed) == reservoirSelections(seed),
                "reservoir helper is repeatable for each seed");

    std::default_random_engine sourceRng(112233);
    auto copiedRng = sourceRng;
    (void)copiedRng();
    require(sourceRng() == std::default_random_engine(112233)(),
            "agent RNG copy is isolated");
    search::ScumSearchAgent2 sourceAgent;
    sourceAgent.simulationCountBase = 10000;
    sourceAgent.rng = std::default_random_engine(112233);
    auto branchAgent = sourceAgent;
    branchAgent.simulationCountBase = 100000;
    (void)branchAgent.rng();
    require(sourceAgent.simulationCountBase == 10000
            && sourceAgent.rng == std::default_random_engine(112233),
            "agent budget and RNG copy are isolated");

    const auto savedPolicy = one_combat::captureOocPolicyThreadState();
    auto alteredPolicy = savedPolicy;
    alteredPolicy.pathActionUses += 7;
    alteredPolicy.pathAggr += 1.25;
    alteredPolicy.tokCheckPending = !savedPolicy.tokCheckPending;
    alteredPolicy.shopV = !savedPolicy.shopV;
    alteredPolicy.strategicTraceRows += "fixture";
    alteredPolicy.strategicTraceDecision += 3;
    alteredPolicy.actFightProbeDecisionIdx += 4;
    alteredPolicy.actFightProbeActionIdx += 5;
    alteredPolicy.actFightProbeFutureIdx += 6;
    one_combat::restoreOocPolicyThreadState(alteredPolicy);
    const auto restoredPolicy = one_combat::captureOocPolicyThreadState();
    const bool policyCopied = restoredPolicy.pathActionUses == alteredPolicy.pathActionUses
        && restoredPolicy.pathAggr == alteredPolicy.pathAggr
        && restoredPolicy.tokCheckPending == alteredPolicy.tokCheckPending
        && restoredPolicy.shopV == alteredPolicy.shopV
        && restoredPolicy.strategicTraceRows == alteredPolicy.strategicTraceRows
        && restoredPolicy.strategicTraceDecision == alteredPolicy.strategicTraceDecision
        && restoredPolicy.actFightProbeDecisionIdx == alteredPolicy.actFightProbeDecisionIdx
        && restoredPolicy.actFightProbeActionIdx == alteredPolicy.actFightProbeActionIdx
        && restoredPolicy.actFightProbeFutureIdx == alteredPolicy.actFightProbeFutureIdx;
    one_combat::restoreOocPolicyThreadState(savedPolicy);
    require(policyCopied, "OOC policy thread state copy/restore");
    require(one_combat::captureOocPolicyThreadState().pathActionUses == savedPolicy.pathActionUses,
            "OOC policy thread state restoration");

    std::stringstream featureHeader(richStateHeader());
    std::string feature;
    int featureCount = 0;
    while (std::getline(featureHeader, feature, ',')) ++featureCount;
    require(featureCount == 1017, "rich state feature schema is 1,017 columns");
    require(vwinThreadCpuNanos() > 0, "thread CPU clock is available");
    std::cout << "vwin refresh contract: treasure/selector sampling pools and final MAP labels, "
                 "deterministic option cap and per-seed reservoir helper, "
                 "targeted REST identity/public-state/explicit-key gates, "
                 "detached agent/policy snapshots, "
                 "1,017-feature header, and thread CPU clock passed\n";
    return 0;
}

static std::string vwinCompoundStateFingerprint(const GameContext &gc) {
    std::ostringstream out;
    out << static_cast<int>(gc.screenState) << ':' << static_cast<int>(gc.curRoom) << ':'
        << static_cast<int>(gc.curEvent) << ':' << gc.act << ':' << gc.floorNum << ':'
        << gc.curHp << ':' << gc.maxHp << ':' << gc.gold << ':' << gc.deck.size() << ':';
    for (const auto &card : gc.deck.cards)
        out << static_cast<int>(card.id) << '/' << card.misc << '/' << card.upgraded << ';';
    return out.str();
}

int vwinRefreshDecisionSinkSelfTest() {
    auto require = [](bool value, const std::string &why) {
        if (!value) throw std::runtime_error("vwin DECISION selftest: " + why);
    };
    using Action = search::GameAction;
    using RewardAction = Action::RewardsActionType;
    const WholeCombatTeacher teacher{"decision-sink-fixture", nlohmann::json::object()};
    auto legacyOutput = [&](const VwinCollector &capture) {
        std::ostringstream map, raw, decisions, combat;
        vwinWriteCollector(map, raw, decisions, nullptr, combat, capture.sourceSeed,
                           capture, 0, teacher);
        return std::vector<std::string>{map.str(), raw.str(), decisions.str(), combat.str()};
    };
    auto run = [&](const GameContext &initial, const std::vector<Action> &actions, bool enabled) {
        auto gc = detachedCounterfactualCopy(initial);
        VwinCollector capture;
        capture.sourceSeed = initial.seed;
        capture.captureDecisionSink = enabled;
        capture.allowSampling = true;
        capture.samplesPerType = 1;
        PathHistory path;
        search::ScumSearchAgent2 agent;
        for (const auto &action : actions)
            vwinObservePolicyStep(capture, gc, path, agent, [&] { action.execute(gc); });
        require(!capture.pendingSinkAction, "fixture resolves its compound decisions");
        return capture;
    };
    // Use a synthetic unsupported selector, independent of which real events
    // the simulator currently implements. Exercise the production observer
    // around a fixture policy step and then a real supported treasure action.
    auto unsupportedRun = [&](bool enabled) {
        GameContext gc(CharacterClass::IRONCLAD, 0x334007, 0);
        gc.curRoom = Room::EVENT;
        gc.screenState = ScreenState::CARD_SELECT;
        gc.info.selectScreenType = CardSelectScreenType::INVALID;
        gc.regainControlAction = [](GameContext &next) { next.screenState = ScreenState::MAP_SCREEN; };
        const auto enumeration = search::enumerateOocSemanticActions(gc);
        require(!enumeration.supported && !enumeration.complete && !enumeration.error.empty(),
                "synthetic fixture must actually have unsupported selector semantics");
        VwinCollector capture;
        capture.sourceSeed = gc.seed;
        capture.captureDecisionSink = enabled;
        PathHistory path;
        search::ScumSearchAgent2 agent;
        vwinObservePolicyStep(capture, gc, path, agent, [&] {
            search::g_onGameActionExecute(Action(0).bits, &gc);
            // Only the synthetic policy step supplies this transition; no
            // invalid action is executed against the simulator.
            gc.screenState = ScreenState::TREASURE_ROOM;
            gc.curRoom = Room::TREASURE;
        });
        require(gc.screenState == ScreenState::TREASURE_ROOM,
                "unsupported fixture step completes and reaches the next screen");
        vwinObservePolicyStep(capture, gc, path, agent, [&] { Action(1).execute(gc); });
        return capture;
    };
    const auto unsupportedOff = unsupportedRun(false);
    const auto unsupportedOn = unsupportedRun(true);
    require(legacyOutput(unsupportedOff) == legacyOutput(unsupportedOn)
            && unsupportedOff.trace == unsupportedOn.trace,
            "unsupported screen preserves legacy errors and continuation with capture enabled");
    require(unsupportedOn.decisionSinkRows.size() == 1
            && unsupportedOn.decisionSinkRows.front().rowIdx == 0
            && unsupportedOn.decisionSinkRows.front().screen == "treasure"
            && unsupportedOn.decisionSinkLog[0]["rowIdx"] == -1
            && unsupportedOn.decisionSinkLog[0]["supported"] == false
            && !unsupportedOn.decisionSinkLog[0]["error"].get<std::string>().empty(),
            "unsupported capture is logged and a later supported screen is captured");

    VwinCollector skipped;
    skipped.captureDecisionSink = true;
    PathHistory skippedPath;
    GameContext partial(CharacterClass::IRONCLAD, 0x334008, 0);
    partial.screenState = ScreenState::BOSS_RELIC_REWARDS;
    std::fill(std::begin(partial.info.bossRelics), std::end(partial.info.bossRelics), RelicId::INVALID);
    vwinObserveDecisionScreen(skipped, partial, skippedPath, Action(3).bits, -1);
    partial.info.bossRelics[0] = RelicId::BLACK_BLOOD;
    vwinObserveDecisionScreen(skipped, partial, skippedPath, Action(3).bits, -1);
    require(skipped.decisionSinkRows.empty()
            && skipped.decisionSinkLog[0]["optionCount"] == 1
            && skipped.decisionSinkLog[1]["optionCount"] == 2
            && skipped.decisionSinkLog[0]["complete"] == false
            && skipped.decisionSinkLog[1]["complete"] == false,
            "partial enumerations with one or multiple candidates are logged without rows");
    GameContext singleton(CharacterClass::IRONCLAD, 0x334009, 0);
    singleton.openCombatRewardScreen(Rewards{});
    vwinObserveDecisionScreen(skipped, singleton, skippedPath, Action(99).bits, -1);
    require(skipped.decisionSinkLog.back()["optionCount"] == 1
            && skipped.decisionSinkLog.back()["error"] == "",
            "singleton returns before attempting a chosen-key match");
    partial.screenState = ScreenState::TREASURE_ROOM;
    partial.curRoom = Room::TREASURE;
    vwinObserveDecisionScreen(skipped, partial, skippedPath, Action(99).bits, -1);
    require(skipped.decisionSinkLog.back()["error"] == "chosen_primitive_binding_unresolved",
            "unmatched primitive is a capture error, not an exception");
    vwinObserveDecisionScreen(skipped, partial, skippedPath, Action(1).bits, -1);
    require(skipped.decisionSinkRows.size() == 1 && skipped.decisionSinkRows[0].rowIdx == 0,
            "skipped screens do not consume row indices");

    GameContext smith(CharacterClass::IRONCLAD, 0x334010, 0);
    smith.screenState = ScreenState::REST_ROOM;
    smith.curRoom = Room::REST;
    smith.regainControlAction = [](GameContext &gc) { gc.screenState = ScreenState::MAP_SCREEN; };
    VwinCollector unresolved;
    unresolved.captureDecisionSink = true;
    vwinObserveDecisionScreen(unresolved, smith, skippedPath, Action(1).bits, -1);
    Action(1).execute(smith);
    vwinObserveDecisionScreen(unresolved, smith, skippedPath, Action(0).bits, -1);
    require(unresolved.pendingSinkAction.has_value() && unresolved.decisionSinkRows.size() == 2,
            "compound reserves a parent row before the valid selector row");
    // Inject a missing/unmatchable observed target without executing an invalid action.
    unresolved.pendingSinkAction->observedPrimitiveBits.back() = Action(99).bits;
    Action(0).execute(smith);
    vwinFinishDecisionSink(unresolved, &smith);
    vwinObserveDecisionScreen(unresolved, partial, skippedPath, Action(1).bits, -1);
    require(!unresolved.pendingSinkAction && unresolved.decisionSinkRows.size() == 2
            && unresolved.decisionSinkRows[0].screen == "selector"
            && unresolved.decisionSinkRows[0].rowIdx == 0
            && unresolved.decisionSinkRows[1].rowIdx == 1
            && unresolved.decisionSinkLog[0]["rowIdx"] == -1
            && unresolved.decisionSinkLog[0]["error"] == "compound_selector_semantic_binding_unresolved"
            && unresolved.decisionSinkLog[1]["rowIdx"] == 0
            && unresolved.decisionSinkLog[2]["rowIdx"] == 1,
            "unresolved compound preserves valid later rows and contiguous log joins");

    GameContext shop(CharacterClass::IRONCLAD, 0x334005, 0);
    shop.screenState = ScreenState::SHOP_ROOM;
    shop.curRoom = Room::SHOP;
    shop.gold = 500;
    shop.regainControlAction = [](GameContext &gc) { gc.screenState = ScreenState::MAP_SCREEN; };
    std::fill(std::begin(shop.info.shop.prices), std::end(shop.info.shop.prices), -1);
    shop.info.shop.cards[0] = Card(CardId::BASH);
    shop.info.shop.cardPrice(0) = 42;
    shop.info.shop.cards[1] = Card(CardId::INFLAME);
    shop.info.shop.cardPrice(1) = 61;
    shop.info.shop.removeCost = 75;
    const std::vector<Action> purchases{
        Action(RewardAction::CARD, 0), Action(RewardAction::CARD, 1), Action(RewardAction::SKIP)};
    const auto off = run(shop, purchases, false);
    const auto on = run(shop, purchases, true);
    require(off.decisionSinkRows.empty(), "sink defaults off");
    require(on.decisionSinkRows.size() == 3, "two shop purchases plus leave produce three rows");
    require(legacyOutput(off) == legacyOutput(on) && off.trace == on.trace,
            "shop capture preserves every legacy output and replay trace");
    for (int i = 0; i < 3; ++i) {
        const auto &row = on.decisionSinkRows[i];
        const auto contents = nlohmann::json::parse(row.screenContentsJson);
        require(row.rowIdx == i && row.screen == "shop", "shop rows are ordered");
        require(contents["cards"][0]["price"] == (i == 0 ? 42 : -1)
                && contents["cards"][1]["price"] == (i < 2 ? 61 : -1)
                && contents["removeCost"] == 75,
                "each shop snapshot captures its own remaining inventory");
        require(row.candidateKeys.size() > 1
                && std::find(row.candidateKeys.begin(), row.candidateKeys.end(), row.chosenKey)
                    != row.candidateKeys.end(), "chosen semantic key is in the full candidate set");
    }
    const auto &offSample = off.sampled.at("SHOP").front();
    const auto &onSample = on.sampled.at("SHOP").front();
    require(offSample.decisionIdx == onSample.decisionIdx
            && offSample.chosenKey == onSample.chosenKey
            && offSample.sourceTraceIndex == onSample.sourceTraceIndex,
            "capture preserves reservoir selection and replay suffix indexing");

    GameContext reward(CharacterClass::IRONCLAD, 0x334006, 0);
    Rewards items;
    items.addGold(35);
    CardReward cards;
    cards.push_back(Card(CardId::BASH));
    cards.push_back(Card(CardId::INFLAME));
    items.addCardReward(cards);
    reward.openCombatRewardScreen(items);
    reward.regainControlAction = [](GameContext &gc) { gc.screenState = ScreenState::MAP_SCREEN; };
    const std::vector<Action> pickups{
        Action(RewardAction::GOLD, 0), Action(RewardAction::CARD, 0, 0), Action(RewardAction::SKIP)};
    const auto rewardsOff = run(reward, pickups, false);
    const auto rewardsOn = run(reward, pickups, true);
    require(rewardsOn.decisionSinkRows.size() == 2,
            "rewards capture includes gold pickup and card choice, omits singleton leave");
    require(rewardsOn.decisionSinkRows[0].decisionIdx == -1
            && rewardsOn.decisionSinkRows[1].decisionIdx == 0,
            "capture-only reward pickup does not consume a sampling decision index");
    require(legacyOutput(rewardsOff) == legacyOutput(rewardsOn)
            && rewardsOff.trace == rewardsOn.trace,
            "reward capture preserves the card-reward log and sampling trace");
    const auto before = nlohmann::json::parse(rewardsOn.decisionSinkRows[0].screenContentsJson);
    const auto after = nlohmann::json::parse(rewardsOn.decisionSinkRows[1].screenContentsJson);
    require(before["gold"].size() == 1 && after["gold"].empty()
            && before["cardRewards"] == after["cardRewards"],
            "reward snapshots contain exactly the still-unclaimed items");
    std::ostringstream map, raw, decisions, decisionSink, combat;
    vwinWriteCollector(map, raw, decisions, &decisionSink, combat, rewardsOn.sourceSeed,
                       rewardsOn, 1, teacher);
    const auto header = vwinDecisionSinkHeader();
    require(std::count(header.begin(), header.end(), ',') + 1 == 1029,
            "DECISION schema retains the unchanged 1017 rich features");
    const auto sinkText = decisionSink.str();
    require(std::count(sinkText.begin(), sinkText.end(), '\n') == 2,
            "writer emits one row per captured decision");
    std::cout << "vwin DECISION contract: unsupported/incomplete/unmatched capture continuation, "
                 "compound-error row joins, sequential shop states, reward pickups, schema, "
                 "unchanged sampling and legacy outputs passed\n";
    return 0;
}

int vwinRefreshRewardTypeSelfTest() {
    auto require = [](bool ok, const std::string &message) {
        if (!ok) throw std::runtime_error("vwin reward type selftest: " + message);
    };
    GameContext gc(CharacterClass::IRONCLAD, 0x334334ULL, 0);
    Rewards rewards;
    rewards.addGold(50);
    rewards.addPotion(Potion::BLOCK_POTION);
    rewards.addRelic(RelicId::ANCHOR);
    CardReward firstGroup;
    firstGroup.push_back(Card(CardId::BASH));
    firstGroup.push_back(Card(CardId::STRIKE_RED));
    CardReward secondGroup;
    secondGroup.push_back(Card(CardId::DEFEND_RED));
    secondGroup.push_back(Card(CardId::IRON_WAVE));
    rewards.addCardReward(firstGroup);
    rewards.addCardReward(secondGroup);
    gc.openCombatRewardScreen(rewards);

    bool supported = false, complete = false;
    std::string error;
    auto options = vwinOptions(gc, supported, complete, error);
    require(supported && complete, "mixed reward screen enumeration is complete: " + error);
    using Effect = search::OocSemanticEffect;
    auto findEffect = [&](Effect effect) {
        return std::find_if(options.begin(), options.end(), [&](const auto &option) {
            return option.semantic && option.semantic->effect == effect;
        });
    };
    const auto card = findEffect(Effect::TAKE_CARD);
    const auto skip = findEffect(Effect::SKIP_CARD_REWARD);
    require(card != options.end() && skip != options.end(),
            "card take and skip alternatives exist");
    require(vwinDecisionType(gc, options, card->key, card->primitiveBits) == "CARD_REWARD"
            && vwinDecisionType(gc, options, skip->key, skip->primitiveBits) == "CARD_REWARD",
            "taking or skipping a card is labelled CARD_REWARD");

    const auto cardGroupOptions = vwinCardRewardGroupOptions(options, card->key);
    require(cardGroupOptions.size() == 3,
            "card sample contains exactly the selected group's two cards and skip");
    require(std::all_of(cardGroupOptions.begin(), cardGroupOptions.end(), vwinIsCardRewardChoice),
            "card sample excludes gold, potion, relic, and leave actions");
    require(std::any_of(cardGroupOptions.begin(), cardGroupOptions.end(), [&](const auto &option) {
        return option.key == card->key;
    }), "card sample retains the chosen card");
    require(std::any_of(cardGroupOptions.begin(), cardGroupOptions.end(), [&](const auto &option) {
        return option.key == skip->key;
    }), "card sample retains the selected group's skip option");

    for (const auto effect : {Effect::TAKE_GOLD, Effect::TAKE_POTION,
                              Effect::TAKE_RELIC, Effect::LEAVE_REWARDS}) {
        const auto pickup = findEffect(effect);
        require(pickup != options.end(), "reward fixture includes a non-card action");
        require(vwinDecisionType(gc, options, pickup->key, pickup->primitiveBits).empty(),
                "non-card reward action is skipped instead of labelled CARD_REWARD");
    }

    gc.relics.add({RelicId::SINGING_BOWL, 0});
    error.clear();
    options = vwinOptions(gc, supported, complete, error);
    const auto bowl = std::find_if(options.begin(), options.end(), [&](const auto &option) {
        return option.semantic && option.semantic->effect == Effect::SINGING_BOWL;
    });
    require(bowl != options.end(), "Singing Bowl skip action exists");
    require(vwinDecisionType(gc, options, bowl->key, bowl->primitiveBits) == "CARD_REWARD",
            "Singing Bowl skip remains a card-reward choice");
    const auto bowlOptions = vwinCardRewardGroupOptions(options, bowl->key);
    require(bowlOptions.size() == 3
            && std::all_of(bowlOptions.begin(), bowlOptions.end(), vwinIsCardRewardChoice),
            "Singing Bowl alternatives remain limited to that card group");

    std::cout << "vwin reward type contract: card take/skip sampled by group; pickups skipped\n";
    return 0;
}

int vwinRefreshMatchAndKeepSelfTest() {
    auto require = [](bool ok, const std::string &message) {
        if (!ok) throw std::runtime_error("vwin Match and Keep selftest: " + message);
    };
    struct FixtureGuard {
        WinNet floor = g_floorNet;
        bool tok = g_oocStrategicTokNet.ok, native = g_nativeOoc, cardWin = g_cardWin,
             cardNN = g_cardNN, cardAction = g_cardAction, actionNN = g_oocActionNN;
        int bossV = g_bossV;
        double skip = g_cardSkipThresh;
        const PathHistory *path = t_curPath;
        OocPolicyThreadState policy = one_combat::captureOocPolicyThreadState();
        decltype(search::g_onGameActionExecute) observer = search::g_onGameActionExecute;
        ~FixtureGuard() {
            g_floorNet = floor; g_oocStrategicTokNet.ok = tok; g_nativeOoc = native;
            g_cardWin = cardWin; g_cardNN = cardNN; g_cardAction = cardAction;
            g_oocActionNN = actionNN; g_bossV = bossV; g_cardSkipThresh = skip;
            t_curPath = path; one_combat::restoreOocPolicyThreadState(policy);
            search::g_onGameActionExecute = observer;
        }
    } guard;
    g_oocStrategicTokNet.ok = false;
    g_nativeOoc = true;
    g_cardWin = g_cardNN = g_cardAction = g_oocActionNN = false;
    g_bossV = 0;
    g_cardSkipThresh = 0.5;
    search::g_onGameActionExecute = {};
    // Real fallback evaluation wants the first Fiend Fire, but not a duplicate.
    g_floorNet = WinNet{};
    g_floorNet.ok = true;
    g_floorNet.logistic = false;
    const int ff = richIdxMap().at("d" + std::to_string(int(CardId::FIEND_FIRE)));
    g_floorNet.nodes = {{ff, 0.5f, 1, 2}, {-1, 1.0f, 0, 0},
                       {ff, 1.5f, 3, 4}, {-1, 2.0f, 0, 0}, {-1, 0.0f, 0, 0}};
    g_floorNet.roots = {0, g_floorNet.nodes.size()};
    one_combat::restoreOocPolicyThreadState(OocPolicyThreadState{});
    const auto sampled = one_combat::captureOocPolicyThreadState();
    GameContext source(CharacterClass::IRONCLAD, 0x334115, 0);
    source.act = 3; source.floorNum = 42;
    source.curRoom = Room::EVENT; source.curEvent = Event::MATCH_AND_KEEP;
    source.screenState = ScreenState::EVENT_SCREEN;
    source.info.eventData = 5;
    source.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
    source.info.toSelectCards.clear();
    for (int i = 0; i < 12; ++i) {
        source.info.toSelectCards.push_back({Card(i < 2 ? CardId::FIEND_FIRE : CardId::BASH),
            i < 4 ? GameContext::MATCH_AND_KEEP_SEEN : GameContext::MATCH_AND_KEEP_UNSEEN});
    }
    PathHistory path;
    t_curPath = &path;
    search::ScumSearchAgent2 agent;
    auto step = [&](GameContext &gc) { runFullRunOocPolicyStep(gc, agent, false, false); };
    const auto key = std::make_pair(int(CardId::FIEND_FIRE), false);
    auto siblingA = detachedCounterfactualCopy(source);
    siblingA.obtainCard(Card(CardId::FIEND_FIRE));
    step(siblingA);
    require(siblingA.info.toSelectCards[4].deckIdx == GameContext::MATCH_AND_KEEP_FACE_UP,
            "altered sibling rejects the known Fiend Fire pair and explores slot four");
    one_combat::restoreOocPolicyThreadState(sampled);
    auto siblingB = detachedCounterfactualCopy(source);
    step(siblingB);
    require(siblingB.info.toSelectCards[0].deckIdx == GameContext::MATCH_AND_KEEP_FACE_UP,
            "restored sibling must accept Fiend Fire instead of inheriting sibling A's rejection");
    const auto midEvent = one_combat::captureOocPolicyThreadState();
    require(midEvent.matchAndKeepWant.seed == source.seed
            && midEvent.matchAndKeepWant.act == 3 && midEvent.matchAndKeepWant.floor == 42
            && midEvent.matchAndKeepWant.want.at(key), "event identity and preference are captured");
    require(sampled.matchAndKeepWant.want.empty(), "captured map is an independent value copy");
    require(t_curPath == &path && !t_oocHypotheticalStep,
            "real hypothetical card valuation restores path and policy-call marker");

    // A nested branch changes the cache, then restores the populated outer snapshot.
    one_combat::restoreOocPolicyThreadState(sampled);
    auto nested = detachedCounterfactualCopy(source);
    nested.obtainCard(Card(CardId::FIEND_FIRE));
    step(nested);
    require(!one_combat::captureOocPolicyThreadState().matchAndKeepWant.want.at(key),
            "nested altered branch really computed the opposite preference");
    one_combat::restoreOocPolicyThreadState(midEvent);
    const auto restored = one_combat::captureOocPolicyThreadState().matchAndKeepWant;
    require(restored.seed == midEvent.matchAndKeepWant.seed
            && restored.act == midEvent.matchAndKeepWant.act
            && restored.floor == midEvent.matchAndKeepWant.floor
            && restored.want == midEvent.matchAndKeepWant.want,
            "nested restore preserves the complete populated cache");
    // Even if the deck changes, the original preference must persist within the
    // same event. Clearing/revaluing on every click would reject this second pick.
    siblingB.obtainCard(Card(CardId::FIEND_FIRE));
    const int before = siblingB.deck.size();
    step(siblingB);
    require(siblingB.deck.size() == before + 1
            && siblingB.info.toSelectCards[1].deckIdx == GameContext::MATCH_AND_KEEP_MATCHED,
            "same-event second click reuses the cached preference");
    auto nextEvent = detachedCounterfactualCopy(source);
    ++nextEvent.floorNum;
    nextEvent.obtainCard(Card(CardId::FIEND_FIRE));
    step(nextEvent);
    require(nextEvent.info.toSelectCards[4].deckIdx == GameContext::MATCH_AND_KEEP_FACE_UP
            && !one_combat::captureOocPolicyThreadState().matchAndKeepWant.want.at(key),
            "different event identity retains ordinary lazy invalidation");
    std::cout << "vwin Match and Keep: PASS; sibling isolation, populated snapshot, "
                 "nested restore, hypothetical scope, same-event reuse and lazy invalidation\n";
    return 0;
}

int vwinRefreshContinuationSelfTest() {
    auto require = [](bool ok, const std::string &message) {
        if (!ok) throw std::runtime_error("vwin continuation selftest: " + message);
    };
    struct FixtureGuard {
        std::unique_ptr<OocStrategicTokNet> tok = std::make_unique<OocStrategicTokNet>(g_oocStrategicTokNet);
        WinNet floor = g_floorNet;
        bool native = g_nativeOoc, cardWin = g_cardWin, cardNN = g_cardNN,
             cardAction = g_cardAction, regret = g_oocStrategicGateRegret;
        int bossV = g_bossV;
        double threshold = g_cardSkipThresh, margin = g_oocStrategicMarginCard;
        std::string trace = g_oocStrategicTracePath;
        const PathHistory *path = t_curPath;
        OocPolicyThreadState policy = one_combat::captureOocPolicyThreadState();
        decltype(search::g_onGameActionExecute) observer = search::g_onGameActionExecute;
        ~FixtureGuard() {
            g_oocStrategicTokNet = *tok; g_floorNet = floor;
            g_nativeOoc = native; g_cardWin = cardWin; g_cardNN = cardNN;
            g_cardAction = cardAction; g_bossV = bossV;
            g_cardSkipThresh = threshold; g_oocStrategicMarginCard = margin;
            g_oocStrategicGateRegret = regret; g_oocStrategicTracePath = trace;
            t_curPath = path; one_combat::restoreOocPolicyThreadState(policy);
            search::g_onGameActionExecute = observer;
        }
    } guard;
    g_oocStrategicTokNet = *std::make_unique<OocStrategicTokNet>();
    auto &net = g_oocStrategicTokNet;
    net.ok = true;
    // Real V4 inference: Iron Wave alone scores > 1. Both groups contain it,
    // so V4 ties and falls through with two groups, but acts with one group.
    net.eCard[static_cast<int>(CardId::IRON_WAVE)][0] = 4.0f;
    net.ent0w[0][0] = 1.0f;
    net.ent3w[0][0] = 1.0f;
    net.q0w[0][OocStrategicTokNet::POLIN - OocStrategicTokNet::ENTOUT] = 1.0f;
    net.q2w[0] = 1.0f;
    g_floorNet = WinNet{};
    g_floorNet.ok = true; // Constant floor value: fallback takes candidate zero.
    g_nativeOoc = true;
    g_cardWin = g_cardNN = g_cardAction = false;
    g_bossV = 0;
    g_cardSkipThresh = -0.5;
    g_oocStrategicMarginCard = 1.0;
    g_oocStrategicGateRegret = false;
    g_oocStrategicTracePath.clear();
    one_combat::restoreOocPolicyThreadState(OocPolicyThreadState{});
    search::g_onGameActionExecute = {};

    GameContext source(CharacterClass::IRONCLAD, 0x334041, 0);
    Rewards rewards;
    for (auto first : {CardId::COMBUST, CardId::SHRUG_IT_OFF}) {
        CardReward group;
        group.push_back(Card(first));
        group.push_back(Card(CardId::IRON_WAVE));
        rewards.addCardReward(group);
    }
    source.openCombatRewardScreen(rewards);
    PathHistory path;
    t_curPath = &path;
    search::ScumSearchAgent2 agent;
    VwinCollector capture;
    capture.sourceSeed = source.seed;
    capture.samplesPerType = 2;
    capture.allowSampling = capture.captureDecisionSink = true;
    require(!one_combat::inCardRewardFallback(), "marker starts clear");
    vwinObservePolicyStep(capture, source, path, agent, [&] {
        require(!one_combat::oocOnePlyCardRewardPolicy(source, agent), "V4 declines the two-group tie");
        one_combat::serverCardRewardPolicy(source);
    });
    require(!one_combat::inCardRewardFallback(), "normal return restores marker");
    require(capture.decisions.size() == 2 && capture.decisionSinkRows.size() == 2,
            "both intermediate decisions and sink states are captured");
    auto &samples = capture.sampled.at("CARD_REWARD");
    require(samples.size() == 2 && std::all_of(samples.begin(), samples.end(), [](const auto &s) {
        return s.continuation == VwinContinuation::CARD_REWARD_FALLBACK_DRAIN;
    }), "every actual fallback action records its continuation");
    const auto &sample = samples.front();
    require(sample.options.size() == 3, "both cards and skip retained");
    int checked = 0;
    for (const auto &option : sample.options) {
        auto branch = detachedCounterfactualCopy(*sample.pre);
        PathHistory branchPath = sample.path;
        t_curPath = &branchPath;
        auto branchAgent = sample.agentAfter;
        one_combat::restoreOocPolicyThreadState(sample.policyAfter);
        auto forced = search::executeOocSemanticAction(branch, *option.semantic);
        require(forced.ok, "each retained candidate executes");
        VwinCollector replay;
        replay.captureDecisionSink = true;
        replay.decisionIdx = sample.decisionIdx + 1;
        vwinCaptureForcedDecision(replay, detachedCounterfactualCopy(*sample.pre),
                                  branchPath, forced.executedPrimitiveBits, sample.decisionIdx);
        if (option.key == sample.chosenKey) {
            auto broken = detachedCounterfactualCopy(branch);
            VwinCollector fresh;
            fresh.allowSampling = fresh.captureDecisionSink = true;
            fresh.samplesPerType = 1;
            vwinObservePolicyStep(fresh, broken, branchPath, branchAgent, [&] {
                require(one_combat::oocOnePlyCardRewardPolicy(broken, branchAgent),
                        "broken fresh V4 entry handles group two");
            });
            require(fresh.decisions.size() == 1
                    && fresh.decisions.front().chosenKey != capture.decisions[1].chosenKey,
                    "old replay picks a different second card");
            require(fresh.sampled.at("CARD_REWARD").front().continuation == VwinContinuation::NONE,
                    "actual V4-handled action has no fallback continuation");
        }
        vwinResumeContinuation(sample, replay, branch, branchPath, branchAgent);
        require(branch.info.rewardsContainer.cardRewardCount == 0
                && replay.decisions.size() == 1
                && replay.decisions.front().chosenKey == capture.decisions[1].chosenKey,
                "chosen and untaken siblings resume the fallback second choice");
        require(replay.decisionSinkRows.size() == 2
                && replay.decisionSinkRows[1].decisionIdx == sample.decisionIdx + 1,
                "forced and intermediate sibling sink rows remain present");
        if (option.key == sample.chosenKey) {
            require(vwinCompoundStateFingerprint(branch) == vwinCompoundStateFingerprint(source)
                    && replay.decisionSinkRows[1].features == capture.decisionSinkRows[1].features,
                    "chosen replay matches source result and intermediate state");
        }
        ++checked;
    }
    require(checked == 3, "no sibling skipped");
    // The marker is scoped even when an action callback nests another drain
    // and throws before the outer action executes.
    auto throwing = detachedCounterfactualCopy(*sample.pre);
    search::g_onGameActionExecute = [&](std::uint32_t, const GameContext *target) {
        if (target != &throwing) return;
        require(one_combat::inCardRewardFallback(), "outer fallback marker is active");
        auto nested = detachedCounterfactualCopy(source); // Already drained.
        one_combat::serverCardRewardPolicy(nested);
        require(one_combat::inCardRewardFallback(), "nested return preserves outer marker");
        throw std::runtime_error("fixture interruption");
    };
    bool interrupted = false;
    try { one_combat::serverCardRewardPolicy(throwing); }
    catch (const std::runtime_error &e) {
        if (std::string(e.what()) != "fixture interruption") throw;
        interrupted = true;
    }
    require(interrupted && !one_combat::inCardRewardFallback(), "exception restores marker");
    std::cout << "vwin continuation: PASS; real V4 tie/fresh-entry divergence, fallback chosen + "
                 "2 untaken siblings, intermediate rows, nesting and exceptions\n";
    return 0;
}

int vwinRefreshCompoundSelfTest() {
    auto require = [](bool ok, const std::string &message) {
        if (!ok) throw std::runtime_error("vwin compound selftest: " + message);
    };
    struct CompoundFixture {
        const char *name;
        ScreenState screen;
        Room room;
        Event event;
        RelicId relic;
        search::OocSemanticSource source;
    };
    const std::vector<CompoundFixture> fixtures{
        {"smith", ScreenState::REST_ROOM, Room::REST, Event::INVALID, RelicId::INVALID,
         search::OocSemanticSource::CAMPFIRE_SMITH},
        {"peace_pipe", ScreenState::REST_ROOM, Room::REST, Event::INVALID, RelicId::PEACE_PIPE,
         search::OocSemanticSource::CAMPFIRE_PEACE_PIPE},
        {"shop_remove", ScreenState::SHOP_ROOM, Room::SHOP, Event::INVALID, RelicId::INVALID,
         search::OocSemanticSource::SHOP_REMOVE},
        {"event_remove", ScreenState::EVENT_SCREEN, Room::EVENT, Event::OLD_BEGGAR,
         RelicId::INVALID, search::OocSemanticSource::EVENT}
    };
    int checked = 0;
    for (const auto &fixture : fixtures) {
        GameContext pre(CharacterClass::IRONCLAD, 0x334334ULL + checked, 0);
        pre.screenState = fixture.screen;
        pre.curRoom = fixture.room;
        pre.curEvent = fixture.event;
        pre.gold = 500;
        pre.regainControlAction = [](GameContext &gc) {
            ++gc.info.eventData;
            gc.screenState = ScreenState::MAP_SCREEN;
            gc.regainControlAction = nullptr;
        };
        if (fixture.relic != RelicId::INVALID) pre.relics.add({fixture.relic, 0});
        if (fixture.screen == ScreenState::SHOP_ROOM) {
            std::fill(std::begin(pre.info.shop.prices), std::end(pre.info.shop.prices), -1);
            pre.info.shop.removeCost = 75;
        }

        bool supported = false, complete = false;
        std::string error;
        auto options = vwinOptions(pre, supported, complete, error);
        require(supported && complete, std::string(fixture.name) + " enumeration is complete: " + error);
        const auto selected = std::find_if(options.begin(), options.end(), [&](const auto &option) {
            return option.semantic && option.semantic->source == fixture.source
                && search::oocSemanticPrimitiveCompoundSelector(pre,
                    [&]() {
                        const auto bindings = search::enumerateOocSemanticPrimitiveBindings(pre);
                        const auto binding = std::find_if(bindings.bindings.begin(), bindings.bindings.end(),
                            [&](const auto &candidate) {
                                return vwinOptionKey(candidate.semantic) == option.key;
                            });
                        return binding == bindings.bindings.end() ? std::uint32_t{0}
                                                                  : binding->primitiveBits;
                    }()) != CardSelectScreenType::INVALID;
        });
        require(selected != options.end(), std::string(fixture.name) + " compound candidates exist");
        const auto bindings = search::enumerateOocSemanticPrimitiveBindings(pre);
        const auto binding = std::find_if(bindings.bindings.begin(), bindings.bindings.end(),
            [&](const auto &candidate) { return vwinOptionKey(candidate.semantic) == selected->key; });
        require(binding != bindings.bindings.end()
                && binding->compoundSelector != CardSelectScreenType::INVALID,
                std::string(fixture.name) + " source binding has a selector");

        auto expected = detachedCounterfactualCopy(pre);
        auto previous = std::move(search::g_onGameActionExecute);
        search::g_onGameActionExecute = {};
        search::OocExecutionResult expectedExecution;
        try {
            expectedExecution = search::executeOocSemanticAction(expected, *selected->semantic);
            search::g_onGameActionExecute = std::move(previous);
        } catch (...) {
            search::g_onGameActionExecute = std::move(previous);
            throw;
        }
        require(expectedExecution.ok && expectedExecution.executedPrimitiveBits.size() >= 2,
                std::string(fixture.name) + " semantic compound has source and selector actions");

        GameContext source = detachedCounterfactualCopy(pre);
        std::vector<std::uint32_t> observed;
        previous = std::move(search::g_onGameActionExecute);
        search::g_onGameActionExecute = [&](std::uint32_t bits, const GameContext *target) {
            if (target == &source) observed.push_back(bits);
        };
        try {
            for (const auto bits : expectedExecution.executedPrimitiveBits)
                search::GameAction(bits).execute(source);
            search::g_onGameActionExecute = std::move(previous);
        } catch (...) {
            search::g_onGameActionExecute = std::move(previous);
            throw;
        }
        require(observed == expectedExecution.executedPrimitiveBits,
                std::string(fixture.name) + " observer captures the complete compound sequence");

        VwinCollector capture;
        capture.sourceSeed = 13000000ULL + checked;
        capture.samplesPerType = 1;
        capture.allowSampling = true;
        PathHistory path;
        const auto rowIndex = vwinBeginDecision(capture, pre, path, options,
            vwinScreenDecisionType(pre), "", true, true, "", true);
        require(capture.eligibleByType.empty(),
                std::string(fixture.name) + " waits for the selector before reservoir admission");
        VwinPendingDecision pending;
        pending.rowIndex = rowIndex;
        pending.selector = binding->compoundSelector;
        pending.options = options;
        pending.pre = std::make_unique<GameContext>(detachedCounterfactualCopy(pre));
        pending.path = path;
        pending.observedPrimitiveBits = observed;
        search::ScumSearchAgent2 agent;
        vwinFinishDecision(capture, std::move(pending), agent,
                           one_combat::captureOocPolicyThreadState());

        require(capture.decisions.at(rowIndex).chosenKey == selected->key,
                std::string(fixture.name) + " resolves the full chosen semantic key");
        require(capture.eligibleByType[capture.decisions.at(rowIndex).type] == 1
                && vwinSelectedDecision(capture, capture.decisions.at(rowIndex).decisionIdx),
                std::string(fixture.name) + " becomes a sampled/branchable decision");
        auto sample = std::find_if(capture.sampled.at(capture.decisions.at(rowIndex).type).begin(),
            capture.sampled.at(capture.decisions.at(rowIndex).type).end(), [&](const auto &value) {
                return value.decisionIdx == capture.decisions.at(rowIndex).decisionIdx;
            });
        require(sample != capture.sampled.at(capture.decisions.at(rowIndex).type).end()
                && sample->options.size() >= 2,
                std::string(fixture.name) + " retains semantic branch alternatives");

        int branchCount = 0;
        bool chosenReplayMatched = false;
        for (const auto &option : sample->options) {
            require(option.semantic.has_value(), std::string(fixture.name) + " branch is semantic");
            auto branch = detachedCounterfactualCopy(*sample->pre);
            previous = std::move(search::g_onGameActionExecute);
            search::g_onGameActionExecute = {};
            search::OocExecutionResult result;
            try {
                result = search::executeOocSemanticAction(branch, *option.semantic);
                search::g_onGameActionExecute = std::move(previous);
            } catch (...) {
                search::g_onGameActionExecute = std::move(previous);
                throw;
            }
            require(result.ok && !result.executedPrimitiveBits.empty(),
                    std::string(fixture.name) + " semantic alternative executes as a branch");
            ++branchCount;
            if (option.key == sample->chosenKey) {
                chosenReplayMatched = result.executedPrimitiveBits == observed
                    && vwinCompoundStateFingerprint(branch) == vwinCompoundStateFingerprint(source);
            }
        }
        require(branchCount == static_cast<int>(sample->options.size()),
                std::string(fixture.name) + " executes every retained branch alternative");
        require(chosenReplayMatched,
                std::string(fixture.name) + " chosen semantic branch replays the observed source action");
        ++checked;
    }

    struct PolicyFixtureGuard {
        bool oocActionNN = g_oocActionNN;
        bool actFightProbeAllOoc = g_actFightProbeAllOoc;
        bool oocMapRoute = g_oocMapRoute;
        bool oocStrategicRest = g_oocStrategicRest;
        bool restWin = g_restWin;
        int pathV = g_pathV;
        int eventV = g_eventV;
        const PathHistory *currentPath = t_curPath;
        OocPolicyThreadState policy = one_combat::captureOocPolicyThreadState();
        ~PolicyFixtureGuard() {
            g_oocActionNN = oocActionNN;
            g_actFightProbeAllOoc = actFightProbeAllOoc;
            g_oocMapRoute = oocMapRoute;
            g_oocStrategicRest = oocStrategicRest;
            g_restWin = restWin;
            g_pathV = pathV;
            g_eventV = eventV;
            t_curPath = currentPath;
            one_combat::restoreOocPolicyThreadState(policy);
        }
    } guard;
    g_oocActionNN = false;
    g_actFightProbeAllOoc = false;
    g_oocMapRoute = false;
    g_oocStrategicRest = false;
    g_restWin = false;
    g_pathV = 0;
    g_eventV = 0;

    GameContext source(CharacterClass::IRONCLAD, 0x334334ULL, 0);
    source.screenState = ScreenState::REST_ROOM;
    source.curRoom = Room::REST;
    source.act = 1;
    source.curHp = 70;
    source.regainControlAction = [](GameContext &gc) {
        gc.screenState = ScreenState::MAP_SCREEN;
        gc.regainControlAction = nullptr;
    };
    require(source.deck.getUpgradeableCount() > 0,
            "step-boundary fixture has an upgradeable card for the smith action");

    VwinCollector stepCapture;
    stepCapture.sourceSeed = 13000000ULL;
    stepCapture.samplesPerType = 1;
    stepCapture.allowSampling = true;
    stepCapture.captureDecisionSink = true;
    PathHistory stepPath;
    search::ScumSearchAgent2 stepAgent;
    stepAgent.rng = std::default_random_engine(998877);
    t_curPath = &stepPath;
    std::vector<std::uint32_t> observedSmithBits;
    auto previous = std::move(search::g_onGameActionExecute);
    search::g_onGameActionExecute = [&](std::uint32_t bits, const GameContext *target) {
        if (target == &source) observedSmithBits.push_back(bits);
    };
    try {
        vwinRefreshRunPolicyStep(stepCapture, source, stepPath, stepAgent);
        require(source.screenState == ScreenState::CARD_SELECT
                && source.info.selectScreenType == CardSelectScreenType::UPGRADE,
                "real policy step executes Smith and opens its card target selector");
        require(stepCapture.pendingAction
                && vwinPendingAwaitsSelector(*stepCapture.pendingAction, source)
                && stepCapture.pendingAction->observedPrimitiveBits.size() == 1,
                "Smith decision remains pending after the source action step");
        require(stepCapture.decisions.size() == 1
                && stepCapture.decisions.front().chosenKey.empty()
                && stepCapture.eligibleByType.empty(),
                "Smith is not resolved or sampled before its selector target");

        vwinRefreshRunPolicyStep(stepCapture, source, stepPath, stepAgent);
        search::g_onGameActionExecute = std::move(previous);
    } catch (...) {
        search::g_onGameActionExecute = std::move(previous);
        throw;
    }
    require(source.screenState == ScreenState::MAP_SCREEN
            && !stepCapture.pendingAction && observedSmithBits.size() == 2,
            "second real policy step selects the card and closes the compound decision");
    require(stepCapture.decisionSinkRows.size() == 2
            && stepCapture.decisionSinkRows[0].screen == "rest"
            && stepCapture.decisionSinkRows[1].screen == "selector"
            && stepCapture.decisionSinkRows[0].decisionIdx == 0
            && stepCapture.decisionSinkRows[1].decisionIdx == -1
            && !stepCapture.decisionSinkRows[0].chosenKey.empty()
            && !stepCapture.decisionSinkRows[1].chosenKey.empty(),
            "DECISION captures the source screen and its separate card-selector state");
    const auto &smithRow = stepCapture.decisions.front();
    require(!smithRow.chosenKey.empty()
            && stepCapture.eligibleByType[smithRow.type] == 1
            && vwinSelectedDecision(stepCapture, smithRow.decisionIdx),
            "step-spanning Smith decision resolves and enters the reservoir");
    const auto &smithSample = stepCapture.sampled.at(smithRow.type).front();
    require(smithSample.options.size() >= 2
            && std::all_of(smithSample.options.begin(), smithSample.options.end(),
                [](const auto &option) { return option.semantic.has_value(); }),
            "step-spanning Smith decision retains semantic branch alternatives");
    const auto chosenSmith = std::find_if(smithSample.options.begin(), smithSample.options.end(),
        [&](const auto &option) { return option.key == smithSample.chosenKey; });
    require(chosenSmith != smithSample.options.end(),
            "step-spanning Smith sample retains the observed semantic choice");
    auto smithReplay = detachedCounterfactualCopy(*smithSample.pre);
    previous = std::move(search::g_onGameActionExecute);
    search::g_onGameActionExecute = {};
    search::OocExecutionResult smithExecution;
    try {
        smithExecution = search::executeOocSemanticAction(smithReplay, *chosenSmith->semantic);
        search::g_onGameActionExecute = std::move(previous);
    } catch (...) {
        search::g_onGameActionExecute = std::move(previous);
        throw;
    }
    VwinCollector forcedCapture;
    forcedCapture.captureDecisionSink = true;
    auto observer = std::move(search::g_onGameActionExecute);
    search::g_onGameActionExecute = {};
    try {
        vwinCaptureForcedDecision(forcedCapture, detachedCounterfactualCopy(*smithSample.pre),
                                  smithSample.path, smithExecution.executedPrimitiveBits,
                                  smithSample.decisionIdx);
    } catch (...) {
        search::g_onGameActionExecute = std::move(observer);
        throw;
    }
    search::g_onGameActionExecute = std::move(observer);
    require(forcedCapture.decisionSinkRows.size() == 2
            && forcedCapture.decisionSinkRows[0].chosenKey == stepCapture.decisionSinkRows[0].chosenKey
            && forcedCapture.decisionSinkRows[1].chosenKey == stepCapture.decisionSinkRows[1].chosenKey
            && forcedCapture.decisionSinkRows[1].features == stepCapture.decisionSinkRows[1].features,
            "forced branch capture includes the same source and intermediate selector states");
    require(smithExecution.ok && smithExecution.executedPrimitiveBits == observedSmithBits
            && vwinCompoundStateFingerprint(smithReplay) == vwinCompoundStateFingerprint(source),
            "step-spanning Smith chosen branch replays the observed selector action");
    std::cout << "vwin compound contract: " << checked
              << " Smith/Peace Pipe/shop/event semantic fixtures plus a real two-step Smith capture "
                 "sampled, branched, and chosen-replay matched\n";
    return 0;
}

int vwinRefreshBranchParitySelfTest(std::uint64_t seed, int sims, int asc) {
    if (sims < 1 || asc != 0)
        throw std::runtime_error("vwin branch parity selftest: require positive SIMS and Ascension 0");
    WholeCombatTeacher fixture{"vwin-branch-parity-selftest", nlohmann::json::object()};
    VwinCollector source;
    source.sourceSeed = seed;
    source.samplesPerType = 1;
    source.branchId = "source";
    source.captureRefresh = true;
    source.allowSampling = true;
    const auto sourceResult = runCombatEvalGenSeed(seed, sims, asc, fixture, false, &source);
    if (!sourceResult.trajectoryValid)
        throw std::runtime_error("vwin branch parity selftest: source trajectory is invalid");
    auto samples = vwinSamplesInSourceOrder(source);
    if (samples.empty())
        throw std::runtime_error("vwin branch parity selftest: no supported multi-option decision sampled");
    auto *sample = samples.front();
    const auto chosen = std::find_if(sample->options.begin(), sample->options.end(), [&](const auto &option) {
        return option.key == sample->chosenKey;
    });
    if (chosen == sample->options.end())
        throw std::runtime_error("vwin branch parity selftest: chosen option was not retained by cap");
    VwinBranchStart start{sample, *chosen, "selftest-chosen-replay"};
    VwinCollector replay;
    replay.sourceSeed = seed;
    replay.branchId = start.branchId;
    replay.deviationIdx = 1;
    replay.captureRefresh = true;
    const auto replayResult = runCombatEvalGenSeed(seed, sims, asc, fixture, false, &replay, &start);
    if (sample->sourceTraceIndex > source.trace.size())
        throw std::runtime_error("vwin branch parity selftest: source trace index is invalid");
    const std::vector<std::string> expected(
        source.trace.begin() + static_cast<std::ptrdiff_t>(sample->sourceTraceIndex),
        source.trace.end());
    if (expected != replay.trace || sourceResult.finalOutcome != replayResult.finalOutcome
        || sourceResult.finalFloor != replayResult.finalFloor || sourceResult.finalHp != replayResult.finalHp)
        throw std::runtime_error("vwin branch parity selftest: chosen replay diverged from source suffix");
    if (source.rawRows.size() != replay.rawRows.size())
        throw std::runtime_error("vwin branch parity selftest: WIN_RAW victory count changed");
    std::cout << "vwin branch parity: seed=" << seed << " decision=" << sample->decisionIdx
              << " type=" << sample->type << " events=" << expected.size()
              << " outcome=" << combatEvalGameOutcome(sourceResult.finalOutcome)
              << " floor=" << sourceResult.finalFloor << " hp=" << sourceResult.finalHp << "\n";
    return 0;
}
