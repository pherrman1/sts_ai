// heart1 prior-mapping selftest, leaf annotation, capture/teacher, priors and parity commands.
// Split from heart1_policy.cpp; declarations shared by the heart1_*.cpp files are in heart1_detail.h.
#include "heart1_policy.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <immintrin.h>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <iostream>
#include <utility>

#include "constants/Events.h"
#include "game/Map.h"
#include "game/Neow.h"
#include "sim/search/RunGoal.h"

using namespace sts;
using GA = sts::search::GameAction;
using RT = sts::search::GameAction::RewardsActionType;
#include "heart1_detail.h"  // after the using-declarations it relies on

namespace one_combat::heart1 {

void priorMappingSelfTest() {
    const auto require = [](bool ok, const char *what) {
        if (!ok) throw std::runtime_error(std::string("heart1 prior mapping selftest: ") + what);
    };
    // The record builder is usable without network weights and ignores hidden
    // future/RNG fields. This is a limited invariance fixture, not live parity.
    GameContext gc{};
    gc.cc = CharacterClass::IRONCLAD; gc.ascension = 20; gc.act = 1;
    gc.curHp = 70; gc.maxHp = 80; gc.boss = MonsterEncounter::HEXAGHOST;
    gc.map = std::make_shared<Map>(); gc.screenState = ScreenState::REST_ROOM;
    gc.curRoom = Room::REST; gc.keysEnabled = true;
    gc.deck.obtainRaw(Card(CardId::BASH));
    gc.relics.add({RelicId::NUNCHAKU, 2});
    Choice first, hidden;
    require(buildChoice(gc, first), "weight-free public record fixture");
    auto altered = gc;
    altered.seed = 987654321; altered.miscRng = Random(456);
    altered.cardRarityFactor = -35; altered.secondBoss = MonsterEncounter::TIME_EATER;
    altered.monsterList.push_back(MonsterEncounter::CULTIST);
    require(buildChoice(altered, hidden) && recordToJson(first.record) == recordToJson(hidden.record),
        "record must ignore seed, RNG, hidden counters and future encounter queue");
    altered.relics.getRelicValueRef(RelicId::NUNCHAKU) = 3;
    require(buildChoice(altered, hidden) && recordToJson(first.record) != recordToJson(hidden.record),
        "record retains a public relic counter");
    nlohmann::json leaf, changed;
    auto boundary = gc;
    boundary.screenState = ScreenState::BATTLE;
    boundary.info.encounter = MonsterEncounter::CULTIST;
    require(buildPublicLeafRecord(boundary, leaf), "battle-start leaf record");
    boundary.monsterList.push_back(MonsterEncounter::SLIME_BOSS);
    boundary.miscRng = Random(123);
    boundary.secondBoss = MonsterEncounter::TIME_EATER;
    require(buildPublicLeafRecord(boundary, changed) && leaf == changed, "battle record ignores future/RNG");
    boundary.info.encounter = MonsterEncounter::JAW_WORM;
    require(buildPublicLeafRecord(boundary, changed) && leaf != changed, "battle record keeps current encounter");
    boundary.screenState = ScreenState::EVENT_SCREEN;
    boundary.curEvent = Event::MATCH_AND_KEEP;
    boundary.info.eventData = 5;
    boundary.info.toSelectCards.clear();
    boundary.info.toSelectCards.push_back({Card(CardId::BASH), GameContext::MATCH_AND_KEEP_UNSEEN});
    boundary.info.toSelectCards.push_back({Card(CardId::STRIKE_RED), GameContext::MATCH_AND_KEEP_SEEN});
    require(buildPublicLeafRecord(boundary, leaf), "memory-game leaf record");
    boundary.info.toSelectCards[0].card = Card(CardId::DEFEND_RED, 1);
    boundary.miscRng = Random(789);
    require(buildPublicLeafRecord(boundary, changed) && leaf == changed, "unseen board identity is masked");
    boundary.info.toSelectCards[1].card = Card(CardId::DEFEND_RED);
    require(buildPublicLeafRecord(boundary, changed) && leaf != changed, "visible board identity is retained");
    require(buildPublicLeafRecord(boundary, leaf), "memory-game visible update");
    --boundary.info.eventData;
    require(buildPublicLeafRecord(boundary, changed) && leaf != changed, "public attempts retained");
    boundary.outcome = GameOutcome::PLAYER_LOSS;
    require(!buildPublicLeafRecord(boundary, changed), "true terminal rejected");
    Choice c;
    c.record.screenState = static_cast<int>(ScreenState::REWARDS);
    c.record.offeredCards = {1, 2};
    c.record.offeredUpgrades = {0, 0};
    FixedChoice skip;
    skip.action = FA_SKIP;
    c.record.fixedActions = {skip};
    c.actions = {GA(RT::CARD, 0, 0), GA(RT::CARD, 0, 1), GA(RT::SKIP)};
    const std::vector<float> logits{0.5f, 2.0f, -1.0f};
    std::map<std::string, std::uint64_t> tally;
    const auto got = mapPriorLogits(c, logits, false,
        {GA(RT::CARD, 0, 0), GA(RT::CARD, 0, 1), GA(RT::CARD, 0, 5), GA(RT::GOLD, 0), GA(0xc0000001u), GA(RT::SKIP)},
        &tally);
    require(got && *got == std::vector<double>{0.5, 2.0, -1.0, 2.0, -1.0, -1.0},
            "skip card -> skip token, gold -> best, discard -> lowest");
    {
        // mapChoiceTokens must name exactly the logits mapPriorLogits used.
        const std::vector<GA> primitives{GA(RT::CARD, 0, 0), GA(RT::CARD, 0, 1), GA(RT::CARD, 0, 5),
            GA(RT::GOLD, 0), GA(0xc0000001u), GA(RT::SKIP)};
        const auto tokens = mapChoiceTokens(c, false, primitives);
        const std::vector<std::string> kinds{"token", "token", "skip_card", "gold", "discard_potion", "token"};
        require(tokens.size() == primitives.size(), "token mapping size");
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            require(tokens[i].kind == kinds[i], "token mapping kind");
            double v = tokens[i].kind == "gold" ? 2.0 : tokens[i].kind == "discard_potion" ? -1.0
                : -std::numeric_limits<double>::infinity();
            for (const int t : tokens[i].tokens) v = std::max(v, double(logits.at(t)));
            require(v == (*got)[i], "token mapping agrees with mapPriorLogits");
        }
        require(mapChoiceTokens(c, true, {GA(RT::CARD, 0, 5)})[0].kind == "none"
                && mapChoiceTokens(c, false, {GA(RT::RELIC, 0)})[0].kind == "none", "unmapped token kinds");
    }
    require(tally["scored:REWARDS"] == 1 && tally["mapped:REWARDS:skip_card"] == 1
            && tally["mapped:REWARDS:gold"] == 1 && tally["mapped:REWARDS:discard_potion"] == 1, "tally of mappings");
    require(!mapPriorLogits(c, logits, true, {GA(RT::CARD, 0, 5)}, &tally)
            && tally["fallback:REWARDS:bowl_no_token"] == 1, "bowl without a bowl token falls back");
    require(!mapPriorLogits(c, logits, false, {GA(RT::RELIC, 0)}, &tally)
            && tally["fallback:REWARDS:no_token"] == 1, "unmapped primitive falls back");
    c.record.screenState = static_cast<int>(ScreenState::MAP_SCREEN);
    require(!mapPriorLogits(c, logits, false, {GA(RT::CARD, 0, 5)}, &tally), "skip-card mapping is REWARDS only");
}

