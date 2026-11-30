// V-win decision collector, decision-sink helpers, production-policy guard and collector writers.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

std::string vwinSha256(const std::string &text) {
    unsigned char digest[EVP_MAX_MD_SIZE]{};
    unsigned int size = 0;
    EVP_MD_CTX *raw = EVP_MD_CTX_new();
    if (!raw) throw std::runtime_error("vwin refresh: cannot allocate SHA256 context");
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(raw, EVP_MD_CTX_free);
    if (EVP_DigestInit_ex(context.get(), EVP_sha256(), nullptr) != 1
        || EVP_DigestUpdate(context.get(), text.data(), text.size()) != 1
        || EVP_DigestFinal_ex(context.get(), digest, &size) != 1 || size != 32)
        throw std::runtime_error("vwin refresh: SHA256 computation failed");
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (unsigned int i = 0; i < size; ++i) out << std::setw(2) << static_cast<unsigned>(digest[i]);
    return out.str();
}

std::string vwinOptionKey(const search::OocSemanticAction &action) {
    return search::canonicalOocSemanticActionKey(action);
}

static std::string vwinMapOptionKey(std::uint32_t bits) {
    std::ostringstream out;
    out << "map:" << std::hex << std::setw(8) << std::setfill('0') << bits;
    return out.str();
}

std::string vwinScreenDecisionType(const GameContext &gc) {
    if (gc.screenState == ScreenState::MAP_SCREEN) return "MAP";
    if (gc.screenState == ScreenState::EVENT_SCREEN)
        return gc.curEvent == Event::NEOW ? "NEOW" : "EVENT";
    if (gc.screenState == ScreenState::BOSS_RELIC_REWARDS) return "BOSS_RELIC";
    if (gc.screenState == ScreenState::TREASURE_ROOM) return "TREASURE";
    if (gc.curRoom == Room::REST || gc.screenState == ScreenState::REST_ROOM) return "REST";
    if (gc.curRoom == Room::SHOP || gc.screenState == ScreenState::SHOP_ROOM) return "SHOP";
    if (gc.screenState == ScreenState::CARD_SELECT) {
        if (gc.curRoom == Room::REST) return "REST";
        if (gc.curRoom == Room::SHOP) return "SHOP";
        return "OTHER_SELECTOR";
    }
    return "OTHER_SELECTOR";
}

std::vector<VwinOption> vwinOptions(const GameContext &gc,
                                           bool &supported, bool &complete,
                                           std::string &error) {
    std::vector<VwinOption> result;
    if (gc.screenState == ScreenState::MAP_SCREEN) {
        supported = complete = true;
        for (const auto &action : search::GameAction::getAllActionsInState(gc))
            result.push_back({vwinMapOptionKey(action.bits), action.bits, true, std::nullopt});
        return result;
    }
    const auto enumeration = search::enumerateOocSemanticActions(gc);
    supported = enumeration.supported;
    complete = enumeration.complete;
    error = enumeration.error;
    for (const auto &action : enumeration.actions)
        result.push_back({vwinOptionKey(action), 0, false, action});
    return result;
}

static std::string vwinDecisionScreenName(const GameContext &gc) {
    switch (gc.screenState) {
        case ScreenState::EVENT_SCREEN: return "event";
        case ScreenState::REWARDS: return "rewards";
        case ScreenState::BOSS_RELIC_REWARDS: return "boss_relic";
        case ScreenState::CARD_SELECT: return "selector";
        case ScreenState::TREASURE_ROOM: return "treasure";
        case ScreenState::REST_ROOM: return "rest";
        case ScreenState::SHOP_ROOM: return "shop";
        case ScreenState::MAP_SCREEN: return "map";
        default: return "other";
    }
}

static const char *vwinSelectorTypeName(CardSelectScreenType type) {
    switch (type) {
        case CardSelectScreenType::TRANSFORM: return "transform";
        case CardSelectScreenType::TRANSFORM_UPGRADE: return "transform_upgrade";
        case CardSelectScreenType::UPGRADE: return "upgrade";
        case CardSelectScreenType::REMOVE: return "remove";
        case CardSelectScreenType::DUPLICATE: return "duplicate";
        case CardSelectScreenType::OBTAIN: return "obtain";
        case CardSelectScreenType::BOTTLE: return "bottle";
        case CardSelectScreenType::BONFIRE_SPIRITS: return "bonfire_spirits";
        case CardSelectScreenType::INVALID: return "invalid";
    }
    return "invalid";
}

nlohmann::json vwinCardContents(const Card &card) {
    return {{"id", static_cast<int>(card.id)},
            {"upgraded", card.isUpgraded()},
            {"misc", card.misc}};
}

