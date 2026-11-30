#include "sim/search/RunGoal.h"
#include "sim/search/OocHiddenFuture.h"
#include <ctime>
#include <map>
#include <sstream>
#include "run_profile.h"
#include "ooc_mcts_adapter.h"
#ifndef STS_LIVE_ADVISOR
#include "screen_leaf_net.h"
#include "screen_leaf_gbm.h"
#include "compact_tree.h"
#include "screen_leaf_s0.h"
#include "ooc_leaf_capture.h"
#include "ooc_selective_silver_audit.h"
#include "ooc_leaf_capture_sink.h"
#include "driver_shared.h"
#include <cerrno>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/wait.h>
#endif
#include "ooc_profile.h"
#include "combat_transition_runtime.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <numeric>
#include <time.h>
#include <unistd.h>
#include "../ooc_strategic_tok_net.h"
#include "run_driver.h"
#include "heart1_policy.h"
#include "screen_leaf_snapshot.h"
#include "heart_leaf.h"
#include "ooc_checkpoint_policy.h"
#include "ooc_native_fallback.h"
#include "ooc_policy.h"
#include "combat/BattleContext.h"
#include "sim/search/NativeSilverBackend.h"
#include "../ooc_test_state.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <limits>
#include "sim/search/PotionRewardPolicy.h"
#include <iomanip>
#include <iostream>
#include <set>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <nlohmann/json.hpp>
#include "ooc_mcts_live_state.h"


namespace one_combat {
static_assert(!std::is_constructible_v<OocGameContextModel, const GameContext &>,
              "OOC MCTS roots must require explicit PathHistory");
namespace ooc_live_detail {
std::string liveGraphPath;
std::uint64_t liveGraphDecisionIndex = 1;
std::mutex liveTraceMutex;
#ifndef STS_LIVE_ADVISOR
constexpr std::uint64_t leafReplayOrdinal = 1025;
// Only the explicit diagnostic command (and its synthetic test) sets this.
LeafReplayMode *leafReplayMode = nullptr;
LeafStabilityMode *leafStabilityMode = nullptr;
double waitedChildCpuSeconds() {
    rusage usage{};
    if (getrusage(RUSAGE_CHILDREN, &usage) != 0)
        throw std::runtime_error("stability_child_rusage_failed");
    return usage.ru_utime.tv_sec + usage.ru_stime.tv_sec
        + (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1e6;
}
ReplayJson stabilityReport(const std::string &status, const std::string &reason) {
    const auto *mode = leafStabilityMode;
    return {{"schema", "ooc-leaf-stability-v1"}, {"status", status}, {"reason", reason},
        {"runSeed", mode ? mode->seed : 0}, {"ascension", 20},
        {"planSha256", mode ? mode->planSha256 : ""},
        {"leaves", mode ? mode->leaves : ReplayJson::array()},
        {"roots", mode ? mode->roots : ReplayJson::array()},
        {"rootPrefixStopped", true}, {"gameplayResult", nullptr},
        {"targetMeaning", "conditional on full copied leaf state and the existing iterative future-redraw teacher kernel"},
        {"teacherQualification", "NOT_QUALIFIED"}, {"publicParityQualified", false},
        {"replayability", "unavailable"}, {"childCpuLimitSeconds", 10},
        {"childWallLimitMs", 10000}, {"cumulativeChildCpuLimitSeconds", 30},
        {"childCpuSeconds", mode ? waitedChildCpuSeconds() - mode->childCpuStart : 0}};
}
[[noreturn]] void failStability(const std::string &reason) {
    throw LeafStabilityComplete{stabilityReport("INVALID", reason)};
}
const StabilityLeaf *selectedStabilityLeaf(std::uint64_t ordinal) {
    if (!leafStabilityMode || !leafStabilityMode->rootActive) return nullptr;
    for (const auto &leaf : leafStabilityMode->schedule)
        if (leaf.decisionIndex == leafStabilityMode->decisionIndex && leaf.ordinal == ordinal) return &leaf;
    return nullptr;
}
void validateStabilityRoot(const sts::search::OocMctsResult &result, const OocGameContextModel &model) {
    auto &mode = *leafStabilityMode;
    ReplayJson actions = ReplayJson::array();
    for (const auto &action : result.rootActions)
        actions.push_back({{"id", action.id}, {"prior", action.prior}, {"visits", action.visits}, {"q", action.q}});
    mode.roots.push_back({{"decisionIndex", mode.decisionIndex}, {"aborted", result.aborted},
        {"abortReason", result.abortReason}, {"completedSimulations", result.metrics.simulations},
        {"leafCalls", model.leafCalls()}, {"rootActions", std::move(actions)},
        {"selectedAction", result.selectedAction ? ReplayJson(*result.selectedAction) : ReplayJson(nullptr)},
        {"validated", false}});
    if (result.aborted) failStability("selected_root_search_aborted");
    if (!result.selectedAction || result.metrics.simulations == 0
            || result.metrics.simulations > mode.expectedSimulations
            || !model.observationError().empty())
        failStability("selected_root_incomplete_or_invalid");
    for (const auto &selected : mode.schedule) {
        if (selected.decisionIndex != mode.decisionIndex) continue;
        auto found = std::find_if(mode.leaves.begin(), mode.leaves.end(), [&](const ReplayJson &leaf) {
            return leaf.at("decisionIndex") == selected.decisionIndex && leaf.at("ordinal") == selected.ordinal;
        });
        if (found == mode.leaves.end()) failStability("scheduled_leaf_not_reached");
        if (found->at("repetitions").size() != 16 || found->at("parent").is_null()
                || !found->contains("controlComparison") || found->at("controlComparison").at("status") != "PASS")
            failStability("scheduled_leaf_incomplete_or_invalid");
    }
    mode.roots.back()["validated"] = true;
    for (auto &leaf : mode.leaves)
        if (leaf.at("decisionIndex") == mode.decisionIndex) leaf["rootValidated"] = true;
    if (mode.decisionIndex == mode.schedule.back().decisionIndex) {
        if (mode.leaves.size() != mode.schedule.size()) failStability("scheduled_leaf_count_mismatch");
        throw LeafStabilityComplete{stabilityReport("STABILITY_MEASURED", "all_scheduled_leaves_and_roots_validated")};
    }
}
ReplayJson replayReport(const std::string &status, const std::string &reason) {
    return {{"status", status}, {"reason", reason}, {"decisionIndex", 0},
        {"ordinal", leafReplayOrdinal}, {"runSeed", leafReplayMode ? leafReplayMode->seed : 0},
        {"scope", "single_same_model_id_map_leaf"}, {"rootPrefixStopped", true},
        {"gameplayResult", nullptr}, {"childWallLimitMs", 10000}, {"childCpuLimitSeconds", 10},
        {"transportByteLimit", leafReplayByteLimit}};
}
void requireReplaySingleThread() {
#ifdef __linux__
    DIR *directory = opendir("/proc/self/task");
    if (!directory) throw std::runtime_error("cannot_inspect_process_threads");
    unsigned count = 0;
    while (const auto *entry = readdir(directory)) if (entry->d_name[0] != '.') ++count;
    closedir(directory);
    if (count != 1) throw std::runtime_error("replay_requires_exactly_one_os_thread");
#else
    throw std::runtime_error("replay_requires_linux");
#endif
}
std::string replayRngString(const std::mt19937_64 &rng) {
    std::ostringstream out; out << rng; return out.str();
}
std::string replayPathString(const PathHistory &path) {
    return ReplayJson{{"roomVisits", path.roomVisits}, {"lastNodeKey", path.lastNodeKey}}.dump();
}
std::string replayStateString(const GameContext &gc) {
    // Test fingerprint is a structured exact string, not an object-byte hash.
    // Add the two newer visible fields omitted by that fixture helper.
    return sts::test::oocStateFingerprint(gc) + "|keysEnabled=" + std::to_string(gc.keysEnabled)
        + "|restRoomResolved=" + std::to_string(gc.restRoomResolved);
}
std::string replayFingerprint(const std::string &value) {
    // Compact report identity only. Source nonmutation uses full-string ==.
    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char byte : value) { hash ^= byte; hash *= 1099511628211ull; }
    std::ostringstream out; out << std::hex << std::setw(16) << std::setfill('0') << hash;
    return out.str();
}
ReplayJson replayEvaluation(std::optional<double> value, const std::string &error, bool terminal,
        const sts::search::OocEndpoint &endpoint, std::uint64_t combats, std::uint64_t steps,
        const std::mt19937_64 &rng, bool unchanged) {
    return {{"value", value ? ReplayJson(*value) : ReplayJson(nullptr)}, {"error", error},
        {"terminal", terminal}, {"endpoint", {{"hp", endpoint.hp}, {"maxHp", endpoint.maxHp},
        {"floor", endpoint.floor}}}, {"actualCombats", combats}, {"projectionSteps", steps},
        {"finalRng", replayRngString(rng)}, {"sourceUnchanged", unchanged}};
}
ReplayJson compareReplay(const ReplayJson &parent, const ReplayJson &child) {
    auto report = replayReport("PASS", "exact_same_state_rng_evaluation");
    report["parent"] = parent; report["child"] = child;
    report["differentFields"] = ReplayJson::array();
    const auto valid = [](const ReplayJson &value) {
        return value.is_object() && value.contains("error") && value.at("error") == ""
            && value.contains("value") && value.at("value").is_number()
            && std::isfinite(value.at("value").get<double>())
            && value.at("value").get<double>() >= 0 && value.at("value").get<double>() <= 1;
    };
    if (!valid(parent) || !valid(child)) {
        report["status"] = "INVALID"; report["reason"] = "unsupported_or_invalid_evaluation";
        return report;
    }
    for (const char *key : {"value", "error", "terminal", "endpoint", "actualCombats",
                            "projectionSteps", "finalRng", "sourceUnchanged"})
        if (!parent.contains(key) || !child.contains(key) || parent.at(key) != child.at(key))
            report["differentFields"].push_back(key);
    if (!parent.value("sourceUnchanged", false) || !child.value("sourceUnchanged", false)) {
        report["status"] = "INVALID"; report["reason"] = "source_mutation";
    } else if (!report["differentFields"].empty()) {
        report["status"] = "FAIL"; report["reason"] = "replay_mismatch";
    }
    return report;
}
// Fork before either evaluation. Only the child sees replay cache/metric and
// callback mutations; the parent waits before doing its scheduled evaluation.
ReplayJson forkLeafReplay(const std::function<ReplayJson()> &evaluate, int timeoutMs, int cpuSeconds, std::size_t byteLimit) {
    requireReplaySingleThread();
    int channel[2];
    if (pipe(channel) != 0) throw std::runtime_error("replay_pipe_failed");
    struct Channel { int read, write; ~Channel() { if (read >= 0) close(read); if (write >= 0) close(write); } }
        pipeEnds{channel[0], channel[1]};
    if (channel[0] <= 2 || channel[1] <= 2)
        throw std::runtime_error("replay_requires_standard_descriptors");
    // Enumerate in the single-threaded parent; never leave capture/model/socket
    // descriptors writable in the child. Do not flush inherited stdio buffers.
    std::vector<int> inherited;
    DIR *directory = opendir("/proc/self/fd");
    if (!directory) throw std::runtime_error("cannot_inspect_process_fds");
    const int scanFd = dirfd(directory);
    while (const auto *entry = readdir(directory)) {
        char *end = nullptr;
        const long fd = std::strtol(entry->d_name, &end, 10);
        if (*entry->d_name && end && !*end && fd > 2 && fd != channel[1] && fd != scanFd)
            inherited.push_back(static_cast<int>(fd));
    }
    closedir(directory);
    const auto started = std::chrono::steady_clock::now();
    const pid_t child = fork();
    if (child < 0) throw std::runtime_error("replay_fork_failed");
    if (child == 0) {
        for (int fd : inherited) close(fd);
        const int nullFd = open("/dev/null", O_RDWR);
        if (nullFd < 0) _exit(121);
        for (int fd = 0; fd < 3; ++fd) if (dup2(nullFd, fd) < 0) _exit(121);
        if (nullFd > 2) close(nullFd);
        const rlimit cpu{rlim_t(cpuSeconds), rlim_t(cpuSeconds)};
        if (setrlimit(RLIMIT_CPU, &cpu) != 0) _exit(122);
        try {
            const auto payload = evaluate().dump();
            if (payload.size() > byteLimit) _exit(123);
            std::size_t at = 0;
            while (at < payload.size()) {
                const ssize_t count = write(channel[1], payload.data() + at, payload.size() - at);
                if (count < 0 && errno == EINTR) continue;
                if (count <= 0) _exit(124);
                at += static_cast<std::size_t>(count);
            }
            close(channel[1]);
            _exit(0);
        } catch (...) { _exit(125); }
    }
    close(pipeEnds.write); pipeEnds.write = -1;
    struct Reap {
        pid_t pid; bool done = false;
        ~Reap() { if (!done) { kill(pid, SIGKILL); while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} } }
    } reap{child};
    std::string payload;
    int status = 0;
    bool eof = false, exited = false;
    while (!eof || !exited) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started).count();
        if (elapsed >= timeoutMs) throw std::runtime_error("replay_child_timeout");
        pollfd fd{eof ? -1 : pipeEnds.read, POLLIN | POLLHUP, 0};
        const int ready = poll(&fd, 1, std::min<int>(50, timeoutMs - elapsed));
        if (ready < 0 && errno != EINTR) throw std::runtime_error("replay_pipe_poll_failed");
        if (ready > 0 && (fd.revents & (POLLIN | POLLHUP))) {
            char buffer[4096];
            const ssize_t count = read(pipeEnds.read, buffer, sizeof(buffer));
            if (count == 0) eof = true;
            else if (count < 0 && errno != EINTR) throw std::runtime_error("replay_pipe_read_failed");
            else if (count > 0) {
                payload.append(buffer, static_cast<std::size_t>(count));
                if (payload.size() > byteLimit) throw std::runtime_error("replay_payload_limit");
            }
        }
        if (!exited) {
            const auto waited = waitpid(child, &status, WNOHANG);
            if (waited == child) { exited = true; reap.done = true; }
            else if (waited < 0 && errno != EINTR) throw std::runtime_error("replay_wait_failed");
        }
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw std::runtime_error("replay_child_failed_status_" + std::to_string(status));
    auto result = ReplayJson::parse(payload);
    if (!result.is_object()) throw std::runtime_error("replay_child_result_not_object");
    return result;
}
#endif
GameContext detachedCopy(const GameContext &parent) { return sts::search::detachedGameCopy(parent); }
// Re-determinize only a detached hypothetical state (sim/search/OocHiddenFuture.h).
void sampleNoncombatFuture(GameContext &gc, std::mt19937_64 &rng) { sts::search::sampleNoncombatFuture(gc, rng); }

// Search-equivalence of two sampled successors of one chance node (#384).
// Omits exactly what sampleNoncombatFuture re-draws before every later
// transition and leaf continuation: the run seed, every RNG stream (a counter
// only positions a re-seeded stream), pool order, unseen monster/elite queue
// entries, the A20 second Act-3 boss, hidden chest gold/tier and unsearched
// Dead Adventurer reward order. Everything copied forward is kept, including
// hidden room/potion/rarity counters. Separate parts let a diagnostic
// attribute a split to one component.
enum OutcomePart { HIDDEN, SCREEN, PLAYER, DECK, RELICS, POTIONS, MAP, PATH, OUTCOME_PARTS };
std::array<std::string, OUTCOME_PARTS> outcomeEquivalenceParts(const GameContext &g, const PathHistory &path) {
    std::array<std::string, OUTCOME_PARTS> parts;
    {
        sts::test::ooc_state_detail::Writer w;
        w.values(g.monsterChance, g.shopChance, g.treasureChance, g.potionChance, g.cardRarityFactor);
        const auto members = [&](auto pool) { std::sort(pool.begin(), pool.end()); w.sequence(pool); };
        members(g.eventList); members(g.shrineList); members(g.specialOneTimeEventList);
        members(g.commonRelicPool); members(g.uncommonRelicPool); members(g.rareRelicPool);
        members(g.shopRelicPool); members(g.bossRelicPool); members(g.colorlessCardPool);
        const auto seen = [&](const auto &list, int offset) {
            const int n = std::clamp<int>(offset, 0, list.size());
            w.value(offset);
            for (int i = 0; i < n; ++i) w.value(list[i]);
        };
        seen(g.monsterList, g.monsterListOffset);
        seen(g.eliteMonsterList, g.eliteMonsterListOffset);
        if (!(g.act == 3 && g.ascension >= 20)) w.value(g.secondBoss);
        parts[HIDDEN] = w.finish();
    }
    {
        sts::test::ooc_state_detail::Writer w;
        auto info = g.info;
        if (g.screenState == sts::ScreenState::TREASURE_ROOM) {
            info.haveGold = false;
            info.tier = sts::RelicTier::COMMON;
        }
        if (g.screenState == sts::ScreenState::EVENT_SCREEN && g.curEvent == sts::Event::DEAD_ADVENTURER
                && info.phase >= 0 && info.phase <= int(info.rewards.size()))
            std::sort(info.rewards.begin() + info.phase, info.rewards.end());
        w.values(g.outcome, g.screenState, info, g.lastRoom, g.curEvent, g.curRoom, g.boss,
                 static_cast<bool>(g.regainControlAction), g.restRoomResolved);
        parts[SCREEN] = w.finish();
    }
    {
        sts::test::ooc_state_detail::Writer w;
        w.values(g.noteForYourselfCard, g.skipBattles, g.act, g.ascension, g.floorNum, g.cc,
                 g.curHp, g.maxHp, g.gold, g.wingBootsCharges, g.shopRemoveCount, g.speedrunPace,
                 g.curMapNodeX, g.curMapNodeY, g.blueKey, g.greenKey, g.redKey, g.keysEnabled,
                 g.smokeBombUsed);
        parts[PLAYER] = w.finish();
    }
    {
        sts::test::ooc_state_detail::Writer w;
        w.sequence(g.deck.cards);
        w.sequence(g.deck.bottleIdxs);
        parts[DECK] = w.finish();
    }
    {
        sts::test::ooc_state_detail::Writer w;
        w.sequence(g.relics.relics);
        parts[RELICS] = w.finish();
    }
    {
        sts::test::ooc_state_detail::Writer w;
        w.values(g.potionCount, g.potionCapacity);
        w.sequence(g.potions);
        parts[POTIONS] = w.finish();
    }
    {
        sts::test::ooc_state_detail::Writer w;
        w.value(static_cast<bool>(g.map));
        if (g.map) {
            w.values(g.map->burningEliteX, g.map->burningEliteY, g.map->burningEliteBuff);
            for (const auto &row : g.map->nodes) w.sequence(row);
        }
        parts[MAP] = w.finish();
    }
    {
        sts::test::ooc_state_detail::Writer w;
        w.sequence(path.roomVisits);
        w.value(path.lastNodeKey);
        parts[PATH] = w.finish();
    }
    return parts;
}
std::uint64_t outcomeEquivalenceKeyOf(const GameContext &g, const PathHistory &path) {
    std::string joined;
    for (const auto &part : outcomeEquivalenceParts(g, path)) { joined += part; joined += '|'; }
    return std::hash<std::string>{}(joined);
}