nlohmann::json leafAnnotation(const GameContext &gc) {
    Choice choice;
    std::string reason;
    if (gc.outcome != GameOutcome::UNDECIDED || gc.screenState == ScreenState::BATTLE)
        return {{"unsupported", "terminal_or_battle"}};
    if (!buildChoice(gc, choice, &reason) || choice.record.choiceCount() == 0)
        return {{"unsupported", reason.empty() ? "no_choice" : reason}};
    const Output scored = net().forward(choice.record);
    return {{"value", scored.value}, {"record", recordToJson(choice.record)}};
}

namespace {
// STS_OOC_HEART1_CAPTURE: distillation rows from prior calls (observation only).
struct Capture {
    std::string path;
    std::uint64_t every = 8, selectEvery = 1;
    std::mutex mutex;
    std::uint64_t calls = 0, selects = 0;
    std::unordered_set<std::size_t> seen;
};

std::uint64_t positiveKnob(const char *key, std::uint64_t fallback) {
    const char *p = std::getenv(key);
    if (!p || !*p) return fallback;
    char *end = nullptr;
    const unsigned long long v = std::strtoull(p, &end, 10);
    if (*end || v == 0) throw std::runtime_error(std::string(key) + " must be a positive integer");
    return std::uint64_t(v);
}

Capture *capture() {
    static Capture *c = [] () -> Capture * {
        const char *p = std::getenv("STS_OOC_HEART1_CAPTURE");
        if (!p || !*p) return nullptr;
        auto *out = new Capture;
        out->path = p;
        out->every = positiveKnob("STS_OOC_HEART1_CAPTURE_EVERY", 8);
        out->selectEvery = positiveKnob("STS_OOC_HEART1_CAPTURE_SELECT_EVERY", 1);
        return out;
    }();
    return c;
}

// The capture labels with STS_OOC_HEART1_TEACHER when set (e.g. heart1 while a
// student serves the prior), else with the serving net.
const Net &teacher() {
    static const Net *t = [] {
        const char *p = std::getenv("STS_OOC_HEART1_TEACHER");
        if (!p || !*p) return &net();
        auto *model = new Net;
        std::string error;
        if (!model->load(p, &error)) throw std::runtime_error("STS_OOC_HEART1_TEACHER: " + error);
        std::fprintf(stderr, "[heart1] capture teacher %s (dim %d, layers %d)\n", p, model->dim(), model->layers());
        return static_cast<const Net *>(model);
    }();
    return *t;
}

// Sources whose successor can be a card select (smith, toke, shop removal,
// event options, boss relics such as Astrolabe).
bool maySelect(const GameContext &gc, const GA &a) {
    switch (gc.screenState) {
        case ScreenState::REST_ROOM: case ScreenState::EVENT_SCREEN: case ScreenState::BOSS_RELIC_REWARDS:
            return true;
        case ScreenState::SHOP_ROOM: return a.getRewardsActionType() == RT::CARD_REMOVE;
        default: return false;
    }
}

// One JSON line per new record (records already written by this process are skipped).
void captureRow(Capture &c, nlohmann::json row, const Choice &choice, const std::vector<float> *serve) {
    const auto record = recordToJson(choice.record);
    const std::size_t key = std::hash<std::string>{}(record.dump());
    {
        std::lock_guard<std::mutex> lock(c.mutex);
        if (!c.seen.insert(key).second) return;
    }
    const Output scored = teacher().forward(choice.record);
    std::vector<std::uint32_t> tokenBits;
    for (const auto &a : choice.actions) tokenBits.push_back(a.bits);
    row["record"] = record;
    row["logits"] = scored.logits;
    row["value"] = scored.value;
    row["token_bits"] = tokenBits;
    if (serve) row["serve"] = *serve;
    const std::string line = row.dump() + '\n';
    std::lock_guard<std::mutex> lock(c.mutex);
    // One append write per line, so forked writers do not interleave.
    std::FILE *f = std::fopen(c.path.c_str(), "a");
    if (!f || std::fwrite(line.data(), 1, line.size(), f) != line.size() || std::fclose(f) != 0)
        throw std::runtime_error("STS_OOC_HEART1_CAPTURE: write failed");
}

}  // namespace