nlohmann::json vwinDecisionScreenContents(
        const GameContext &gc, const std::vector<VwinOption> &options) {
    nlohmann::json contents = {
        {"screen", vwinDecisionScreenName(gc)},
        {"screenState", static_cast<int>(gc.screenState)},
    };
    auto availableOptions = [&] {
        nlohmann::json result = nlohmann::json::array();
        for (const auto &option : options) {
            nlohmann::json item = {{"key", option.key}};
            if (option.semantic) {
                item["effect"] = static_cast<int>(option.semantic->effect);
                item["source"] = static_cast<int>(option.semantic->source);
            }
            result.push_back(std::move(item));
        }
        return result;
    };

    switch (gc.screenState) {
        case ScreenState::EVENT_SCREEN: {
            contents["eventId"] = static_cast<int>(gc.curEvent);
            contents["optionIds"] = nlohmann::json::array();
            for (const auto &action : search::GameAction::getAllActionsInState(gc))
                contents["optionIds"].push_back(action.getIdx1());
            if (gc.curEvent == Event::NEOW) {
                contents["neowOffers"] = nlohmann::json::array();
                for (const auto &offer : gc.info.neowRewards)
                    contents["neowOffers"].push_back({
                        {"bonusId", static_cast<int>(offer.r)},
                        {"drawbackId", static_cast<int>(offer.d)}
                    });
            }
            break;
        }
        case ScreenState::REWARDS: {
            const auto &rewards = gc.info.rewardsContainer;
            contents["gold"] = nlohmann::json::array();
            for (int i = 0; i < rewards.goldRewardCount; ++i)
                contents["gold"].push_back(rewards.gold[i]);
            contents["cardRewards"] = nlohmann::json::array();
            for (int group = 0; group < rewards.cardRewardCount; ++group) {
                nlohmann::json cards = nlohmann::json::array();
                for (const auto &card : rewards.cardRewards[group])
                    cards.push_back(vwinCardContents(card));
                contents["cardRewards"].push_back({
                    {"group", group}, {"cards", std::move(cards)}
                });
            }
            contents["relics"] = nlohmann::json::array();
            for (int i = 0; i < rewards.relicCount; ++i)
                contents["relics"].push_back(static_cast<int>(rewards.relics[i]));
            contents["potions"] = nlohmann::json::array();
            for (int i = 0; i < rewards.potionCount; ++i)
                contents["potions"].push_back(static_cast<int>(rewards.potions[i]));
            contents["emeraldKey"] = rewards.emeraldKey;
            contents["sapphireKey"] = rewards.sapphireKey;
            break;
        }
        case ScreenState::BOSS_RELIC_REWARDS:
            contents["relics"] = nlohmann::json::array();
            for (const auto relic : gc.info.bossRelics) {
                if (relic != RelicId::INVALID)
                    contents["relics"].push_back(static_cast<int>(relic));
            }
            break;
        case ScreenState::CARD_SELECT:
            contents["selectorType"] = vwinSelectorTypeName(gc.info.selectScreenType);
            contents["selectorTypeId"] = static_cast<int>(gc.info.selectScreenType);
            contents["requiredPicks"] = gc.info.toSelectCount;
            contents["completedPicks"] = gc.info.haveSelectedCards.size();
            contents["cards"] = nlohmann::json::array();
            for (const auto &card : gc.info.toSelectCards)
                contents["cards"].push_back({
                    {"deckIndex", card.deckIdx}, {"card", vwinCardContents(card.card)}
                });
            break;
        case ScreenState::TREASURE_ROOM:
            contents["chestSize"] = static_cast<int>(gc.info.chestSize);
            contents["availableOptions"] = availableOptions();
            break;
        case ScreenState::REST_ROOM:
            contents["availableOptions"] = availableOptions();
            break;
        case ScreenState::SHOP_ROOM: {
            const auto &shop = gc.info.shop;
            contents["cards"] = nlohmann::json::array();
            for (int i = 0; i < 7; ++i) {
                const int price = shop.cardPrice(i);
                contents["cards"].push_back({
                    {"slot", i},
                    {"id", price < 0 ? nlohmann::json(nullptr)
                                      : nlohmann::json(static_cast<int>(shop.cards[i].id))},
                    {"price", price},
                    {"card", price < 0 ? nlohmann::json(nullptr) : vwinCardContents(shop.cards[i])}
                });
            }
            contents["relics"] = nlohmann::json::array();
            for (int i = 0; i < 3; ++i) {
                const int price = shop.relicPrice(i);
                contents["relics"].push_back({
                    {"slot", i},
                    {"id", price < 0 ? nlohmann::json(nullptr)
                                      : nlohmann::json(static_cast<int>(shop.relics[i]))},
                    {"price", price}
                });
            }
            contents["potionSlots"] = nlohmann::json::array();
            for (int i = 0; i < 3; ++i) {
                const int price = shop.potionPrice(i);
                contents["potionSlots"].push_back({
                    {"slot", i},
                    {"id", price < 0 ? nlohmann::json(nullptr)
                                      : nlohmann::json(static_cast<int>(shop.potions[i]))},
                    {"price", price}
                });
            }
            contents["removeCost"] = shop.removeCost;
            contents["policyBuyableRelics"] = nlohmann::json::array();
            for (const auto &option : options) {
                if (!option.semantic
                    || option.semantic->effect != search::OocSemanticEffect::BUY_RELIC)
                    continue;
                const auto *target = std::get_if<search::OocShopTarget>(&option.semantic->target);
                const auto *relic = target ? std::get_if<RelicId>(&target->entity) : nullptr;
                if (!target || !relic) continue;
                contents["policyBuyableRelics"].push_back({
                    {"id", static_cast<int>(*relic)}, {"price", target->expectedPrice},
                    {"key", option.key}
                });
            }
            contents["ownedPotionCapacity"] = gc.potionCapacity;
            contents["ownedPotions"] = nlohmann::json::array();
            for (int i = 0; i < gc.potionCapacity && i < static_cast<int>(gc.potions.size()); ++i)
                contents["ownedPotions"].push_back(static_cast<int>(gc.potions[i]));
            break;
        }
        default:
            contents["availableOptions"] = availableOptions();
            break;
    }
    return contents;
}

static std::optional<VwinDecisionSnapshot> vwinMakeDecisionSnapshot(
        const GameContext &gc, const PathHistory &path,
        const std::vector<VwinOption> &options, bool supported, bool complete) {
    if (gc.screenState == ScreenState::MAP_SCREEN || options.size() < 2)
        return std::nullopt;
    VwinDecisionSnapshot snapshot;
    snapshot.screen = vwinDecisionScreenName(gc);
    snapshot.screenContentsJson = vwinDecisionScreenContents(gc, options).dump();
    snapshot.features = richRow(gc, path);
    snapshot.supported = supported;
    snapshot.complete = complete;
    for (const auto &option : options) snapshot.candidateKeys.push_back(option.key);
    std::sort(snapshot.candidateKeys.begin(), snapshot.candidateKeys.end());
    return snapshot;
}

nlohmann::json one_combat::screenLeafPublicContract(const sts::GameContext &gc) {
    bool supported = false, complete = false;
    std::string error;
    const auto options = vwinOptions(gc, supported, complete, error);
    if (!supported || !complete) throw std::runtime_error("incomplete restored DECISION: " + error);
    std::vector<std::string> keys;
    std::vector<std::string> replacementDiscards;
    for (const auto &option : options) keys.push_back(option.key);
    for (const auto &option : options)
        if (option.semantic && option.semantic->effect == search::OocSemanticEffect::DISCARD_POTION)
            replacementDiscards.push_back(option.key);
    std::sort(keys.begin(), keys.end());
    std::sort(replacementDiscards.begin(), replacementDiscards.end());
    return {{"screenContents", vwinDecisionScreenContents(gc, options)}, {"candidateKeys", keys},
            {"replacementDiscardKeys", replacementDiscards}};
}

bool vwinIsCardRewardChoice(const VwinOption &option) {
    if (!option.semantic || option.semantic->source != search::OocSemanticSource::REWARDS)
        return false;
    using Effect = search::OocSemanticEffect;
    return option.semantic->effect == Effect::TAKE_CARD
        || option.semantic->effect == Effect::SKIP_CARD_REWARD
        || option.semantic->effect == Effect::SINGING_BOWL;
}