void sampleLiveOocHiddenCountersImpl(GameContext &gc, std::mt19937_64 &rng,
                                     int priorEventRooms, bool questionHistoryComplete) {
    // Only '?' room transitions change these room chances. Bound increments
    // by the number of rooms already visited in this act, and reproduce the
    // native float-addition lattice (including Juzu's >1 monster chance).
    if (!questionHistoryComplete) {
        const int actStart = gc.act <= 1 ? 0 : gc.act == 2 ? 17 : gc.act == 3 ? 34 : 51;
        const int priorRooms = std::clamp(std::min(gc.floorNum - actStart, priorEventRooms), 0, 16);
        gc.monsterChance = 0.1f;
        gc.shopChance = 0.03f;
        gc.treasureChance = 0.02f;
        // Draw one latent outcome per observed '?' room, then update all three
        // counters together by the native room-outcome rule. Independent lattice
        // draws create counter triples that no room history could have produced.
        for (int i = 0; i < priorRooms; ++i) {
            const int outcome = std::uniform_int_distribution<int>(0, 3)(rng);
            gc.monsterChance = outcome == 0 ? 0.1f : gc.monsterChance + 0.1f;
            gc.shopChance = outcome == 1 ? 0.03f : gc.shopChance + 0.03f;
            gc.treasureChance = outcome == 2 ? 0.02f : gc.treasureChance + 0.02f;
        }
    }
    gc.potionChance = 10 * std::uniform_int_distribution<int>(-4, 6)(rng);
    gc.cardRarityFactor = std::uniform_int_distribution<int>(-40, 5)(rng);
}

void require(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }
// Bosses beaten so far: a boss counts once its fight is over (rewards, boss chest).
// transitionToAct keeps curRoom at BOSS_TREASURE until the first map node, with
// curMapNodeY reset to -1, so only a chest still on the old map is past-boss.
int bossesCleared(const GameContext &gc) {
    const bool past = (gc.curRoom == sts::Room::BOSS && gc.screenState != sts::ScreenState::BATTLE)
        || (gc.curRoom == sts::Room::BOSS_TREASURE && gc.curMapNodeY != -1);
    return gc.act - 1 + past;
}
double bossLeafUtility(const CombatTransitionExpectation &estimate) {
    const double survival = 1.0 - estimate.death;
    return 0.75 * survival + 0.25 * survival * estimate.winningHpFraction;
}
// Phase-0 Smoke Bomb approximation (#370). The qualified CTM excludes combats
// that start with a Smoke Bomb. Rather than abort the whole search, value such
// a combat as if the Smoke Bomb slot were empty (no escape) and return the
// Smoke Bomb unused afterwards; a potion the CTM generated into that slot is
// dropped, since the occupied slot could not have held it. Against bosses the
// Smoke Bomb cannot be used, so only slot occupancy differs there.
class InitialSmokeBombMaskingSampler final : public CombatTransitionSampler {
    std::shared_ptr<const CombatTransitionSampler> inner_;
    static constexpr int kEmpty = static_cast<int>(sts::Potion::EMPTY_POTION_SLOT);
    static constexpr int kSmoke = static_cast<int>(sts::Potion::SMOKE_BOMB);
public:
    struct Masked {
        GameContext gc;
        CombatPredictorInputV1 input;
        std::vector<int> slots;
    };
    explicit InitialSmokeBombMaskingSampler(std::shared_ptr<const CombatTransitionSampler> inner)
        : inner_(std::move(inner)) {}
    static std::optional<Masked> mask(const GameContext &gc, const CombatPredictorInputV1 &input) {
        if (gc.smokeBombUsed) return std::nullopt;
        std::vector<int> slots;
        for (int i = 0; i < static_cast<int>(gc.potions.size()); ++i)
            if (gc.potions[i] == sts::Potion::SMOKE_BOMB) slots.push_back(i);
        if (slots.empty()) return std::nullopt;
        Masked masked{gc, input, slots};
        for (int slot : slots) {
            masked.gc.potions[slot] = sts::Potion::EMPTY_POTION_SLOT;
            --masked.gc.potionCount;
            for (auto &token : masked.input.potions)
                if (token.slot == slot && token.potionId == kSmoke) token.potionId = kEmpty;
            --masked.input.globals.potionCount;
        }
        return masked;
    }
    static CombatRuntimeSample restore(CombatRuntimeSample sample, const std::vector<int> &slots) {
        if (sample.outcome != CombatRuntimeSample::Outcome::VICTORY
                && sample.outcome != CombatRuntimeSample::Outcome::ESCAPE) return sample;
        auto &post = sample.rawPost;
        for (int slot : slots) post.potions.at(slot) = kSmoke;
        post.potionCount = static_cast<int>(std::count_if(post.potions.begin(), post.potions.end(),
            [](int p) { return p > kEmpty; }));
        return sample;
    }
    std::unique_ptr<PreparedCombatTransition> prepare(const GameContext &gc,
            const CombatPredictorInputV1 &input) const override {
        auto masked = mask(gc, input);
        if (!masked) return inner_->prepare(gc, input);
        class Restoring final : public PreparedCombatTransition {
            std::unique_ptr<PreparedCombatTransition> inner_;
            std::vector<int> slots_;
        public:
            Restoring(std::unique_ptr<PreparedCombatTransition> inner, std::vector<int> slots)
                : inner_(std::move(inner)), slots_(std::move(slots)) {}
            const CombatRuntimeSupport &support() const override { return inner_->support(); }
            CombatRuntimeSample sample(std::mt19937_64 &rng) const override {
                return restore(inner_->sample(rng), slots_);
            }
        };
        return std::make_unique<Restoring>(inner_->prepare(masked->gc, masked->input), masked->slots);
    }
    CombatRuntimeSupport support(const GameContext &gc, const CombatPredictorInputV1 &input) const override {
        const auto masked = mask(gc, input);
        return masked ? inner_->support(masked->gc, masked->input) : inner_->support(gc, input);
    }
    CombatRuntimeSupport forecastSupport(const CombatPredictorInputV1 &input) const override {
        return inner_->forecastSupport(input);
    }
    CombatTransitionExpectation forecastExpectation(const CombatPredictorInputV1 &input) const override {
        return inner_->forecastExpectation(input);
    }
    CombatTransitionExpectation expectation(const GameContext &gc, const CombatPredictorInputV1 &input) const override {
        const auto masked = mask(gc, input);
        return masked ? inner_->expectation(masked->gc, masked->input) : inner_->expectation(gc, input);
    }
    CombatRuntimeSample sample(const GameContext &gc, const CombatPredictorInputV1 &input,
            std::mt19937_64 &rng) const override {
        const auto masked = mask(gc, input);
        if (!masked) return inner_->sample(gc, input, rng);
        return restore(inner_->sample(masked->gc, masked->input, rng), masked->slots);
    }
};
std::shared_ptr<const CombatTransitionSampler> maskInitialSmokeBomb(
        std::shared_ptr<const CombatTransitionSampler> sampler) {
    // An escape-capable CTM supports the Smoke Bomb itself and may sample the escape.
    if (!sampler || sampler->modelsSmokeBombEscape()) return sampler;
    return std::make_shared<InitialSmokeBombMaskingSampler>(std::move(sampler));
}
void applySampledCombatExit(GameContext &gc, const CombatRuntimeSample &sample) {
    const bool escape = sample.outcome == CombatRuntimeSample::Outcome::ESCAPE;
    if ((sample.outcome != CombatRuntimeSample::Outcome::VICTORY && !escape)
        || sample.rawPost.smokeBombUsed != escape
        || (escape && sts::isBossEncounter(gc.info.encounter)))
        throw std::runtime_error("combat outcome disagrees with RAW smokeBombUsed");
    applyCombatTransitionState(gc, sample.rawPost);
    gc.regainControl();
}
}
void sampleLiveOocHiddenCounters(GameContext &gc, std::mt19937_64 &rng,
                                 int priorEventRooms, bool questionHistoryComplete) {
    sampleLiveOocHiddenCountersImpl(gc, rng, priorEventRooms, questionHistoryComplete);
}
#ifndef STS_LIVE_ADVISOR
OocMctsDependencies defaultOocMctsDependencies() {
    OocMctsDependencies dependencies;
    dependencies.policyAvailable = [] { return g_oocStrategicTokNet.ok; };
    dependencies.policyLogits = [](const GameContext &gc, const PathHistory &path,
                                   const std::vector<GameAction> &actions) {
        if (!g_oocStrategicTokNet.ok) throw std::runtime_error("OOC MCTS V4 unavailable");
        const TokState ts = buildTokState(gc, path);
        const auto prepared = g_oocStrategicTokNet.prepareState(ts.glob, ts.nDk, ts.dk,
            ts.nRl, ts.rl, ts.nPt, ts.pt);
        const auto policyPrefix = g_oocStrategicTokNet.preparePolicyPrefix(prepared);
        std::vector<double> result;
        result.reserve(actions.size());
        for (const auto action : actions) {
            int type, c1, c2, c3, d1, d2, d3, entityType, entityId;
            float price;
            strategicCands(gc, action, type, c1, c2, c3, d1, d2, d3);
            tokEntity(gc, action, entityType, entityId, price);
            const int cats[6] = {c1, c2, c3, d1, d2, d3};
            const float entity[4] = {float(entityType == 0), float(entityType == 1),
                                     float(entityType == 2), float(entityType == 3)};
            const double logit = g_oocStrategicTokNet.predictPolicyLogit(prepared, policyPrefix, action.bits,
                cats, type, int(gc.screenState), entity, entityId, price);
            if (!std::isfinite(logit)) throw std::runtime_error("OOC MCTS nonfinite policy logit");
            result.push_back(logit);
        }
        return result;
    };
    if (winNetOk()) {
        // Features only read the state, so no detached copy or t_curPath swap.
        dependencies.leafValue = [](const GameContext &source, const PathHistory &path) {
            std::vector<float> raw;
            {
                OocProfileScope features(OocProfileBucket::LeafFeatures);
                raw = richFeatureVec(source, path);
            }
            OocProfileScope predict(OocProfileBucket::LeafPredict);
            return vStateWinNativeFeatures(raw);
        };
    }
    dependencies.continuationStep = [](GameContext &gc, PathHistory &, std::mt19937_64 &) {
        ScumSearchAgent2 agent;
        agent.simulationCountBase = 10000;
        runFullRunOocPolicyStep(gc, agent, false, true);
    };
    if (one_combat::heart1::enabled()) {
        dependencies.heart1PolicyLogits = [](const GameContext &gc, const std::vector<GameAction> &actions,
                                             std::map<std::string, std::uint64_t> *tally) {
            return one_combat::heart1::priorLogits(gc, actions, tally);
        };
    }
    dependencies.potionKeepValue = [](const GameContext &gc) { return ::potionKeepValue(gc); };
    dependencies.stopAfterAct = [] { return g_stopAfterAct; };
    return dependencies;
}
#endif
std::vector<double> oocPolicyWeights(const std::vector<double> &logits, double temperature) {
    if (!std::isfinite(temperature) || temperature <= 0)
        throw std::invalid_argument("OOC MCTS invalid policy temperature");
    for (double l : logits) if (!std::isfinite(l)) throw std::runtime_error("OOC MCTS nonfinite policy logit");
    if (logits.empty()) return {};
    double largest = *std::max_element(logits.begin(), logits.end());
    std::vector<double> weights;
    for (double l : logits) {
        double w = std::exp((l - largest) / temperature);
        if (!std::isfinite(w) || w < 0) throw std::runtime_error("OOC MCTS invalid policy weight");
        weights.push_back(w);
    }
    return weights;
}
#ifndef STS_LIVE_ADVISOR
OocGameContextModel::OocGameContextModel(const GameContext &gc, const PathHistory &path,
    std::shared_ptr<const CombatTransitionSampler> sampler, OocAdapterOptions opts)
    : OocGameContextModel(gc, path, std::move(sampler), std::move(opts),
                          defaultOocMctsDependencies()) {}
#endif

