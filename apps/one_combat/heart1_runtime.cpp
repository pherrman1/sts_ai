// heart1 runtime: global net, policy step, PPO sampling, prior-logit mapping.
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

// ---------------------------------------------------------------- policy

namespace {
std::once_flag g_loadOnce;
Net g_net;
std::mutex g_traceMutex;

const char *weightsPath() {
    const char *p = std::getenv("STS_OOC_HEART1");
    return p && *p ? p : nullptr;
}
}  // namespace

bool enabled() { return weightsPath() != nullptr; }

const Net &net() {
    std::call_once(g_loadOnce, [] {
        std::string error;
        if (!g_net.load(weightsPath(), &error))
            throw std::runtime_error("STS_OOC_HEART1: " + error);
        std::fprintf(stderr, "[heart1] loaded %s (dim %d, heads %d, hidden %d, layers %d, trim_map %d)\n",
                     g_net.path().c_str(), g_net.dim(), g_net.heads(), g_net.hidden(), g_net.layers(),
                     g_net.trimMap() ? 1 : 0);
    });
    return g_net;
}

bool policyStep(GameContext &gc) {
    if (!enabled()) return false;
    const Net &model = net();
    const int freeTaken = takeFreeRewards(gc);
    if (gc.outcome != GameOutcome::UNDECIDED || gc.screenState == ScreenState::BATTLE) return freeTaken > 0;
    Choice choice;
    if (!buildChoice(gc, choice)) return freeTaken > 0;
    const int nChoice = choice.record.choiceCount();
    if (nChoice == 0) return freeTaken > 0;
    int chosen = 0;
    Output scored;
    const char *trace = std::getenv("STS_OOC_HEART1_TRACE");
    const bool tracing = trace && *trace;
    if (nChoice > 1) {
        scored = model.forward(choice.record, /*logitsOnly=*/!tracing);
        // Temperature 0: np.argmax, first maximum in token order.
        chosen = int(std::max_element(scored.logits.begin(), scored.logits.end()) - scored.logits.begin());
    }
    if (tracing && nChoice > 1) {
        nlohmann::json line = {{"seed", std::to_string(gc.seed)}, {"act", gc.act}, {"floor", gc.floorNum},
                               {"record", recordToJson(choice.record)}, {"logits", scored.logits},
                               {"value", scored.value}, {"chosen", chosen},
                               {"bits", choice.actions[chosen].bits}};
        std::lock_guard<std::mutex> lock(g_traceMutex);
        std::ofstream(trace, std::ios::app) << line.dump() << '\n';
    }
    choice.actions[chosen].execute(gc);
    return true;
}

// ---------------------------------------------------------------- PPO (S0)

namespace {
bool envFlag(const char *key) {
    const char *v = std::getenv(key);
    if (!v || !*v || std::string(v) == "0") return false;
    if (std::string(v) == "1") return true;
    throw std::runtime_error(std::string(key) + " must be 0 or 1");
}

std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

std::uint64_t ppoSalt() {
    const char *v = std::getenv("STS_OOC_HEART1_SAMPLE_SALT");
    if (!v || !*v) return 0;
    const std::string text(v);
    if (text.size() > 19 || text.find_first_not_of("0123456789") != std::string::npos)
        throw std::runtime_error("STS_OOC_HEART1_SAMPLE_SALT must be a decimal integer");
    return std::stoull(text);
}

// This thread's lines of the current game (written whole at its end).
struct PpoGame {
    std::uint64_t seed = 0;
    std::string lines;
    int decisions = 0, single = 0, fallbacks = 0, autoGold = 0, pendingGold = 0;
    std::map<std::string, int> fallbackReasons;
};
thread_local PpoGame t_ppo;
std::mutex g_ppoTrajMutex;
}  // namespace

bool ppoEnabled() {
    static const bool on = envFlag("STS_OOC_HEART1_PPO");
    return on;
}

bool ppoKeyRule() {
    static const bool on = envFlag("STS_OOC_HEART1_PPO_KEY_RULE");
    return on;
}

bool ppoDrinkTokens() {
    static const bool on = [] {
        const char *v = std::getenv("STS_OOC_HEART1_PPO_DRINK");
        if (!v || !*v || std::string(v) == "1") return true;
        if (std::string(v) == "0") return false;
        throw std::runtime_error("STS_OOC_HEART1_PPO_DRINK must be 0 or 1");
    }();
    return on;
}

double ppoTemperature() {
    static const double t = [] {
        const char *v = std::getenv("STS_OOC_HEART1_TEMPERATURE");
        if (!v || !*v) return 1.0;
        char *end = nullptr;
        const double x = std::strtod(v, &end);
        if (!end || *end || !(x >= 0) || !std::isfinite(x))
            throw std::runtime_error("STS_OOC_HEART1_TEMPERATURE must be a finite number >= 0");
        return x;
    }();
    return t;
}