std::string vwinDecisionType(const GameContext &gc,
                                    const std::vector<VwinOption> &options,
                                    const std::string &chosenKey,
                                    std::uint32_t chosenPrimitiveBits) {
    if (gc.screenState != ScreenState::REWARDS) return vwinScreenDecisionType(gc);
    const auto chosen = std::find_if(options.begin(), options.end(), [&](const auto &option) {
        return option.key == chosenKey;
    });
    if (chosen != options.end())
        return vwinIsCardRewardChoice(*chosen) ? "CARD_REWARD" : std::string{};
    if (search::GameAction(chosenPrimitiveBits).getRewardsActionType()
        == search::GameAction::RewardsActionType::CARD)
        return "CARD_REWARD";
    // Gold, potion, relic, key, and leave actions are deterministic pickups or
    // screen control. Keep them out of the card-reward sampling pool.
    return {};
}

std::vector<VwinOption> vwinCardRewardGroupOptions(
        const std::vector<VwinOption> &options, const std::string &chosenKey) {
    const auto chosen = std::find_if(options.begin(), options.end(), [&](const auto &option) {
        return option.key == chosenKey;
    });
    if (chosen == options.end() || !vwinIsCardRewardChoice(*chosen)) return {};
    const auto *chosenTarget = std::get_if<search::OocRewardTarget>(&chosen->semantic->target);
    if (!chosenTarget) return {};

    std::vector<VwinOption> result;
    for (const auto &option : options) {
        if (!vwinIsCardRewardChoice(option)) continue;
        const auto *target = std::get_if<search::OocRewardTarget>(&option.semantic->target);
        if (target && target->cardGroup == chosenTarget->cardGroup
            && target->groupOccurrence == chosenTarget->groupOccurrence)
            result.push_back(option);
    }
    return result;
}

std::vector<VwinOption> vwinLimitOptions(const std::vector<VwinOption> &options,
                                                const std::string &chosenKey,
                                                std::uint64_t seed, int decisionIdx) {
    if (options.size() <= 6) return options;
    std::vector<std::pair<std::string, VwinOption>> ranked;
    for (const auto &option : options) {
        if (option.key == chosenKey) continue;
        ranked.emplace_back(vwinSha256("vwin-option-cap-334-v1:" + std::to_string(seed)
            + ":" + std::to_string(decisionIdx) + ":" + option.key), option);
    }
    std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) {
        return a.first == b.first ? a.second.key < b.second.key : a.first < b.first;
    });
    std::vector<VwinOption> result;
    const auto chosen = std::find_if(options.begin(), options.end(), [&](const auto &option) {
        return option.key == chosenKey;
    });
    if (chosen == options.end()) return {};
    result.push_back(*chosen);
    for (std::size_t i = 0; i < 5 && i < ranked.size(); ++i) result.push_back(ranked[i].second);
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
        return a.key < b.key;
    });
    return result;
}

// ooccfpilotgen GEN=2 option cap. Options that differ only in the deck
// position of an identical card (same id, misc, upgrade, bottle) are one
// option; the chosen key represents its class, otherwise the smallest key.
// The chosen option and every skip/leave option are always kept; the rest
// fill up to six by sha256 rank.
static std::string vwinCfCanonicalKey(const std::string &key) {
    static const std::regex occurrence("occurrence=[0-9]+");
    return std::regex_replace(key, occurrence, "occurrence=*");
}

static bool vwinCfAlwaysKeep(const VwinOption &option) {
    using Effect = search::OocSemanticEffect;
    if (!option.semantic) return false;
    const auto effect = option.semantic->effect;
    return effect == Effect::SKIP_CARD_REWARD || effect == Effect::SKIP_BOSS_RELIC
        || effect == Effect::LEAVE_SHOP || effect == Effect::LEAVE_CAMPFIRE
        || effect == Effect::LEAVE_REWARDS;
}

static std::vector<VwinOption> vwinCfLimitOptions(const std::vector<VwinOption> &options,
                                                  const std::string &chosenKey,
                                                  std::uint64_t seed, int decisionIdx) {
    std::map<std::string, VwinOption> classes;
    for (const auto &option : options) {
        const auto canonical = vwinCfCanonicalKey(option.key);
        auto found = classes.find(canonical);
        if (found == classes.end()) classes.emplace(canonical, option);
        else if (option.key == chosenKey
                 || (found->second.key != chosenKey && option.key < found->second.key))
            found->second = option;
    }
    std::vector<VwinOption> result;
    std::vector<std::pair<std::string, VwinOption>> ranked;
    for (const auto &[canonical, option] : classes) {
        if (option.key == chosenKey || vwinCfAlwaysKeep(option)) result.push_back(option);
        else ranked.emplace_back(vwinSha256("ooc-cf-option-cap-v2:" + std::to_string(seed)
            + ":" + std::to_string(decisionIdx) + ":" + canonical), option);
    }
    if (std::none_of(result.begin(), result.end(),
                     [&](const auto &option) { return option.key == chosenKey; }))
        return {};
    std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) {
        return a.first == b.first ? a.second.key < b.second.key : a.first < b.first;
    });
    for (std::size_t i = 0; i < ranked.size() && result.size() < 6; ++i)
        result.push_back(ranked[i].second);
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
        return a.key < b.key;
    });
    return result;
}

std::optional<std::size_t> vwinReservoirSlot(std::mt19937_64 &rng, int seen,
                                                     int capacity, std::size_t retained) {
    if (seen < 1 || capacity < 1)
        throw std::runtime_error("vwin refresh: invalid reservoir sampling state");
    if (retained < static_cast<std::size_t>(capacity)) return retained;
    const auto selected = std::uniform_int_distribution<int>(1, seen)(rng);
    if (selected > capacity) return std::nullopt;
    return static_cast<std::size_t>(selected - 1);
}