OocGameContextModel::OocGameContextModel(const GameContext &gc, const PathHistory &path,
    std::shared_ptr<const CombatTransitionSampler> sampler, OocAdapterOptions opts,
    OocMctsDependencies deps)
    : combatSampler(maskInitialSmokeBomb(std::move(sampler))), options(std::move(opts)),
      dependencies(std::move(deps)) {
    if (!std::isfinite(options.priorTemperature) || options.priorTemperature <= 0 || (options.leafCombats != 0 && options.leafCombats != 1 && options.leafCombats != 3 && options.leafCombats != 5))
        throw std::invalid_argument("OOC MCTS invalid adapter options");
    if (options.leafObserver && (!options.leafCaptureStride || !options.leafCaptureLimit))
        throw std::invalid_argument("OOC leaf observation requires positive stride and limit");
    if (!options.bossLeaf && !dependencies.leafValue)
        throw std::runtime_error("OOC MCTS requires a leaf-value dependency");
    if (!dependencies.policyAvailable || !dependencies.policyLogits
            || !dependencies.policyAvailable())
        throw std::runtime_error("OOC MCTS requires native V4 policy dependencies");
    if ((options.heart1Prior || options.heart1LeafPolicy) && !dependencies.heart1PolicyLogits)
        throw std::runtime_error("OOC MCTS heart1 prior/leaf policy requires STS_OOC_HEART1");
    if (options.heart1Coverage && !options.heart1Prior)
        throw std::invalid_argument("OOC MCTS heart1 coverage requires the heart1 prior");
    if (options.targetPrior && !options.heart1Prior)
        throw std::invalid_argument("OOC MCTS target prior requires the heart1 prior");
    if (options.heart1LeafSelects && !(options.heart1LeafPolicy && options.heart1Coverage))
        throw std::invalid_argument("OOC MCTS heart1 leaf selects require LEAF_POLICY=heart1 and heart1full");
    if (options.heart1Prior && !options.priorTracePath.empty())
        throw std::runtime_error("STS_OOC_MCTS_PRIOR_TRACE does not support STS_OOC_MCTS_PRIOR=heart1");
    if (!dependencies.potionKeepValue) dependencies.potionKeepValue = [](const GameContext &) { return 4.0; };
    if (!dependencies.stopAfterAct) dependencies.stopAfterAct = [] { return 0; };
    auto root = detachedCopy(gc);
    collectForcedRewardGold(root);
#ifndef STS_LIVE_ADVISOR
    // The live advisor plays root rules as live actions before searching, so
    // its root must keep the observed candidate set.
    if (options.treeRules) while (oocTreeRuleStep(root)) {}
#endif
    auto history = path;
    history.update(root);
    states.push_back({std::move(root), history, {}});
}
const GameContext &OocGameContextModel::state(sts::search::OocStateId id) const { return states.at(id).gc; }
const PathHistory &OocGameContextModel::pathHistory(sts::search::OocStateId id) const { return states.at(id).path; }
const OocGameContextModel::CombatPrediction &OocGameContextModel::prediction(sts::search::OocStateId id) const {
    return states.at(id).combatPrediction;
}
namespace ooc_live_detail {
std::string graphRoomName(sts::Room room) {
    switch (room) {
        case sts::Room::MONSTER: return "Monster";
        case sts::Room::ELITE: return "Elite";
        case sts::Room::EVENT: return "Event";
        case sts::Room::SHOP: return "Shop";
        case sts::Room::REST: return "Rest";
        case sts::Room::TREASURE: return "Treasure";
        case sts::Room::BOSS: return "Boss";
        case sts::Room::BOSS_TREASURE: return "Boss treasure";
        default: return "Unknown";
    }
}
std::string graphEntityName(const sts::search::OocEntity &entity) {
    if (const auto *card = std::get_if<sts::Card>(&entity)) return card->getName();
    if (const auto *relic = std::get_if<sts::RelicId>(&entity)) return sts::getRelicName(*relic);
    if (const auto *potion = std::get_if<sts::Potion>(&entity)) return sts::getPotionName(*potion);
    if (const auto *gold = std::get_if<int>(&entity)) return std::to_string(*gold) + " gold";
    if (std::get_if<sts::Key>(&entity)) return "key";
    return "";
}
std::string candidateLabel(const GameContext &source, const OocGameContextModel::Candidate &action) {
    if (!action.semantic) {
        if (source.screenState == sts::ScreenState::MAP_SCREEN) {
            const int x = action.primitive.getIdx1(), y = source.curMapNodeY + 1;
            const bool hasRoom = source.map && y >= 0 && y < 15 && x >= 0 && x < 7;
            const std::string room = hasRoom ? graphRoomName(source.map->nodes[y][x].room) : "Unknown";
            return "Travel to " + room + " room at (" + std::to_string(x) + "," + std::to_string(y) + ")";
        }
        return "Choose game action " + std::to_string(action.primitive.bits);
    }
    static constexpr const char *effects[] = {
        "Upgrade card", "Remove card", "Transform card", "Transform and upgrade card",
        "Duplicate card", "Take card", "Bottle card", "Sacrifice card", "Take relic",
        "Collect gold", "Take potion", "Take key", "Skip card reward", "Use Singing Bowl",
        "Leave rewards", "Open chest", "Leave treasure", "Rest", "Take Ruby Key",
        "Lift", "Dig", "Leave campfire", "Buy card", "Buy relic", "Buy potion",
        "Leave shop", "Choose event option", "Take boss relic", "Skip boss relic", "Discard potion"
    };
    const auto effect = static_cast<unsigned>(action.semantic->effect);
    std::string label = effect < std::size(effects) ? effects[effect] : "OOC action";
    std::string target;
    const auto &payload = action.semantic->target;
    if (const auto *card = std::get_if<sts::search::OocCardTarget>(&payload))
        target = sts::getCardName(card->id);
    else if (const auto *selection = std::get_if<sts::search::OocSelectorTarget>(&payload)) {
        if (const auto *card = std::get_if<sts::search::OocCardTarget>(&selection->card))
            target = sts::getCardName(card->id);
        else if (const auto *candidate = std::get_if<sts::search::OocCandidateTarget>(&selection->card))
            target = candidate->card.getName();
    } else if (const auto *reward = std::get_if<sts::search::OocRewardTarget>(&payload))
        target = graphEntityName(reward->entity);
    else if (const auto *shop = std::get_if<sts::search::OocShopTarget>(&payload))
        target = graphEntityName(shop->entity);
    else if (const auto *relic = std::get_if<sts::search::OocRelicTarget>(&payload))
        target = sts::getRelicName(relic->relic);
    else if (const auto *event = std::get_if<sts::search::OocEventTarget>(&payload))
        target = std::to_string(event->option);
    else if (const auto *transaction = std::get_if<sts::search::OocTransactionTarget>(&payload))
        target = sts::getCardName(transaction->card.id);
    if (!target.empty()) label = action.semantic->effect == sts::search::OocSemanticEffect::TAKE_GOLD
        ? "Collect " + target : label + ": " + target;
    return label;
}
std::string graphActionLabel(const OocGameContextModel &model, const sts::search::OocTreeNode &node) {
    return candidateLabel(model.state(node.state), model.candidate(node.state, node.action));
}

thread_local OocDecisionLog *t_decisionLog = nullptr;
std::string decisionLogPath;
constexpr const char *kLogScreens[] = {"INVALID", "EVENT", "REWARDS", "BOSS_RELIC",
    "CARD_SELECT", "MAP", "TREASURE", "REST", "SHOP", "BATTLE"};
std::string logScreen(const GameContext &gc) {
    const auto screen = static_cast<unsigned>(gc.screenState);
    std::string out = screen < std::size(kLogScreens) ? kLogScreens[screen] : "UNKNOWN";
    if (gc.screenState == sts::ScreenState::EVENT_SCREEN)
        out += std::string(":") + sts::eventIdStrings[static_cast<int>(gc.curEvent)];
    if (gc.screenState == sts::ScreenState::CARD_SELECT)
        out += ":select" + std::to_string(static_cast<int>(gc.info.selectScreenType));
    if (gc.screenState != sts::ScreenState::MAP_SCREEN)
        out += std::string("@") + sts::roomStrings[static_cast<int>(gc.curRoom)];
    return out;
}
std::string logEffect(const std::string &label) {
    const auto colon = label.find(':');
    return colon == std::string::npos ? label : label.substr(0, colon);
}
// Public summary of what one rollout step changed (no RNG, no copies of hidden state).
struct LogSnapshot {
    std::multiset<std::string> deck, relics, potions;
    int gold, hp, maxHp, floor;
    sts::ScreenState screen;
    sts::Room room;
    explicit LogSnapshot(const GameContext &gc) : gold(gc.gold), hp(gc.curHp), maxHp(gc.maxHp),
            floor(gc.floorNum), screen(gc.screenState), room(gc.curRoom) {
        for (const auto &c : gc.deck.cards) deck.insert(std::string(c.getName()) + (c.isUpgraded() ? "+" : ""));
        for (const auto &r : gc.relics.relics) relics.insert(sts::getRelicName(r.id));
        for (int i = 0; i < gc.potionCapacity && i < int(gc.potions.size()); ++i)
            if (gc.potions[i] != sts::Potion::EMPTY_POTION_SLOT && gc.potions[i] != sts::Potion::INVALID)
                potions.insert(sts::getPotionName(gc.potions[i]));
    }
};
std::pair<std::string, std::string> logDiff(const LogSnapshot &a, const LogSnapshot &b) {
    std::vector<std::string> detail;
    std::set<std::string> kinds;
    const auto sets = [&](const std::multiset<std::string> &x, const std::multiset<std::string> &y, const char *kind) {
        std::vector<std::string> added, removed;
        std::set_difference(y.begin(), y.end(), x.begin(), x.end(), std::back_inserter(added));
        std::set_difference(x.begin(), x.end(), y.begin(), y.end(), std::back_inserter(removed));
        for (const auto &v : added) { detail.push_back(std::string("+") + kind + ":" + v); kinds.insert(std::string("+") + kind); }
        for (const auto &v : removed) { detail.push_back(std::string("-") + kind + ":" + v); kinds.insert(std::string("-") + kind); }
    };
    sets(a.deck, b.deck, "card");
    sets(a.relics, b.relics, "relic");
    sets(a.potions, b.potions, "potion");
    if (b.gold != a.gold) { detail.push_back("gold:" + std::to_string(b.gold - a.gold)); kinds.insert(b.gold > a.gold ? "+gold" : "-gold"); }
    if (b.hp != a.hp) { detail.push_back("hp:" + std::to_string(b.hp - a.hp)); kinds.insert(b.hp > a.hp ? "+hp" : "-hp"); }
    if (b.maxHp != a.maxHp) { detail.push_back("maxHp:" + std::to_string(b.maxHp - a.maxHp)); kinds.insert("maxHp"); }
    if (a.screen == sts::ScreenState::MAP_SCREEN && b.floor != a.floor) {
        const std::string room = sts::roomStrings[static_cast<int>(b.room)];
        detail.push_back("enter:" + room); kinds.insert("enter:" + room);
    }
    std::string d, k;
    for (const auto &x : detail) d += (d.empty() ? "" : " ") + x;
    for (const auto &x : kinds) k += (k.empty() ? "" : " ") + x;
    return {d.empty() ? "no visible change" : d, k.empty() ? "no visible change" : k};
}
}
void annotateOocTree(const OocGameContextModel &model, sts::search::OocTreeSnapshot &tree) {
    static const char *screens[] = {"invalid", "event", "rewards", "boss relic",
        "card select", "map", "treasure", "rest", "shop", "battle"};
    for (auto &node : tree.nodes) {
        const auto &state = model.state(node.state);
        node.floor = state.floorNum;
        node.mapX = state.curMapNodeX;
        node.mapY = state.curMapNodeY;
        node.hp = state.curHp;
        node.maxHp = state.maxHp;
        node.gold = state.gold;
        const auto screen = static_cast<unsigned>(state.screenState);
        node.screen = screen < std::size(screens) ? screens[screen] : "unknown";
        const auto room = static_cast<unsigned>(state.curRoom);
        node.room = room < std::size(sts::roomStrings) ? sts::roomStrings[room] : "unknown";
        if (node.chance) {
            node.key = model.candidate(node.state, node.action).key;
            node.label = graphActionLabel(model, node);
        } else {
            node.outcome = state.outcome == sts::GameOutcome::PLAYER_LOSS ? "loss"
                : state.outcome == sts::GameOutcome::PLAYER_VICTORY ? "victory" : "undecided";
            std::string place = node.screen == "map" ? "Map choice"
                : graphRoomName(state.curRoom) + " room · " + node.screen;
            if (node.mapY >= 0) place += " (" + std::to_string(node.mapX) + "," + std::to_string(node.mapY) + ")";
            node.label = "Floor " + std::to_string(node.floor) + " · " + place
                + " · HP " + std::to_string(node.hp) + "/" + std::to_string(node.maxHp)
                + " · " + std::to_string(node.gold) + " gold";
            if (node.outcome == "loss") node.label = "CTM sampled loss · entered combat at HP "
                + std::to_string(node.hp) + "/" + std::to_string(node.maxHp)
                + " · final HP unavailable · Floor " + std::to_string(node.floor);
            if (node.outcome == "victory") node.label = "Victory · " + node.label;
        }
    }
    for (auto &edge : tree.edges) {
        if (!edge.particle || !edge.childId) continue;
        const auto &node = tree.nodes.at(*edge.childId);
        const auto &prediction = model.prediction(node.state);
        if (!prediction.used) continue;
        edge.combatModelUsed = true;
        const auto encounter = static_cast<unsigned>(prediction.encounter);
        edge.combatEncounter = encounter < std::size(sts::monsterEncounterEnumNames)
            ? sts::monsterEncounterEnumNames[encounter] : "unknown encounter";
        edge.combatOutcome = prediction.outcome;
    }
}
namespace ooc_live_detail {
// Search choice key; with tree rules, copies of one card are also a single
// choice for bottle, duplicate and bonfire (as for upgrade/remove/transform).
std::string mctsChoiceKey(sts::search::OocSemanticAction action, const GameContext &gc, bool treeRules) {
    using E = sts::search::OocSemanticEffect;
    if (treeRules && (action.effect == E::BOTTLE_CARD || action.effect == E::DUPLICATE_CARD
            || action.effect == E::SACRIFICE_CARD)) {
        if (auto *card = std::get_if<sts::search::OocCardTarget>(&action.target)) card->occurrence = 0;
        else if (auto *transaction = std::get_if<sts::search::OocTransactionTarget>(&action.target))
            transaction->card.occurrence = 0;
        else if (auto *selector = std::get_if<sts::search::OocSelectorTarget>(&action.target))
            if (auto *card = std::get_if<sts::search::OocCardTarget>(&selector->card)) card->occurrence = 0;
    }
    return sts::search::canonicalOocMctsChoiceKey(action, &gc);
}
}
std::string oocMctsChoiceKey(sts::search::OocSemanticAction action, const GameContext &gc, bool treeRules) {
    return mctsChoiceKey(std::move(action), gc, treeRules);
}
std::optional<double> OocGameContextModel::terminalValue(sts::search::OocStateId id) const {
    switch (state(id).outcome) {
        case sts::GameOutcome::PLAYER_LOSS: return 0;
        case sts::GameOutcome::PLAYER_VICTORY:
            return sts::search::runGoalVictory(state(id), options.collectKeys, dependencies.stopAfterAct()) ? 1 : 0;
        case sts::GameOutcome::UNDECIDED: return std::nullopt;
    }
    throw std::runtime_error("OOC MCTS invalid outcome");
}
// heart1full scores screens V4 cannot encode, except card selects other than
// UPGRADE: student C was distilled with no CARD_SELECT rows and removes the best
// card (audit-2026-10-17 heart1-distill finding 1), so those stay uniform in the
// tree and go to the chain in rollouts.
bool heart1FullScreen(const GameContext &gc) {
    return gc.screenState != sts::ScreenState::CARD_SELECT
        || gc.info.selectScreenType == sts::CardSelectScreenType::UPGRADE;
}
OocGameContextModel::Metadata &OocGameContextModel::mutableMetadata(sts::search::OocStateId id) const {
    const auto &snapshot = states.at(id);
    if (!snapshot.metadata) {
        OocProfileScope profile(OocProfileBucket::Metadata);
        Metadata value;
        const auto &gc = snapshot.gc;
        if (gc.outcome == sts::GameOutcome::UNDECIDED && gc.screenState == sts::ScreenState::MAP_SCREEN
            && v4DecisionSupported(gc)) {
            std::set<std::uint32_t> ids;
            for (auto action : v4CandidateActions(gc)) {
                if (!ids.insert(action.bits).second) { value.candidates.clear(); break; }
                value.candidates.push_back({action.bits, "map:" + std::to_string(action.bits), {}, action});
            }
            value.sourcePriorCovered = true;
        } else if (options.bossEdge && gc.outcome == sts::GameOutcome::UNDECIDED
                   && gc.screenState == sts::ScreenState::MAP_SCREEN && gc.map && gc.curMapNodeY == 14) {
            for (auto action : GameAction::getAllActionsInState(gc))
                if (action.isValidAction(gc))
                    value.candidates.push_back({static_cast<sts::search::OocActionId>(value.candidates.size()),
                        "map:" + std::to_string(action.bits), {}, action});
            value.sourcePriorCovered = true;
        } else if (gc.outcome == sts::GameOutcome::UNDECIDED && gc.screenState != sts::ScreenState::BATTLE
                   && gc.screenState != sts::ScreenState::MAP_SCREEN) {
            const auto enumeration = sts::search::enumerateOocSemanticPrimitiveBindings(gc);
            if (enumeration.supported && enumeration.complete) {
                std::set<std::string> keys;
                std::set<std::string> cardChoices;
                std::set<std::uint32_t> sources;
                std::map<std::string, std::vector<GameAction>> groups;
                std::set<std::uint32_t> droppedKeys;
                for (const auto &binding : enumeration.bindings) {
                    if (!GameAction(binding.primitiveBits).isValidAction(gc)) continue;
                    if ((!options.collectKeys && (binding.semantic.effect == sts::search::OocSemanticEffect::TAKE_KEY
                            || binding.semantic.effect == sts::search::OocSemanticEffect::TAKE_RUBY_KEY))
                            || !sts::search::heartKeyActionAllowed(gc, options.collectKeys, GameAction(binding.primitiveBits))) {
                        droppedKeys.insert(binding.primitiveBits);
                        continue;
                    }
                    if (id == 0 && options.rootPrimitiveBits
                            && !options.rootPrimitiveBits->count(binding.primitiveBits)) continue;
                    const auto key = sts::search::canonicalOocSemanticActionKey(binding.semantic);
                    if (!keys.insert(key).second) { value.candidates.clear(); break; }
                    const auto choiceKey = mctsChoiceKey(binding.semantic, gc, options.treeRules);
                    groups[choiceKey].push_back(GameAction(binding.primitiveBits));
                    sources.insert(binding.primitiveBits);
                    if (!cardChoices.insert(choiceKey).second) continue;
                    value.candidates.push_back({static_cast<sts::search::OocActionId>(value.candidates.size()),
                        key, binding.semantic, GameAction(binding.primitiveBits), binding.compoundSelector});
                }
                if (!value.candidates.empty())
                    for (const auto &candidate : value.candidates)
                        value.priorSourceGroups.push_back(groups.at(
                            mctsChoiceKey(*candidate.semantic, gc, options.treeRules)));
                if (v4DecisionSupported(gc)) {
                    std::set<std::uint32_t> qualified;
                    auto primitives = v4CandidateActions(gc);
                    primitives.erase(std::remove_if(primitives.begin(), primitives.end(),
                        [&](auto action) { return droppedKeys.count(action.bits) != 0; }), primitives.end());
                    for (auto action : primitives)
                        if (id != 0 || !options.rootPrimitiveBits || options.rootPrimitiveBits->count(action.bits))
                            qualified.insert(action.bits);
                    const std::size_t qualifiedCount = std::count_if(primitives.begin(), primitives.end(),
                        [&](auto action) { return id != 0 || !options.rootPrimitiveBits
                            || options.rootPrimitiveBits->count(action.bits); });
                    value.sourcePriorCovered = qualified.size() == qualifiedCount && qualified == sources;
                }
            }
        }
        if (id == 0 && options.rootPrimitiveBits && gc.screenState == sts::ScreenState::MAP_SCREEN) {
            const auto &allowed = *options.rootPrimitiveBits;
            value.candidates.erase(std::remove_if(value.candidates.begin(), value.candidates.end(),
                [&](const auto &candidate) { return !allowed.count(candidate.primitive.bits); }),
                value.candidates.end());
            if (v4DecisionSupported(gc)) {
                std::set<std::uint32_t> qualified;
                for (const auto &action : v4CandidateActions(gc))
                    if (allowed.count(action.bits)) qualified.insert(action.bits);
                std::set<std::uint32_t> sources;
                for (const auto &candidate : value.candidates) sources.insert(candidate.primitive.bits);
                value.sourcePriorCovered = qualified == sources;
            }
        }
        if (options.heart1Coverage && !value.sourcePriorCovered && value.candidates.size() > 1
                && heart1FullScreen(gc))
            value.sourcePriorCovered = value.heart1OnlyCoverage = true;
        value.boundary = value.candidates.empty();
        value.edges.resize(value.candidates.size());
        snapshot.metadata = std::move(value);
        ++continuation_.metadataBuilds;
    }
    return *snapshot.metadata;
}
const OocGameContextModel::Metadata &OocGameContextModel::metadata(sts::search::OocStateId id) const {
    return mutableMetadata(id);
}
bool OocGameContextModel::isLeafBoundary(sts::search::OocStateId id) const {
    if (id != 0 && state(id).screenState == sts::ScreenState::MAP_SCREEN
            && options.stopAtMapCheckpoint)
        return true;
    return metadata(id).boundary;
}
std::optional<sts::search::OocActionId> OocGameContextModel::soleLegalAction(sts::search::OocStateId id) const {
    if (terminalValue(id) || isLeafBoundary(id)) return std::nullopt;
    const auto &actions = metadata(id).candidates;
    if (actions.size()==1 && actions.front().primitive.isValidAction(state(id))) {
        if (options.priorTracePath.empty()) return actions.front().id;
        auto &cached = mutableMetadata(id);
        if (!cached.priors)
            cached.priors = std::vector<sts::search::OocPlannerAction>{{actions.front().id, 1.0}};
        tracePrior(id, cached, *cached.priors);
        return actions.front().id;
    }
    return std::nullopt;
}
const OocGameContextModel::Candidate &OocGameContextModel::candidate(sts::search::OocStateId id,
    sts::search::OocActionId action) const {
    const auto &candidates = metadata(id).candidates;
    const auto it = std::find_if(candidates.begin(), candidates.end(),
        [&](const auto &c) { return c.id == action; });
    if (it == candidates.end()) throw std::runtime_error("OOC MCTS illegal action ID");
    return *it;
}
std::vector<double> OocGameContextModel::policyLogits(sts::search::OocStateId id) const {
    OocProfileScope profile(OocProfileBucket::PolicyLogits);
    if (terminalValue(id) || isLeafBoundary(id)) throw std::runtime_error("OOC MCTS actions requested at leaf");
    if (!dependencies.policyAvailable()) throw std::runtime_error("OOC MCTS V4 unavailable");
    const auto &snapshot = states.at(id);
    const auto &gc = snapshot.gc;
    auto &cached = mutableMetadata(id);
    if (cached.candidates.size() == 1) ++continuation_.singletonPolicyLogitCalls;
    if (cached.logits) return *cached.logits;
    const auto &actions = cached.candidates;
    if (!cached.sourcePriorCovered) return std::vector<double>(actions.size(), 0.0);
    if (actions.size() == 1) ++continuation_.singletonPolicyInferenceCalls;
    ++continuation_.priorBuilds;
    std::vector<GameAction> sources;
    std::map<std::uint32_t, std::size_t> sourceIndexes;
    const auto addSource = [&](GameAction a) {
        if (!sourceIndexes.count(a.bits)) {
            sourceIndexes.emplace(a.bits, sources.size());
            sources.push_back(a);
        }
    };
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (cached.priorSourceGroups.empty()) addSource(actions[i].primitive);
        else for (const auto a : cached.priorSourceGroups.at(i)) addSource(a);
    }
    OocProfileScope prediction(OocProfileBucket::PolicyPredict);
    std::optional<std::vector<double>> heart1Logits;
    if (options.heart1Prior) {
        heart1Logits = dependencies.heart1PolicyLogits(gc, sources, &continuation_.heart1PriorReasons);
        ++(heart1Logits ? continuation_.heart1PriorNodes : continuation_.heart1PriorFallbacks);
    }
    if (cached.heart1OnlyCoverage && !heart1Logits) {
        // V4 cannot score these sources: the node keeps its uniform prior.
        cached.heart1OnlyFailed = true;
        cached.logits = std::vector<double>(actions.size(), 0.0);
        return *cached.logits;
    }
    const auto sourceLogits = heart1Logits ? *heart1Logits : dependencies.policyLogits(gc, snapshot.path, sources);
    if (sourceLogits.size() != sources.size())
        throw std::runtime_error("OOC MCTS policy-logit count mismatch");
    for (double logit : sourceLogits)
        if (!std::isfinite(logit)) throw std::runtime_error("OOC MCTS nonfinite policy logit");
    if (!options.priorTracePath.empty())
        cached.priorTraceSources = Metadata::PriorTraceSources{sources, sourceLogits};
    std::vector<double> logits;
    logits.reserve(actions.size());
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (cached.priorSourceGroups.empty()) {
            logits.push_back(sourceLogits.at(sourceIndexes.at(actions[i].primitive.bits)));
        } else {
            const auto &group = cached.priorSourceGroups.at(i);
            double sum = 0;
            for (const auto action : group) sum += sourceLogits.at(sourceIndexes.at(action.bits));
            logits.push_back(sum / group.size()); // mean logit: no physical-copy multiplicity bonus
        }
    }
    cached.logits = logits;
    return logits;
}
void OocGameContextModel::tracePrior(sts::search::OocStateId id, Metadata &cached,
    const std::vector<sts::search::OocPlannerAction> &actions) const {
    if (options.priorTracePath.empty() || cached.priorTraceWritten) return;
    const auto &gc = state(id);
    const auto &candidates = cached.candidates;
    if (actions.size() != candidates.size())
        throw std::runtime_error("OOC MCTS prior trace candidate count mismatch");

    const bool singleton = candidates.size() == 1;
    const bool uniform = options.uniformPrior || !cached.sourcePriorCovered;
    const bool modelPrior = cached.sourcePriorCovered && !uniform && !singleton;
    static constexpr std::array<const char *, 10> screenNames = {"invalid", "event", "card reward",
        "boss relic", "card select", "map", "treasure", "rest", "shop", "battle"};
    const int screenId = int(gc.screenState);
    const std::string screenName = screenId >= 0 && screenId < int(screenNames.size())
        ? screenNames[screenId] : "unknown";
    const int roomId = int(gc.curRoom);
    const std::string roomName = roomId >= 0 && roomId < int(std::size(sts::roomStrings))
        ? sts::roomStrings[roomId] : "unknown";
    nlohmann::json row = {
        {"schemaVersion", 1},
        {"runSeed", options.priorTraceRunSeed},
        {"decisionIndex", options.priorTraceDecisionIndex},
        {"searchSeed", options.priorTraceSearchSeed},
        {"modelStateId", id},
        {"stateRole", id == 0 ? "root" : "hypothetical"},
        {"floor", gc.floorNum},
        {"screenId", screenId}, {"screen", screenName},
        {"roomId", roomId}, {"room", roomName},
        {"priorTemperature", options.priorTemperature},
        {"candidateCount", candidates.size()},
        {"sourcePriorCovered", cached.sourcePriorCovered},
        {"singleton", singleton},
        {"uniformPrior", uniform},
        {"candidates", nlohmann::json::array()}
    };

    std::vector<double> normalizedWeights;
    if (modelPrior) {
        if (!cached.logits || cached.logits->size() != candidates.size())
            throw std::runtime_error("OOC MCTS prior trace missing production candidate logits");
        if (!cached.priorTraceSources)
            throw std::runtime_error("OOC MCTS prior trace missing native source logits");
        const auto &sources = cached.priorTraceSources->actions;
        const auto &sourceLogits = cached.priorTraceSources->logits;
        if (sources.size() != sourceLogits.size())
            throw std::runtime_error("OOC MCTS prior trace source-logit count mismatch");
        std::map<std::uint32_t, std::size_t> sourceIndexes;
        for (std::size_t i = 0; i < sources.size(); ++i) {
            if (!sourceIndexes.emplace(sources[i].bits, i).second)
                throw std::runtime_error("OOC MCTS prior trace duplicate source primitive");
            if (!std::isfinite(sourceLogits[i]))
                throw std::runtime_error("OOC MCTS prior trace nonfinite source logit");
        }
        if (cached.priorSourceGroups.empty() && sources.size() != candidates.size())
            throw std::runtime_error("OOC MCTS prior trace direct-source count mismatch");
        if (!cached.priorSourceGroups.empty() && cached.priorSourceGroups.size() != candidates.size())
            throw std::runtime_error("OOC MCTS prior trace source-group count mismatch");

        const auto tokenState = buildTokStatePure(gc, states.at(id).path);
        if (tokenState.nDk < 0 || tokenState.nDk > 96
                || tokenState.nRl < 0 || tokenState.nRl > 64
                || tokenState.nPt < 0 || tokenState.nPt > 8)
            throw std::runtime_error("OOC MCTS prior trace invalid token-state length");
        nlohmann::json tokens = {{"glob", nlohmann::json::array()},
            {"deck", {{"nDk", tokenState.nDk}, {"tokens", nlohmann::json::array()}}},
            {"relic", {{"nRl", tokenState.nRl}, {"tokens", nlohmann::json::array()}}},
            {"potion", {{"nPt", tokenState.nPt}, {"tokens", nlohmann::json::array()}}}};
        for (const float value : tokenState.glob) {
            if (!std::isfinite(value)) throw std::runtime_error("OOC MCTS prior trace nonfinite global input");
            tokens["glob"].push_back(value);
        }
        for (int i = 0; i < tokenState.nDk; ++i)
            tokens["deck"]["tokens"].push_back({tokenState.dk[i][0], tokenState.dk[i][1], tokenState.dk[i][2]});
        for (int i = 0; i < tokenState.nRl; ++i)
            tokens["relic"]["tokens"].push_back({tokenState.rl[i][0], tokenState.rl[i][1]});
        for (int i = 0; i < tokenState.nPt; ++i)
            tokens["potion"]["tokens"].push_back({tokenState.pt[i][0], tokenState.pt[i][1]});
        row["tokenState"] = std::move(tokens);

        row["sourcePrimitives"] = nlohmann::json::array();
        for (std::size_t i = 0; i < sources.size(); ++i) {
            int type, c1, c2, c3, d1, d2, d3, entityType, entityId;
            float price;
            strategicCands(gc, sources[i], type, c1, c2, c3, d1, d2, d3);
            tokEntity(gc, sources[i], entityType, entityId, price);
            if (!std::isfinite(price))
                throw std::runtime_error("OOC MCTS prior trace nonfinite source-action feature");
            row["sourcePrimitives"].push_back({
                {"primitiveBits", sources[i].bits}, {"actionType", type},
                {"cats", {c1, c2, c3, d1, d2, d3}}, {"screen", int(gc.screenState)},
                {"entityType", entityType}, {"entityId", entityId},
                {"goldGePrice", price}, {"teacherSourceLogit", sourceLogits[i]}});
        }

        std::vector<double> reproducedCandidateLogits;
        reproducedCandidateLogits.reserve(candidates.size());
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            double reproduced = 0;
            if (cached.priorSourceGroups.empty()) {
                const auto found = sourceIndexes.find(candidates[i].primitive.bits);
                if (found == sourceIndexes.end())
                    throw std::runtime_error("OOC MCTS prior trace direct primitive source missing");
                reproduced = sourceLogits.at(found->second);
            } else {
                const auto &group = cached.priorSourceGroups.at(i);
                if (group.empty()) throw std::runtime_error("OOC MCTS prior trace empty semantic source group");
                for (const auto source : group) {
                    const auto found = sourceIndexes.find(source.bits);
                    if (found == sourceIndexes.end())
                        throw std::runtime_error("OOC MCTS prior trace semantic source missing");
                    reproduced += sourceLogits.at(found->second);
                }
                reproduced /= group.size();
            }
            if (!std::isfinite(reproduced) || reproduced != cached.logits->at(i))
                throw std::runtime_error("OOC MCTS prior trace candidate-logit reproduction mismatch");
            reproducedCandidateLogits.push_back(reproduced);
        }

        auto expectedWeights = oocPolicyWeights(reproducedCandidateLogits, options.priorTemperature);
        std::map<std::uint32_t, std::size_t> multiplicity;
        for (const auto &candidate : candidates) ++multiplicity[candidate.primitive.bits];
        for (std::size_t i = 0; i < expectedWeights.size(); ++i) {
            expectedWeights[i] /= multiplicity.at(candidates[i].primitive.bits);
            if (!std::isfinite(expectedWeights[i]) || actions[i].id != candidates[i].id
                    || expectedWeights[i] != actions[i].prior)
                throw std::runtime_error("OOC MCTS prior trace planner-weight reproduction mismatch");
        }
        const double totalWeight = std::accumulate(expectedWeights.begin(), expectedWeights.end(), 0.0);
        if (!std::isfinite(totalWeight) || totalWeight <= 0)
            throw std::runtime_error("OOC MCTS prior trace invalid prior normalization");
        normalizedWeights.reserve(expectedWeights.size());
        for (const double weight : expectedWeights) normalizedWeights.push_back(weight / totalWeight);

        row["teacherCandidateLogits"] = reproducedCandidateLogits;
        row["teacherRawPriorWeights"] = expectedWeights;
        row["teacherNormalizedPrior"] = normalizedWeights;
    }

    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (actions[i].id != candidates[i].id)
            throw std::runtime_error("OOC MCTS prior trace candidate ID/order mismatch");
        const auto &candidate = candidates[i];
        nlohmann::json groups = nlohmann::json::array();
        if (!cached.priorSourceGroups.empty())
            for (const auto source : cached.priorSourceGroups.at(i)) groups.push_back(source.bits);
        nlohmann::json item = {{"candidateId", candidate.id}, {"semanticKey", candidate.key},
            {"primitiveBits", candidate.primitive.bits}, {"hasSemantic", candidate.semantic.has_value()},
            {"compoundSelector", int(candidate.compoundSelector)}, {"priorSourceGroup", std::move(groups)},
            {"searchPriorWeight", actions[i].prior}};
        if (modelPrior) {
            item["teacherCandidateLogit"] = cached.logits->at(i);
            item["teacherRawPriorWeight"] = actions[i].prior;
            item["teacherNormalizedPrior"] = normalizedWeights.at(i);
        }
        row["candidates"].push_back(std::move(item));
    }

    std::lock_guard<std::mutex> lock(liveTraceMutex);
    std::ofstream out(options.priorTracePath, std::ios::app);
    if (!out) throw std::runtime_error("STS_OOC_MCTS_PRIOR_TRACE cannot open output");
    out << row.dump() << '\n';
    if (!out) throw std::runtime_error("STS_OOC_MCTS_PRIOR_TRACE write failed");
    cached.priorTraceWritten = true;
}
// STS_OOC_MCTS_TARGET_PRIOR: split a compound source's prior over its target cards by heart1's
// policy on the selector screen the source opens, instead of equally. A group heart1 cannot
// score keeps the equal split.
void OocGameContextModel::applyTargetPrior(const GameContext &gc, const std::vector<Candidate> &actions,
                                           std::vector<double> &weights) const {
    std::map<std::uint32_t, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < actions.size(); ++i)
        if (actions[i].compoundSelector != sts::CardSelectScreenType::INVALID && actions[i].semantic)
            groups[actions[i].primitive.bits].push_back(i);
    auto &reasons = continuation_.heart1PriorReasons;
    for (const auto &[bits, members] : groups) {
        if (members.size() < 2) continue;
        auto selector = detachedCopy(gc);
        GameAction(bits).execute(selector);
        if (selector.screenState != sts::ScreenState::CARD_SELECT || selector.info.toSelectCount != 1) {
            ++reasons["target:skip_not_single_select"]; continue;
        }
        const auto selectActions = GameAction::getAllActionsInState(selector);
        const auto logits = dependencies.heart1PolicyLogits(selector, selectActions, &reasons);
        if (!logits || logits->size() != selectActions.size()) { ++reasons["target:skip_unscored"]; continue; }
        const auto probs = oocPolicyWeights(*logits, options.priorTemperature);
        std::vector<double> shares;
        for (const auto i : members) {
            auto copy = detachedCopy(gc);
            const auto executed = sts::search::executeOocSemanticAction(copy, *actions[i].semantic);
            if (!executed.ok || executed.executedPrimitiveBits.size() != 2
                    || executed.executedPrimitiveBits.front() != bits) break;
            const auto pick = std::find_if(selectActions.begin(), selectActions.end(),
                [&](const auto &a) { return a.bits == executed.executedPrimitiveBits.back(); });
            if (pick == selectActions.end()) break;
            shares.push_back(probs[pick - selectActions.begin()]);
        }
        double total = 0.0, mass = 0.0;
        for (const auto s : shares) total += s;
        if (shares.size() != members.size() || !(total > 0.0)) { ++reasons["target:skip_unmatched"]; continue; }
        for (const auto i : members) mass += weights[i];
        for (std::size_t k = 0; k < members.size(); ++k) weights[members[k]] = mass * shares[k] / total;
        ++reasons["target:scored"];
    }
}
// STS_OOC_MCTS_POTION_KEEP_PRIOR: discard candidates on a reward screen are scored relative to
// "Leave rewards" by ADR-0039 keep values. Discarding only gains the best reward potion when the
// belt is full and Sozu is absent; otherwise the gain is nothing and the discard is a pure loss.
static bool applyPotionKeepPrior(const GameContext &gc,
    const std::vector<OocGameContextModel::Candidate> &actions, std::vector<double> &logits) {
    if (gc.screenState != sts::ScreenState::REWARDS) return false;
    std::vector<std::size_t> discards;
    std::optional<double> leave;
    double bestOther = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const auto effect = actions[i].semantic ? std::optional(actions[i].semantic->effect) : std::nullopt;
        if (effect == sts::search::OocSemanticEffect::DISCARD_POTION) discards.push_back(i);
        else if (effect == sts::search::OocSemanticEffect::LEAVE_REWARDS) leave = logits[i];
        else bestOther = std::max(bestOther, logits[i]);
    }
    if (discards.empty()) return false;
    const double base = leave ? *leave : std::isfinite(bestOther) ? bestOther : 0.0;
    const auto &r = gc.info.rewardsContainer;
    int offered = 0;
    if (gc.potionCount >= gc.potionCapacity && !gc.hasRelic(sts::RelicId::SOZU))
        for (int i = 0; i < r.potionCount; ++i) offered = std::max(offered, sts::search::potionKeepRank(r.potions[i]));
    for (const auto i : discards) {
        const int slot = actions[i].primitive.getIdx1();
        const int held = slot >= 0 && slot < gc.potionCapacity ? sts::search::potionKeepRank(gc.potions[slot]) : 0;
        logits[i] = base + double(offered - std::max(held, 0)) / 100.0;
    }
    return true;
}
std::vector<sts::search::OocPlannerAction> OocGameContextModel::legalActions(sts::search::OocStateId id) const {
    OocProfileScope priorBuild(OocProfileBucket::PriorBuild);
    if (terminalValue(id) || isLeafBoundary(id)) throw std::runtime_error("OOC MCTS actions requested at leaf");
    auto &cached = mutableMetadata(id);
    if (cached.priors) return *cached.priors;
    const auto &actions = cached.candidates;
    if (t_decisionLog) {
        const auto n = actions.size();
        const std::string width = n == 1 ? "1 option" : n <= 3 ? "2-3 options" : n <= 9 ? "4-9 options" : "10+ options";
        t_decisionLog->add(id == 0 ? "root_node" : "tree_node", logScreen(state(id)) + " | " + width
            + (n > 1 && (options.uniformPrior || !cached.sourcePriorCovered) ? " | uniform prior" : ""));
    }
    OocProfileScope singletonPrior(OocProfileBucket::SingletonPrior, actions.size() == 1);
    if (actions.size() == 1) {
        std::vector<sts::search::OocPlannerAction> result{{actions.front().id, 1.0}};
        cached.priors = result;
        tracePrior(id, cached, result);
        return result;
    }
    bool uniform = options.uniformPrior || !cached.sourcePriorCovered;
    std::vector<double> weights;
    std::optional<std::vector<double>> logits;
    if (!uniform) {
        logits = policyLogits(id);
        uniform = cached.heart1OnlyFailed;
        if (uniform) logits.reset();
    }
    if (options.potionKeepPrior && !options.uniformPrior) {
        // A uniform node scores its other candidates 0, so discards sit relative to that.
        auto keep = logits ? *logits : std::vector<double>(actions.size(), 0.0);
        if (applyPotionKeepPrior(state(id), actions, keep)) {
            logits = keep;
            uniform = false;
            if (t_decisionLog) t_decisionLog->add("potion_keep_prior", id == 0 ? "root" : "tree");
        }
    }
    if (!uniform) weights = oocPolicyWeights(*logits, options.priorTemperature);
    if (uniform) weights.assign(actions.size(), 1.0);
    if (!uniform) {
        std::map<std::uint32_t, std::size_t> counts;
        for (const auto &a : actions) ++counts[a.primitive.bits];
        for (std::size_t i=0; i<actions.size(); ++i) weights[i] /= counts.at(actions[i].primitive.bits);
        if (options.targetPrior) applyTargetPrior(state(id), actions, weights);
    }
    std::vector<sts::search::OocPlannerAction> result;
    result.reserve(actions.size());
    for (std::size_t i=0; i<actions.size(); ++i)
        result.push_back({actions[i].id, weights[i]});
    cached.priors = result;
    tracePrior(id, cached, result);
    return result;
}
sts::search::OocStateId OocGameContextModel::sampleSuccessor(sts::search::OocStateId id,
    sts::search::OocActionId action, std::mt19937_64 &rng) {
    OocProfileScope profile(OocProfileBucket::Successor);
    if (terminalValue(id) || isLeafBoundary(id)) throw std::runtime_error("OOC MCTS transition from leaf");
    auto &cached = mutableMetadata(id);
    const auto &actions = cached.candidates;
    auto it = std::find_if(actions.begin(), actions.end(), [&](const auto &a) { return a.id == action; });
    if (it == actions.end()) throw std::runtime_error("OOC MCTS illegal action ID");
    auto &edge = cached.edges.at(it - actions.begin());
    if (!options.sampleNoncombat && edge.deterministic) return *edge.deterministic;
    auto child = Snapshot{detachedCopy(state(id)), states.at(id).path, {}};
    // A live MAP root is searchable.  The hidden room outcome must be sampled
    // before transitionToMapNode consumes monster/shop/treasure chances.
    // Qualified successors retain their updated room counters.
    if (options.sampleNoncombat) {
        sampleNoncombatFuture(child.gc, rng);
        if (id == 0 && dependencies.sampleHiddenCounters)
            dependencies.sampleHiddenCounters(child.gc, rng);
    }
    if (it->semantic) {
        const auto executed = sts::search::executeOocSemanticAction(child.gc, *it->semantic);
        if (!executed.ok) throw sts::search::OocSearchUnsupported("semantic_execution:" + executed.error);
    } else it->primitive.execute(child.gc);
    collectForcedRewardGold(child.gc);
    child.path.update(child.gc);
    const bool enteredCombat = child.gc.screenState == sts::ScreenState::BATTLE;
    const auto encounter = enteredCombat ? child.gc.info.encounter : sts::MonsterEncounter::INVALID;
    // A sampled future can change the encounter and predictor input on every
    // visit. Never borrow a preparation from another hypothetical successor.
    std::unique_ptr<PreparedCombatTransition> sampledCombat;
    auto &preparationCache = options.sampleNoncombat ? sampledCombat : edge.combat;
    if (enteredCombat && combatSampler && !preparationCache) {
        OocProfileScope preparation(OocProfileBucket::CombatPrepare);
        const auto input = captureCombatPredictorInput(child.gc, child.gc.info.encounter,
                                                       dependencies.potionKeepValue(child.gc));
        preparationCache = combatSampler->prepare(child.gc, input);
        ++continuation_.preparedCombats;
    }
    if (enteredCombat) ++continuation_.combatEdgeSamples;
    if (options.checkpointLeaves && enteredCombat) {
        const auto outcome = resolveCombat(child, rng, preparationCache.get());
        child.combatPrediction = {true, encounter,
            outcome == CombatRuntimeSample::Outcome::DEATH ? "death"
            : outcome == CombatRuntimeSample::Outcome::ESCAPE ? "escape" : "victory"};
    }
    else if (combatSampler && enteredCombat) {
        if (preparationCache->support().supported) {
            ++combatSamples_;
            const auto sampled = preparationCache->sample(rng);
            if (sampled.outcome != CombatRuntimeSample::Outcome::UNSUPPORTED)
                child.combatPrediction = {true, encounter,
                    sampled.outcome == CombatRuntimeSample::Outcome::DEATH ? "death"
                    : sampled.outcome == CombatRuntimeSample::Outcome::ESCAPE ? "escape" : "victory"};
            switch (sampled.outcome) {
                case CombatRuntimeSample::Outcome::UNSUPPORTED: break;
                case CombatRuntimeSample::Outcome::DEATH:
                    child.gc.outcome = sts::GameOutcome::PLAYER_LOSS;
                    break;
                case CombatRuntimeSample::Outcome::VICTORY:
                case CombatRuntimeSample::Outcome::ESCAPE:
                    applySampledCombatExit(child.gc, sampled);
                    // Live runs record the entered room before combat and the
                    // continuation on the next loop, including act changes.
                    child.path.update(child.gc);
                    break;
            }
        }
    }
    if (options.treeRules && child.gc.outcome == sts::GameOutcome::UNDECIDED) {
        bool applied = false;
        while (oocTreeRuleStep(child.gc)) applied = true;
        if (applied) child.path.update(child.gc);
    }
    if (!options.sampleNoncombat && options.checkpointLeaves && !enteredCombat) edge.deterministic = states.size();
    if (t_decisionLog) {
        const auto &source = state(id);
        std::string label = logEffect(candidateLabel(source, *it));
        if (source.screenState == sts::ScreenState::MAP_SCREEN)
            label = std::string("Travel to ") + sts::roomStrings[static_cast<int>(child.gc.curRoom)];
        t_decisionLog->add("tree_action", logScreen(source) + " | " + label);
        if (enteredCombat)
            t_decisionLog->add("tree_combat", std::string(sts::monsterEncounterEnumNames[static_cast<int>(encounter)])
                + " -> " + (child.combatPrediction.used ? child.combatPrediction.outcome : "unsupported"));
        t_decisionLog->add("tree_successor", logScreen(child.gc));
    }
    if (options.siblingCapture) parents_[states.size()] = {id, action};
    states.push_back(std::move(child));
    return states.size()-1;
}
double OocGameContextModel::bossLeafValue(const GameContext &source) const {
    if (!combatSampler) throw std::runtime_error("OOC MCTS boss leaf requires combat evaluator");
    struct BossProbe { sts::MonsterEncounter encounter; int act, floor; };
    static constexpr BossProbe bosses[] = {
        {sts::MonsterEncounter::SLIME_BOSS, 1, 17},
        {sts::MonsterEncounter::THE_GUARDIAN, 1, 17},
        {sts::MonsterEncounter::HEXAGHOST, 1, 17},
        {sts::MonsterEncounter::CHAMP, 2, 34},
        {sts::MonsterEncounter::COLLECTOR, 2, 34},
        {sts::MonsterEncounter::AUTOMATON, 2, 34},
        {sts::MonsterEncounter::AWAKENED_ONE, 3, 50},
        {sts::MonsterEncounter::DONU_AND_DECA, 3, 50},
        {sts::MonsterEncounter::TIME_EATER, 3, 50},
        {sts::MonsterEncounter::THE_HEART, 4, 55}
    };
    double total = 0;
    for (const auto &boss : bosses) {
        auto probe = detachedCopy(source);
        const auto encounter = boss.encounter;
        probe.act = boss.act;
        probe.floorNum = boss.floor;
        probe.curRoom = sts::Room::BOSS;
        probe.info.encounter = encounter;
        const auto input = captureCombatPredictorInput(probe, encounter,
                                                       dependencies.potionKeepValue(probe));
        const auto estimate = combatSampler->expectation(probe, input);
        if (!estimate.supported)
            throw sts::search::OocSearchUnsupported("boss_leaf_unsupported_" + std::to_string((int)encounter));
        const double value = bossLeafUtility(estimate);
        if (!std::isfinite(value) || value < 0 || value > 1)
            throw std::runtime_error("OOC MCTS invalid boss leaf value");
        total += value;
    }
    return total / std::size(bosses);
}
double OocGameContextModel::leafValue(sts::search::OocStateId id) const {
    OocProfileScope profile(OocProfileBucket::EvaluateLeaf);
    if (options.checkpointLeaves && !terminalValue(id)
        && state(id).screenState != sts::ScreenState::MAP_SCREEN)
        throw std::runtime_error("OOC MCTS leaf requires a resolved map checkpoint");
    if (auto terminal = terminalValue(id)) return *terminal;
    if (options.checkpointLeaves && options.constantLeaf) return 0.5;
    if (options.bossLeaf) return bossLeafValue(state(id));
    OocProfileScope inference(OocProfileBucket::LeafValue);
    return leafAnchorValue(state(id), states.at(id).path);
}
std::optional<std::uint64_t> OocGameContextModel::outcomeEquivalenceKey(sts::search::OocStateId id) const {
    // Without sampled futures a successor's concrete RNG is its future.
    if (!options.sampleNoncombat) return std::nullopt;
    return outcomeEquivalenceKeyOf(state(id), pathHistory(id));
}
bool OocGameContextModel::isDeterministicTransition(sts::search::OocStateId id,
    sts::search::OocActionId action) const {
    if (options.sampleNoncombat) return false;
    const auto &cached = metadata(id);
    const auto it = std::find_if(cached.candidates.begin(), cached.candidates.end(),
        [&](auto candidate) { return candidate.id == action; });
    return it != cached.candidates.end() && cached.edges.at(it-cached.candidates.begin()).deterministic.has_value();
}
CombatRuntimeSample::Outcome OocGameContextModel::resolveCombat(Snapshot &child, std::mt19937_64 &rng,
    const PreparedCombatTransition *prepared) {
    OocProfileScope profile(OocProfileBucket::CombatResolve);
    ++continuation_.imaginedCombats;
    const int battleAct = child.gc.act;
    const auto battleRoom = child.gc.curRoom;
    const bool firstA20Act3Boss = battleAct == 3 && child.gc.ascension >= 20
        && child.gc.info.encounter == child.gc.boss;
    bool victory = false;
    auto sampledOutcome = CombatRuntimeSample::Outcome::UNSUPPORTED;
    const auto input = prepared ? CombatPredictorInputV1{}
        : captureCombatPredictorInput(child.gc, child.gc.info.encounter,
                                      dependencies.potionKeepValue(child.gc));
    const auto support = prepared ? prepared->support()
        : combatSampler ? combatSampler->support(child.gc, input)
                        : CombatRuntimeSupport{false, "missing_sampler"};
    auto reason = support.reason;
    if (support.supported) {
        // Survival-weighted rollout (#883): weight by P(survive) and draw from the CTM conditioned on survival by
        // rejection; the sampler's death probability is 1 - runtime survival, as its expectation reports.
        std::optional<CombatTransitionExpectation> weighted;
        // Act-4 fights may be routed to native Silver (STS_OOC_MCTS_ACT4_SILVER_SIMS), whose death rate the CTM
        // expectation does not describe; they keep the sampled death, which is also unbiased.
        const bool act4Fight = child.gc.info.encounter == sts::MonsterEncounter::SHIELD_AND_SPEAR
            || child.gc.info.encounter == sts::MonsterEncounter::THE_HEART;
        if (rolloutSurvivalWeight_ && !prepared && !act4Fight) {
            auto expected = combatSampler->expectation(child.gc, input);
            if (expected.supported && std::isfinite(expected.death) && expected.death >= 0 && expected.death <= 1)
                weighted = std::move(expected);
        }
        if (weighted && weighted->death >= 1 - 1e-6) {
            *rolloutSurvivalWeight_ = 0;
            child.gc.outcome = sts::GameOutcome::PLAYER_LOSS;
            return CombatRuntimeSample::Outcome::DEATH;
        }
        if (weighted) *rolloutSurvivalWeight_ *= 1.0 - double(weighted->death);
        const auto draw = [&] {
            if (!weighted) return prepared ? prepared->sample(rng) : combatSampler->sample(child.gc, input, rng);
            for (int attempt = 0; attempt < 100000; ++attempt) {
                auto sample = combatSampler->sample(child.gc, input, rng);
                if (sample.outcome != CombatRuntimeSample::Outcome::DEATH) return sample;
            }
            throw sts::search::OocSearchUnsupported("survival_weight_rejection_limit");
        };
        const auto sampled = draw();
        if (sampled.outcome != CombatRuntimeSample::Outcome::UNSUPPORTED) {
            sampledOutcome = sampled.outcome;
            ++combatSamples_;
            if (sampled.outcome != CombatRuntimeSample::Outcome::DEATH) {
                applySampledCombatExit(child.gc, sampled);
                victory = true;
            }
        } else reason = "sample_returned_unsupported";
    }
    if (t_decisionLog && t_decisionLog->inRollout) {
        const std::string encounter = sts::monsterEncounterEnumNames[static_cast<int>(child.gc.info.encounter)];
        const std::string outcome = sampledOutcome == CombatRuntimeSample::Outcome::DEATH ? "death"
            : sampledOutcome == CombatRuntimeSample::Outcome::ESCAPE ? "escape"
            : sampledOutcome == CombatRuntimeSample::Outcome::VICTORY ? "victory" : "unsupported:" + reason;
        t_decisionLog->add("rollout_combat", encounter + " -> " + outcome);
        if (t_decisionLog->rollout)
            t_decisionLog->rollout->at("steps").push_back({{"floor", child.gc.floorNum}, {"screen", "BATTLE"},
                {"by", "CTM sample"}, {"result", encounter + " -> " + outcome
                    + (victory ? " (HP " + std::to_string(child.gc.curHp) + "/" + std::to_string(child.gc.maxHp) + ")" : "")}});
    }
    if (sampledOutcome == CombatRuntimeSample::Outcome::DEATH) {
        child.gc.outcome = sts::GameOutcome::PLAYER_LOSS;
        return sampledOutcome;
    }
    if (!victory) {
        ++continuation_.unsupportedCombats;
        ++continuation_.supportReasons[reason.empty() ? "unspecified" : reason];
        throw sts::search::OocSearchUnsupported(reason.empty() ? "unspecified" : reason);
    }
    if (victory && dependencies.stopAfterAct() > 0 && battleAct == dependencies.stopAfterAct()
            && battleRoom == sts::Room::BOSS && !firstA20Act3Boss)
        child.gc.outcome = sts::GameOutcome::PLAYER_VICTORY;
    child.path.update(child.gc);
    return sampledOutcome;
}
namespace {
sts::search::OocEndpoint endpointOf(const sts::GameContext &gc) {
    return {gc.curHp, gc.maxHp, gc.floorNum};
}
}
std::optional<sts::search::OocEndpoint> OocGameContextModel::endpoint(sts::search::OocStateId id) const {
    return endpointOf(state(id));
}
double OocGameContextModel::evaluateLeaf(sts::search::OocStateId id, std::mt19937_64 &rng) {
    bool terminal = false;
    sts::search::OocEndpoint endpoint;
    return evaluateLeafImpl(id, rng, terminal, endpoint);
}
sts::search::OocLeafEvaluation OocGameContextModel::evaluateLeafWithOutcome(
        sts::search::OocStateId id, std::mt19937_64 &rng) {
    bool terminal = false;
    sts::search::OocEndpoint endpoint;
    const double value = evaluateLeafImpl(id, rng, terminal, endpoint);
    return {value, terminal, endpoint};
}
std::optional<double> OocGameContextModel::screenLeafValue(const GameContext &gc, const PathHistory &path) {
#ifdef STS_LIVE_ADVISOR
    (void)gc; (void)path; throw std::runtime_error("screen leaf is unavailable in the live advisor");
#else
    if (!options.screenLeafNet && !options.screenLeafGbm) throw std::runtime_error("screen leaf requested without a loaded model");
    nlohmann::json contract;
    try { contract = screenLeafPublicContract(gc); }
    catch (const std::exception &) { ++continuation_.screenLeafFallbacks; return std::nullopt; }
    const auto &contents = contract.at("screenContents");
    if (options.screenLeafNet && !options.screenLeafNet->covers(contents.at("screen").get<std::string>())) {
        ++continuation_.screenLeafFallbacks; return std::nullopt;
    }
    std::vector<float> rich;
    if (options.screenLeafGbm) rich = richFeatureVec(gc, path);
    else {
        const std::string row = richRow(gc, path);
        rich.reserve(1017);
        for (const char *p = row.c_str(); *p;) {
            char *end = nullptr; rich.push_back(std::strtof(p, &end));
            if (end == p) throw std::runtime_error("screen leaf rich row parse");
            p = *end == ',' ? end + 1 : end;
        }
    }
    OocProfileScope inference(OocProfileBucket::LeafValue);
    ++continuation_.screenLeafEvaluations;
    const auto keys = contract.at("candidateKeys").get<std::vector<std::string>>();
    if (options.screenLeafGbm) {
        static const int goldIndex = richIdxMap().at("gold");
        const auto screenFeatures = screenGbmFeatures(contents, keys, rich.at(goldIndex));
        rich.insert(rich.end(), screenFeatures.begin(), screenFeatures.end());
        const double x2b = std::clamp(anchorValue(gc, path), 1e-7, 1 - 1e-7);
        const double margin = std::log(x2b / (1 - x2b)) + options.screenLeafGbm->residual(rich);
        return 1.0 / (1.0 + std::exp(-margin));
    }
    return options.screenLeafNet->predictFromRich(rich, contents, keys);
#endif
}
double OocGameContextModel::leafAnchorValue(const GameContext &gc, const PathHistory &path) const {
    const double x = anchorValue(gc, path);
    if (options.leafCalibration.empty() || gc.ascension < options.leafCalibrationMinAscension) return x;
    const auto &c = options.leafCalibration;
    const double z = std::clamp(x, 1e-7, 1 - 1e-7);
    return 1.0 / (1.0 + std::exp(-(c[std::clamp(gc.act, 1, 4) - 1] + c[4] * std::log(z / (1 - z)))));
}
double OocGameContextModel::anchorValue(const GameContext &gc, const PathHistory &path) const {
#ifndef STS_LIVE_ADVISOR
    if (options.screenLeafGbm && options.screenLeafGbm->hasAnchor()) {
        OocProfileScope predict(OocProfileBucket::LeafPredict);
        return options.screenLeafGbm->anchor(richFeatureVec(gc, path));
    }
    if (options.leafWinNet) {
        OocProfileScope predict(OocProfileBucket::LeafPredict);
        const double value = options.leafWinNet->predict(richFeatureVec(gc, path));
        if (!std::isfinite(value) || value < 0 || value > 1)
            throw std::runtime_error("OOC MCTS invalid leaf win model value");
        return value;
    }
    if (options.heart1ValueNet) {
        // Same record as the heart1 prior and the AZ-loop capture rows the value head was trained on.
        one_combat::heart1::Choice choice;
        bool encoded = false;
        if (gc.outcome == sts::GameOutcome::UNDECIDED && gc.screenState != sts::ScreenState::BATTLE) {
            try { encoded = one_combat::heart1::buildChoice(gc, choice); }
            catch (const std::exception &) {}
        }
        if (encoded) {
            OocProfileScope predict(OocProfileBucket::LeafPredict);
            const double logit = options.heart1ValueNet->forward(choice.record).value;
            if (!std::isfinite(logit)) throw std::runtime_error("OOC MCTS nonfinite heart1 leaf value");
            ++continuation_.heart1ValueLeafEvaluations;
            if (options.heart1ValueWeight < 1) {
                predict.stop();   // X2-B profiles itself
                const double w = options.heart1ValueWeight;
                const double x2b = std::clamp(dependencies.leafValue(gc, path), 1e-7, 1 - 1e-7);
                return 1.0 / (1.0 + std::exp(-((1 - w) * std::log(x2b / (1 - x2b)) + w * logit)));
            }
            return 1.0 / (1.0 + std::exp(-logit));
        }
        ++continuation_.heart1ValueLeafFallbacks;
    }
#endif
    return dependencies.leafValue(gc, path);
}
// `endpoint` receives the player state that was actually evaluated: the node
// itself, or the detached continuation where it stopped.
double OocGameContextModel::evaluateLeafImpl(sts::search::OocStateId id,
        std::mt19937_64 &rng, bool &terminal, sts::search::OocEndpoint &endpoint) {
#ifndef STS_LIVE_ADVISOR
    if (options.siblingCapture) {
        auto row = siblingLeafExtras(id);
        const double value = evaluateLeafObserved(id, rng, terminal, endpoint);
        if (row) {
            (*row)["value"] = value;
            (*row)["valueTerminal"] = terminal;
            (*row)["valueEndFloor"] = endpoint.floor;
            options.siblingCapture->write(*row);
        }
        return value;
    }
#endif
    return evaluateLeafObserved(id, rng, terminal, endpoint);
}
#ifndef STS_LIVE_ADVISOR
// Extra evaluations run in a forked child from the untouched pre-evaluation
// parent, so the scheduled leaf evaluation and the search are unchanged.
std::optional<nlohmann::json> OocGameContextModel::siblingLeafExtras(sts::search::OocStateId id) {
    auto &capture = *options.siblingCapture;
    if (id == 0 || capture.captured >= capture.maxLeaves) return std::nullopt;
    const auto parent = parents_.find(id);
    if (parent == parents_.end()) return std::nullopt;
    unsigned depth = 1;
    for (auto at = parent->second.first; at != 0; ++depth) {
        const auto up = parents_.find(at);
        if (up == parents_.end() || depth > capture.maxDepth) return std::nullopt;
        at = up->second.first;
    }
    if (depth > capture.maxDepth) return std::nullopt;
    const auto ordinal = capture.captured++;
    const auto &gc = state(id);
    const auto &from = state(parent->second.first);
    nlohmann::json row = {{"seed", capture.runSeed}, {"decision", capture.decisionIndex},
        {"searchSeed", capture.searchSeed}, {"ordinal", ordinal}, {"leaf", id},
        {"parent", parent->second.first}, {"action", parent->second.second}, {"depth", depth},
        {"parentScreen", int(from.screenState)}, {"parentFloor", from.floorNum},
        {"actionKey", candidate(parent->second.first, parent->second.second).key},
        {"screen", int(gc.screenState)}, {"act", gc.act}, {"floor", gc.floorNum},
        {"hp", gc.curHp}, {"maxHp", gc.maxHp}, {"gold", gc.gold},
        {"outcome", int(gc.outcome)}, {"boundary", isLeafBoundary(id)}};
    if (capture.commonSeeds) row["commonSeeds"] = true;
    if (capture.swkeyedRepeats) row["rolloutEstimator"] = "swkeyed";
    const auto policyBefore = captureOocPolicyThreadState();
    const unsigned seconds = 20 + 4 * (capture.repeats + 2 * capture.longRepeats) + 30 * capture.refereeRepeats
        + (capture.mono ? 30 + 2 * 40 * capture.monoRepeats : 0)
        + capture.vrRepeats * unsigned(capture.vrArms.size());
    try { row["extra"] = forkLeafReplay([&] {
        nlohmann::json out = nlohmann::json::object();
        const auto leafCombatsBefore = options.leafCombats;
        const bool refereeBefore = options.refereeRollout;
        const auto anchorStart = std::clock();
        try { out["x2b"] = anchorValue(gc, pathHistory(id)); }
        catch (const std::exception &e) { out["x2bError"] = e.what(); }
        out["anchorCpuSeconds"] = double(std::clock() - anchorStart) / CLOCKS_PER_SEC;
        try {
            nlohmann::json publicRecord;
            std::string reason;
            if (gc.outcome == sts::GameOutcome::UNDECIDED && one_combat::heart1::buildPublicLeafRecord(gc, publicRecord, &reason)) {
                out["record"] = std::move(publicRecord);
                out["recordSchema"] = "heart1-public-record-v2";
                out["recordPublicParityQualified"] = false;
                out["wingBootsCounter"] = one_combat::heart1::wingBootsCounter() ? 1 : 0;
            } else out["recordError"] = reason.empty() ? "terminal_or_battle" : reason;
        } catch (const std::exception &e) { out["recordError"] = e.what(); }
        if (capture.annotate) {
            try { out["annotation"] = capture.annotate(gc); }
            catch (const std::exception &e) { out["annotationError"] = e.what(); }
        }
        const auto evaluations = [&](const char *name, unsigned count, std::uint64_t kind) {
            auto &list = out[name] = nlohmann::json::array();
            for (unsigned r = 0; r < count; ++r) {
                restoreOocPolicyThreadState(policyBefore);
                // seed_seq keeps the low 32 bits of each value; ordinals stay far below this marker.
                const std::uint64_t leafKey = capture.commonSeeds ? 0xFFFFFFFFull : ordinal;
                std::seed_seq seq{capture.searchSeed, capture.decisionIndex, leafKey, kind, std::uint64_t(r)};
                std::mt19937_64 stream(seq);
                bool ended = false;
                sts::search::OocEndpoint end;
                refereeActEnd_.reset();
                try {
                    const double value = evaluateLeafUnobserved(id, stream, ended, end);
                    list.push_back({{"value", value}, {"terminal", ended}, {"endFloor", end.floor}});
                    // A rollout that ends before the act does is its own act-end value.
                    if (options.refereeRollout && !options.refereeActEndCalibration.empty())
                        list.back()["actEnd"] = refereeActEnd_.value_or(value);
                } catch (const std::exception &e) { list.push_back({{"error", e.what()}}); }
            }
        };
        const auto rolloutStart = std::clock();
        const auto heart1StepsBefore = continuation_.heart1LeafSteps;
        const auto heart1FallbacksBefore = continuation_.heart1LeafFallbacks;
        // STS_OOC_SIBLING_ROLLOUT=swkeyed: the label repeats use the §703 estimator (child process only).
        options.survivalWeightedRollout = options.keyedRolloutStreams = capture.swkeyedRepeats;
        evaluations("repeats", capture.repeats, 1);
        options.survivalWeightedRollout = options.keyedRolloutStreams = false;
        out["rolloutCpuSeconds"] = double(std::clock() - rolloutStart) / CLOCKS_PER_SEC;
        out["rolloutPolicy"] = options.heart1LeafPolicy ? "heart1" :
            options.uniformLeafPolicy ? "uniform" : options.priorLeafPolicy ? "prior" : "v4";
        out["heart1RolloutSteps"] = continuation_.heart1LeafSteps - heart1StepsBefore;
        out["heart1RolloutFallbacks"] = continuation_.heart1LeafFallbacks - heart1FallbacksBefore;
        // Issue #883 variance arms, all paired by repeat index r (kind 4); indep alone uses per-leaf seeds.
        if (!capture.vrArms.empty()) {
            auto &vr = out["vr"] = nlohmann::json::object();
            // Shuffled arm order per leaf, so warm caches favour no arm on average in the CPU comparison.
            auto order = capture.vrArms;
            std::seed_seq orderSeq{capture.searchSeed, capture.decisionIndex, std::uint64_t(ordinal), std::uint64_t(5)};
            std::mt19937_64 orderRng(orderSeq);
            std::shuffle(order.begin(), order.end(), orderRng);
            vr["order"] = order;
            for (const auto &arm : order) {
                options.survivalWeightedRollout = arm == "sw" || arm == "swkeyed";   // child process only
                options.keyedRolloutStreams = arm == "keyed" || arm == "swkeyed";
                const std::uint64_t leafKey = arm == "indep" ? ordinal : 0xFFFFFFFFull;
                auto &values = vr[arm]["values"] = nlohmann::json::array();
                auto &deaths = vr[arm]["terminal"] = nlohmann::json::array();
                const auto armStart = std::clock();
                for (unsigned r = 0; r < capture.vrRepeats; ++r) {
                    restoreOocPolicyThreadState(policyBefore);
                    std::seed_seq seq{capture.searchSeed, capture.decisionIndex, leafKey, std::uint64_t(4), std::uint64_t(r)};
                    std::mt19937_64 stream(seq);
                    bool ended = false;
                    sts::search::OocEndpoint end;
                    refereeActEnd_.reset();
                    try {
                        values.push_back(evaluateLeafUnobserved(id, stream, ended, end));
                        deaths.push_back(ended);
                    } catch (const std::exception &e) { values.push_back(nullptr); deaths.push_back(e.what()); }
                }
                vr[arm]["cpuSeconds"] = double(std::clock() - armStart) / CLOCKS_PER_SEC;
            }
            options.survivalWeightedRollout = options.keyedRolloutStreams = false;
        }
        if (capture.longRepeats) {
            options.leafCombats = 5;  // child process only
            evaluations("long5", capture.longRepeats, 2);
        }
        if (capture.refereeRepeats) {
            options.refereeRollout = true;  // child process only: play to the end of the game
            const auto refereeStart = std::clock();
            evaluations("referee", capture.refereeRepeats, 3);
            out["refereeCpuSeconds"] = double(std::clock() - refereeStart) / CLOCKS_PER_SEC;
        }
        if (capture.mono && gc.outcome == sts::GameOutcome::UNDECIDED) {
            // Child process only: the leaf's own snapshot is edited in place and restored after each variant.
            options.leafCombats = leafCombatsBefore;
            options.refereeRollout = refereeBefore;
            out["mono"] = monoVariants(id, policyBefore);
        }
        return out;
    }, int(seconds) * 1000, int(seconds), std::size_t(1) << 24); }
    catch (const std::exception &e) { row["extraError"] = e.what(); }
    return row;
}
// STS_OOC_SIBLING_MONO (issue #886), forked child only: paired variants of one leaf that differ only in current HP
// (within 1..maxHp) or in one upgraded card (the first upgradable copy of each card id). Each variant is checked
// against the leaf's rich features (only curHp or that card's u feature may change; Searing Blow may change none),
// scored with X2-B, the calibrated leaf anchor, heart1's value and monoRepeats rollouts on the repeats' streams, and
// restored exactly before the next one.
nlohmann::json OocGameContextModel::monoVariants(sts::search::OocStateId id, const OocPolicyThreadState &policyBefore) {
    const auto &capture = *options.siblingCapture;
    auto &snap = states.at(id);
    static const std::vector<std::string> names = [] {
        std::vector<std::string> n(richIdxMap().size());
        for (const auto &[name, index] : richIdxMap()) n.at(index) = name;
        return n;
    }();
    const auto baseState = replayStateString(snap.gc);
    const auto baseRich = richFeatureVec(snap.gc, snap.path);
    // Candidate metadata is cached per state and may depend on HP: variants recompute it, the leaf gets its own back.
    struct MetadataGuard {
        std::optional<Metadata> &slot; std::optional<Metadata> saved;
        ~MetadataGuard() { slot = std::move(saved); }
    } metadataGuard{snap.metadata, std::move(snap.metadata)};
    snap.metadata.reset();
    nlohmann::json out = {{"repeats", capture.monoRepeats}, {"act", snap.gc.act},
        {"boss", sts::monsterEncounterEnumNames[int(snap.gc.boss)]},
        {"redSkull", snap.gc.hasRelic(sts::RelicId::RED_SKULL)},
        {"meatOnTheBone", snap.gc.hasRelic(sts::RelicId::MEAT_ON_THE_BONE)},
        {"variants", nlohmann::json::array()}};
    const auto score = [&](nlohmann::json v) {
        snap.metadata.reset();
        const auto rich = richFeatureVec(snap.gc, snap.path);
        auto &diff = v["featureDiff"] = nlohmann::json::array();
        for (std::size_t i = 0; i < rich.size() && i < baseRich.size(); ++i)
            if (rich[i] != baseRich[i]) diff.push_back({names.at(i), baseRich[i], rich[i]});
        if (rich.size() != baseRich.size()) v["featureSizeError"] = true;
        try { v["x2b"] = anchorValue(snap.gc, snap.path); v["leafAnchor"] = leafAnchorValue(snap.gc, snap.path); }
        catch (const std::exception &e) { v["anchorError"] = e.what(); }
        if (capture.annotate) {
            try { v["heart1"] = capture.annotate(snap.gc).at("value"); }
            catch (const std::exception &e) { v["heart1Error"] = e.what(); }
        }
        const auto start = std::clock();
        auto &list = v["rollouts"] = nlohmann::json::array();
        for (unsigned r = 0; r < capture.monoRepeats; ++r) {
            restoreOocPolicyThreadState(policyBefore);
            // The repeats' seeds (kind 1): rollout r of every variant pairs with repeat r of the leaf.
            const std::uint64_t leafKey = capture.commonSeeds ? 0xFFFFFFFFull : capture.captured - 1;
            std::seed_seq seq{capture.searchSeed, capture.decisionIndex, leafKey, std::uint64_t(1), std::uint64_t(r)};
            std::mt19937_64 stream(seq);
            bool ended = false;
            sts::search::OocEndpoint end;
            try {
                const double value = evaluateLeafUnobserved(id, stream, ended, end);
                list.push_back({{"value", value}, {"terminal", ended}, {"endFloor", end.floor}, {"endHp", end.hp}});
            } catch (const std::exception &e) { list.push_back({{"error", e.what()}}); }
        }
        v["rolloutCpuSeconds"] = double(std::clock() - start) / CLOCKS_PER_SEC;
        out["variants"].push_back(std::move(v));
    };
    const auto restored = [&] {
        snap.metadata.reset();
        if (replayStateString(snap.gc) == baseState) return true;
        out["restoreError"] = true;
        return false;
    };
    score({{"kind", "base"}});
    if (!restored()) return out;
    const int hp = snap.gc.curHp;
    for (const int delta : {-24, -12, -6, -3, -1, 1, 3, 6, 12}) {
        if (hp + delta < 1 || hp + delta > snap.gc.maxHp) continue;
        snap.gc.curHp = hp + delta;
        score({{"kind", "hp"}, {"delta", delta}});
        snap.gc.curHp = hp;
        if (!restored()) return out;
    }
    std::set<int> seen;
    for (int i = 0; i < snap.gc.deck.size(); ++i) {
        const auto card = snap.gc.deck.cards[i];
        if (!card.canUpgrade() || !seen.insert(int(card.getId())).second) continue;
        const auto deck = snap.gc.deck;
        snap.gc.deck.upgrade(i);
        score({{"kind", "upgrade"}, {"card", sts::cardEnumStrings[int(card.getId())]}, {"cardId", int(card.getId())},
            {"deckIndex", i}, {"wasUpgraded", card.isUpgraded()}, {"bottled", snap.gc.deck.isCardBottled(i)},
            {"cardType", int(card.getType())}});
        snap.gc.deck = deck;
        if (!restored()) return out;
    }
    return out;
}
nlohmann::json OocGameContextModel::refereeRootActions(const std::vector<sts::search::OocActionId> &actions,
        unsigned n, std::uint64_t seed) {
    const auto policyBefore = captureOocPolicyThreadState();
    const unsigned seconds = 60 + 30 * unsigned(actions.size()) * n;
    try { return forkLeafReplay([&] {
        options.refereeRollout = true;  // child process only
        options.siblingCapture.reset();
        options.leafObserver = {};
        options.priorTracePath.clear();
        nlohmann::json out = {{"n", n}, {"actions", nlohmann::json::object()}};
        const auto start = std::clock();
        for (const auto action : actions) {
            auto &list = out["actions"][std::to_string(action)] = nlohmann::json::array();
            for (unsigned r = 0; r < n; ++r) {
                restoreOocPolicyThreadState(policyBefore);
                std::seed_seq seq{seed, std::uint64_t(r), std::uint64_t(4)};
                std::mt19937_64 stream(seq);
                refereeActEnd_.reset();
                try {
                    const auto child = sampleSuccessor(0, action, stream);
                    const auto e = evaluateLeafWithOutcome(child, stream);
                    list.push_back({{"value", e.value}, {"terminal", e.terminal},
                                    {"endFloor", e.endpoint ? e.endpoint->floor : -1}});
                    if (!options.refereeActEndCalibration.empty()) list.back()["actEnd"] = refereeActEnd_.value_or(e.value);
                } catch (const std::exception &failure) { list.push_back({{"error", failure.what()}}); }
            }
        }
        out["cpuSeconds"] = double(std::clock() - start) / CLOCKS_PER_SEC;
        return out;
    }, int(seconds) * 1000, int(seconds), std::size_t(1) << 24); }
    catch (const std::exception &e) { return nlohmann::json{{"error", e.what()}}; }
}
nlohmann::json OocGameContextModel::priceRootActions(unsigned n, std::uint64_t seed, unsigned top, bool actEndOnly) {
    if (options.refereeActEndCalibration.empty()) throw std::runtime_error("campfire price requires an act-end calibration");
    const auto policyBefore = captureOocPolicyThreadState();
    auto actions = legalActions(0);
    nlohmann::json out = {{"n", n}, {"legalActions", actions.size()}, {"actions", nlohmann::json::array()}};
    if (top > 0 && actions.size() > top) {
        std::stable_sort(actions.begin(), actions.end(), [](const auto &a, const auto &b) { return a.prior > b.prior; });
        actions.resize(top);
        out["top"] = top;
    }
    const auto start = std::clock();
    for (const auto &action : actions) {
        const auto &c = candidate(0, action.id);
        nlohmann::json row = {{"id", action.id}, {"prior", action.prior}, {"key", c.key},
            {"label", candidateLabel(state(0), c)}};
        // kind 5: the search's own leaf (rollout3 + calibrated X2-B); kind 6: to the act's end, act-end value.
        // With records, an act-end entry also names its start state (an index into "starts": a sampled successor,
        // so a stochastic action has several) and carries the public record at the act end ("endRecord").
        std::vector<std::string> startKeys;
        for (const bool referee : {false, true}) {
            if (!referee && actEndOnly) continue;
            options.refereeRollout = options.refereeStopAtActEnd = referee;
            auto &list = row[referee ? "actEnd" : "leaf"] = nlohmann::json::array();
            for (unsigned r = 0; r < n; ++r) {
                restoreOocPolicyThreadState(policyBefore);
                std::seed_seq seq{seed, std::uint64_t(r), std::uint64_t(referee ? 6 : 5)};
                std::mt19937_64 stream(seq);
                refereeActEnd_.reset();
                refereeActEndHp_.reset();
                refereeActEndRecord_.reset();
                try {
                    const auto child = sampleSuccessor(0, action.id, stream);
                    nlohmann::json start;
                    const bool records = referee && options.refereeActEndRecords;
                    const bool hasStart = records && heart1::buildPublicLeafRecord(state(child), start);
                    const auto e = evaluateLeafWithOutcome(child, stream);
                    list.push_back({{"value", e.value}, {"terminal", e.terminal},
                                    {"endFloor", e.endpoint ? e.endpoint->floor : -1}});
                    if (refereeActEndHp_) list.back()["hp"] = {refereeActEndHp_->first, refereeActEndHp_->second};
                    if (records) {
                        if (hasStart) {
                            const auto key = start.dump();
                            const auto at = std::find(startKeys.begin(), startKeys.end(), key);
                            list.back()["start"] = int(at - startKeys.begin());
                            if (at == startKeys.end()) {
                                startKeys.push_back(key);
                                row["starts"].push_back(std::move(start));
                            }
                        } else list.back()["start"] = nullptr;
                        if (refereeActEndRecord_) list.back()["endRecord"] = std::move(*refereeActEndRecord_);
                    }
                } catch (const std::exception &failure) { list.push_back({{"error", failure.what()}}); }
            }
        }
        out["actions"].push_back(std::move(row));
    }
    options.refereeRollout = options.refereeStopAtActEnd = false;
    out["cpuSeconds"] = double(std::clock() - start) / CLOCKS_PER_SEC;
    return out;
}
#endif
double OocGameContextModel::evaluateLeafObserved(sts::search::OocStateId id,
        std::mt19937_64 &rng, bool &terminal, sts::search::OocEndpoint &endpoint) {
    if (!options.leafObserver)
        return evaluateLeafUnobserved(id, rng, terminal, endpoint);
    const auto ordinal = ++leafCalls_;
    if (leafObservationCount_ >= options.leafCaptureLimit
            || (ordinal - 1) % options.leafCaptureStride != 0)
        return evaluateLeafUnobserved(id, rng, terminal, endpoint);
    ++leafObservationCount_;
#ifndef STS_LIVE_ADVISOR
    if (leafReplayMode && leafReplayMode->rootActive && ordinal == leafReplayOrdinal)
        replaySelectedLeaf(id, rng);
#endif
    const auto rngBefore = rng;
    const auto combatsBefore = combatSamples_;
    const auto stepsBefore = continuation_.projectionSteps;
    const auto observe = [&](std::optional<double> value, const std::string &error) {
        try {
            options.leafObserver({state(id), pathHistory(id), id, ordinal, rngBefore, rng,
                value, terminal, endpoint, combatSamples_ - combatsBefore,
                continuation_.projectionSteps - stepsBefore, error});
        } catch (const std::exception &failure) {
            if (observationError_.empty()) observationError_ = *failure.what()
                ? failure.what() : "OOC leaf observer failure";
        } catch (...) {
            if (observationError_.empty()) observationError_ = "unknown OOC leaf observer failure";
        }
    };
    double value;
    try {
#ifndef STS_LIVE_ADVISOR
        if (selectedStabilityLeaf(ordinal))
            value = stabilitySelectedLeaf(id, ordinal, rng, terminal, endpoint);
        else
#endif
        value = evaluateLeafUnobserved(id, rng, terminal, endpoint);
    } catch (const sts::search::OocSearchUnsupported &failure) {
        observe(std::nullopt, failure.what());
        throw;
    }
    observe(value, {});
    return value;
}