nlohmann::json captureBase(const GameContext &gc, const char *kind) {
    // deck_misc follows obs.deck.cards (Ritual Dagger damage, Genetic Algorithm block), which heart1 does not see.
    std::vector<int> misc;
    for (const auto &c : gc.deck.cards) misc.push_back(c.misc);
    return {{"kind", kind}, {"act", gc.act}, {"floor", gc.floorNum},
            {"screen", int(gc.screenState)}, {"select_type", int(gc.info.selectScreenType)}, {"deck_misc", misc},
            {"wing_boots_counter", wingBootsCounter() ? 1 : 0}};
}

namespace {

// Every EVERY-th prior call writes the node; every SELECT_EVERY-th card select that a
// source opens is written too (the state the tree reaches only as a compound
// candidate, so the prior is never asked there).
void captureCall(const GameContext &gc, const Choice &choice, const std::vector<float> &serve,
                 const std::vector<GA> &actions) {
    Capture &c = *capture();
    std::uint64_t call;
    {
        std::lock_guard<std::mutex> lock(c.mutex);
        call = c.calls++;
    }
    if (call % c.every == 0) {
        auto row = captureBase(gc, "node");
        std::vector<std::uint32_t> bits;
        for (const auto a : actions) bits.push_back(a.bits);
        row["src_bits"] = bits;
        captureRow(c, std::move(row), choice, &serve);
    }
    for (const auto a : actions) {
        if (!maySelect(gc, a) || !a.isValidAction(gc)) continue;
        GameContext next = gc;
        if (gc.map) next.map = std::make_shared<Map>(*gc.map);
        a.execute(next);
        Choice select;
        if (next.outcome != GameOutcome::UNDECIDED || next.screenState != ScreenState::CARD_SELECT
                || !buildChoice(next, select) || select.record.choiceCount() < 2)
            continue;
        {
            std::lock_guard<std::mutex> lock(c.mutex);
            if (c.selects++ % c.selectEvery != 0) continue;
        }
        auto row = captureBase(next, "select");
        row["parent_screen"] = int(gc.screenState);
        row["parent_bits"] = a.bits;
        const auto served = enabled() ? net().forward(select.record, /*logitsOnly=*/true).logits : std::vector<float>{};
        captureRow(c, std::move(row), select, &served);
    }
}
}  // namespace