static void vwinMaybeSampleDecision(VwinCollector &capture, std::size_t rowIndex,
                                    const std::vector<VwinOption> &options,
                                    const std::string &chosenKey,
                                    const GameContext &pre, const PathHistory &path) {
    const auto &row = capture.decisions.at(rowIndex);
    if (!capture.allowSampling || !row.supported || !row.complete || options.size() < 2
        || chosenKey.empty()
        || std::none_of(options.begin(), options.end(), [&](const auto &option) {
               return option.key == chosenKey;
           })
        || capture.samplesPerType <= 0) return;
    if (capture.cfTarget) {
        const auto &target = *capture.cfTarget;
        if (row.type != "REST" || pre.screenState != ScreenState::REST_ROOM
            || pre.act != target.act || pre.floorNum != target.floor
            || (target.decisionIdx >= 0 && row.decisionIdx != target.decisionIdx)) return;
    }
    int &seen = capture.eligibleByType[row.type];
    ++seen;
    auto &reservoir = capture.sampled[row.type];
    std::optional<std::size_t> slot;
    if (capture.cfTarget) {
        if (seen != 1 || !reservoir.empty())
            throw std::runtime_error("ooc cf target: ambiguous repeated REST target");
        slot = 0;
    } else {
        auto rng = capture.reservoirRng.find(row.type);
        if (rng == capture.reservoirRng.end()) {
            const std::string identity = "vwin-refresh-334-v1:" + std::to_string(capture.sourceSeed)
                + ":" + row.type;
            const auto digest = vwinSha256(identity);
            const std::uint64_t state = std::stoull(digest.substr(0, 16), nullptr, 16);
            rng = capture.reservoirRng.emplace(row.type, std::mt19937_64(state)).first;
        }
        slot = vwinReservoirSlot(rng->second, seen, capture.samplesPerType, reservoir.size());
    }
    if (!slot) return;
    VwinSampledDecision sample;
    sample.decisionIdx = row.decisionIdx;
    sample.fightIdx = capture.fightIdx;
    sample.type = row.type;
    // Capture the live call site, before its fallback invocation unwinds.
    if (row.type == "CARD_REWARD" && one_combat::inCardRewardFallback())
        sample.continuation = VwinContinuation::CARD_REWARD_FALLBACK_DRAIN;
    sample.chosenKey = chosenKey;
    sample.pre = std::make_unique<GameContext>(detachedCounterfactualCopy(pre));
    sample.path = path;
    sample.options = options;
    if (*slot == reservoir.size()) reservoir.push_back(std::move(sample));
    else reservoir[*slot] = std::move(sample);
}

std::size_t vwinBeginDecision(VwinCollector &capture, const GameContext &gc,
                                     const PathHistory &path,
                                     const std::vector<VwinOption> &options,
                                     const std::string &decisionType,
                                     const std::string &chosenKey,
                                     bool supported, bool complete,
                                     const std::string &error,
                                     bool deferSampling) {
    VwinDecisionRow row;
    row.branchId = capture.branchId;
    row.deviationIdx = capture.deviationIdx;
    row.decisionIdx = capture.decisionIdx++;
    row.act = gc.act;
    row.floor = gc.floorNum;
    row.screen = static_cast<int>(gc.screenState);
    row.type = decisionType;
    row.supported = supported;
    row.complete = complete;
    row.error = error;
    row.chosenKey = chosenKey;
    for (const auto &option : options) row.candidateKeys.push_back(option.key);
    const std::size_t rowIndex = capture.decisions.size();
    capture.decisions.push_back(row);
    if (!deferSampling) vwinMaybeSampleDecision(capture, rowIndex, options, chosenKey, gc, path);
    return rowIndex;
}

static std::string vwinResolveObservedCompoundKey(
        const GameContext &pre, const std::vector<VwinOption> &options,
        const std::vector<std::uint32_t> &observedPrimitiveBits) {
    if (observedPrimitiveBits.size() < 2) return {};
    std::set<std::string> matches;
    auto previous = std::move(search::g_onGameActionExecute);
    search::g_onGameActionExecute = {};
    try {
        for (const auto &option : options) {
            if (!option.semantic) continue;
            auto replay = detachedCounterfactualCopy(pre);
            const auto result = search::executeOocSemanticAction(replay, *option.semantic);
            if (result.ok && result.executedPrimitiveBits == observedPrimitiveBits)
                matches.insert(option.key);
        }
    } catch (...) {
        search::g_onGameActionExecute = std::move(previous);
        throw;
    }
    search::g_onGameActionExecute = std::move(previous);
    return matches.size() == 1 ? *matches.begin() : std::string{};
}

void vwinFinishDecision(VwinCollector &capture, VwinPendingDecision pending,
                               const search::ScumSearchAgent2 &agent,
                               const OocPolicyThreadState &policyState) {
    if (pending.rowIndex >= capture.decisions.size())
        throw std::runtime_error("vwin refresh: decision row index is out of range");
    auto &row = capture.decisions[pending.rowIndex];
    std::string chosenKey = pending.chosenKey;
    if (pending.selector != CardSelectScreenType::INVALID) {
        if (pending.pre)
            chosenKey = vwinResolveObservedCompoundKey(*pending.pre, pending.options,
                                                        pending.observedPrimitiveBits);
        if (chosenKey.empty() && row.error.empty())
            row.error = "compound_selector_semantic_binding_unresolved";
        if (!chosenKey.empty() && pending.pre)
            vwinMaybeSampleDecision(capture, pending.rowIndex, pending.options, chosenKey,
                                    *pending.pre, pending.path);
    }
    row.chosenKey = chosenKey;
    if (chosenKey.empty() && !row.error.empty()) row.error += ";chosen_option_unresolved";
    const auto found = capture.sampled.find(row.type);
    if (found != capture.sampled.end()) {
        for (auto &sample : found->second) {
            if (sample.decisionIdx != row.decisionIdx) continue;
            sample.chosenKey = chosenKey;
            // A targeted diagnostic validates the complete legal inventory
            // first, then keeps the baseline plus explicitly requested keys.
            if (!capture.cfTarget)
                sample.options = capture.cfOptionCapV2
                    ? vwinCfLimitOptions(sample.options, chosenKey, capture.sourceSeed, sample.decisionIdx)
                    : vwinLimitOptions(sample.options, chosenKey, capture.sourceSeed, sample.decisionIdx);
            sample.agentAfter = agent;
            sample.policyAfter = policyState;
            sample.sourceTraceIndex = capture.trace.size();
            break;
        }
    }
    capture.trace.push_back("D:" + std::to_string(row.decisionIdx) + ":" + chosenKey);
}

static std::string vwinResolveChosenKey(const GameContext &gc, std::uint32_t bits,
                                       const std::vector<std::string> &allowedKeys);