#ifndef STS_LIVE_ADVISOR
double OocGameContextModel::stabilitySelectedLeaf(sts::search::OocStateId id,
        std::uint64_t ordinal, std::mt19937_64 &rng, bool &terminal,
        sts::search::OocEndpoint &endpoint) {
    auto &mode = *leafStabilityMode;
    const auto &selected = *selectedStabilityLeaf(ordinal);
    for (const auto &prior : mode.leaves)
        if (prior.at("decisionIndex") == mode.decisionIndex && prior.at("ordinal") == ordinal)
            failStability("duplicate_scheduled_leaf");
    mode.leaves.push_back({{"decisionIndex", mode.decisionIndex}, {"ordinal", ordinal},
        {"stateId", id}, {"initialScreen", int(state(id).screenState)},
        {"initialTerminal", terminalValue(id).has_value()}, {"rootValidated", false},
        {"repetitions", ReplayJson::array()}, {"control", nullptr}, {"parent", nullptr}});
    auto &report = mode.leaves.back();
    try {
        if (state(id).screenState != sts::ScreenState::MAP_SCREEN || terminalValue(id))
            failStability("scheduled_leaf_is_not_nonterminal_map");
        if (id != selected.expectedStateId) failStability("scheduled_leaf_state_id_mismatch");
        report["input"] = oocLeafCandidateInput(state(id), pathHistory(id));
        if (report.at("input") != selected.expectedInput) failStability("scheduled_leaf_input_mismatch");
        const auto rngBefore = rng;
        const auto policyBefore = captureOocPolicyThreadState();
        const auto sourceBefore = replayStateString(state(id));
        const auto pathBefore = replayPathString(pathHistory(id));
        report["plannerRngBefore"] = replayRngString(rngBefore);
        report["stateFingerprint"] = replayFingerprint(sourceBefore);
        report["pathFingerprint"] = replayFingerprint(pathBefore);
        report["fingerprintAlgorithm"] = "fnv1a64-report-only; source checks compare full structured strings";
        report["keysEnabled"] = state(id).keysEnabled;
        report["restRoomResolved"] = state(id).restRoomResolved;
        report["callbackCustody"] = "fresh fork from same parent before every evaluation; not serialized";
        const auto evaluate = [&](std::mt19937_64 &stream, bool &ended, sts::search::OocEndpoint &end) {
            const auto combatsBefore = combatSamples_;
            const auto stepsBefore = continuation_.projectionSteps;
            std::optional<double> value;
            std::string error;
            try { value = evaluateLeafUnobserved(id, stream, ended, end); }
            catch (const std::exception &e) { error = e.what(); }
            catch (...) { error = "nonstandard_leaf_failure"; }
            return replayEvaluation(value, error, ended, end,
                combatSamples_ - combatsBefore, continuation_.projectionSteps - stepsBefore,
                stream, replayStateString(state(id)) == sourceBefore
                    && replayPathString(pathHistory(id)) == pathBefore);
        };
        const auto child = [&](std::mt19937_64 initial, const char *phase,
                std::optional<std::uint64_t> repeat, std::optional<std::uint64_t> seed) {
            // Reserve one complete existing 10-second child allowance. All
            // controls and repetitions share this single 30-second budget.
            const auto used = waitedChildCpuSeconds() - mode.childCpuStart;
            if (used > 20) failStability("cumulative_child_cpu_budget_exhausted");
            ReplayJson row = {{"decisionIndex", mode.decisionIndex}, {"ordinal", ordinal},
                {"stateId", id}, {"phase", phase},
                {"repeatIndex", repeat ? ReplayJson(*repeat) : ReplayJson(nullptr)},
                {"seed", seed ? ReplayJson(*seed) : ReplayJson(nullptr)},
                {"initialRng", replayRngString(initial)}};
            row["evaluation"] = forkLeafReplay([&] {
                restoreOocPolicyThreadState(policyBefore);
                bool ended = false;
                sts::search::OocEndpoint end;
                return evaluate(initial, ended, end);
            });
            row["cumulativeChildCpuSeconds"] = waitedChildCpuSeconds() - mode.childCpuStart;
            if (repeat) report["repetitions"].push_back(row);
            else report["control"] = row;
            if (mode.progress) mode.progress(row);
            if (row.at("cumulativeChildCpuSeconds").get<double>() > 30)
                failStability("cumulative_child_cpu_budget_exceeded");
            const auto checked = compareReplay(row.at("evaluation"), row.at("evaluation"));
            if (checked.at("status") != "PASS")
                failStability("child_" + checked.at("reason").get<std::string>());
        };
        child(rngBefore, "control", std::nullopt, std::nullopt);
        for (std::size_t repeat = 0; repeat < selected.repeatSeeds.size(); ++repeat)
            child(std::mt19937_64(selected.repeatSeeds[repeat]), "repetition", repeat,
                selected.repeatSeeds[repeat]);
        // No child ever mutates this process: keep the scheduled evaluation,
        // stream, backup, policy mutations and observation exactly as before.
        report["parent"] = evaluate(rng, terminal, endpoint);
        const auto compared = compareReplay(report.at("parent"), report.at("control").at("evaluation"));
        report["controlComparison"] = {{"status", compared.at("status")},
            {"reason", compared.at("reason")}, {"differentFields", compared.at("differentFields")}};
        if (compared.at("status") != "PASS")
            failStability("same_rng_control_" + compared.at("reason").get<std::string>());
        return report.at("parent").at("value").get<double>();
    } catch (const std::exception &error) { failStability(error.what()); }
}
[[noreturn]] void OocGameContextModel::replaySelectedLeaf(sts::search::OocStateId id,
        std::mt19937_64 &rng) {
    auto report = replayReport("INVALID", "replay_not_completed");
    report["stateId"] = id;
    report["initialScreen"] = int(state(id).screenState);
    report["initialTerminal"] = terminalValue(id).has_value();
    if (state(id).screenState != sts::ScreenState::MAP_SCREEN || terminalValue(id)) {
        report["status"] = "NOT_REACHED";
        report["reason"] = "scheduled_leaf_is_not_nonterminal_map";
        throw LeafReplayComplete{std::move(report)};
    }
    try {
        const auto rngBefore = rng;
        const auto policyBefore = captureOocPolicyThreadState();
        const auto sourceBefore = replayStateString(state(id));
        const auto pathBefore = replayPathString(pathHistory(id));
        report["plannerRngBefore"] = replayRngString(rngBefore);
        report["fingerprintAlgorithm"] = "fnv1a64-report-only; source checks compare full structured strings";
        report["stateFingerprint"] = replayFingerprint(sourceBefore);
        report["pathFingerprint"] = replayFingerprint(pathBefore);
        report["keysEnabled"] = state(id).keysEnabled;
        report["restRoomResolved"] = state(id).restRoomResolved;
        report["callbackCustody"] = "fork-inherited callable and captures; not serialized";
        const auto evaluate = [&](std::mt19937_64 &stream) {
            const auto combatsBefore = combatSamples_;
            const auto stepsBefore = continuation_.projectionSteps;
            bool terminal = false;
            sts::search::OocEndpoint endpoint;
            std::optional<double> value;
            std::string error;
            try { value = evaluateLeafUnobserved(id, stream, terminal, endpoint); }
            catch (const std::exception &e) { error = e.what(); }
            catch (...) { error = "nonstandard_leaf_failure"; }
            return replayEvaluation(value, error, terminal, endpoint,
                combatSamples_ - combatsBefore, continuation_.projectionSteps - stepsBefore,
                stream, replayStateString(state(id)) == sourceBefore
                    && replayPathString(pathHistory(id)) == pathBefore);
        };
        // Fork happens at the exact pre-evaluation boundary. Policy, callbacks,
        // model id/root context and caches are copied by process isolation.
        const auto child = forkLeafReplay([&] {
            restoreOocPolicyThreadState(policyBefore);
            auto replayRng = rngBefore;
            return evaluate(replayRng);
        });
        // Child was reaped before this ordinary scheduled teacher evaluation.
        const auto parent = evaluate(rng);
        const auto compared = compareReplay(parent, child);
        report.update(compared);
        report["stateId"] = id;
    } catch (const std::exception &error) {
        report["status"] = "INVALID";
        report["reason"] = error.what();
    }
    throw LeafReplayComplete{std::move(report)};
}
#endif