double sampleUniform(std::uint64_t runSeed, std::uint64_t salt, std::uint64_t index) {
    const std::uint64_t x = splitmix64(runSeed ^ splitmix64(salt ^ splitmix64(index ^ 0x5050'4f53'414d'504cull)));
    return double(x >> 11) * 0x1.0p-53;
}

int sampleChoice(const std::vector<float> &logits, double temperature, double u, double *logp) {
    if (logits.empty()) throw std::runtime_error("heart1 sampleChoice: no logits");
    const int n = int(logits.size());
    const double t = temperature > 0 ? temperature : 1.0;
    double mx = -std::numeric_limits<double>::infinity();
    for (float l : logits) mx = std::max(mx, double(l) / t);
    double sum = 0;
    for (float l : logits) sum += std::exp(double(l) / t - mx);
    const double logSum = std::log(sum);
    int chosen = 0;
    if (temperature <= 0) {
        // Temperature 0: np.argmax, first maximum in token order (policyStep's rule).
        chosen = int(std::max_element(logits.begin(), logits.end()) - logits.begin());
    } else {
        double acc = 0;
        chosen = -1;
        for (int i = 0; i < n; ++i) {
            const double p = std::exp(double(logits[i]) / t - mx - logSum);
            acc += p;
            if (u < acc) { chosen = i; break; }
        }
        if (chosen < 0)  // u beyond the rounded total: the last index with mass
            for (int i = n - 1; i >= 0 && chosen < 0; --i)
                if (std::exp(double(logits[i]) / t - mx - logSum) > 0) chosen = i;
        if (chosen < 0) chosen = n - 1;
    }
    if (logp) *logp = double(logits[chosen]) / t - mx - logSum;
    return chosen;
}

void ppoBeginGame(std::uint64_t seed) {
    t_ppo = PpoGame{};
    t_ppo.seed = seed;
}

PpoGameCounts ppoGameCounts() {
    return {t_ppo.decisions, t_ppo.single, t_ppo.fallbacks, t_ppo.autoGold};
}

namespace {
void ppoLine(const nlohmann::json &line) {
    t_ppo.lines += line.dump();
    t_ppo.lines += '\n';
}

const char *ppoFallback(const GameContext &gc, std::uint64_t index, const std::string &reason) {
    if (envFlag("STS_OOC_HEART1_PPO_STRICT"))
        throw std::runtime_error("STS_OOC_HEART1_PPO_STRICT: no net choice at screen "
                                 + std::to_string(int(gc.screenState)) + ": " + reason);
    ++t_ppo.fallbacks;
    ++t_ppo.fallbackReasons[reason];
    ppoLine({{"type", "fallback"}, {"seed", std::to_string(gc.seed)}, {"idx", index}, {"act", gc.act},
             {"floor", gc.floorNum}, {"screen", int(gc.screenState)}, {"event", int(gc.curEvent)},
             {"reason", reason}, {"auto_gold", std::exchange(t_ppo.pendingGold, 0)}});
    return nullptr;
}
}  // namespace

const char *ppoStep(GameContext &gc, std::uint64_t index) {
    if (!enabled()) throw std::runtime_error("STS_OOC_HEART1_PPO needs STS_OOC_HEART1");
    const Net &model = net();
    const int gold = takeFreeRewards(gc, /*relics=*/false);
    t_ppo.pendingGold += gold;
    t_ppo.autoGold += gold;
    if (gc.outcome != GameOutcome::UNDECIDED || gc.screenState == ScreenState::BATTLE)
        return gold > 0 ? "auto_gold" : ppoFallback(gc, index, "not_a_decision");
    ChoiceOptions options;
    options.fullCoverage = true;
    options.drinkTokens = ppoDrinkTokens();
    options.keyMask = ppoKeyRule();
    Choice choice;
    std::string reason;
    if (!buildChoice(gc, choice, &reason, options)) return ppoFallback(gc, index, reason);
    const int nChoice = choice.record.choiceCount();
    if (nChoice == 0) return ppoFallback(gc, index, "no_choice");
    // Full forward: the value is the critic's input for GAE.
    const Output scored = model.forward(choice.record, /*logitsOnly=*/false);
    const double temperature = ppoTemperature();
    double logp = 0;
    const int chosen = nChoice == 1 ? 0
        : sampleChoice(scored.logits, temperature, sampleUniform(gc.seed, ppoSalt(), index), &logp);
    const char *source = nChoice == 1 ? "heart1_ppo_single" : "heart1_ppo";
    (nChoice == 1 ? t_ppo.single : t_ppo.decisions)++;
    ppoLine({{"type", "decision"}, {"seed", std::to_string(gc.seed)}, {"idx", index}, {"act", gc.act},
             {"floor", gc.floorNum}, {"screen", int(gc.screenState)}, {"source", source}, {"n", nChoice},
             {"record", recordToJson(choice.record)}, {"logits", scored.logits}, {"value", scored.value},
             {"chosen", chosen}, {"logp", logp}, {"temp", temperature},
             {"bits", choice.actions[chosen].bits}, {"auto_gold", std::exchange(t_ppo.pendingGold, 0)}});
    choice.actions[chosen].execute(gc);
    return source;
}

void ppoEndGame(const GameContext &gc, const nlohmann::json &outcome) {
    const char *path = std::getenv("STS_OOC_HEART1_PPO_TRAJ");
    nlohmann::json reasons = nlohmann::json::object();
    for (const auto &[k, v] : t_ppo.fallbackReasons) reasons[k] = v;
    nlohmann::json game = {{"type", "game"}, {"schema", "heart1-ppo-traj-v1"}, {"seed", std::to_string(gc.seed)},
        {"net", enabled() ? net().path() : ""}, {"temp", ppoTemperature()}, {"salt", std::to_string(ppoSalt())},
        {"key_rule", ppoKeyRule()}, {"drink_tokens", ppoDrinkTokens()}, {"decisions", t_ppo.decisions},
        {"single", t_ppo.single},
        {"fallbacks", t_ppo.fallbacks}, {"fallback_reasons", reasons}, {"auto_gold", t_ppo.autoGold},
        {"outcome", outcome}};
    ppoLine(game);
    std::fprintf(stderr, "[heart1_ppo] seed=%llu decisions=%d single=%d fallbacks=%d auto_gold=%d\n",
                 static_cast<unsigned long long>(gc.seed), t_ppo.decisions, t_ppo.single, t_ppo.fallbacks,
                 t_ppo.autoGold);
    if (path && *path) {
        std::lock_guard<std::mutex> lock(g_ppoTrajMutex);
        std::ofstream out(path, std::ios::app | std::ios::binary);
        out << t_ppo.lines;
        out.flush();
        if (!out) throw std::runtime_error(std::string("STS_OOC_HEART1_PPO_TRAJ: cannot write ") + path);
    }
    t_ppo = PpoGame{};
}

void ppoSelfTest() {
    const auto check = [](bool ok, const std::string &what) {
        if (!ok) throw std::runtime_error("heart1 ppo selftest: " + what);
    };
    // Temperature 0 is the argmax with the first maximum.
    const std::vector<float> tie{0.5f, 2.f, 2.f, -1.f};
    for (double u : {0.0, 0.3, 0.999}) check(sampleChoice(tie, 0, u) == 1, "argmax first maximum");
    // Sampled frequencies follow softmax(logits / T).
    const std::vector<float> logits{1.f, 0.f, -0.5f, 2.f};
    for (double t : {1.0, 0.5, 2.0}) {
        std::vector<double> p(logits.size()), count(logits.size(), 0);
        double sum = 0;
        for (std::size_t i = 0; i < logits.size(); ++i) sum += p[i] = std::exp(logits[i] / t);
        for (auto &x : p) x /= sum;
        const int n = 200000;
        for (int k = 0; k < n; ++k) {
            double logp = 0;
            const int c = sampleChoice(logits, t, sampleUniform(12345, 7, std::uint64_t(k)), &logp);
            check(std::abs(logp - std::log(p[c])) < 1e-12, "log-prob of the sampled index");
            count[c] += 1;
        }
        for (std::size_t i = 0; i < p.size(); ++i)
            check(std::abs(count[i] / n - p[i]) < 0.005, "sample frequency at temperature " + std::to_string(t));
    }
    // The uniform is a pure function of (seed, salt, index) and differs across them.
    check(sampleUniform(1, 2, 3) == sampleUniform(1, 2, 3), "uniform is deterministic");
    check(sampleUniform(1, 2, 3) != sampleUniform(1, 3, 3) && sampleUniform(1, 2, 3) != sampleUniform(1, 2, 4),
          "uniform depends on salt and index");
    std::cout << "heart1 ppo selftest passed\n";
}

std::optional<std::vector<double>> mapPriorLogits(const Choice &choice, const std::vector<float> &logits,
                                                  bool singingBowl, const std::vector<GA> &actions,
                                                  std::map<std::string, std::uint64_t> *tally) {
    if (logits.size() != choice.actions.size()) throw std::runtime_error("heart1: logit count mismatch");
    // A primitive behind several tokens keeps its best token.
    std::map<std::uint32_t, double> byBits;
    for (std::size_t i = 0; i < choice.actions.size(); ++i) {
        const auto [it, inserted] = byBits.emplace(choice.actions[i].bits, logits[i]);
        if (!inserted) it->second = std::max(it->second, double(logits[i]));
    }
    // Fixed tokens follow the card, relic and potion tokens.
    const Record &r = choice.record;
    const std::size_t fixedStart = r.offeredCards.size() + r.offeredRelics.size() + r.offeredPotions.size();
    const auto fixedLogit = [&](int fa) -> std::optional<double> {
        for (std::size_t k = 0; k < r.fixedActions.size(); ++k)
            if (r.fixedActions[k].action == fa) return double(logits.at(fixedStart + k));
        return std::nullopt;
    };
    const bool rewards = r.screenState == static_cast<int>(ScreenState::REWARDS);
    const bool shop = r.screenState == static_cast<int>(ScreenState::SHOP_ROOM);
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (const float l : logits) { lo = std::min(lo, double(l)); hi = std::max(hi, double(l)); }
    const std::string where = rewards ? "REWARDS" : shop ? "SHOP" : "screen" + std::to_string(r.screenState);
    std::map<std::string, std::uint64_t> mapped;
    const auto fail = [&](const char *kind) -> std::optional<std::vector<double>> {
        if (tally) ++(*tally)["fallback:" + where + ":" + kind];
        return std::nullopt;
    };
    std::vector<double> out;
    out.reserve(actions.size());
    for (const auto action : actions) {
        if (const auto it = byBits.find(action.bits); it != byBits.end()) { out.push_back(it->second); continue; }
        // Tree primitives silverbot's choice space lacks:
        // - skip one card reward (CARD idx2 5 without Singing Bowl): silverbot declines a card by skipping;
        //   with Singing Bowl, silverbot offers the bowl token on the last card reward only.
        // - gold: silverbot always takes it for free (take_free_rewards), so heart1's best logit.
        // - discard a held potion for a reward or shop potion: silverbot's engine offers no discard, so
        //   heart1's lowest logit at the node.
        if (rewards && action.getRewardsActionType() == GA::RewardsActionType::CARD && action.getIdx2() == 5) {
            const auto l = fixedLogit(singingBowl ? FA_SINGING_BOWL : FA_SKIP);
            if (!l) return fail(singingBowl ? "bowl_no_token" : "skip_card_no_token");
            out.push_back(*l);
            ++mapped[singingBowl ? "bowl" : "skip_card"];
        } else if (rewards && action.getRewardsActionType() == GA::RewardsActionType::GOLD) {
            out.push_back(hi);
            ++mapped["gold"];
        } else if ((rewards || shop) && action.isPotionDiscard()) {
            out.push_back(lo);
            ++mapped["discard_potion"];
        } else {
            return fail(action.isPotionDiscard() ? "discard_potion" : "no_token");
        }
    }
    if (tally) {
        ++(*tally)["scored:" + where];
        for (const auto &[kind, n] : mapped) (*tally)["mapped:" + where + ":" + kind] += n;
    }
    return out;
}

std::vector<TokenMapping> mapChoiceTokens(const Choice &choice, bool singingBowl, const std::vector<GA> &actions) {
    const Record &r = choice.record;
    const std::size_t fixedStart = r.offeredCards.size() + r.offeredRelics.size() + r.offeredPotions.size();
    const auto fixedToken = [&](int fa) {
        for (std::size_t k = 0; k < r.fixedActions.size(); ++k)
            if (r.fixedActions[k].action == fa) return int(fixedStart + k);
        return -1;
    };
    const bool rewards = r.screenState == static_cast<int>(ScreenState::REWARDS);
    const bool shop = r.screenState == static_cast<int>(ScreenState::SHOP_ROOM);
    std::vector<TokenMapping> out(actions.size());
    for (std::size_t a = 0; a < actions.size(); ++a) {
        const auto action = actions[a];
        auto &m = out[a];
        for (std::size_t i = 0; i < choice.actions.size(); ++i)
            if (choice.actions[i].bits == action.bits) m.tokens.push_back(int(i));
        if (!m.tokens.empty()) { m.kind = "token"; continue; }
        // Same order and rules as mapPriorLogits.
        if (rewards && action.getRewardsActionType() == GA::RewardsActionType::CARD && action.getIdx2() == 5) {
            const int t = fixedToken(singingBowl ? FA_SINGING_BOWL : FA_SKIP);
            if (t >= 0) { m.tokens = {t}; m.kind = singingBowl ? "bowl" : "skip_card"; }
            else m.kind = "none";
        } else if (rewards && action.getRewardsActionType() == GA::RewardsActionType::GOLD) {
            m.kind = "gold";
        } else if ((rewards || shop) && action.isPotionDiscard()) {
            m.kind = "discard_potion";
        } else {
            m.kind = "none";
        }
    }
    return out;
}

}  // namespace one_combat::heart1