bool vwinPendingAwaitsSelector(const VwinPendingDecision &pending,
                                      const GameContext &gc) {
    return pending.selector != CardSelectScreenType::INVALID
        && gc.screenState == ScreenState::CARD_SELECT
        && gc.info.selectScreenType == pending.selector;
}

void vwinObservePolicyStep(VwinCollector &capture, GameContext &gc,
                                  PathHistory &path, search::ScumSearchAgent2 &agent,
                                  const std::function<void()> &step) {
    auto finishPendingDecision = [&] {
        if (!capture.pendingAction) return;
        auto pending = std::move(*capture.pendingAction);
        capture.pendingAction.reset();
        vwinFinishDecision(capture, std::move(pending), agent,
                           one_combat::captureOocPolicyThreadState());
    };

    auto previous = std::move(search::g_onGameActionExecute);
    search::g_onGameActionExecute = [&](std::uint32_t bits, const GameContext *target) {
        if (target == &gc) {
            path.update(gc);
            bool consumedCompoundSelector = false;
            if (capture.pendingAction
                && vwinPendingAwaitsSelector(*capture.pendingAction, gc)) {
                capture.pendingAction->observedPrimitiveBits.push_back(bits);
                vwinObserveDecisionScreen(capture, gc, path, bits, -1);
                consumedCompoundSelector = true;
            }
            if (!consumedCompoundSelector) {
                finishPendingDecision();
                bool supported = false, complete = false;
                std::string error;
                auto options = vwinOptions(gc, supported, complete, error);
                std::vector<std::string> keys;
                keys.reserve(options.size());
                for (const auto &option : options) keys.push_back(option.key);
                const auto selector = search::oocSemanticPrimitiveCompoundSelector(gc, bits);
                const auto chosenKey = selector == CardSelectScreenType::INVALID
                    ? vwinResolveChosenKey(gc, bits, keys) : std::string{};
                const auto decisionType = vwinDecisionType(gc, options, chosenKey, bits);
                vwinObserveDecisionScreen(capture, gc, path, bits,
                    decisionType.empty() ? -1 : capture.decisionIdx);
                if (gc.screenState != ScreenState::REWARDS || decisionType == "CARD_REWARD") {
                    if (decisionType == "CARD_REWARD" && !chosenKey.empty()) {
                        auto cardOptions = vwinCardRewardGroupOptions(options, chosenKey);
                        const bool chosenPresent = std::any_of(cardOptions.begin(), cardOptions.end(),
                            [&](const auto &option) { return option.key == chosenKey; });
                        if (chosenPresent) {
                            options = std::move(cardOptions);
                        } else {
                            supported = false;
                            complete = false;
                            if (error.empty()) error = "card_reward_group_binding_unresolved";
                        }
                    }
                    if ((!supported || !complete) && error.empty())
                        error = "semantic_option_enumeration_unsupported_or_incomplete";
                    else if (supported && complete && options.size() >= 2 && chosenKey.empty()
                             && selector == CardSelectScreenType::INVALID)
                        error = "chosen_primitive_binding_unresolved";
                    const auto rowIndex = vwinBeginDecision(capture, gc, path,
                        options, decisionType, chosenKey, supported, complete, error,
                        selector != CardSelectScreenType::INVALID);
                    if (gc.screenState == ScreenState::MAP_SCREEN) {
                        capture.mapRows.push_back({capture.branchId, capture.deviationIdx,
                            capture.mapRowIdx++, gc.act, gc.floorNum, gc.curMapNodeX,
                            gc.curMapNodeY, richRow(gc, path)});
                    }
                    VwinPendingDecision pending;
                    pending.rowIndex = rowIndex;
                    pending.chosenKey = chosenKey;
                    pending.selector = selector;
                    pending.observedPrimitiveBits.push_back(bits);
                    if (selector != CardSelectScreenType::INVALID) {
                        pending.options = std::move(options);
                        pending.pre = std::make_unique<GameContext>(detachedCounterfactualCopy(gc));
                        pending.path = path;
                    }
                    capture.pendingAction = std::move(pending);
                }
            }
        }
        if (previous) previous(bits, target);
    };
    try {
        step();
    } catch (...) {
        search::g_onGameActionExecute = std::move(previous);
        throw;
    }
    search::g_onGameActionExecute = std::move(previous);

    vwinFinishDecisionSink(capture, &gc);

    // A source action that opened its compound selector is only half of the
    // semantic decision. Keep it pending across policy steps until the target
    // is selected, or until policy moves to a different screen.
    if (!capture.pendingAction
        || !vwinPendingAwaitsSelector(*capture.pendingAction, gc))
        finishPendingDecision();
}

void vwinRefreshRunPolicyStep(VwinCollector &capture, GameContext &gc,
                                     PathHistory &path, search::ScumSearchAgent2 &agent) {
    vwinObservePolicyStep(capture, gc, path, agent,
        [&] { runFullRunOocPolicyStep(gc, agent, false, true); });
}

void vwinResumeContinuation(const VwinSampledDecision &decision,
                                   VwinCollector &capture, GameContext &gc,
                                   PathHistory &path, search::ScumSearchAgent2 &agent) {
    if (decision.continuation == VwinContinuation::CARD_REWARD_FALLBACK_DRAIN
        && gc.screenState == ScreenState::REWARDS
        && gc.info.rewardsContainer.cardRewardCount > 0) {
        // Every sibling resumes the sampled invocation before another V4 gate.
        vwinObservePolicyStep(capture, gc, path, agent,
            [&] { one_combat::serverCardRewardPolicy(gc); });
    }
}

bool vwinSelectedDecision(const VwinCollector &capture, int decisionIdx) {
    for (const auto &[type, samples] : capture.sampled) {
        (void)type;
        if (std::any_of(samples.begin(), samples.end(), [&](const auto &sample) {
                return sample.decisionIdx == decisionIdx;
            })) return true;
    }
    return false;
}

std::string vwinRunoutHeader() {
    return "sourceSeed,branchId,deviationIdx,finalOutcome,finalWon,finalFloor,finalHp,fightCount,"
           "trajectoryComplete,trajectoryValid,combatRows,invalidCombatRows,teacherId,"
           "simulatorHealthFailures,fatalFailure";
}

std::string vwinCombatHeader() {
    return "sourceSeed,branchId,deviationIdx," + std::string("fightIdx,act,floor,roomClass,encounter,teacherId,")
        + richStateHeader() + "," + combatEvalLabelHeader();
}