double OocGameContextModel::evaluateLeafUnobserved(sts::search::OocStateId id,
        std::mt19937_64 &rng, bool &terminal, sts::search::OocEndpoint &endpoint) {
    terminal = terminalValue(id).has_value();
    endpoint = endpointOf(state(id));
    OocProfileScope profile(OocProfileBucket::EvaluateLeaf);
    struct RolloutLog {
        OocDecisionLog *log = t_decisionLog;
        ~RolloutLog() { if (log) { log->inRollout = false; log->rollout = nullptr; } }
    } rolloutLog;
    if (t_decisionLog) {
        const auto &leaf = state(id);
        std::string start = terminal ? (leaf.outcome == sts::GameOutcome::PLAYER_LOSS ? "terminal: death" : "terminal: victory")
            : logScreen(leaf);
        if (!terminal && metadata(id).boundary) {
            std::string reason = "no candidates";
            if (leaf.screenState == sts::ScreenState::MAP_SCREEN) reason = v4DecisionSupported(leaf)
                ? "map candidates not unique" : "map step without a V4 decision (boss node)";
            else {
                const auto enumeration = sts::search::enumerateOocSemanticPrimitiveBindings(leaf);
                if (!enumeration.error.empty()) reason = enumeration.error;
            }
            start += " | not searchable: " + reason;
        }
        t_decisionLog->add("leaf_start", start);
        t_decisionLog->inRollout = true;
        if (!terminal && t_decisionLog->sampleRollouts.size() < t_decisionLog->sampleLimit) {
            t_decisionLog->sampleRollouts.push_back({{"leafStateId", id}, {"start", start},
                {"floor", leaf.floorNum}, {"hp", leaf.curHp}, {"maxHp", leaf.maxHp}, {"gold", leaf.gold},
                {"steps", nlohmann::json::array()}});
            t_decisionLog->rollout = &t_decisionLog->sampleRollouts.back();
        }
    }
    if (id != 0 && state(id).screenState == sts::ScreenState::MAP_SCREEN
            && options.stopAtMapCheckpoint)
        return leafValue(id);
    if (!options.checkpointLeaves && !options.sampleNoncombat) return leafValue(id);
    auto child = Snapshot{detachedCopy(state(id)), states.at(id).path, {}};
    struct EndpointOnExit {
        const GameContext &gc; sts::search::OocEndpoint &out;
        ~EndpointOnExit() { out = endpointOf(gc); }
    } endpointOnExit{child.gc, endpoint};
    // Event-keyed streams (#883 research): each rollout event takes a fresh stream keyed by its public position, so
    // keys are unique within one trajectory and every event still gets independent uniforms.
    std::mt19937_64 keyedStream;
    std::map<std::array<int, 4>, int> keyedOccurrences;
    const std::uint64_t keyedBase = options.keyedRolloutStreams ? rng() : 0;
    const auto streamFor = [&](int kind) -> std::mt19937_64 & {
        if (!options.keyedRolloutStreams) return rng;
        const std::array<int, 4> key{child.gc.act, child.gc.floorNum, int(child.gc.screenState), kind};
        const int occurrence = keyedOccurrences[key]++;
        std::seed_seq seq{std::uint32_t(keyedBase), std::uint32_t(keyedBase >> 32), std::uint32_t(key[0]),
            std::uint32_t(key[1]), std::uint32_t(key[2]), std::uint32_t(key[3]), std::uint32_t(occurrence)};
        keyedStream.seed(seq);
        return keyedStream;
    };
    // Survival-weighted rollouts (#883 research) scale the value by the product of CTM survival probabilities.
    double survivalWeight = 1;
    struct WeightScope {
        double *&slot; double *saved;
        ~WeightScope() { slot = saved; }
    } weightScope{rolloutSurvivalWeight_, rolloutSurvivalWeight_};
    rolloutSurvivalWeight_ = options.survivalWeightedRollout ? &survivalWeight : nullptr;
    if (options.sampleNoncombat) {
        auto &start = streamFor(1);
        sampleNoncombatFuture(child.gc, start);
        if (id == 0 && dependencies.sampleHiddenCounters)
            dependencies.sampleHiddenCounters(child.gc, start);
    }
    if (!options.checkpointLeaves) {
        if (child.gc.outcome == sts::GameOutcome::PLAYER_LOSS) { terminal = true; return 0; }
        if (child.gc.outcome == sts::GameOutcome::PLAYER_VICTORY) {
            terminal = true;
            return sts::search::runGoalVictory(child.gc, options.collectKeys, dependencies.stopAfterAct()) ? 1 : 0;
        }
        return options.bossLeaf ? bossLeafValue(child.gc)
            : leafAnchorValue(child.gc, child.path);
    }
#ifndef STS_LIVE_ADVISOR
    ImaginedScope scope;
    t_curPath=&child.path;
#endif
    if (child.gc.screenState == sts::ScreenState::BATTLE) ++continuation_.battleLeaves;
    else if (child.gc.screenState == sts::ScreenState::MAP_SCREEN) ++continuation_.mapLeaves;
    else ++continuation_.pendingLeaves;
    // A boss rollout spans up to a whole act of decisions. Its target is the
    // next boss after the searched decision, so a leaf the tree already played
    // past that boss scores 1 instead of rolling on to a later boss.
    // A referee rollout plays the rest of the game.
    const int maxSteps = options.bossRollout ? 8192 : options.refereeRollout ? 16384 : options.leafCombats ? 1024 : 256;
    const int targetBosses = bossesCleared(state(0)) + 1;
    unsigned additionalCombats = 0;
    const auto checkpoint = [&]() -> std::optional<double> {
        child.path.update(child.gc);
        if (child.gc.outcome == sts::GameOutcome::PLAYER_LOSS) { terminal = true; return 0; }
        if (child.gc.outcome == sts::GameOutcome::PLAYER_VICTORY) {
            terminal = true;
            return sts::search::runGoalVictory(child.gc, options.collectKeys, dependencies.stopAfterAct()) ? 1 : 0;
        }
        if (options.refereeRollout && !options.refereeActEndCalibration.empty() && !refereeActEnd_
                && child.gc.screenState == sts::ScreenState::MAP_SCREEN && child.gc.act > state(0).act) {
            const auto &cal = options.refereeActEndCalibration;
            const double z = std::clamp(dependencies.leafValue(child.gc, child.path), 1e-7, 1 - 1e-7);
            refereeActEnd_ = 1.0 / (1.0 + std::exp(-(cal[std::clamp(child.gc.act, 1, 4) - 1] + cal[4] * std::log(z / (1 - z)))));
            refereeActEndHp_ = std::pair{child.gc.curHp, child.gc.maxHp};
#ifndef STS_LIVE_ADVISOR
            if (options.refereeActEndRecords) {
                nlohmann::json record;
                refereeActEndRecord_ = heart1::buildPublicLeafRecord(child.gc, record) ? record : nlohmann::json();
            }
#endif
            if (options.refereeStopAtActEnd) return refereeActEnd_;
        }
        if (options.bossRollout)
            return bossesCleared(child.gc) >= targetBosses ? std::optional<double>(1.0) : std::nullopt;
        if (options.screenLeaf && child.gc.screenState != sts::ScreenState::BATTLE
                && child.gc.screenState != sts::ScreenState::MAP_SCREEN)
            if (const auto value = screenLeafValue(child.gc, child.path)) return value;
        // Direct probe: value the first non-combat state without a playout.
        if (((options.directLeaf || options.screenLeaf) && child.gc.screenState != sts::ScreenState::BATTLE)
                || (child.gc.screenState == sts::ScreenState::MAP_SCREEN
                && ((!options.refereeRollout && additionalCombats >= options.leafCombats)
                    || options.stopAtMapCheckpoint))) {
            if (options.constantLeaf) return 0.5;
            if (options.bossLeaf) return bossLeafValue(child.gc);
            OocProfileScope inference(OocProfileBucket::LeafValue);
            return leafAnchorValue(child.gc, child.path);
        }
        return std::nullopt;
    };
    const int startFloor = child.gc.floorNum;
    const auto loggedCheckpoint = [&]() -> std::optional<double> {
        const auto value = checkpoint();
        if (value && t_decisionLog) {
            std::string end = child.gc.outcome == sts::GameOutcome::PLAYER_LOSS ? "death"
                : child.gc.outcome == sts::GameOutcome::PLAYER_VICTORY ? "victory"
                : "value model at " + logScreen(child.gc);
            t_decisionLog->add("rollout_end", end + " | after " + std::to_string(additionalCombats) + " rollout combats");
            t_decisionLog->add("rollout_floors_advanced", std::to_string(child.gc.floorNum - startFloor));
            if (t_decisionLog->rollout) {
                (*t_decisionLog->rollout)["end"] = end;
                (*t_decisionLog->rollout)["value"] = *value;
                (*t_decisionLog->rollout)["endFloor"] = child.gc.floorNum;
            }
        }
        return value;
    };
    const double value = boundedContinuation(maxSteps,loggedCheckpoint,[&] {
        ++continuation_.projectionSteps;
        auto &rng = streamFor(child.gc.screenState == sts::ScreenState::BATTLE ? 2 : 3);
        if (child.gc.screenState == sts::ScreenState::BATTLE) {
            try { resolveCombat(child,rng); }
            catch (const sts::search::OocSearchUnsupported &) {
                // The CTM stack cannot price an active Lizard Tail at some boundaries
                // (Fairy Potion, Entropic Brew); whole-act boss rollouts reach them
                // in nearly every search. Play this rollout on with the tail spent.
                constexpr auto tail = sts::RelicId::LIZARD_TAIL;
                if (!options.bossRollout || !child.gc.relics.has(tail)
                        || child.gc.relics.getRelicValue(tail) != 1) throw;
                child.gc.relics.getRelicValueRef(tail) = 0;
                ++continuation_.supportReasons["bossrollout_lizard_spent"];
                resolveCombat(child,rng);
            }
            ++additionalCombats;
        }
        else {
            if (options.sampleNoncombat) sampleNoncombatFuture(child.gc, rng);
            bool applied = false;
            if (options.priorLeafPolicy || options.heart1LeafPolicy) {
                const std::string screen = t_decisionLog ? logScreen(child.gc) : std::string{};
                if (options.treeRules && oocTreeRuleStep(child.gc)) applied = true;
                else
                if (v4DecisionSupported(child.gc)
                        || (options.heart1LeafPolicy && options.heart1Coverage
                            && (heart1FullScreen(child.gc) || options.heart1LeafSelects))) {
                    const auto actions = v4CandidateActions(child.gc);
                    std::set<std::uint32_t> ids;
                    bool unique = !actions.empty();
                    for (auto action : actions) if (!ids.insert(action.bits).second) unique = false;
                    if (unique) {
                        std::optional<std::vector<double>> logits;
                        if (options.heart1LeafPolicy) {
                            logits = dependencies.heart1PolicyLogits(child.gc, actions, &continuation_.heart1LeafReasons);
                            if (!logits) ++continuation_.heart1LeafFallbacks;
                        } else logits = dependencies.policyLogits(child.gc, child.path, actions);
                        if (logits) {
                            if (logits->size() != actions.size())
                                throw std::runtime_error("OOC MCTS rollout policy-logit count mismatch");
                            if (!std::all_of(logits->begin(), logits->end(), [](double x) { return std::isfinite(x); }))
                                throw std::runtime_error("OOC MCTS nonfinite rollout policy logit");
                            const auto best = std::max_element(logits->begin(), logits->end()) - logits->begin();
                            actions[best].execute(child.gc); applied = true;
                            if (options.heart1LeafPolicy) ++continuation_.heart1LeafSteps;
                            else ++continuation_.priorLeafSteps;
                        }
                    }
                }
                if (applied && t_decisionLog) t_decisionLog->add("rollout_step", screen
                    + (options.heart1LeafPolicy ? " | heart1 leaf policy/rule" : " | prior leaf policy"));
            }
            if (!applied && options.uniformLeafPolicy && v4DecisionSupported(child.gc)) {
                const auto actions = v4CandidateActions(child.gc);
                std::set<std::uint32_t> ids;
                bool unique = !actions.empty();
                for (auto action : actions) if (!ids.insert(action.bits).second) unique = false;
                if (unique) {
                    const auto selected = std::uniform_int_distribution<std::size_t>(0, actions.size()-1)(rng);
                    actions[selected].execute(child.gc); applied = true;
                }
            }
            if (!applied) {
                if (!dependencies.continuationStep)
                    throw sts::search::OocSearchUnsupported("missing_continuation_step");
                // Resampled queues are public samples; skip the fallback's
                // encounter mixture there (ADR-0028).
                std::optional<NativeOocResampledQueueScope> resampled;
                if (options.sampleNoncombat) resampled.emplace();
                std::optional<NativeOocGreedyShopScope> greedyShop;
                if (options.greedyRolloutShop) greedyShop.emplace();
                std::optional<LogSnapshot> before;
                std::string screen;
                if (t_decisionLog) { before.emplace(child.gc); screen = logScreen(child.gc); }
                if (options.heart1LeafPolicy)
                    ++continuation_.heart1LeafReasons["chain:screen" + std::to_string(static_cast<int>(child.gc.screenState))];
                dependencies.continuationStep(child.gc, child.path, rng);
                if (t_decisionLog) {
                    const auto [detail, kinds] = logDiff(*before, LogSnapshot(child.gc));
#ifndef STS_LIVE_ADVISOR
                    const std::string handler = lastOocChainHandler();
#else
                    const std::string handler = "advisor";
#endif
                    t_decisionLog->add("rollout_step", screen + " | " + handler + " | " + kinds);
                    if (t_decisionLog->rollout)
                        t_decisionLog->rollout->at("steps").push_back({{"floor", before->floor},
                            {"screen", screen}, {"by", handler}, {"result", detail}});
                }
            } else if (t_decisionLog && options.uniformLeafPolicy) {
                t_decisionLog->add("rollout_step", logScreen(child.gc) + " | uniform leaf policy");
            }
        }
    });
    return survivalWeight * value;
}

}

namespace one_combat {
sts::search::OocMctsResult searchWithSoleRootShortcut(sts::search::OocGenerativeModel &model,
    const sts::search::OocMctsConfig &config, std::optional<sts::search::OocActionId> soleAction,
    std::uint64_t simulations) {
    if (!config.observeRootLock && config.rootCheckpointSimulations.empty()
        && config.maxDepth && soleAction) {
        sts::search::OocMctsResult result;
        result.selectedAction = soleAction;
        result.rootActions.push_back({*soleAction, 1.0, 0, 0.0});
        result.metrics.trivialRootBypasses = 1;
        return result;
    }
    return sts::search::OocMctsPlanner(config).search(model, 0, simulations);
}
// The value-level A/B's arm M (stage-0 fit, rounded to four decimals): ADR-0057.
const std::vector<double> &a20LeafCalibration() {
    static const std::vector<double> values{-2.5384, -2.9227, -3.6523, -3.6334, 1.0535};
    return values;
}
}