std::optional<std::vector<double>> priorLogits(const GameContext &gc, const std::vector<GA> &actions,
                                               std::map<std::string, std::uint64_t> *tally) {
    Choice choice;
    if (!enabled() || gc.outcome != GameOutcome::UNDECIDED || gc.screenState == ScreenState::BATTLE
            || !buildChoice(gc, choice) || choice.record.choiceCount() == 0) {
        if (tally) ++(*tally)["fallback:screen" + std::to_string(static_cast<int>(gc.screenState)) + ":unencoded"];
        return std::nullopt;
    }
    const auto logits = net().forward(choice.record, /*logitsOnly=*/true).logits;
    if (capture()) captureCall(gc, choice, logits, actions);
    return mapPriorLogits(choice, logits, gc.hasRelic(RelicId::SINGING_BOWL), actions, tally);
}

std::optional<std::vector<double>> priorLogits(const Net &model, const GameContext &gc,
                                               const std::vector<GA> &actions,
                                               std::map<std::string, std::uint64_t> *tally) {
    Choice choice;
    if (gc.outcome != GameOutcome::UNDECIDED || gc.screenState == ScreenState::BATTLE
            || !buildChoice(gc, choice) || choice.record.choiceCount() == 0) {
        if (tally) ++(*tally)["fallback:screen" + std::to_string(static_cast<int>(gc.screenState)) + ":unencoded"];
        return std::nullopt;
    }
    return mapPriorLogits(choice, model.forward(choice.record).logits, gc.hasRelic(RelicId::SINGING_BOWL),
                          actions, tally);
}

namespace {
nlohmann::json scoreJson(const Net &model, const Record &record) {
    const Output out = model.forward(record);
    const int best = int(std::max_element(out.logits.begin(), out.logits.end()) - out.logits.begin());
    return {{"logits", out.logits}, {"value", out.value}, {"pooled", out.pooled}, {"argmax", best}};
}

Net loadOrThrow(const std::string &path) {
    Net model;
    std::string error;
    if (!model.load(path, &error)) throw std::runtime_error("heart1: " + error);
    return model;
}
}  // namespace

namespace {

// Cards whose play (or, for a power, whose effect) draws cards: the Ironclad and
// colorless pool. A hand list for the x3_deck "draws" aggregate (arch screen IN_DECK).
bool drawsCards(CardId id) {
    switch (id) {
        case CardId::POMMEL_STRIKE: case CardId::SHRUG_IT_OFF: case CardId::BATTLE_TRANCE:
        case CardId::BURNING_PACT: case CardId::OFFERING: case CardId::WARCRY:
        case CardId::DARK_EMBRACE: case CardId::EVOLVE: case CardId::BRUTALITY:
        case CardId::MASTER_OF_STRATEGY: case CardId::FINESSE: case CardId::FLASH_OF_STEEL:
        case CardId::DEEP_BREATH: case CardId::IMPATIENCE: case CardId::THINKING_AHEAD:
            return true;
        default:
            return false;
    }
}

constexpr int kCardIdCount = int(sizeof(cardTypes) / sizeof(cardTypes[0]));

int roundedPercent(int num, int den) { return den > 0 ? (200 * num + den) / (2 * den) : 0; }

}  // namespace

void deckAggregates(const Record &r, float out[kDeckAggCount]) {
    int attacks = 0, skills = 0, powers = 0, starter = 0, exhaust = 0, draws = 0, upgraded = 0;
    int costSum = 0, costed = 0, curses = 0;
    const int n = int(r.deckCards.size());
    for (int i = 0; i < n; ++i) {
        const int raw = r.deckCards[i];
        if (raw < 0 || raw >= kCardIdCount) continue;
        const auto id = static_cast<CardId>(raw);
        const bool up = i < int(r.deckUpgrades.size()) && r.deckUpgrades[i] != 0;
        switch (getCardType(id)) {
            case CardType::ATTACK: ++attacks; break;
            case CardType::SKILL: ++skills; break;
            case CardType::POWER: ++powers; break;
            case CardType::CURSE: ++curses; break;
            default: break;
        }
        starter += isStarterStrikeOrDefend(id);
        exhaust += doesCardExhaust(id, up);
        draws += drawsCards(id);
        upgraded += up;
        const int cost = getEnergyCost(id, up);
        if (cost >= 0) { costSum += cost; ++costed; }
    }
    const int v[kDeckAggCount] = {attacks, skills, powers, starter, exhaust, draws, roundedPercent(upgraded, n),
                                  roundedPercent(costSum, costed), n, curses};
    for (int k = 0; k < kDeckAggCount; ++k) out[k] = float(std::min(std::max(v[k], -1), 999));
}