std::string vwinMapHeader() {
    return "sourceSeed,branchId,deviationIdx,rowIdx,act,floor,mapX,mapY,teacherId,"
        + richStateHeader();
}

std::string vwinRawHeader() {
    return "sourceSeed,branchId,deviationIdx,rowIdx,act,floor,mapX,mapY,teacherId,"
        + richStateHeader() + ",roomClass,actBoss,encounter,preHp,preMaxHp,prePotions,preGold,postAfterBattleHp";
}

std::string vwinDecisionHeader() {
    return "sourceSeed,branchId,deviationIdx,decisionIdx,type,act,floor,screen,optionCount,"
        "chosenKey,supported,complete,sampled,candidateKeysJson,error";
}

std::string vwinDecisionSinkHeader() {
    return "sourceSeed,branchId,deviationIdx,rowIdx,decisionIdx,act,floor,screen,teacherId,"
        + richStateHeader() + ",screenContents,candidates,won";
}

std::string vwinBranchHeader() {
    return "sourceSeed,decisionIdx,type,optionKey,chosen,branchId,won,finalFloor,finalHp,valid";
}

static std::string vwinResolveChosenKey(const GameContext &gc, std::uint32_t bits,
                                       const std::vector<std::string> &allowedKeys) {
    if (gc.screenState == ScreenState::MAP_SCREEN) {
        const auto key = vwinMapOptionKey(bits);
        return std::find(allowedKeys.begin(), allowedKeys.end(), key) != allowedKeys.end()
            ? key : std::string{};
    }
    const auto bindings = search::enumerateOocSemanticPrimitiveBindings(gc);
    if (!bindings.supported || !bindings.complete) return {};
    std::set<std::string> matches;
    for (const auto &binding : bindings.bindings) {
        if (binding.primitiveBits != bits) continue;
        const auto key = vwinOptionKey(binding.semantic);
        if (std::find(allowedKeys.begin(), allowedKeys.end(), key) != allowedKeys.end())
            matches.insert(key);
    }
    return matches.size() == 1 ? *matches.begin() : std::string{};
}

void vwinFinishDecisionSink(VwinCollector &capture, const GameContext *gc,
                                   bool force) {
    if (!capture.captureDecisionSink || !capture.pendingSinkAction) return;
    const auto &waiting = *capture.pendingSinkAction;
    if (!force && gc && gc->screenState == ScreenState::CARD_SELECT
        && gc->info.selectScreenType == waiting.selector) return;
    auto pending = std::move(*capture.pendingSinkAction);
    capture.pendingSinkAction.reset();
    auto &row = capture.decisionSinkRows.at(pending.rowIndex);
    row.chosenKey = vwinResolveObservedCompoundKey(*pending.pre, pending.options,
                                                   pending.observedPrimitiveBits);
    if (row.chosenKey.empty()) {
        auto &log = capture.decisionSinkLog.at(pending.logIndex);
        log["rowIdx"] = -1;
        log["error"] = "compound_selector_semantic_binding_unresolved";
        // Selector rows may already follow the reserved parent row. Retain
        // those valid captures, closing the gap in their independent indices.
        capture.decisionSinkRows.erase(capture.decisionSinkRows.begin() + pending.rowIndex);
        for (std::size_t i = pending.rowIndex; i < capture.decisionSinkRows.size(); ++i)
            capture.decisionSinkRows[i].rowIdx = static_cast<int>(i);
        for (auto &entry : capture.decisionSinkLog) {
            const int idx = entry.at("rowIdx").get<int>();
            if (idx > static_cast<int>(pending.rowIndex)) entry["rowIdx"] = idx - 1;
        }
        --capture.decisionSinkRowIdx;
    }
}

void vwinObserveDecisionScreen(VwinCollector &capture, const GameContext &gc,
                                      const PathHistory &path, std::uint32_t bits,
                                      int decisionIdx) {
    if (!capture.captureDecisionSink) return;
    vwinFinishDecisionSink(capture, &gc);
    if (capture.pendingSinkAction)
        capture.pendingSinkAction->observedPrimitiveBits.push_back(bits);
    if (gc.screenState == ScreenState::MAP_SCREEN) return;
    bool supported = false, complete = false;
    std::string error;
    const auto options = vwinOptions(gc, supported, complete, error);
    const auto logIndex = capture.decisionSinkLog.size();
    capture.decisionSinkLog.push_back({
        {"rowIdx", -1}, {"decisionIdx", decisionIdx},
        {"screen", vwinDecisionScreenName(gc)}, {"optionCount", options.size()},
        {"supported", supported}, {"complete", complete},
        {"error", supported && complete ? "" : "semantic_option_enumeration_unsupported_or_incomplete"},
        {"enumerationError", error}
    });
    // Partial enumerations cannot establish the real option count. Log their
    // support/error status even when zero or one candidates were returned.
    // Singleton screens need no chosen binding or feature snapshot.
    if (options.size() < 2 || !supported || !complete) return;
    const auto selector = search::oocSemanticPrimitiveCompoundSelector(gc, bits);
    std::vector<std::string> keys;
    for (const auto &option : options) keys.push_back(option.key);
    const auto chosenKey = selector == CardSelectScreenType::INVALID
        ? vwinResolveChosenKey(gc, bits, keys) : std::string{};
    if (selector == CardSelectScreenType::INVALID && chosenKey.empty()) {
        capture.decisionSinkLog[logIndex]["error"] = "chosen_primitive_binding_unresolved";
        return;
    }
    if (selector != CardSelectScreenType::INVALID && capture.pendingSinkAction) {
        capture.decisionSinkLog[logIndex]["error"] = "compound_selector_semantic_binding_unresolved";
        return;
    }
    auto snapshot = vwinMakeDecisionSnapshot(gc, path, options, supported, complete);
    if (!snapshot) return;
    VwinDecisionSinkRow row;
    row.branchId = capture.branchId;
    row.deviationIdx = capture.deviationIdx;
    row.rowIdx = capture.decisionSinkRowIdx++;
    capture.decisionSinkLog[logIndex]["rowIdx"] = row.rowIdx;
    row.decisionIdx = decisionIdx;
    row.act = gc.act;
    row.floor = gc.floorNum;
    row.screen = std::move(snapshot->screen);
    row.features = std::move(snapshot->features);
    row.screenContentsJson = std::move(snapshot->screenContentsJson);
    row.candidateKeys = std::move(snapshot->candidateKeys);
    row.supported = supported;
    row.complete = complete;
    row.chosenKey = chosenKey;
    if (selector != CardSelectScreenType::INVALID) {
        VwinPendingSinkDecision pending;
        pending.rowIndex = capture.decisionSinkRows.size();
        pending.logIndex = logIndex;
        pending.selector = selector;
        pending.pre = std::make_unique<GameContext>(detachedCounterfactualCopy(gc));
        pending.options = options;
        pending.observedPrimitiveBits.push_back(bits);
        capture.pendingSinkAction = std::move(pending);
    }
    capture.decisionSinkRows.push_back(std::move(row));
}

// Semantic execution intentionally disables observers. Reconstruct its public
// intermediate screens from the returned primitives on a detached state copy.
// This never changes the real branch, its agent, policy state, or trace indices.
void vwinCaptureForcedDecision(VwinCollector &capture, GameContext before,
                                      const PathHistory &path,
                                      const std::vector<std::uint32_t> &bits,
                                      int decisionIdx) {
    for (std::size_t i = 0; i < bits.size(); ++i) {
        vwinObserveDecisionScreen(capture, before, path, bits[i], i == 0 ? decisionIdx : -1);
        search::GameAction(bits[i]).execute(before);
        vwinFinishDecisionSink(capture, &before);
    }
    vwinFinishDecisionSink(capture, nullptr, true);
}

std::uint64_t vwinThreadCpuNanos() {
    timespec value{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &value) != 0)
        throw std::runtime_error("vwin refresh: thread CPU clock unavailable");
    return static_cast<std::uint64_t>(value.tv_sec) * 1000000000ULL
        + static_cast<std::uint64_t>(value.tv_nsec);
}

const char *combatEvalGameOutcome(GameOutcome outcome) {
    switch (outcome) {
        case GameOutcome::PLAYER_VICTORY: return "PLAYER_VICTORY";
        case GameOutcome::PLAYER_LOSS: return "PLAYER_LOSS";
        case GameOutcome::UNDECIDED: return "UNDECIDED";
    }
    return "UNDECIDED";
}

int combatEvalFinalWon(GameOutcome outcome) {
    return outcome == GameOutcome::PLAYER_VICTORY ? 1
        : outcome == GameOutcome::PLAYER_LOSS ? 0 : -1;
}

bool vwinTeacherNativeOocEnabled(const nlohmann::json &policy) {
    return policy.value("native_ooc", false);
}

bool vwinTeacherFlagEnabled(const nlohmann::json &flags, const char *name) {
    const auto it = flags.find(name);
    if (it == flags.end()) return true;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_number_integer()) return it->get<int>() != 0;
    return true;
}

void vwinRequireProductionPolicy(const WholeCombatTeacher &teacher) {
    constexpr const char *kPinnedV4TokenSha256 =
        "e62abd833fc8cb9081a1cec4a1a012832ac3b0e3166da3892841911664f1184c";
    auto require = [](bool ok, const char *what) {
        if (!ok) throw std::runtime_error(std::string("vwin refresh: expected frozen V4 policy: ") + what);
    };
    const char *vpath = std::getenv("STS_VPATH");
    require(!one_combat::vPathPolicyEnabled() && (!vpath || std::atoi(vpath) == 0),
            "STS_VPATH/V-informed pathing disabled");
    require(g_nativeOoc && g_floorNet.ok && g_winNet.ok, "native floor/win heads loaded");
    require(g_oocStrategicTokNet.ok && g_oocStrategicTok == 1, "V4 token model loaded");
    require(fileSha256(g_oocStrategicTokNet.path) == kPinnedV4TokenSha256,
            "pinned V4 token artifact SHA-256");
    require(!g_collectKeys, "act-4 keys disabled");
    require(g_oocStrategicRest && g_oocStrategicEvent && g_oocStrategicShop
            && g_oocStrategicTreasure && g_oocStrategicBossRelic,
            "V4 strategic gates enabled");
    const auto effectiveMargin = [](double overrideMargin) {
        return overrideMargin >= 0.0 ? overrideMargin : g_oocStrategicMargin;
    };
    require(effectiveMargin(g_oocStrategicMarginCard) == 1.0
            && effectiveMargin(g_oocStrategicMarginRest) == 1.0
            && effectiveMargin(g_oocStrategicMarginEvent) == 1.0
            && effectiveMargin(g_oocStrategicMarginShop) == 1.0
            && effectiveMargin(g_oocStrategicMarginTreasure) == 1.0
            && effectiveMargin(g_oocStrategicMarginBossRelic) == 1.0,
            "all active V4 gate margins are 1.0");
    require(!g_oocActionNN, "experimental OOC action model disabled");
    require(g_oocStrategicMargin == 1.0, "V4 strategic margin is 1.0");
    require(!g_oocMapRoute && !g_oocStrategicMap && g_pathV == 0 && g_eventV == 0
            && !g_oocShopBeam && g_oocStrategicQ && !g_oocStrategicScorePolicy
            && !g_restWin && g_bossRelicV == 0 && g_neowV == 0
            && !g_cardWin && !g_cardNN && !g_cardAction && !g_shopWin && g_bossV == 0
            && g_bossDraft == 0 && !g_actFightProbeDraft && !g_actFightProbeAllOoc
            && !g_actFightProbePredict && !g_actFightProbeEncounterNN
            && !g_oocStrategicGateRegret,
            "non-default action/policy interventions disabled");
    if (const char *mcts = std::getenv("STS_OOC_MCTS"))
        require(std::string(mcts) == "0", "STS_OOC_MCTS is off");
    const auto &spec = teacher.specification;
    require(spec.contains("ooc_policy") && spec["ooc_policy"].is_object(),
            "teacher binds ooc_policy");
    const auto &policy = spec["ooc_policy"];
    const auto &flags = policy.at("flags");
    const auto &parameters = policy.at("parameters");
    require(vwinTeacherNativeOocEnabled(policy), "teacher native_ooc=true");
    require(!flags.value("collect_keys", true), "teacher collect_keys=false");
    require(flags.value("ooc_strategic_rest", false)
            && flags.value("ooc_strategic_event", false)
            && flags.value("ooc_strategic_shop", false)
            && flags.value("ooc_strategic_treasure", false)
            && flags.value("ooc_strategic_boss_relic", false),
            "teacher V4 strategic gates");
    require(flags.value("ooc_strategic_tok", false)
            && flags.value("ooc_strategic_card", false), "teacher V4 token/card gate");
    require(flags.value("ooc_strategic_q", false), "teacher strategic Q scoring is enabled");
    require(parameters.value("strategic_margin", -1.0) == 1.0,
            "teacher strategic margin");
    require(policy.value("shopV", false) && policy.value("restV", true) == false,
            "teacher default shop/rest fallback chain");
    for (const char *flag : {"ooc_action_nn", "act_fight_probe_all_ooc", "ooc_map_route",
            "ooc_strategic_map", "path_v", "event_v", "ooc_shop_beam",
            "ooc_strategic_score_policy", "rest_win", "boss_relic_v", "neow_v", "card_win",
            "card_nn", "card_action", "shop_win", "boss_v", "boss_draft",
            "act_fight_probe_draft", "act_fight_probe_predict", "act_fight_probe_encounter_nn",
            "act_fight_probe_gate_regret"})
        require(!vwinTeacherFlagEnabled(flags, flag), "teacher disables non-default intervention flag");
    const auto &artifacts = policy.at("model_artifacts");
    require(std::any_of(artifacts.begin(), artifacts.end(), [](const auto &artifact) {
        return artifact.value("role", std::string{}) == "ooc_strategic_tok";
    }), "teacher hashes the V4 token artifact");
}