int cardTableCommand(int argc, char **argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: one_combat heart1cardtable <out.json>\n");
        return 2;
    }
    nlohmann::json cards = nlohmann::json::array();
    for (int raw = 0; raw < kCardIdCount; ++raw) {
        const auto id = static_cast<CardId>(raw);
        cards.push_back({{"id", raw}, {"name", cardEnumStrings[raw]},
                         {"type", cardTypeStrings[int(getCardType(id))]},
                         {"cost", {getEnergyCost(id, false), getEnergyCost(id, true)}},
                         {"exhaust", {doesCardExhaust(id, false), doesCardExhaust(id, true)}},
                         {"starter", isStarterStrikeOrDefend(id)}, {"draws", drawsCards(id)}});
    }
    std::ofstream out(argv[2]);
    if (!out) throw std::runtime_error("heart1cardtable: cannot open output");
    out << nlohmann::json({{"schema", "heart1-x3-card-table-v1"}, {"cards", cards}}).dump(1) << '\n';
    std::printf("heart1cardtable cards=%d -> %s\n", kCardIdCount, argv[2]);
    return 0;
}

int scoreCommand(int argc, char **argv) {
    if (argc != 5) {
        std::fprintf(stderr, "usage: one_combat heart1score <weights.bin> <records.jsonl> <out.jsonl>\n");
        return 2;
    }
    const Net model = loadOrThrow(argv[2]);
    std::ifstream in(argv[3]);
    std::ofstream out(argv[4]);
    if (!in || !out) throw std::runtime_error("heart1score: cannot open input or output");
    std::string line;
    int n = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const auto j = nlohmann::json::parse(line);
        out << scoreJson(model, recordFromJson(j.contains("record") ? j.at("record") : j)).dump() << '\n';
        ++n;
    }
    std::printf("heart1score records=%d -> %s\n", n, argv[4]);
    return 0;
}

int replayCommand(int argc, char **argv) {
    if (argc != 7) {
        std::fprintf(stderr, "usage: one_combat heart1replay <weights.bin> <asc> <seed> <plan.json> <out.jsonl>\n");
        return 2;
    }
    const Net model = loadOrThrow(argv[2]);
    const int asc = std::stoi(argv[3]);
    const std::uint64_t seed = std::stoull(argv[4]);
    std::ifstream planIn(argv[5]);
    if (!planIn) throw std::runtime_error("heart1replay: cannot open plan");
    const auto plan = nlohmann::json::parse(planIn);
    std::ofstream out(argv[6]);
    GameContext gc(CharacterClass::IRONCLAD, seed, asc);
    int step = 0;
    for (const auto &s : plan) {
        nlohmann::json row = {{"step", step}};
        // silverbot keeps a reward screen open with only "proceed" left after
        // a Neow card or potion pick; ours has already left it. Skip that step.
        if (s.value("proceed_only", false) && gc.screenState != ScreenState::REWARDS) {
            row["skipped"] = "proceed_absent";
            out << row.dump() << '\n';
            ++step;
            continue;
        }
        if (s.value("record", false)) {
            Choice choice;
            std::string reason;
            if (!buildChoice(gc, choice, &reason)) {
                row["unsupported"] = reason;
            } else {
                row["record"] = recordToJson(choice.record);
                std::vector<std::uint32_t> bits;
                for (const auto &a : choice.actions) bits.push_back(a.bits);
                row["bits"] = bits;
                if (choice.record.choiceCount() > 1) row.update(scoreJson(model, choice.record));
            }
            out << row.dump() << '\n';
        }
        const GA action(s.at("bits").get<std::uint32_t>());
        if (!action.isValidAction(gc)) {
            out << nlohmann::json({{"step", step}, {"invalid_action", action.bits}}).dump() << '\n';
            return 1;
        }
        action.execute(gc);
        ++step;
    }
    return 0;
}

}  // namespace one_combat::heart1