int vwinVPathPolicyGuardSelfTest() {
    const char *vpath = std::getenv("STS_VPATH");
    if (!vpath || std::atoi(vpath) == 0 || !one_combat::vPathPolicyEnabled())
        throw std::runtime_error("vwin VPATH guard selftest: run with STS_VPATH=1");
    try {
        WholeCombatTeacher unused{"vwin-vpath-guard-selftest", nlohmann::json::object()};
        vwinRequireProductionPolicy(unused);
    } catch (const std::exception &error) {
        if (std::string(error.what()).find("STS_VPATH/V-informed pathing disabled")
            != std::string::npos) {
            std::cout << "vwin refresh policy guard: enabled STS_VPATH rejected\n";
            return 0;
        }
        throw;
    }
    throw std::runtime_error("vwin VPATH guard selftest: enabled STS_VPATH was accepted");
}

void vwinWriteCollector(std::ostream &mapOut, std::ostream &rawOut,
                               std::ostream &decisionOut, std::ostream *decisionSinkOut,
                               std::ostream &combatOut, std::uint64_t sourceSeed,
                               const VwinCollector &capture, int won,
                               const WholeCombatTeacher &teacher) {
    for (const auto &row : capture.mapRows)
        mapOut << sourceSeed << ',' << row.branchId << ',' << row.deviationIdx << ','
               << row.rowIdx << ',' << row.act << ',' << row.floor << ',' << row.mapX << ','
               << row.mapY << ',' << teacher.id << ',' << row.features << '\n';
    for (const auto &row : capture.rawRows)
        rawOut << sourceSeed << ',' << row.branchId << ',' << row.deviationIdx << ','
               << row.rowIdx << ',' << row.act << ',' << row.floor << ',' << row.mapX << ','
               << row.mapY << ',' << teacher.id << ',' << row.features << ','
               << csvQuote(row.roomClass) << ',' << row.actBoss << ',' << csvQuote(row.encounter)
               << ',' << row.preHp << ',' << row.preMaxHp << ',' << row.prePotions << ','
               << row.preGold << ',' << row.postAfterBattleHp << '\n';
    for (const auto &row : capture.decisions) {
        nlohmann::json keys = nlohmann::json::array();
        for (const auto &key : row.candidateKeys) keys.push_back(key);
        decisionOut << sourceSeed << ',' << row.branchId << ',' << row.deviationIdx << ','
                    << row.decisionIdx << ',' << row.type << ',' << row.act << ',' << row.floor
                    << ',' << row.screen << ',' << row.candidateKeys.size() << ','
                    << csvQuote(row.chosenKey) << ',' << (row.supported ? 1 : 0) << ','
                    << (row.complete ? 1 : 0) << ','
                    << (vwinSelectedDecision(capture, row.decisionIdx) ? 1 : 0) << ','
                    << csvQuote(keys.dump()) << ',' << csvQuote(row.error) << '\n';
    }
    if (decisionSinkOut) {
        for (const auto &row : capture.decisionSinkRows) {
            nlohmann::json candidates = {
                {"optionKeys", row.candidateKeys}, {"chosenKey", row.chosenKey},
                {"supported", row.supported}, {"complete", row.complete}
            };
            *decisionSinkOut << sourceSeed << ',' << row.branchId << ',' << row.deviationIdx
                << ',' << row.rowIdx << ',' << row.decisionIdx << ',' << row.act << ','
                << row.floor << ',' << csvQuote(row.screen) << ',' << csvQuote(teacher.id)
                << ',' << row.features << ',' << csvQuote(row.screenContentsJson) << ','
                << csvQuote(candidates.dump()) << ',' << won << '\n';
        }
    }
    combatOut << capture.combatRows;
}

void vwinWriteRunout(std::ostream &out, std::uint64_t sourceSeed,
                            const VwinCollector &capture,
                            const CombatEvalSeedResult &result,
                            const WholeCombatTeacher &teacher,
                            const char *branchParity) {
    out << sourceSeed << ',' << capture.branchId << ',' << capture.deviationIdx << ','
        << combatEvalGameOutcome(result.finalOutcome) << ','
        << combatEvalFinalWon(result.finalOutcome) << ',' << result.finalFloor << ','
        << result.finalHp << ',' << result.fightCount << ','
        << (result.trajectoryComplete ? 1 : 0) << ',' << (result.trajectoryValid ? 1 : 0)
        << ',' << std::count(result.rows.begin(), result.rows.end(), '\n') << ','
        << result.invalidCombatRows << ',' << teacher.id << ','
        << result.simulatorHealthFailures << ',' << (result.fatalFailure ? 1 : 0) << ','
        << branchParity << '\n';
}

std::vector<VwinSampledDecision *> vwinSamplesInSourceOrder(VwinCollector &capture) {
    std::vector<VwinSampledDecision *> result;
    for (auto &[type, samples] : capture.sampled) {
        (void)type;
        for (auto &sample : samples) result.push_back(&sample);
    }
    std::sort(result.begin(), result.end(), [](const auto *a, const auto *b) {
        return a->decisionIdx < b->decisionIdx;
    });
    return result;
}
