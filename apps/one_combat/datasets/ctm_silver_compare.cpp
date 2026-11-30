// CTM vs low-sim Silver comparison (ctmsilvercomparegen), CTM teacher A20 selftest and the legacy teacher schema compatibility selftest.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

// The legacy signed combat label deliberately excludes escape. The A20
// transition comparison accepts its separate RAW ESCAPE outcome, but only when
// that is the sole label rejection and the completed surviving boundary is valid.
bool ctmTeacherA20ValidEscape(const std::string &reason, int won, int terminalHp,
                                    const std::optional<one_combat::CombatTransitionPersistentState> &raw,
                                    int rawCaptureCount) {
    return reason == "escape" && won == 1 && terminalHp > 0 && rawCaptureCount == 1
        && raw && raw->smokeBombUsed && raw->curHp > 0 && raw->maxHp >= raw->curHp;
}

namespace { void ctmTeacherA20SelfTest(); }



int teacherSchemaCompatibilitySelfTest() {
    ctmTeacherA20SelfTest();
    for (const auto &[name, value] : std::vector<std::pair<const char *, const char *>>{
             {"STS_FAIR", "1"}, {"STS_SEARCHER3", "0"}, {"STS_SILVER_SEARCH", "1"},
             {"STS_SILVER_EXACT_ROOT_BUDGETS", "1"}, {"STS_SILVER_REUSE_CAP_MODE", "allocated"},
             {"STS_SILVER_ADAPTIVE", "0"}, {"STS_SILVER_VNET_LEAF_DIRECT", "0"}})
        setenv(name, value, 1);

    search::installNativeSilverBackend();
    const std::filesystem::path stem = std::filesystem::temp_directory_path()
        / ("sts_legacy_teacher_compat_" + trainingExecutableGitSha()
           + "_" + std::to_string(search::nativeSilverReuseCap()));
    const std::filesystem::path teacherPath = stem.string() + ".json";
    const std::filesystem::path wholePath = stem.string() + ".whole.csv";
    const std::filesystem::path evalPath = stem.string() + ".eval.csv";
    const auto cleanup = [&] {
        for (const auto &path : {teacherPath, wholePath, evalPath,
                                 std::filesystem::path(wholePath.string() + ".provenance.json"),
                                 std::filesystem::path(evalPath.string() + ".provenance.json")}) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    };
    try {
        const std::string leafPath = "models/silver_leaf_m10_10k.txt";
        const nlohmann::json teacher = {
            {"teacher_id", "legacy-schema-compat"},
            {"git_sha", trainingExecutableGitSha()},
            {"executable_sha256", fileSha256(g_mainBinaryPath)},
            {"combat_backend", "native_silver"},
            {"rng_regime", "project_fair"},
            {"search_configuration", {
                {"simulation_budgets", {10000}}, {"exploration_parameter", 25.0},
                {"exploration_parameter_chance", 25.0}, {"chance_widening_c", 3.7028},
                {"chance_widening_alpha", 0.52389}, {"end_turn_widening_c", 3.7028},
                {"end_turn_widening_alpha", 0.52389}, {"reuse_cap_mode", "allocated"},
                {"reuse_cap", 32768}, {"sequential_halving", false}, {"pruning", false},
                {"learned_visit_puct", false}, {"direct_learned_leaf", false}, {"adaptive", false},
            }},
            {"environment", {
                {"STS_FAIR", "1"}, {"STS_SEARCHER3", "0"}, {"STS_SILVER_SEARCH", "1"},
                {"STS_SILVER_EXACT_ROOT_BUDGETS", "1"}, {"STS_SILVER_REUSE_CAP_MODE", "allocated"},
                {"STS_SILVER_ADAPTIVE", "0"}, {"STS_SILVER_VNET_LEAF_DIRECT", "0"},
            }},
            {"model_artifacts", {{{"role", "combat_value_or_leaf"},
                                   {"path", leafPath}, {"sha256", fileSha256(leafPath)}}}},
        };
        std::ofstream out(teacherPath);
        if (!out) throw std::runtime_error("teacher compatibility: cannot create fixture");
        out << teacher.dump(2) << '\n';
        out.close();
        wholeCombatGen(0, 10000, 0, wholePath.string(), 0, teacherPath.string());
        combatEvalGen(0, 10000, 0, evalPath.string(), 0, teacherPath.string(), "");
    } catch (...) {
        cleanup();
        throw;
    }
    cleanup();
    std::cout << "legacy teacher schema compatibility: wholecombatgen and combatevalgen without RUNOUT accepted\n";
    return 0;
}

namespace {
class PlannerSeedScope {
public:
    explicit PlannerSeedScope(std::optional<std::uint64_t> seed) {
        search::g_nativeSilverPlannerSeedOverride = seed;
    }
    ~PlannerSeedScope() { search::g_nativeSilverPlannerSeedOverride.reset(); }
};

} // namespace

// CTM vs low-sim Silver as combat-outcome forecasters (research comparison).
// Replays every real fight of each exact-10k source trajectory. At each fight
// entry it scores the production CTM stack (survival and winning-HP expectation,
// CPU per forecast and per sample) and replays the fight under fixed Silver arms.
// "control" keeps the source hidden future and must reproduce the source fight;
// every other arm redraws the six combat RNG streams the battle carries (counters
// kept), as a planner resolving a hypothetical fight would. Replicate k uses the
// same redraw and planner seed in every arm. The root prior is off for the source
// and the 10k arms and on for the prior arms (thread override).
namespace {
std::uint64_t ctmSilverMix(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
std::uint64_t ctmSilverReplicateSeed(std::uint64_t sourceSeed, int fightIdx, int k, std::uint64_t salt) {
    return ctmSilverMix(ctmSilverMix(sourceSeed ^ salt) ^ (static_cast<std::uint64_t>(fightIdx) << 16)
                        ^ static_cast<std::uint64_t>(k));
}
void ctmSilverRedrawCombatFuture(GameContext &gc, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    for (auto stream : {&gc.aiRng, &gc.cardRandomRng, &gc.miscRng, &gc.monsterHpRng,
                        &gc.potionRng, &gc.shuffleRng}) {
        const auto counter = stream->counter;
        *stream = sts::Random(rng());
        stream->counter = counter;
    }
}
// BattleContext::init reseeds four ordinary streams from gc.seed + floor.
// Changing only the six GC streams does not redraw those initialized futures.
// Keep native four-stream correlation; this A20-only kernel also handles the
// Colosseum continuation, which uses the copied GC streams instead.
void ctmTeacherA20RedrawCombatFuture(GameContext &gc, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    gc.seed = rng();
    for (auto stream : {&gc.aiRng, &gc.cardRandomRng, &gc.miscRng, &gc.monsterHpRng,
                        &gc.potionRng, &gc.shuffleRng}) {
        const auto counter = stream->counter;
        *stream = sts::Random(rng());
        stream->counter = counter;
    }
}
struct RootPriorScope {
    explicit RootPriorScope(bool on) { search::g_nativeSilverRootPriorOverride = on; }
    ~RootPriorScope() { search::g_nativeSilverRootPriorOverride.reset(); }
};
struct TreePriorScope {
    explicit TreePriorScope(int minVisits) {
        if (minVisits > 0) search::g_nativeSilverTreePriorOverride = minVisits;
    }
    ~TreePriorScope() { search::g_nativeSilverTreePriorOverride.reset(); }
};
// treeMinVisits > 0 adds the §452 tree prior (needs prior = true).
// priorModel (non-empty) scores this arm's prior with that policy model instead
// of the STS_SILVER_ROOT_PRIOR one (Silver AZ MLP armset).
// rollout (rollout479 armset): leaf rollout options for this arm's replays only; the source run
// and the control keep the production rollouts.
struct CtmSilverArm { std::string name; int budget; bool prior; bool redraw; int replicates; int treeMinVisits = 0;
                      std::string priorModel; bool finalFightLeaf = false;
                      search::SilverSearcher::RolloutConfig rollout = {}; std::string cardTable;
                      std::string rootTableModel;
                      std::optional<search::NativeSilverSearchParams> params;
                      int maxBackup = 0;      // maxbackup armset: SilverSearcher::maxBackupMinVisits
                      bool leafHead = false; };  // leafhead armset: this arm's leaves use the armset's head
struct RolloutScope {
    explicit RolloutScope(const search::SilverSearcher::RolloutConfig &config) {
        search::g_nativeSilverRolloutOverride = config;
    }
    ~RolloutScope() { search::g_nativeSilverRolloutOverride.reset(); }
};
// maxbackup armset: this arm's max-backup threshold (0 = mean backups).
struct MaxBackupScope {
    explicit MaxBackupScope(int m) { search::g_nativeSilverMaxBackupOverride = m; }
    ~MaxBackupScope() { search::g_nativeSilverMaxBackupOverride.reset(); }
};
// leafhead armset: this arm's leaf head.
struct LeafHeadScope {
    explicit LeafHeadScope(const search::SilverSearcher::LeafHead &h) { search::g_nativeSilverLeafHeadOverride = h; }
    ~LeafHeadScope() { search::g_nativeSilverLeafHeadOverride.reset(); }
};
// widen518: this arm's Silver search constants (chance widening per category).
struct SearchParamsScope {
    explicit SearchParamsScope(const search::NativeSilverSearchParams &p) { search::g_nativeSilverSearchParamOverride = p; }
    ~SearchParamsScope() { search::g_nativeSilverSearchParamOverride.reset(); }
};
// roottable armset: this arm's replays build a per-root rollout card table with this model.
struct RolloutRootTableScope {
    explicit RolloutRootTableScope(const search::CombatValueNet *net) {
        search::g_nativeSilverRolloutRootTableOverride = net;
    }
    ~RolloutRootTableScope() { search::g_nativeSilverRolloutRootTableOverride = nullptr; }
};
struct FinalFightLeafScope {
    explicit FinalFightLeafScope(bool on) { search::g_nativeSilverFinalFightLeafOverride = on; }
    ~FinalFightLeafScope() { search::g_nativeSilverFinalFightLeafOverride.reset(); }
};
// rootregret armset (per-root Silver search-parameter pilot): during the base2500 replay, every
// probed multi-action root is searched again from a fresh tree, independent of the replay's own
// randomness: twice at 20,000 simulations with the base constants as the
// reference, and kRootRegretReps times per candidate arm (shared planner seeds per replicate, so arms
// are paired). Every search copies the replay searcher's settings (leaf weights, gen-6 root and tree
// prior, rollouts) and changes only the constants and the budget. One JSONL row per probed root.
constexpr int kRootRegretReps = 4;
struct RootRegretArm { std::string name; int budget; int reps; search::NativeSilverSearchParams params; };
std::vector<RootRegretArm> rootRegretArms() {
    const search::NativeSilverSearchParams base;
    auto endWide = base; endWide.endTurnWideningC = 2 * base.endTurnWideningC;
    auto otherNarrow = base; otherNarrow.chanceWideningC = 2.0; otherNarrow.chanceWideningAlpha = 0.5;
    auto c12 = base; c12.exploration = c12.explorationChance = 12.5;
    auto c50 = base; c50.exploration = c50.explorationChance = 50.0;
    return {{"base2500", 2500, kRootRegretReps, base}, {"endwide2500", 2500, kRootRegretReps, endWide},
            {"othernarrow2500", 2500, kRootRegretReps, otherNarrow}, {"c12_2500", 2500, kRootRegretReps, c12},
            {"c50_2500", 2500, kRootRegretReps, c50}, {"base10000", 10000, 2, base}};
}
struct RootRegretProbe {
    std::ostream *out = nullptr;
    std::string stateId;
    std::uint64_t sourceSeed = 0;
    int fightIdx = 0, act = 0, floor = 0, every = 1, refSims = 20000;
    std::string roomClass, encounter;
    long long probed = 0, observed = 0;
    double cpuSeconds = 0;

    static nlohmann::json edgesJson(const search::SilverSearcher &s) {
        nlohmann::json edges = nlohmann::json::array();
        for (const auto &e : s.rootNode().edges) {
            const bool hasQ = e.node && e.node->simulationCount > 0;
            edges.push_back({e.action.bits, e.visitCount,
                             hasQ ? nlohmann::json(e.node->evaluationSum / e.node->simulationCount) : nlohmann::json(nullptr)});
        }
        return edges;
    }
    void observe(const search::NativeSilverRootView &view) {
        const auto &src = view.searcher;
        if (view.skipped || src.rootNode().edges.size() < 2) return;
        ++observed;
        const std::uint64_t rootKey = ctmSilverReplicateSeed(sourceSeed, fightIdx, view.decision, 0x5007E6);
        if (every > 1 && rootKey % static_cast<std::uint64_t>(every) != 0) return;
        const auto t0 = vwinThreadCpuNanos();
        const auto &state = src.rootSearchState();
        const auto run = [&](const search::NativeSilverSearchParams &p, int budget, std::uint64_t planner) {
            BattleContext root = state;
            root.seed = planner;   // SilverSearcher seeds its rollouts from root.seed
            search::seedSearchRng(root, search::nativeSilverBattleSeed(root));
            auto s = std::make_unique<search::SilverSearcher>(root, src.searchContext());
            s->evalWeights = src.evalWeights;
            s->explorationParameter = p.exploration;
            s->explorationParameterChance = p.explorationChance;
            s->chanceWideningC = p.chanceWideningC;
            s->chanceWideningAlpha = p.chanceWideningAlpha;
            s->endTurnWideningC = p.endTurnWideningC;
            s->endTurnWideningAlpha = p.endTurnWideningAlpha;
            s->rolloutConfig = src.rolloutConfig;
            if (src.rolloutConfig.cardTable && src.rolloutConfig.cardTable == src.rootCardTable.data()) {
                s->rootCardTable = src.rootCardTable;
                s->rolloutConfig.cardTable = s->rootCardTable.data();
            }
            if (!src.rootPrior.empty()) {
                s->rootPrior = search::nativeSilverRootPrior(*s);
                s->rootPriorWeight = s->rootPrior.empty() ? 0 : src.rootPriorWeight;
            }
            s->rootPriorBonus = src.rootPriorBonus;
            s->nodePrior = src.nodePrior;
            s->rolloutPrior = src.rolloutPrior;
            s->treePriorMinVisits = src.treePriorMinVisits;
            if (s->prepareRootActions() != src.rootNode().edges.size())
                throw std::runtime_error("rootregret: probe root has a different action count");
            s->search(budget);
            return s;
        };
        const search::NativeSilverSearchParams base;
        nlohmann::json refs = nlohmann::json::array();
        for (int r = 0; r < 2; ++r) refs.push_back(edgesJson(*run(base, refSims, silver_synth::key(rootKey, 0xEEF, r))));
        nlohmann::json arms = nlohmann::json::object();
        for (const auto &arm : rootRegretArms()) {
            nlohmann::json picks = nlohmann::json::array();
            for (int k = 0; k < arm.reps; ++k) {
                const auto s = run(arm.params, arm.budget, silver_synth::key(rootKey, 0xA12, k));
                const auto best = s->bestAction();
                int idx = -1, visits = 0;
                const auto &edges = s->rootNode().edges;
                for (int e = 0; e < static_cast<int>(edges.size()); ++e)
                    if (edges[e].action.bits == best.bits) { idx = e; visits = edges[e].visitCount; }
                picks.push_back({idx, best.bits, visits});
            }
            arms[arm.name] = picks;
        }
        const double cpu = double(vwinThreadCpuNanos() - t0) / 1e9;
        cpuSeconds += cpu;
        *out << nlohmann::json{
            {"stateId", stateId}, {"sourceSeed", sourceSeed}, {"fightIdx", fightIdx}, {"decision", view.decision},
            {"act", act}, {"floor", floor}, {"roomClass", roomClass}, {"encounter", encounter},
            {"turn", view.live.turn}, {"hp", view.live.player.curHp}, {"maxHp", view.live.player.maxHp},
            {"block", view.live.player.block}, {"energy", view.live.player.energy},
            {"handSize", view.live.cards.cardsInHand}, {"monstersAlive", view.live.monsters.monstersAlive},
            {"inputState", static_cast<int>(view.live.inputState)},
            {"nEdges", src.rootNode().edges.size()}, {"inheritedVisits", view.inheritedVisits},
            {"replayChosen", view.chosen.bits}, {"refSims", refSims}, {"ref", refs}, {"arms", arms},
            {"cpuSeconds", cpu}}.dump() << '\n';
        ++probed;
    }
};
// A20 uses explicit scoped settings; never inherit a preceding research arm's
// budget, planner seed or tree prior, and restore every override on exceptions.
struct CtmTeacherA20Scope {
    decltype(search::g_nativeSilverRootPriorOverride) root = search::g_nativeSilverRootPriorOverride;
    decltype(search::g_nativeSilverTreePriorOverride) tree = search::g_nativeSilverTreePriorOverride;
    decltype(search::g_nativeSilverPlannerSeedOverride) planner = search::g_nativeSilverPlannerSeedOverride;
    decltype(search::g_nativeSilverBudgetOverride) budget = search::g_nativeSilverBudgetOverride;
    decltype(search::g_nativeSilverSearchParamOverride) params = search::g_nativeSilverSearchParamOverride;
    const search::CombatValueNet *net = search::g_nativeSilverPriorNetOverride;
    bool bonusOff = search::g_nativeSilverRootPriorBonusOff;
    CtmTeacherA20Scope(bool prior, int minVisits, const search::CombatValueNet *priorNet,
                       std::optional<std::uint64_t> plannerSeed) {
        search::g_nativeSilverRootPriorOverride = prior;
        search::g_nativeSilverTreePriorOverride = minVisits > 0 ? std::optional<int>(minVisits) : std::nullopt;
        search::g_nativeSilverPlannerSeedOverride = plannerSeed;
        search::g_nativeSilverBudgetOverride = search::NativeSilverBudgetOverride{
            search::NativeSilverBudgetOverride::Policy::Flat, false};
        search::g_nativeSilverSearchParamOverride.reset();
        search::g_nativeSilverPriorNetOverride = priorNet;
        search::g_nativeSilverRootPriorBonusOff = false;
    }
    ~CtmTeacherA20Scope() {
        search::g_nativeSilverRootPriorOverride = root;
        search::g_nativeSilverTreePriorOverride = tree;
        search::g_nativeSilverPlannerSeedOverride = planner;
        search::g_nativeSilverBudgetOverride = budget;
        search::g_nativeSilverSearchParamOverride = params;
        search::g_nativeSilverPriorNetOverride = net;
        search::g_nativeSilverRootPriorBonusOff = bonusOff;
    }
};
void ctmTeacherA20ValidateBounds(int nSeeds, int asc, long long seedOffset, int replicates) {
    if (nSeeds < 1 || nSeeds > 4 || asc != 20 || replicates != 4 || seedOffset < 0
            || seedOffset > std::numeric_limits<long long>::max() - (nSeeds - 1))
        throw std::runtime_error("ctm vs silver: teacher_a20 requires 1..4 seeds, Ascension 20, REPLICATES=4 and a valid seed range");
}
bool ctmTeacherA20Select(int act, const std::string &room, std::set<std::pair<int, std::string>> &seen) {
    const bool eligible = (act == 1 && (room == "NORMAL" || room == "ELITE" || room == "BOSS"))
        || (act == 2 && (room == "ELITE" || room == "BOSS")) || (act == 3 && room == "BOSS");
    return eligible && seen.emplace(act, room).second;
}
const char *ctmSilverRawOutcome(int won, const one_combat::CombatTransitionPersistentState &raw) {
    return won == 0 ? "DEATH" : raw.smokeBombUsed ? "ESCAPE" : won == 1 ? "VICTORY" : "UNDECIDED";
}
// Publish completed data before its progress record. std::endl flushes the
// JSONL record so a CPU-limit SIGKILL leaves the last active replay observable.
void ctmTeacherA20Checkpoint(std::ostream &states, std::ostream &arms,
                              std::ostream &samples, std::ostream &progress,
                              const nlohmann::json &record) {
    states.flush(); arms.flush(); samples.flush();
    if (!states || !arms || !samples)
        throw std::runtime_error("ctm vs silver: cannot flush completed data");
    progress << record.dump() << std::endl;
    if (!progress) throw std::runtime_error("ctm vs silver: cannot flush progress");
}
void ctmTeacherA20SelfTest() {
    const auto require = [](bool ok, const char *why) {
        if (!ok) throw std::runtime_error(std::string("teacher_a20 selftest: ") + why);
    };
    // Simulate abrupt termination without destructors: another reader must see
    // every completed data row and the active replay immediately after checkpoint.
    const auto dir = std::filesystem::temp_directory_path() /
        ("teacher-a20-progress-" + std::to_string(vwinThreadCpuNanos()));
    std::filesystem::create_directory(dir);
    {
        std::ofstream states(dir / "states"), arms(dir / "arms"), samples(dir / "samples"), progress(dir / "progress");
        states << "state\n"; arms << "completed arm\n"; samples << "completed sample\n";
        ctmTeacherA20Checkpoint(states, arms, samples, progress, {{"event", "arm_start"}, {"arm", "prior10k"}, {"k", 2}});
        for (const auto &name : {"states", "arms", "samples", "progress"}) {
            std::ifstream in(dir / name);
            std::string line;
            require(bool(std::getline(in, line)) && !line.empty(), "checkpoint visible while streams remain open");
            if (std::string(name) == "progress")
                require(nlohmann::json::parse(line).at("arm") == "prior10k", "active replay identity persisted");
        }
        std::ostringstream bad;
        bad.setstate(std::ios::badbit);
        bool rejected = false;
        try { ctmTeacherA20Checkpoint(states, arms, samples, bad, {{"event", "arm_complete"}}); }
        catch (const std::runtime_error &) { rejected = true; }
        require(rejected, "progress write failure rejects the run");
    }
    std::filesystem::remove_all(dir);
    ctmTeacherA20ValidateBounds(1, 20, 0, 4);
    ctmTeacherA20ValidateBounds(4, 20, std::numeric_limits<long long>::max() - 3, 4);
    for (const auto &args : std::vector<std::tuple<int, int, long long, int>>{
            {0,20,0,4}, {5,20,0,4}, {1,0,0,4}, {1,20,-1,4}, {1,20,0,3}, {1,20,0,5},
            {4,20,std::numeric_limits<long long>::max(),4}}) {
        bool rejected = false;
        try { std::apply(ctmTeacherA20ValidateBounds, args); } catch (const std::runtime_error &) { rejected = true; }
        require(rejected, "bounds reject before any seed");
    }
    std::set<std::pair<int, std::string>> seen;
    require(!ctmTeacherA20Select(2, "NORMAL", seen) && !ctmTeacherA20Select(3, "ELITE", seen)
        && !ctmTeacherA20Select(4, "BOSS", seen), "only fixed six slots eligible");
    for (const auto &slot : std::vector<std::pair<int, std::string>>{
            {1,"NORMAL"},{1,"ELITE"},{1,"BOSS"},{2,"ELITE"},{2,"BOSS"},{3,"BOSS"}}) {
        require(ctmTeacherA20Select(slot.first, slot.second, seen), "first eligible entry selected");
        require(!ctmTeacherA20Select(slot.first, slot.second, seen), "no second occurrence or substitution");
    }
    require(seen.size() == 6, "six-slot cap");
    // Synthetic initialization only: no search, policy action, or game run.
    GameContext source(CharacterClass::IRONCLAD, 17, 20);
    source.screenState = ScreenState::BATTLE;
    source.curRoom = Room::MONSTER;
    source.floorNum = 1;
    source.info.encounter = MonsterEncounter::CULTIST;
    GameContext pairedA = detachedCounterfactualCopy(source), pairedB = detachedCounterfactualCopy(source);
    ctmTeacherA20RedrawCombatFuture(pairedA, 23);
    ctmTeacherA20RedrawCombatFuture(pairedB, 23);
    auto publicState = [](const GameContext &g) {
        auto j = one_combat::combatTransitionStateJson(one_combat::captureCombatTransitionState(g));
        j.erase("combatRng");
        return j;
    };
    require(publicState(source) == publicState(pairedA) && publicState(source) == publicState(pairedB),
        "redraw preserves persistent combat inputs");
    require(source.seed == 17 && pairedA.seed != source.seed && pairedA.seed == pairedB.seed,
        "detached battle seed redrawn and shared by paired arms");
    BattleContext controlBattle, firstBattle, secondBattle;
    controlBattle.init(source, MonsterEncounter::CULTIST);
    firstBattle.init(pairedA, MonsterEncounter::CULTIST);
    secondBattle.init(pairedB, MonsterEncounter::CULTIST);
    const auto streams = [](const BattleContext &b) {
        return std::array<const sts::Random *, 6>{&b.aiRng, &b.cardRandomRng, &b.miscRng,
            &b.monsterHpRng, &b.potionRng, &b.shuffleRng};
    };
    const auto controlRng = streams(controlBattle), firstRng = streams(firstBattle), secondRng = streams(secondBattle);
    for (std::size_t i = 0; i < firstRng.size(); ++i) {
        const auto bits = [](const sts::Random *r) { return std::make_tuple(r->seed0, r->seed1, r->counter); };
        require(bits(firstRng[i]) == bits(secondRng[i]), "all initialized streams match paired arm");
        require(bits(firstRng[i]) != bits(controlRng[i]), "all initialized streams differ from original future");
    }
    // Exercise the real RAW boundary: Burning Blood may heal after terminal
    // HP is captured, so escape validity must not demand equality of those HPs.
    controlBattle.outcome = Outcome::PLAYER_VICTORY;
    controlBattle.smokeBombUsed = true;
    controlBattle.player.curHp = 20;
    const auto escaped = combatEvalTerminal(controlBattle, MonsterEncounter::CULTIST, 1, 0, 0);
    std::optional<one_combat::CombatTransitionPersistentState> escapedRaw;
    int escapedCaptures = 0;
    source.regainControlAction = [](GameContext &g) { g.screenState = ScreenState::MAP_SCREEN; };
    {
        one_combat::CombatTransitionRawObserverScope rawScope([&](const BattleContext &, GameContext &raw) {
            ++escapedCaptures;
            escapedRaw = one_combat::captureCombatTransitionState(raw);
        });
        controlBattle.exitBattle(source);
    }
    require(!escaped.labelValid && std::string(escaped.reason) == "escape"
        && ctmTeacherA20ValidEscape(escaped.reason, 1, 20, escapedRaw, escapedCaptures),
        "A20 accepts explicit healthy surviving RAW escape without changing legacy labels");
    for (const auto *reason : {"missing_first_decision_hook", "simulator_health_failure", "unknown_encounter", "turn_cap"})
        require(!ctmTeacherA20ValidEscape(reason, 1, 20, escapedRaw, 1), "escape cannot override another rejection");
    require(!ctmTeacherA20ValidEscape("escape", 0, 20, escapedRaw, 1)
        && !ctmTeacherA20ValidEscape("escape", -1, 20, escapedRaw, 1)
        && !ctmTeacherA20ValidEscape("escape", 1, 0, escapedRaw, 1)
        && !ctmTeacherA20ValidEscape("escape", 1, 20, escapedRaw, 0)
        && !ctmTeacherA20ValidEscape("escape", 1, 20, escapedRaw, 2)
        && !ctmTeacherA20ValidEscape("escape", 1, 20, std::nullopt, 1),
        "escape rejects invalid outcome, terminal HP or RAW custody");
    escapedRaw->smokeBombUsed = false;
    require(!ctmTeacherA20ValidEscape("escape", 1, 20, escapedRaw, 1), "escape requires RAW smoke flag");
    CtmTeacherA20Scope restore(false, 0, nullptr, std::nullopt);
    search::CombatValueNet originalNet, armNet;
    search::g_nativeSilverPriorNetOverride = &originalNet;
    search::g_nativeSilverRootPriorOverride = true;
    search::g_nativeSilverTreePriorOverride = 91;
    search::g_nativeSilverPlannerSeedOverride = 123;
    search::g_nativeSilverBudgetOverride = search::NativeSilverBudgetOverride{
        search::NativeSilverBudgetOverride::Policy::Adaptive, true};
    search::g_nativeSilverSearchParamOverride = search::NativeSilverSearchParams{};
    search::g_nativeSilverSearchParamOverride->exploration = 97;
    search::g_nativeSilverRootPriorBonusOff = true;
    try {
        CtmTeacherA20Scope plain(false, 0, nullptr, std::nullopt);
        require(search::g_nativeSilverRootPriorOverride == false && !search::g_nativeSilverTreePriorOverride
            && !search::g_nativeSilverPlannerSeedOverride && !search::g_nativeSilverSearchParamOverride
            && search::g_nativeSilverBudgetOverride->policy == search::NativeSilverBudgetOverride::Policy::Flat
            && !search::g_nativeSilverBudgetOverride->skipSingletonRoots && !search::g_nativeSilverRootPriorBonusOff
            && search::g_nativeSilverPriorNetOverride == nullptr,
            "plain source/control overrides");
        { CtmTeacherA20Scope prior(true, 8, &armNet, 456);
          require(search::g_nativeSilverRootPriorOverride == true && search::g_nativeSilverTreePriorOverride == 8
            && search::g_nativeSilverPlannerSeedOverride == 456
            && search::g_nativeSilverPriorNetOverride == &armNet, "prior arm overrides"); }
        require(search::g_nativeSilverRootPriorOverride == false && !search::g_nativeSilverTreePriorOverride,
            "nested scope restoration");
        throw 1;
    } catch (int) {}
    require(search::g_nativeSilverRootPriorOverride == true && search::g_nativeSilverTreePriorOverride == 91
        && search::g_nativeSilverPlannerSeedOverride == 123 && search::g_nativeSilverRootPriorBonusOff
        && search::g_nativeSilverBudgetOverride->policy == search::NativeSilverBudgetOverride::Policy::Adaptive
        && search::g_nativeSilverBudgetOverride->skipSingletonRoots
        && search::g_nativeSilverSearchParamOverride->exploration == 97
        && search::g_nativeSilverPriorNetOverride == &originalNet, "exception restores prior overrides");
}
struct PriorNetScope {
    explicit PriorNetScope(const search::CombatValueNet *net) { search::g_nativeSilverPriorNetOverride = net; }
    ~PriorNetScope() { search::g_nativeSilverPriorNetOverride = nullptr; }
};
// One forecast sample of the RAW post-combat persistent state (the fields the CTM
// models; RNG streams excluded). The deck is written as an FNV-1a hash.
void ctmSilverWriteSample(std::ostream &out, const std::string &stateId, const std::string &forecaster,
                          int k, const char *outcome,
                          const one_combat::CombatTransitionPersistentState &s) {
    std::ostringstream potions, relics;
    for (int i = 0; i < 5; ++i) potions << (i ? ";" : "") << s.potions[i];
    auto sorted = s.relics;
    std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
        return a.id != b.id ? a.id < b.id : a.data < b.data; });
    for (std::size_t i = 0; i < sorted.size(); ++i) relics << (i ? ";" : "") << sorted[i].id << ':' << sorted[i].data;
    std::vector<std::tuple<int, int, int>> cards;
    for (const auto &c : s.deck) cards.emplace_back(c.id, c.upgraded ? 1 : 0, c.misc);
    std::sort(cards.begin(), cards.end());
    std::uint64_t h = 1469598103934665603ULL;
    for (const auto &[id, up, misc] : cards)
        for (const int v : {id, up, misc, -7}) { h ^= static_cast<std::uint32_t>(v); h *= 1099511628211ULL; }
    out << stateId << ',' << forecaster << ',' << k << ',' << outcome << ',' << s.curHp << ',' << s.maxHp << ','
        << s.gold << ',' << s.potionCount << ',' << potions.str() << ',' << relics.str() << ','
        << std::hex << h << std::dec << ',' << (s.smokeBombUsed ? 1 : 0) << ',' << s.stolenGold << '\n';
}

} // namespace

void ctmSilverCompareGen(int nSeeds, int asc, const std::string &outPrefix, long long seedOffset,
                         const std::string &teacherPath, int replicates) {
    constexpr int sims = 10000;
    const char *armSetEnv = std::getenv("STS_CTMSILVER_ARMSET");
    const std::string armSet = armSetEnv ? armSetEnv : "";
    const bool teacherLarge = armSet == "teacher_a20_large";
    const bool teacherA20 = armSet == "teacher_a20" || teacherLarge;
    if (teacherA20) ctmTeacherA20ValidateBounds(nSeeds, asc, seedOffset, teacherLarge ? 4 : replicates);
    if (teacherLarge && replicates != 16)
        throw std::runtime_error("ctm vs silver: teacher_a20_large requires REPLICATES=16");
    // Ascension 20 is allowed only for the mlpsweep, rollout479, roottable, widen518, rootregret, uniformpl,
    // priorpl, maxbackup and leafhead armsets (§476/§479/§519/§518/§523) and teacher_a20; every other armset is A0.
    const bool sweepArmSet = armSet == "mlpsweep" || armSet == "rollout479" || armSet == "roottable"
            || armSet == "widen518" || armSet == "rootregret"
            || armSet == "uniformpl" || armSet == "priorpl" || armSet == "maxbackup" || armSet == "leafhead";
    if (!teacherA20 && (nSeeds < 1 || !(asc == 0 || (asc == 20 && sweepArmSet)) || seedOffset < 0 || replicates < 0))
        throw std::runtime_error("ctm vs silver: requires a positive seed count, replicates >= 0, Ascension 0 "
                                 "(or 20 with STS_CTMSILVER_ARMSET=mlpsweep, rollout479, roottable, widen518, rootregret, uniformpl, priorpl, "
                                 "maxbackup or leafhead)");
    // REPLICATES = 0 is CTM-only mode: no Silver arms; the production CTM and a
    // research candidate stack (STS_CTMSILVER_CANDIDATE_FAST/_STANDARD plus the
    // STS_CTM_RESEARCH_CANDIDATE_MANIFEST pair, active Lizard on) are scored on the
    // same states. Its truth comes from a full run on the same seeds.
    const bool ctmOnly = replicates == 0;
    if (!search::nativeSilverExactRootBudgets())
        throw std::runtime_error("ctm vs silver: requires STS_SILVER_EXACT_ROOT_BUDGETS=1 (flat budgets, no boss multiplier)");
    if (search::nativeSilverRootPriorPath().empty())
        throw std::runtime_error("ctm vs silver: requires STS_SILVER_ROOT_PRIOR and _WEIGHT for the prior arms");
    trainingCampaignStart();
    const auto teacher = loadWholeCombatTeacher(teacherPath, sims, false, true);
    vwinRequireProductionPolicy(teacher);
    // Deliberately the pre-#418 production stack (lizard_t2 + except_smoke_v2), not
    // the current default: §408/§410 measured it, so it stays pinned
    // for reproducibility after the #418 swap to pathb-r2.
    const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
    const std::string candidateManifest = teacherA20 ? env("STS_CTM_RESEARCH_CANDIDATE_MANIFEST") : "";
    const std::string manifestHash = teacherLarge
        ? "00bb4da6eb9b3117feb0579356436a96f7315ea28a8f3d1f29fd10b827c254ea"
        : "704f2a58c70d731c10ea8f4b00dc977f6d57ee0872480bf53e461e88583404d0";
    if (teacherA20 && (env("STS_CTMSILVER_CANDIDATE_FAST").empty()
            || env("STS_CTMSILVER_CANDIDATE_STANDARD").empty() || candidateManifest.empty()
            || env("STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256")
                != manifestHash))
        throw std::runtime_error("ctm vs silver: A20 teacher requires explicit candidate paths and its frozen manifest SHA256");
    const std::string fastModel = teacherA20 ? env("STS_CTMSILVER_CANDIDATE_FAST")
        : "selfplay/models/combat_transition_deepsets_lizard_t2.native";
    const std::string standardModel = teacherA20 ? env("STS_CTMSILVER_CANDIDATE_STANDARD")
        : "selfplay/models/combat_transition_near_full_except_smoke_v2.native";
    const one_combat::EntropicBrewFallbackCombatTransitionSampler ctm(fastModel, standardModel, true);
    if (teacherA20 && (!ctm.fastRuntime().researchCandidate()
            || ctm.fastRuntime().identity().value("candidateId", std::string{}) != "pathb-a20"
            || ctm.fastRuntime().identity().contains("bossSurvivalLogitShift") != teacherLarge))
        throw std::runtime_error("ctm vs silver: A20 teacher loaded the wrong calibration identity");
    if (!teacherA20 && ctm.fastRuntime().researchCandidate())
        throw std::runtime_error("ctm vs silver: expected the production CTM stack, not a research candidate");
    std::unique_ptr<const one_combat::EntropicBrewFallbackCombatTransitionSampler> candidate;
    std::string candidateFast, candidateStandard, candidateId;
    if (ctmOnly) {
        const char *f = std::getenv("STS_CTMSILVER_CANDIDATE_FAST");
        const char *d = std::getenv("STS_CTMSILVER_CANDIDATE_STANDARD");
        if (!f || !*f || !d || !*d)
            throw std::runtime_error("ctm vs silver: REPLICATES=0 requires STS_CTMSILVER_CANDIDATE_FAST and _STANDARD");
        candidateFast = f; candidateStandard = d;
        candidate = std::make_unique<const one_combat::EntropicBrewFallbackCombatTransitionSampler>(
            candidateFast, candidateStandard, true);
        if (!candidate->fastRuntime().researchCandidate())
            throw std::runtime_error("ctm vs silver: candidate stack did not load as a research candidate");
        candidateId = candidate->fastRuntime().identity().at("candidateId").get<std::string>();
    }
    std::vector<CtmSilverArm> arms;
    // STS_CTMSILVER_ARMSET=treeprior452 (§452) swaps the forecaster arms for the
    // paired fight-level tree-prior pilot at 2k; treeprior452k8 drops the K=1 arm.
    // mlpprior (Silver AZ MLP loop milestone): plain2k, plain_cpu at
    // STS_CTMSILVER_PLAIN_CPU_SIMS, and the MLP tree prior (K = 8, 2k) scored by
    // STS_CTMSILVER_MLP_PRIOR.
    // mlpsweep (§476): for every budget in STS_CTMSILVER_SWEEP_SIMS (comma list),
    // plain<b> and mlp<b> (STS_CTMSILVER_MLP_PRIOR, K = 8); STS_CTMSILVER_HALLWAY_EVERY = n > 1 replays
    // only about one NORMAL fight in n (hash of seed and fight index).
    if (!armSet.empty() && armSet != "treeprior452" && armSet != "treeprior452k8" && armSet != "cpumatch453"
            && armSet != "mlpprior" && armSet != "finalleaf" && armSet != "mlpsweep" && armSet != "rollout479"
            && armSet != "roottable" && armSet != "widen518" && armSet != "rootregret"
            && armSet != "uniformpl" && armSet != "priorpl" && armSet != "maxbackup" && armSet != "leafhead"
            && !teacherA20)
        throw std::runtime_error("ctm vs silver: STS_CTMSILVER_ARMSET must be treeprior452, treeprior452k8, "
                                 "cpumatch453, mlpprior, finalleaf, mlpsweep, rollout479, roottable, widen518, rootregret, "
                                 "uniformpl, priorpl, maxbackup, leafhead or teacher_a20");
    if (!armSet.empty() && ctmOnly)
        throw std::runtime_error("ctm vs silver: STS_CTMSILVER_ARMSET needs REPLICATES > 0");
    std::map<std::string, std::unique_ptr<search::CombatValueNet>> priorNets;
    // leafhead armset: the head arms' value head, its trunk and their settings.
    search::SilverValueHead leafHead;
    search::CombatValueNet leafHeadTrunk;
    search::NativeSilverLeafHeadEnv leafHeadEnv;
    int hallwayEvery = 1;
    std::vector<int> sweepSims;
    if (sweepArmSet) {
        const char *every = std::getenv("STS_CTMSILVER_HALLWAY_EVERY");
        if (every && *every) {
            char *end = nullptr;
            const long n = std::strtol(every, &end, 10);
            if (*end != '\0' || n < 1 || n > 1000)
                throw std::runtime_error("ctm vs silver: STS_CTMSILVER_HALLWAY_EVERY must be 1..1000");
            hallwayEvery = static_cast<int>(n);
        }
    }
    if (armSet == "rootregret") {
        // Per-root search-parameter pilot: the control plus one base2500 replay (gen-6 MLP tree prior, K = 8,
        // as widen518) whose roots are probed by RootRegretProbe (every multi-action root, reference budget
        // 20,000).
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const std::string mlp = env("STS_CTMSILVER_MLP_PRIOR");
        if (mlp.empty()) throw std::runtime_error("ctm vs silver: rootregret requires STS_CTMSILVER_MLP_PRIOR");
        auto net = std::make_unique<search::CombatValueNet>();
        if (!net->load(mlp) || !net->isPolicyMlp)
            throw std::runtime_error("ctm vs silver: cannot load a combat_policy_mlp model from " + mlp);
        priorNets[mlp] = std::move(net);
        if (replicates != 1) throw std::runtime_error("ctm vs silver: rootregret requires REPLICATES=1");
        arms = {{"control", sims, false, false, 1}, {"base2500", 2500, true, true, 1, 8, mlp}};
        arms.back().params = search::NativeSilverSearchParams{};
    } else if (armSet == "widen518") {
        // §518: Silver at 2,500 simulations with the gen-6 MLP tree prior (STS_CTMSILVER_MLP_PRIOR, K = 8,
        // as the §476 mlp arms) on the same redraws, changing only the chance-node widening constants per
        // category (end of turn vs every other chance node). spire = the constants of tfriedel/spire-mentor's
        // STS2 search (end turn C 5.79, alpha 0.44; draws C 2, alpha 0.5).
        const char *mlpEnv = std::getenv("STS_CTMSILVER_MLP_PRIOR");
        const std::string mlp = mlpEnv ? mlpEnv : "";
        if (mlp.empty()) throw std::runtime_error("ctm vs silver: widen518 requires STS_CTMSILVER_MLP_PRIOR");
        auto net = std::make_unique<search::CombatValueNet>();
        if (!net->load(mlp) || !net->isPolicyMlp)
            throw std::runtime_error("ctm vs silver: cannot load a combat_policy_mlp model from " + mlp);
        priorNets[mlp] = std::move(net);
        constexpr int budget = 2500;
        const search::NativeSilverSearchParams base;
        auto endWide = base; endWide.endTurnWideningC = 2 * base.endTurnWideningC;
        auto otherNarrow = base; otherNarrow.chanceWideningC = 2.0; otherNarrow.chanceWideningAlpha = 0.5;
        auto spire = otherNarrow; spire.endTurnWideningC = 5.79; spire.endTurnWideningAlpha = 0.44;
        arms = {{"control", sims, false, false, 1}};
        for (const auto &[name, p] : std::vector<std::pair<std::string, search::NativeSilverSearchParams>>{
                 {"base", base}, {"endwide", endWide}, {"othernarrow", otherNarrow}, {"spire", spire}}) {
            arms.push_back({name + "2500", budget, true, true, replicates, 8, mlp});
            arms.back().params = p;
        }
    } else if (armSet == "mlpsweep" || armSet == "rollout479") {
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const std::string mlp = env("STS_CTMSILVER_MLP_PRIOR");
        if (mlp.empty()) throw std::runtime_error("ctm vs silver: " + armSet + " requires STS_CTMSILVER_MLP_PRIOR");
        std::stringstream list(env("STS_CTMSILVER_SWEEP_SIMS"));
        for (std::string item; std::getline(list, item, ',');) {
            char *end = nullptr;
            const long b = std::strtol(item.c_str(), &end, 10);
            if (item.empty() || *end != '\0' || b < 1 || b > 100000
                    || std::find(sweepSims.begin(), sweepSims.end(), static_cast<int>(b)) != sweepSims.end())
                throw std::runtime_error("ctm vs silver: STS_CTMSILVER_SWEEP_SIMS must list distinct budgets 1..100000");
            sweepSims.push_back(static_cast<int>(b));
        }
        if (sweepSims.empty()) throw std::runtime_error("ctm vs silver: " + armSet + " requires STS_CTMSILVER_SWEEP_SIMS");
        {
            auto net = std::make_unique<search::CombatValueNet>();
            if (!net->load(mlp) || !net->isPolicyMlp)
                throw std::runtime_error("ctm vs silver: cannot load a combat_policy_mlp model from " + mlp);
            priorNets[mlp] = std::move(net);
        }
        arms = {{"control", sims, false, false, 1}};
        for (const int b : sweepSims) {
            const std::string tag = std::to_string(b);
            arms.push_back({"plain" + tag, b, false, true, replicates});
            arms.push_back({"mlp" + tag, b, true, true, replicates, 8, mlp});
        }
        if (armSet == "rollout479") {
            // §479: the source run and control must play the pre-ADR-0040 greedy rollouts.
            const auto &envRollout = search::SilverSearcher::envRolloutConfig();
            if (envRollout.uniform != 0 || envRollout.perLeaf != 1 || envRollout.cardTable != nullptr)
                throw std::runtime_error("ctm vs silver: rollout479 requires STS_SILVER_ROLLOUT_CARD_TABLE=0 and the "
                                         "other STS_SILVER_ROLLOUT_* options unset");
            const std::string table = env("STS_CTMSILVER_CARD_TABLE");
            if (table.empty()) throw std::runtime_error("ctm vs silver: rollout479 requires STS_CTMSILVER_CARD_TABLE");
            const int *tablePtr = search::SilverRolloutAgent::loadPlayTable(table);
            const auto add = [&](const std::string &name, int b, search::SilverSearcher::RolloutConfig r,
                                 const std::string &tablePath) {
                arms.push_back({name + std::to_string(b), b, false, true, replicates});
                arms.back().rollout = r; arms.back().cardTable = tablePath;
                arms.push_back({name + "mlp" + std::to_string(b), b, true, true, replicates, 8, mlp});
                arms.back().rollout = r; arms.back().cardTable = tablePath;
            };
            add("uniform", 2500, {1, 1, nullptr}, "");   // 10k uniform arms dropped by Philipp (2026-10-15)
            add("perleaf2_", 1250, {0, 2, nullptr}, "");
            add("perleaf4_", 625, {0, 4, nullptr}, "");
            add("table", 2500, {0, 1, tablePtr}, table);
        }
    } else if (armSet == "roottable") {
        // Rollout root table: greedy rollouts with the ADR-0040 table vs the per-root table
        // scored by STS_CTMSILVER_ROOT_TABLE_MODEL, plain Silver at every budget in
        // STS_CTMSILVER_SWEEP_SIMS. Source run and control keep the ADR-0040 table (§519, §521).
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const auto &envRollout = search::SilverSearcher::envRolloutConfig();
        if (envRollout.uniform != 0 || envRollout.perLeaf != 1 || envRollout.cardTable != search::kSilverRolloutCardTableG6
                || env("STS_SILVER_ROLLOUT_ROOT_TABLE") != "0")
            throw std::runtime_error("ctm vs silver: roottable requires the ADR-0040 rollouts "
                                     "(STS_SILVER_ROLLOUT_* unset, STS_SILVER_ROLLOUT_ROOT_TABLE=0)");
        const std::string model = env("STS_CTMSILVER_ROOT_TABLE_MODEL");
        auto net = std::make_unique<search::CombatValueNet>();
        if (model.empty() || !net->load(model) || !net->isPolicyMlp)
            throw std::runtime_error("ctm vs silver: roottable requires STS_CTMSILVER_ROOT_TABLE_MODEL "
                                     "(a combat_policy_mlp model)");
        priorNets[model] = std::move(net);
        std::stringstream list(env("STS_CTMSILVER_SWEEP_SIMS"));
        for (std::string item; std::getline(list, item, ',');) {
            char *end = nullptr;
            const long b = std::strtol(item.c_str(), &end, 10);
            if (item.empty() || *end != '\0' || b < 1 || b > 100000
                    || std::find(sweepSims.begin(), sweepSims.end(), static_cast<int>(b)) != sweepSims.end())
                throw std::runtime_error("ctm vs silver: STS_CTMSILVER_SWEEP_SIMS must list distinct budgets 1..100000");
            sweepSims.push_back(static_cast<int>(b));
        }
        if (sweepSims.empty()) throw std::runtime_error("ctm vs silver: roottable requires STS_CTMSILVER_SWEEP_SIMS");
        if (const std::string every = env("STS_CTMSILVER_HALLWAY_EVERY"); !every.empty()) {
            char *end = nullptr;
            const long n = std::strtol(every.c_str(), &end, 10);
            if (*end != '\0' || n < 1 || n > 1000)
                throw std::runtime_error("ctm vs silver: STS_CTMSILVER_HALLWAY_EVERY must be 1..1000");
            hallwayEvery = static_cast<int>(n);
        }
        arms = {{"control", sims, false, false, 1}};
        for (const int b : sweepSims) {
            arms.push_back({"greedy" + std::to_string(b), b, false, true, replicates});
            arms.push_back({"roottable" + std::to_string(b), b, false, true, replicates});
            arms.back().rootTableModel = model;
        }
    } else if (armSet == "uniformpl") {
        // Random playouts per leaf (pilot): greedy<b> with the ADR-0040 table vs uniform<k>x<b>,
        // k uniform random playouts averaged per leaf (STS_CTMSILVER_UNIFORM_PER_LEAF, comma list),
        // plain Silver at every budget in STS_CTMSILVER_SWEEP_SIMS. Source run and control keep
        // the ADR-0040 rollouts.
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const auto &envRollout = search::SilverSearcher::envRolloutConfig();
        if (envRollout.uniform != 0 || envRollout.perLeaf != 1 || envRollout.cardTable != search::kSilverRolloutCardTableG6
                || env("STS_SILVER_ROLLOUT_ROOT_TABLE") != "0")
            throw std::runtime_error("ctm vs silver: uniformpl requires the ADR-0040 rollouts "
                                     "(STS_SILVER_ROLLOUT_* unset, STS_SILVER_ROLLOUT_ROOT_TABLE=0)");
        const auto parseList = [](const std::string &raw, long lo, long hi, const char *name) {
            std::vector<int> out;
            std::stringstream list(raw);
            for (std::string item; std::getline(list, item, ',');) {
                char *end = nullptr;
                const long v = std::strtol(item.c_str(), &end, 10);
                if (item.empty() || *end != '\0' || v < lo || v > hi
                        || std::find(out.begin(), out.end(), static_cast<int>(v)) != out.end())
                    throw std::runtime_error(std::string("ctm vs silver: ") + name + " must list distinct values "
                                             + std::to_string(lo) + ".." + std::to_string(hi));
                out.push_back(static_cast<int>(v));
            }
            if (out.empty()) throw std::runtime_error(std::string("ctm vs silver: uniformpl requires ") + name);
            return out;
        };
        sweepSims = parseList(env("STS_CTMSILVER_SWEEP_SIMS"), 1, 100000, "STS_CTMSILVER_SWEEP_SIMS");
        const auto perLeaf = parseList(env("STS_CTMSILVER_UNIFORM_PER_LEAF"), 1, 64, "STS_CTMSILVER_UNIFORM_PER_LEAF");
        if (const std::string every = env("STS_CTMSILVER_HALLWAY_EVERY"); !every.empty()) {
            char *end = nullptr;
            const long n = std::strtol(every.c_str(), &end, 10);
            if (*end != '\0' || n < 1 || n > 1000)
                throw std::runtime_error("ctm vs silver: STS_CTMSILVER_HALLWAY_EVERY must be 1..1000");
            hallwayEvery = static_cast<int>(n);
        }
        arms = {{"control", sims, false, false, 1}};
        for (const int b : sweepSims) {
            arms.push_back({"greedy" + std::to_string(b), b, false, true, replicates});
            arms.back().rollout = envRollout;
            for (const int k : perLeaf) {
                arms.push_back({"uniform" + std::to_string(k) + "x" + std::to_string(b), b, false, true, replicates});
                arms.back().rollout = envRollout;
                arms.back().rollout.uniform = k;
            }
        }
    } else if (armSet == "priorpl") {
        // Leaf headroom pilot: greedy<b> (production rollouts, ADR-0046 root table) for every budget in
        // STS_CTMSILVER_SWEEP_SIMS vs priorpl<b>, whose playouts play the STS_SILVER_ROOT_PRIOR argmax at every card
        // play (STS_SILVER_ROLLOUT_PRIOR), at the same budgets.
        // Both arms use the root prior and the tree prior (K = 8); only the playout differs. Imagined-fight Silver
        // fallbacks must be off: every imagined fight goes through the CTM.
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const auto &envRollout = search::SilverSearcher::envRolloutConfig();
        if (envRollout.uniform != 0 || envRollout.perLeaf != 1 || envRollout.cardTable != search::kSilverRolloutCardTableG6
                || envRollout.prior || env("STS_SILVER_ROLLOUT_ROOT_TABLE") == "0")
            throw std::runtime_error("ctm vs silver: priorpl requires the production rollouts "
                                     "(STS_SILVER_ROLLOUT_* unset, root table on)");
        for (const char *name : {"STS_OOC_MCTS_ACT4_SILVER_SIMS", "STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS",
                                 "STS_OOC_MCTS_COMBAT_RESOLVER"})
            if (const std::string v = env(name); !v.empty() && v != "0")
                throw std::runtime_error(std::string("ctm vs silver: priorpl requires ") + name + " unset or 0");
        const auto budgets = [&](const char *name) {
            std::vector<int> out;
            std::stringstream list(env(name));
            for (std::string item; std::getline(list, item, ',');) {
                char *end = nullptr;
                const long b = std::strtol(item.c_str(), &end, 10);
                if (item.empty() || *end != '\0' || b < 1 || b > 100000
                        || std::find(out.begin(), out.end(), static_cast<int>(b)) != out.end())
                    throw std::runtime_error(std::string("ctm vs silver: ") + name
                                             + " must list distinct budgets 1..100000");
                out.push_back(static_cast<int>(b));
            }
            return out;
        };
        sweepSims = budgets("STS_CTMSILVER_SWEEP_SIMS");
        if (sweepSims.empty()) throw std::runtime_error("ctm vs silver: priorpl requires STS_CTMSILVER_SWEEP_SIMS");
        if (const std::string every = env("STS_CTMSILVER_HALLWAY_EVERY"); !every.empty()) {
            char *end = nullptr;
            const long n = std::strtol(every.c_str(), &end, 10);
            if (*end != '\0' || n < 1 || n > 1000)
                throw std::runtime_error("ctm vs silver: STS_CTMSILVER_HALLWAY_EVERY must be 1..1000");
            hallwayEvery = static_cast<int>(n);
        }
        arms = {{"control", sims, false, false, 1}};
        for (const int b : sweepSims) {
            arms.push_back({"greedy" + std::to_string(b), b, true, true, replicates, 8});
            arms.back().rollout = envRollout;
        }
        for (const int b : sweepSims) {
            arms.push_back({"priorpl" + std::to_string(b), b, true, true, replicates, 8});
            arms.back().rollout = envRollout;
            arms.back().rollout.prior = true;
        }
    } else if (armSet == "maxbackup") {
        // Exact-solver candidate (thread "Silver leaf and rollout bias"): base<b> (production search, mean
        // backups, production block rule) for every budget in STS_CTMSILVER_SWEEP_SIMS vs fix<b>, which adds
        // max backups (m = 4) and the block-first playout (margin 3, lethal check, offset 4), at the same
        // budgets. Both arms use the root prior, the tree prior
        // (K = 8) and the ADR-0046 root table; both run under a rollout override, so neither plays ADR-0050
        // boss prior playouts. Imagined-fight Silver fallbacks must be off.
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const auto &envRollout = search::SilverSearcher::envRolloutConfig();
        if (envRollout.uniform != 0 || envRollout.perLeaf != 1 || envRollout.cardTable != search::kSilverRolloutCardTableG6
                || envRollout.prior || !(envRollout.blockRule == search::SilverRolloutAgent::BlockRule{})
                || search::SilverSearcher::envMaxBackupMinVisits() != 0 || env("STS_SILVER_ROLLOUT_ROOT_TABLE") == "0")
            throw std::runtime_error("ctm vs silver: maxbackup requires the production search "
                                     "(STS_SILVER_ROLLOUT_*, STS_SILVER_MAX_BACKUP unset, root table on)");
        for (const char *name : {"STS_OOC_MCTS_ACT4_SILVER_SIMS", "STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS",
                                 "STS_OOC_MCTS_COMBAT_RESOLVER"})
            if (const std::string v = env(name); !v.empty() && v != "0")
                throw std::runtime_error(std::string("ctm vs silver: maxbackup requires ") + name + " unset or 0");
        const auto budgets = [&](const char *name) {
            std::vector<int> out;
            std::stringstream list(env(name));
            for (std::string item; std::getline(list, item, ',');) {
                char *end = nullptr;
                const long b = std::strtol(item.c_str(), &end, 10);
                if (item.empty() || *end != '\0' || b < 1 || b > 100000
                        || std::find(out.begin(), out.end(), static_cast<int>(b)) != out.end())
                    throw std::runtime_error(std::string("ctm vs silver: ") + name
                                             + " must list distinct budgets 1..100000");
                out.push_back(static_cast<int>(b));
            }
            return out;
        };
        sweepSims = budgets("STS_CTMSILVER_SWEEP_SIMS");
        if (sweepSims.empty()) throw std::runtime_error("ctm vs silver: maxbackup requires STS_CTMSILVER_SWEEP_SIMS");
        if (const std::string every = env("STS_CTMSILVER_HALLWAY_EVERY"); !every.empty()) {
            char *end = nullptr;
            const long n = std::strtol(every.c_str(), &end, 10);
            if (*end != '\0' || n < 1 || n > 1000)
                throw std::runtime_error("ctm vs silver: STS_CTMSILVER_HALLWAY_EVERY must be 1..1000");
            hallwayEvery = static_cast<int>(n);
        }
        arms = {{"control", sims, false, false, 1}};
        for (const int b : sweepSims) {
            arms.push_back({"base" + std::to_string(b), b, true, true, replicates, 8});
            arms.back().rollout = envRollout;
        }
        for (const int b : sweepSims) {
            arms.push_back({"fix" + std::to_string(b), b, true, true, replicates, 8});
            arms.back().rollout = envRollout;
            arms.back().rollout.blockRule = {3, true, 4};
            arms.back().maxBackup = 4;
        }
    } else if (armSet == "leafhead") {
        // Leaf-value research (../leaf_head_turn_penalty_20261022): base<b> (production search) for every budget in
        // STS_CTMSILVER_SWEEP_SIMS vs head<b>, whose undecided leaves blend the value head STS_CTMSILVER_LEAF_HEAD
        // (with _TRUNK, _BLEND and _TURN_PENALTY, read as STS_SILVER_LEAF_HEAD's) with the playout, at the same
        // budgets. Both arms use the root prior, the tree prior
        // (K = 8) and the ADR-0046 root table under a rollout override that plays production's prior playouts in
        // boss rooms (ADR-0050/0056), so the source run must play them too. Imagined-fight Silver fallbacks and
        // STS_SILVER_LEAF_HEAD must be off.
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const auto &envRollout = search::SilverSearcher::envRolloutConfig();
        if (envRollout.uniform != 0 || envRollout.perLeaf != 1 || envRollout.cardTable != search::kSilverRolloutCardTableG6
                || envRollout.prior || !(envRollout.blockRule == search::SilverRolloutAgent::BlockRule{})
                || search::SilverSearcher::envMaxBackupMinVisits() != 0 || env("STS_SILVER_ROLLOUT_ROOT_TABLE") == "0"
                || !search::nativeSilverLeafSettings().leafHead.empty()
                || !search::nativeSilverLeafSettings().priorPlayoutBossElite
                || search::nativeSilverLeafSettings().priorPlayoutElite)
            throw std::runtime_error("ctm vs silver: leafhead requires the production search (STS_SILVER_ROLLOUT_*, "
                                     "STS_SILVER_MAX_BACKUP and STS_SILVER_LEAF_HEAD unset, root table on, boss-only "
                                     "prior playouts)");
        for (const char *name : {"STS_OOC_MCTS_ACT4_SILVER_SIMS", "STS_OOC_MCTS_UNSUPPORTED_SILVER_SIMS",
                                 "STS_OOC_MCTS_COMBAT_RESOLVER"})
            if (const std::string v = env(name); !v.empty() && v != "0")
                throw std::runtime_error(std::string("ctm vs silver: leafhead requires ") + name + " unset or 0");
        const auto loaded = search::nativeSilverLeafHeadFromEnv("STS_CTMSILVER_LEAF_HEAD", leafHead, leafHeadTrunk);
        if (!loaded) throw std::runtime_error("ctm vs silver: leafhead requires STS_CTMSILVER_LEAF_HEAD");
        leafHeadEnv = *loaded;
        const auto budgets = [&](const char *name) {
            std::vector<int> out;
            std::stringstream list(env(name));
            for (std::string item; std::getline(list, item, ',');) {
                char *end = nullptr;
                const long b = std::strtol(item.c_str(), &end, 10);
                if (item.empty() || *end != '\0' || b < 1 || b > 100000
                        || std::find(out.begin(), out.end(), static_cast<int>(b)) != out.end())
                    throw std::runtime_error(std::string("ctm vs silver: ") + name
                                             + " must list distinct budgets 1..100000");
                out.push_back(static_cast<int>(b));
            }
            return out;
        };
        sweepSims = budgets("STS_CTMSILVER_SWEEP_SIMS");
        if (sweepSims.empty()) throw std::runtime_error("ctm vs silver: leafhead requires STS_CTMSILVER_SWEEP_SIMS");
        arms = {{"control", sims, false, false, 1}};
        for (const int b : sweepSims) {
            arms.push_back({"base" + std::to_string(b), b, true, true, replicates, 8});
            arms.back().rollout = envRollout;
        }
        for (const int b : sweepSims) {
            arms.push_back({"head" + std::to_string(b), b, true, true, replicates, 8});
            arms.back().rollout = envRollout;
            arms.back().leafHead = true;
        }
    } else if (teacherA20) {
        const std::string mlp = env("STS_CTMSILVER_MLP_PRIOR");
        if (mlp.empty() || search::nativeSilverRootPriorWeight() != 400.0)
            throw std::runtime_error("ctm vs silver: teacher_a20 requires STS_CTMSILVER_MLP_PRIOR and root prior weight 400");
        auto net = std::make_unique<search::CombatValueNet>();
        if (!net->load(mlp) || !net->isPolicyMlp)
            throw std::runtime_error("ctm vs silver: cannot load a combat_policy_mlp_v1 model from " + mlp);
        if (teacherLarge && fileSha256(mlp) != "ca9bd7f25cd2fb5c3e82609c35077e1c55d40c3f9c3d27da8e87236997b33228")
            throw std::runtime_error("ctm vs silver: teacher_a20_large requires frozen gen6 E");
        priorNets[mlp] = std::move(net);
        arms = {
            {"control", sims, false, false, 1},
            {"plain2k", 2000, false, true, 4},
            {"prior2k", 2000, true, true, 4, 8, mlp},
            {"plain10k", 10000, false, true, 4},
            {"prior10k", 10000, true, true, 4, 8, mlp},
        };
        if (teacherLarge) {
            const auto anchor = env("STS_CTMSILVER_LARGE_ANCHOR");
            if (anchor != "0" && anchor != "1")
                throw std::runtime_error("ctm vs silver: teacher_a20_large requires explicit anchor 0/1");
            for (auto &arm : arms) if (arm.redraw) arm.replicates = 16;
            if (anchor == "0") arms.resize(3); // control plus the two main 2k conditions
        }
    } else if (armSet == "mlpprior") {
        const auto env = [](const char *name) { const char *v = std::getenv(name); return std::string(v ? v : ""); };
        const std::string cpuSims = env("STS_CTMSILVER_PLAIN_CPU_SIMS");
        const std::string mlp = env("STS_CTMSILVER_MLP_PRIOR");
        char *end = nullptr;
        const long plainCpu = cpuSims.empty() ? 0 : std::strtol(cpuSims.c_str(), &end, 10);
        if (cpuSims.empty() || *end != '\0' || plainCpu < 1 || plainCpu > 100000)
            throw std::runtime_error("ctm vs silver: mlpprior requires STS_CTMSILVER_PLAIN_CPU_SIMS (1..100000)");
        if (mlp.empty()) throw std::runtime_error("ctm vs silver: mlpprior requires STS_CTMSILVER_MLP_PRIOR");
        {
            auto net = std::make_unique<search::CombatValueNet>();
            if (!net->load(mlp) || !net->isPolicyMlp)
                throw std::runtime_error("ctm vs silver: cannot load a combat_policy_mlp_v1 model from " + mlp);
            priorNets[mlp] = std::move(net);
        }
        arms = {
            {"control", sims, false, false, 1},
            {"plain2k", 2000, false, true, replicates},
            {"plain_cpu", static_cast<int>(plainCpu), false, true, replicates},
            {"mlp8_2k", 2000, true, true, replicates, 8, mlp},
        };
    } else if (armSet == "finalleaf") {
        // Final-fight leaf replay: only act-3 boss fights (the run-ending fight
        // without keys) are replayed, by plain exact-10k Silver with the default
        // leaf and with STS_SILVER_FINAL_FIGHT_LEAF's, on the same redraws.
        arms = {
            {"control", sims, false, false, 1},
            {"base10k", sims, false, true, replicates},
            {"final10k", sims, false, true, replicates, 0, "", true},
        };
    } else if (armSet == "cpumatch453") {
        // §453: plain search at about tree8_2k's CPU per fight.
        arms = {
            {"control", sims, false, false, 1},
            {"plain2k", 2000, false, true, replicates},
            {"tree8_2k", 2000, true, true, replicates, 8},
            {"plain6k", 6000, false, true, replicates},
        };
    } else if (!armSet.empty()) {
        arms = {
            {"control", sims, false, false, 1},
            {"plain2k", 2000, false, true, replicates},
            {"root2k", 2000, true, true, replicates},
            {"tree8_2k", 2000, true, true, replicates, 8},
        };
        if (armSet == "treeprior452") arms.push_back({"tree1_2k", 2000, true, true, replicates, 1});
    } else if (!ctmOnly)
        arms = {
            {"control", sims, false, false, 1},
            {"teacher10k", sims, false, true, 2},
            {"prior256", 256, true, true, replicates},
            {"prior64", 64, true, true, replicates},
            {"plain256", 256, false, true, replicates},
        };
    const std::string statesPath = outPrefix + ".states.csv";
    const std::string armsPath = outPrefix + ".arms.csv";
    const std::string samplesPath = outPrefix + ".samples.csv";
    const std::string manifestPath = outPrefix + ".manifest.json";
    const std::string progressPath = outPrefix + ".progress.jsonl";
    for (const auto &path : {statesPath, armsPath, samplesPath, manifestPath})
        if (std::filesystem::exists(path))
            throw std::runtime_error("ctm vs silver: refusing to overwrite existing output " + path);
    if (teacherA20 && std::filesystem::exists(progressPath))
        throw std::runtime_error("ctm vs silver: refusing to overwrite existing progress " + progressPath);
    std::ofstream states(statesPath), armsOut(armsPath), samples(samplesPath);
    if (!states || !armsOut || !samples) throw std::runtime_error("ctm vs silver: cannot open outputs");
    const std::string rootsPath = outPrefix + ".roots.jsonl";
    std::ofstream rootsOut;
    RootRegretProbe probe;
    if (armSet == "rootregret") {
        if (std::filesystem::exists(rootsPath))
            throw std::runtime_error("ctm vs silver: refusing to overwrite existing output " + rootsPath);
        rootsOut.open(rootsPath);
        if (!rootsOut) throw std::runtime_error("ctm vs silver: cannot open " + rootsPath);
        probe.out = &rootsOut;
    }
    std::ofstream progress;
    if (teacherA20) {
        progress.open(progressPath);
        if (!progress) throw std::runtime_error("ctm vs silver: cannot open progress");
    }
    samples << "stateId,forecaster,k,outcome,curHp,maxHp,gold,potionCount,potions,relics,deckHash,"
               "smokeBombUsed,stolenGold\n";
    states << "stateId,sourceSeed,fightIdx,act,floor,roomClass,encounter,preHp,preMaxHp,prePotions,"
              "sourceWon,sourceTerminalHp,sourceValid,ctmSupported,ctmReason,ctmPDeath,ctmMeanHpWin,"
              "ctmExpectedHp,ctmForecastCpuUs,ctmSampleCpuUs";
    if (ctmOnly)
        states << ",candSupported,candReason,candPDeath,candMeanHpWin,candExpectedHp,candForecastCpuUs,"
                  "candSampleCpuUs";
    if (teacherA20)
        states << ",sourcePostHp,sourceRawHp,sourceRawMaxHp,sourceRawOutcome,sourceRawCaptureCount";
    states << '\n';
    armsOut << "stateId,sourceSeed,fightIdx,arm,k,budget,prior,redraw,redrawSeed,won,terminalHp,"
               "cpuSeconds,simulations,decisions,valid,controlReplayMatch,quarantineReason,treeMinVisits";
    // teacher_a20 keeps its frozen analyzer schema; the other armsets add rollout counters (§479).
    if (teacherA20) armsOut << ",plannerSeed,rawHp,rawMaxHp,rawOutcome,rawCaptureCount,battleSeed";
    else armsOut << ",rolloutPlayouts,rolloutActions";
    armsOut << '\n';
    nlohmann::json armSpec = nlohmann::json::array();
    for (const auto &a : arms)
        armSpec.push_back({{"name", a.name}, {"budget", a.budget}, {"rootPrior", a.prior},
                           {"redrawCombatFuture", a.redraw}, {"replicates", a.replicates},
                           {"treeMinVisits", a.treeMinVisits}, {"finalFightLeaf", a.finalFightLeaf},
                           {"rolloutUniform", a.rollout.uniform}, {"rolloutsPerLeaf", a.rollout.perLeaf},
                           {"rolloutCardTable", a.cardTable.empty() ? nlohmann::json(nullptr) : nlohmann::json(a.cardTable)},
                           {"rolloutCardTableSha256", a.cardTable.empty() ? nlohmann::json(nullptr)
                                                                          : nlohmann::json(fileSha256(a.cardTable))},
                           {"rolloutRootTableModel", a.rootTableModel.empty() ? nlohmann::json(nullptr)
                                                                              : nlohmann::json(a.rootTableModel)},
                           {"rolloutRootTableModelSha256", a.rootTableModel.empty() ? nlohmann::json(nullptr)
                                                                   : nlohmann::json(fileSha256(a.rootTableModel))},
                           {"priorModel", a.priorModel.empty() ? nlohmann::json(nullptr) : nlohmann::json(a.priorModel)},
                           {"priorModelSha256", a.priorModel.empty() ? nlohmann::json(nullptr)
                                                                     : nlohmann::json(fileSha256(a.priorModel))}});
    if (armSet == "priorpl")
        for (std::size_t i = 0; i < arms.size(); ++i) armSpec[i]["rolloutPrior"] = arms[i].rollout.prior;
    if (armSet == "maxbackup")
        for (std::size_t i = 0; i < arms.size(); ++i) {
            const auto &r = arms[i].rollout.blockRule;
            armSpec[i]["maxBackup"] = arms[i].maxBackup;
            armSpec[i]["blockRule"] = {{"blockFirstMargin", r.blockFirstMargin},
                                       {"blockLethalCheck", r.blockLethalCheck}, {"blockOffset", r.blockOffset}};
        }
    if (armSet == "leafhead")
        for (std::size_t i = 0; i < arms.size(); ++i)
            armSpec[i]["leafHead"] = !arms[i].leafHead ? nlohmann::json(nullptr) : nlohmann::json{
                {"path", leafHeadEnv.path}, {"sha256", fileSha256(leafHeadEnv.path)},
                {"trunk", leafHeadEnv.trunkPath}, {"trunkSha256", fileSha256(leafHeadEnv.trunkPath)},
                {"blend", leafHeadEnv.blend}, {"turnPenalty", leafHeadEnv.turnPenalty},
                {"winCap", leafHeadEnv.winCap}};
    for (std::size_t i = 0; i < arms.size(); ++i)
        if (const auto &p = arms[i].params)
            armSpec[i]["searchParams"] = {{"exploration", p->exploration}, {"explorationChance", p->explorationChance},
                {"chanceWideningC", p->chanceWideningC}, {"chanceWideningAlpha", p->chanceWideningAlpha},
                {"endTurnWideningC", p->endTurnWideningC}, {"endTurnWideningAlpha", p->endTurnWideningAlpha}};
    int completeSources = 0, validSources = 0, nStates = 0, controlMatches = 0, controlMismatches = 0;
    int ctmSupported = 0, invalidArmRows = 0, candidateSupported = 0, capturedStates = 0, hallwaySkipped = 0;
    std::map<std::string, int> unsupportedReasons;
    nlohmann::json perSeed = nlohmann::json::array();
    constexpr int kTimingReps = 20;
    constexpr int kCtmSamples = 32;
    for (int i = 0; i < nSeeds; ++i) {
        VwinCollector capture;
        capture.sourceSeed = static_cast<std::uint64_t>(seedOffset + i);
        const auto sourceCpuStart = vwinThreadCpuNanos();
        const auto checkpoint = [&](nlohmann::json record) {
            if (!teacherA20) return;
            record["sourceSeed"] = capture.sourceSeed;
            record["elapsedCpuSeconds"] = double(vwinThreadCpuNanos() - sourceCpuStart) / 1e9;
            ctmTeacherA20Checkpoint(states, armsOut, samples, progress, record);
        };
        checkpoint({{"event", "source_start"}});
        capture.captureBoss = true;
        capture.captureAllCombatEntries = true;
        capture.captureRawCombatEntries = teacherA20;
        CombatEvalSeedResult source;
        if (teacherA20) {
            CtmTeacherA20Scope plain(false, 0, nullptr, std::nullopt);
            source = runCombatEvalGenSeed(capture.sourceSeed, sims, asc, teacher, false, &capture);
        } else {
            RootPriorScope plain(false);
            source = runCombatEvalGenSeed(capture.sourceSeed, sims, asc, teacher, false, &capture);
        }
        if (source.trajectoryComplete) ++completeSources;
        if (source.trajectoryValid) ++validSources;
        checkpoint({{"event", "trajectory_complete"}, {"capturedFights", capture.bossEntries.size()},
            {"finalFloor", source.finalFloor}, {"valid", source.trajectoryValid}});
        perSeed.push_back({{"seed", capture.sourceSeed}, {"complete", source.trajectoryComplete},
                           {"valid", source.trajectoryValid}, {"fights", capture.bossEntries.size()},
                           {"finalFloor", source.finalFloor},
                           {"won", source.finalOutcome == GameOutcome::PLAYER_VICTORY}});
        std::set<std::pair<int, std::string>> selectedSlots;
        nlohmann::json captured = nlohmann::json::array(), selected = nlohmann::json::array();
        std::set<std::string> selectedIds;
        if (teacherA20) for (const auto &entry : capture.bossEntries) {
            const auto id = "s" + std::to_string(entry.pre->seed) + "-f" + std::to_string(entry.fightIdx);
            captured.push_back({{"stateId", id}, {"fightIdx", entry.fightIdx}, {"act", entry.act},
                {"roomClass", entry.roomClass}, {"floor", entry.floor}});
            if (teacherA20 && ctmTeacherA20Select(entry.act, entry.roomClass, selectedSlots)) {
                selected.push_back(id);
                selectedIds.insert(id);
            }
        }
        capturedStates += static_cast<int>(capture.bossEntries.size());
        if (teacherA20) {
            perSeed.back()["captured"] = captured;
            perSeed.back()["capturedCount"] = captured.size();
            perSeed.back()["selectedStateIds"] = selected;
            perSeed.back()["selectedCount"] = selected.size();
            perSeed.back()["finalHp"] = source.finalHp;
            perSeed.back()["finalOutcome"] = source.finalOutcome == GameOutcome::PLAYER_VICTORY ? "VICTORY"
                : source.finalOutcome == GameOutcome::PLAYER_LOSS ? "DEATH" : "UNDECIDED";
            perSeed.back()["fatalFailure"] = source.fatalFailure;
            perSeed.back()["simulatorHealthFailures"] = source.simulatorHealthFailures;
            perSeed.back()["invalidCombatRows"] = source.invalidCombatRows;
        }
        for (auto &entry : capture.bossEntries) {
            if (armSet == "finalleaf" && !(entry.act == 3 && entry.roomClass == "BOSS")) continue;
            if (hallwayEvery > 1 && entry.roomClass == "NORMAL"
                    && ctmSilverReplicateSeed(entry.pre->seed, entry.fightIdx, 0, 0x4A11)
                           % static_cast<std::uint64_t>(hallwayEvery) != 0) {
                ++hallwaySkipped;
                continue;
            }
            const auto stateId = "s" + std::to_string(entry.pre->seed) + "-f" + std::to_string(entry.fightIdx);
            if (teacherA20 && !selectedIds.count(stateId)) continue;
            const auto stateCpuStart = vwinThreadCpuNanos();
            checkpoint({{"event", "state_start"}, {"stateId", stateId}, {"fightIdx", entry.fightIdx},
                {"act", entry.act}, {"floor", entry.floor}, {"roomClass", entry.roomClass}, {"encounter", entry.encounter}});
            if (teacherA20 && entry.rawPost)
                ctmSilverWriteSample(samples, stateId, "source", 0, ctmSilverRawOutcome(entry.sourceWon, *entry.rawPost), *entry.rawPost);
            const GameContext &pre = *entry.pre;
            const auto encounter = pre.info.encounter;
            // CTM forecast and one sample, as the OOC planner prepares them.
            const auto input = one_combat::captureCombatPredictorInput(pre, encounter, potionKeepValue(pre));
            struct CtmScore { one_combat::CombatRuntimeSupport support;
                              double pDeath = -1, meanHpWin = -1, expectedHp = -1, forecastUs = -1, sampleUs = -1; };
            const auto scoreCtm = [&](const one_combat::EntropicBrewFallbackCombatTransitionSampler &model,
                                      const char *forecaster) {
                CtmScore r;
                r.support = model.support(pre, input);
                if (!r.support.supported) return r;
                const auto e = model.expectation(pre, input);
                if (!e.supported) throw std::runtime_error("ctm vs silver: supported state without expectation");
                double mass = 0, hp = 0;
                for (std::size_t b = 0; b < e.winningHpHistogram.size(); ++b) {
                    mass += e.winningHpHistogram[b];
                    hp += double(e.winningHpMin + int(b)) * e.winningHpHistogram[b];
                }
                r.pDeath = e.death;
                r.meanHpWin = mass > 0 ? hp / mass : 0.0;
                r.expectedHp = (1.0 - r.pDeath) * r.meanHpWin;
                std::uint64_t t0 = vwinThreadCpuNanos();
                for (int rep = 0; rep < kTimingReps; ++rep) {
                    const auto in = one_combat::captureCombatPredictorInput(pre, encounter, potionKeepValue(pre));
                    const auto x = model.expectation(pre, in);
                    if (!x.supported) throw std::runtime_error("ctm vs silver: timing expectation unsupported");
                }
                r.forecastUs = static_cast<double>(vwinThreadCpuNanos() - t0) / 1e3 / kTimingReps;
                std::mt19937_64 sampleRng(ctmSilverReplicateSeed(entry.pre->seed, entry.fightIdx, 0, 0x5A3B1E));
                t0 = vwinThreadCpuNanos();
                for (int rep = 0; rep < kTimingReps; ++rep) {
                    const auto in = one_combat::captureCombatPredictorInput(pre, encounter, potionKeepValue(pre));
                    const auto prepared = model.prepare(pre, in);
                    const auto sample = prepared->sample(sampleRng);
                    if (teacherA20 && sample.outcome == one_combat::CombatRuntimeSample::Outcome::UNSUPPORTED)
                        throw std::runtime_error("ctm vs silver: teacher_a20 supported state produced unsupported timing sample");
                }
                r.sampleUs = static_cast<double>(vwinThreadCpuNanos() - t0) / 1e3 / kTimingReps;
                // Forecast samples of the whole post-combat state, as the planner draws them.
                std::mt19937_64 drawRng(ctmSilverReplicateSeed(entry.pre->seed, entry.fightIdx, 1, 0x5A3B1E));
                const auto prepared = model.prepare(pre, input);
                for (int k = 0; k < kCtmSamples; ++k) {
                    const auto x = prepared->sample(drawRng);
                    using O = one_combat::CombatRuntimeSample::Outcome;
                    const char *o = x.outcome == O::DEATH ? "DEATH" : x.outcome == O::VICTORY ? "VICTORY"
                        : x.outcome == O::ESCAPE ? "ESCAPE" : "UNSUPPORTED";
                    if (teacherA20 && x.outcome == O::UNSUPPORTED)
                        throw std::runtime_error("ctm vs silver: teacher_a20 supported state produced unsupported sample");
                    ctmSilverWriteSample(samples, stateId, forecaster, k, o, x.rawPost);
                }
                return r;
            };
            const auto prod = scoreCtm(ctm, "ctm");
            const auto &support = prod.support;
            if (support.supported) ++ctmSupported;
            else if (teacherA20) ++unsupportedReasons[support.reason];
            const double pDeath = prod.pDeath, meanHpWin = prod.meanHpWin, expectedHp = prod.expectedHp,
                         forecastUs = prod.forecastUs, sampleUs = prod.sampleUs;
            // The candidate (CTM-only mode) draws with the same seeds as production.
            std::optional<CtmScore> cand;
            if (candidate) {
                cand = scoreCtm(*candidate, "ctm_r2");
                if (cand->support.supported) ++candidateSupported;
            }
            states << stateId << ',' << entry.pre->seed << ',' << entry.fightIdx << ',' << entry.act << ','
                   << entry.floor << ',' << entry.roomClass << ',' << csvQuote(entry.encounter) << ','
                   << pre.curHp << ',' << pre.maxHp << ',' << pre.potionCount << ',' << entry.sourceWon << ','
                   << entry.terminalHp << ',' << (entry.sourceTrajectoryValid && entry.labelValid ? 1 : 0) << ','
                   << (support.supported ? 1 : 0) << ',' << csvQuote(support.supported ? "supported" : support.reason)
                   << ',' << std::setprecision(9) << pDeath << ',' << meanHpWin << ',' << expectedHp << ','
                   << forecastUs << ',' << sampleUs;
            if (cand)
                states << ',' << (cand->support.supported ? 1 : 0) << ','
                       << csvQuote(cand->support.supported ? "supported" : cand->support.reason) << ','
                       << cand->pDeath << ',' << cand->meanHpWin << ',' << cand->expectedHp << ','
                       << cand->forecastUs << ',' << cand->sampleUs;
            if (teacherA20)
                states << ',' << entry.postAfterBattleHp << ',' << (entry.rawPost ? entry.rawPost->curHp : -1)
                    << ',' << (entry.rawPost ? entry.rawPost->maxHp : -1) << ','
                    << (entry.rawPost ? ctmSilverRawOutcome(entry.sourceWon, *entry.rawPost) : "MISSING")
                    << ',' << entry.rawCaptureCount;
            states << '\n';
            ++nStates;
            checkpoint({{"event", "ctm_complete"}, {"stateId", stateId}, {"supported", support.supported},
                {"phaseCpuSeconds", double(vwinThreadCpuNanos() - stateCpuStart) / 1e9}});
            if (teacherA20 && !support.supported) {
                checkpoint({{"event", "state_complete"}, {"stateId", stateId}});
                continue;
            }
            bool controlMatch = false;
            for (const auto &arm : arms) {
                for (int k = 0; k < arm.replicates; ++k) {
                    const auto armCpuStart = vwinThreadCpuNanos();
                    checkpoint({{"event", "arm_start"}, {"stateId", stateId}, {"arm", arm.name},
                        {"k", k}, {"budget", arm.budget}});
                    const std::uint64_t redrawSeed = arm.redraw
                        ? ctmSilverReplicateSeed(entry.pre->seed, entry.fightIdx, k, 0xC0FFEE07) : 0;
                    VwinBossEntry replay;
                    replay.pre = std::make_unique<GameContext>(detachedCounterfactualCopy(*entry.pre));
                    if (arm.redraw) {
                        if (teacherA20) ctmTeacherA20RedrawCombatFuture(*replay.pre, redrawSeed);
                        else ctmSilverRedrawCombatFuture(*replay.pre, redrawSeed);
                    }
                    replay.path = entry.path;
                    replay.agent = entry.agent;
                    replay.policy = entry.policy;
                    replay.fightIdx = entry.fightIdx;
                    std::optional<std::uint64_t> plannerSeed;
                    if (arm.redraw) plannerSeed = ctmSilverReplicateSeed(entry.pre->seed, entry.fightIdx, k, 0x91A77E2);
                    const auto *priorNet = arm.priorModel.empty() ? nullptr : priorNets.at(arm.priorModel).get();
                    std::optional<one_combat::CombatTransitionPersistentState> rawPost;
                    int rawCaptureCount = 0;
                    const auto evaluate = [&] {
                        one_combat::CombatTransitionRawObserverScope rawScope(
                            [&](const BattleContext &, GameContext &raw) {
                                ++rawCaptureCount;
                                if (!rawPost) rawPost = one_combat::captureCombatTransitionState(raw);
                            });
                        return vwinRunBossArm(replay, arm.budget);
                    };
                    VwinArmResult result;
                    if (teacherA20) {
                        CtmTeacherA20Scope scope(arm.prior, arm.treeMinVisits, priorNet, plannerSeed);
                        result = evaluate();
                    } else {
                        PlannerSeedScope plannerScope(plannerSeed);
                        RootPriorScope priorScope(arm.prior);
                        TreePriorScope treeScope(arm.treeMinVisits);
                        PriorNetScope netScope(priorNet);
                        // Control replays the source fight, which ran with the process default
                        // final-fight leaf (ADR-0035: on); forcing it off desynchronized every
                        // run-ending fight whose decisions the leaf changes.
                        std::optional<FinalFightLeafScope> leafScope;
                        if (arm.name != "control") leafScope.emplace(arm.finalFightLeaf);
                        std::optional<RolloutScope> rolloutScope;
                        if ((armSet == "rollout479" || armSet == "uniformpl" || armSet == "priorpl"
                                    || armSet == "maxbackup" || armSet == "leafhead") && arm.name != "control") {
                            auto rollout = arm.rollout;
                            // leafhead: production's boss prior playouts (ADR-0050, boss rooms only by ADR-0056).
                            if (armSet == "leafhead" && entry.roomClass == "BOSS") rollout.prior = true;
                            rolloutScope.emplace(rollout);
                        }
                        MaxBackupScope maxBackupScope(arm.maxBackup);
                        std::optional<LeafHeadScope> leafHeadScope;
                        if (arm.leafHead)
                            leafHeadScope.emplace(search::SilverSearcher::LeafHead{
                                &leafHead, &leafHeadTrunk, leafHeadEnv.blend, leafHeadEnv.turnPenalty,
                                leafHeadEnv.winCap});
                        RolloutRootTableScope rootTableScope(arm.rootTableModel.empty() ? nullptr
                                                             : priorNets.at(arm.rootTableModel).get());
                        std::optional<SearchParamsScope> paramsScope;
                        if (arm.params) paramsScope.emplace(*arm.params);
                        struct ObserverScope {
                            ~ObserverScope() { search::g_nativeSilverRootObserver = nullptr; }
                        } observerScope;
                        if (probe.out && arm.name == "base2500") {
                            probe.stateId = stateId; probe.sourceSeed = entry.pre->seed;
                            probe.fightIdx = entry.fightIdx; probe.act = entry.act; probe.floor = entry.floor;
                            probe.roomClass = entry.roomClass; probe.encounter = entry.encounter;
                            search::g_nativeSilverRootObserver = [&](const search::NativeSilverRootView &view) {
                                probe.observe(view);
                            };
                        }
                        result = evaluate();
                    }
                    if (teacherA20 && !result.valid && ctmTeacherA20ValidEscape(result.quarantineReason,
                            result.won, result.terminalHp, rawPost, rawCaptureCount)) {
                        result.valid = true;
                        result.quarantineReason.clear();
                    }
                    if (rawPost) {
                        const char *o = result.won == 0 ? "DEATH" : rawPost->smokeBombUsed ? "ESCAPE"
                            : result.won == 1 ? "VICTORY" : "UNDECIDED";
                        ctmSilverWriteSample(samples, stateId, arm.name, k, o, *rawPost);
                    }
                    const bool isControl = arm.name == "control";
                    if (isControl) {
                        controlMatch = result.valid && entry.labelValid && result.won == entry.sourceWon
                            && result.terminalHp == entry.terminalHp
                            && result.postAfterBattleHp == entry.postAfterBattleHp
                            && result.firstActionBits == entry.firstActionBits;
                        if (teacherA20)
                            controlMatch = controlMatch && rawCaptureCount == 1 && entry.rawCaptureCount == 1
                                && rawPost && entry.rawPost && one_combat::combatTransitionStateJson(*rawPost)
                                    == one_combat::combatTransitionStateJson(*entry.rawPost);
                        if (controlMatch) ++controlMatches; else ++controlMismatches;
                    }
                    const bool rawValid = !teacherA20 || (rawPost && rawCaptureCount == 1);
                    const bool valid = result.valid && entry.sourceTrajectoryValid && controlMatch && rawValid;
                    std::string reason = result.quarantineReason;
                    if (reason.empty() && !rawValid) reason = rawCaptureCount > 1 ? "repeated_raw_capture" : "missing_raw_capture";
                    if (reason.empty() && !entry.sourceTrajectoryValid) reason = "source_trajectory_invalid";
                    if (reason.empty() && !controlMatch)
                        reason = isControl ? "control_replay_mismatch" : "control_state_invalid";
                    if (!valid) ++invalidArmRows;
                    armsOut << stateId << ',' << entry.pre->seed << ',' << entry.fightIdx << ',' << arm.name << ','
                            << k << ',' << arm.budget << ',' << (arm.prior ? 1 : 0) << ',' << (arm.redraw ? 1 : 0)
                            << ',' << redrawSeed << ',' << result.won << ',' << result.terminalHp << ','
                            << std::setprecision(9) << result.cpuSeconds << ',' << result.simulations << ','
                            << result.decisions << ',' << (valid ? 1 : 0) << ','
                            << (isControl ? (controlMatch ? 1 : 0) : -1) << ',' << csvQuote(reason) << ','
                            << arm.treeMinVisits;
                    if (teacherA20)
                        armsOut << ',' << plannerSeed.value_or(0) << ',' << (rawPost ? rawPost->curHp : -1)
                            << ',' << (rawPost ? rawPost->maxHp : -1) << ','
                            << (rawPost ? ctmSilverRawOutcome(result.won, *rawPost) : "MISSING")
                            << ',' << rawCaptureCount << ',' << replay.pre->seed;
                    else armsOut << ',' << result.rolloutPlayouts << ',' << result.rolloutActions;
                    armsOut << '\n';
                    checkpoint({{"event", "arm_complete"}, {"stateId", stateId}, {"arm", arm.name},
                        {"k", k}, {"budget", arm.budget}, {"combatCpuSeconds", result.cpuSeconds},
                        {"phaseCpuSeconds", double(vwinThreadCpuNanos() - armCpuStart) / 1e9},
                        {"decisions", result.decisions}, {"simulations", result.simulations}, {"valid", valid}});
                }
            }
            checkpoint({{"event", "state_complete"}, {"stateId", stateId}});
        }
        checkpoint({{"event", "source_complete"}, {"selectedStates", selected.size()}});
        states.flush(); armsOut.flush(); samples.flush();
        if (probe.out) rootsOut.flush();
    }
    states.close(); armsOut.close(); samples.close();
    if (probe.out) rootsOut.close();
    if (teacherA20) progress.close();
    nlohmann::json manifest = {
        {"schemaVersion", "ctm_vs_silver_forecast_v1"},
        {"producerGitSha", trainingExecutableGitSha()},
        {"producerExecutableSha256", fileSha256(g_mainBinaryPath)},
        {"teacherId", teacher.id}, {"teacherManifestSha256", fileSha256(teacherPath)},
        {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()}, {"policy", effectiveOocPolicySpecification()},
        {"seedSpec", {{"start", seedOffset}, {"count", nSeeds}, {"ascension", asc}}},
        {"rootPrior", {{"path", search::nativeSilverRootPriorPath()},
                       {"sha256", fileSha256(search::nativeSilverRootPriorPath())},
                       {"weight", search::nativeSilverRootPriorWeight()}}},
        {"ctm", {{"fast", fastModel}, {"fastSha256", fileSha256(fastModel)},
                 {"standard", standardModel}, {"standardSha256", fileSha256(standardModel)},
                 {"activeLizard", true}, {"timingReps", kTimingReps}, {"forecastSamples", kCtmSamples}}},
        {"redraw", "six BattleContext RNG streams (ai, cardRandom, misc, monsterHp, potion, shuffle) reseeded, counters kept"},
        {"ctmOnly", ctmOnly},
        {"candidate", ctmOnly ? nlohmann::json{{"candidateId", candidateId},
            {"fast", candidateFast}, {"fastSha256", fileSha256(candidateFast)},
            {"standard", candidateStandard}, {"standardSha256", fileSha256(candidateStandard)},
            {"manifestSha256", std::getenv("STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256")},
            {"activeLizard", true}, {"supported", candidateSupported}} : nlohmann::json(nullptr)},
        {"arms", armSpec}, {"armSet", armSet.empty() ? "forecast408" : armSet}, {"sources", std::move(perSeed)},
        {"integrity", {{"completeSources", completeSources}, {"validSources", validSources},
            {"states", nStates}, {"ctmSupported", ctmSupported}, {"controlReplayMatches", controlMatches},
            {"controlReplayMismatches", controlMismatches}, {"invalidArmRows", invalidArmRows},
            {"hallwayEvery", hallwayEvery}, {"hallwaySkipped", hallwaySkipped}}},
        {"outputs", {{"statesSha256", fileSha256(statesPath)}, {"armsSha256", fileSha256(armsPath)},
                     {"samplesSha256", fileSha256(samplesPath)}}}
    };
    if (probe.out) {
        nlohmann::json probeArms = nlohmann::json::array();
        for (const auto &a : rootRegretArms())
            probeArms.push_back({{"name", a.name}, {"budget", a.budget}, {"replicates", a.reps},
                {"exploration", a.params.exploration}, {"explorationChance", a.params.explorationChance},
                {"chanceWideningC", a.params.chanceWideningC}, {"chanceWideningAlpha", a.params.chanceWideningAlpha},
                {"endTurnWideningC", a.params.endTurnWideningC}, {"endTurnWideningAlpha", a.params.endTurnWideningAlpha}});
        manifest["rootRegret"] = {{"every", probe.every}, {"refSims", probe.refSims}, {"refReplicates", 2},
            {"arms", probeArms}, {"observedRoots", probe.observed}, {"probedRoots", probe.probed},
            {"probeCpuSeconds", probe.cpuSeconds}, {"rootsSha256", fileSha256(rootsPath)},
            {"rootRow", "ref: 2 x [[bits, visits, q]] per root edge; arms: name -> [[edgeIndex, bits, visits]] per replicate"}};
    }
    if (teacherA20) {
        manifest["schemaVersion"] = teacherLarge ? "ctm_vs_silver_teacher_a20_large_v1" : "ctm_vs_silver_teacher_a20_v2";
        manifest["producerExecutablePath"] = std::filesystem::absolute(g_mainBinaryPath).string();
        manifest["teacherPath"] = std::filesystem::absolute(teacherPath).string();
        manifest["ctm"]["candidateId"] = ctm.fastRuntime().identity().at("candidateId");
        manifest["ctm"]["manifestPath"] = std::filesystem::absolute(candidateManifest).string();
        manifest["ctm"]["manifestSha256"] = fileSha256(candidateManifest);
        manifest["ctm"]["loadedIdentity"] = ctm.fastRuntime().identity();
        manifest["selection"] = {
            {"rule", "first_captured_entry_per_fixed_slot_before_outcome_or_support_filtering"},
            {"slots", nlohmann::json::array({
                {{"act",1},{"roomClass","NORMAL"}}, {{"act",1},{"roomClass","ELITE"}},
                {{"act",1},{"roomClass","BOSS"}}, {{"act",2},{"roomClass","ELITE"}},
                {{"act",2},{"roomClass","BOSS"}}, {{"act",3},{"roomClass","BOSS"}}})},
            {"maxPerSource", 6}, {"absentSlotPolicy", "skip_no_substitution"},
            {"unsupportedPolicy", "retain_state_and_source_raw_exclude_all_forecasts_no_substitution"}
        };
        manifest["redraw"] = "A20 battle seed plus six GC streams redrawn; ordinary init derives four correlated streams from battleSeed+floor, misc/potion retain redrawn GC streams; Colosseum continuation retains six redrawn GC streams";
        manifest["redrawKernel"] = {
            {"id", "teacher_a20_native_init_v1"}, {"engine", "std::mt19937_64"},
            {"drawOrder", {"gc.seed", "gc.aiRng", "gc.cardRandomRng", "gc.miscRng",
                "gc.monsterHpRng", "gc.potionRng", "gc.shuffleRng"}},
            {"gcCountersPreservedBeforeInit", true}, {"ordinaryInitFourCountersReset", true},
            {"redrawSeedSalt", 0xC0FFEE07ULL}, {"plannerSeedSalt", 0x91A77E2ULL},
            {"ctmSeedSalt", 0x5A3B1EULL}, {"sharedSilverReplicates", true},
            {"sourceControlOriginalFuture", true}
        };
        manifest["sourceControl"] = {
            {"budget", 10000}, {"rootPrior", false}, {"treeMinVisits", 0},
            {"budgetPolicy", "flat"}, {"skipSingletonRoots", false},
            {"controlEquality", "source terminal labels, first action, post-callback HP, and exact RAW CombatTransitionPersistentState JSON including combat RNG"}
        };
        manifest["environment"] = teacher.specification.at("environment");
        for (const auto *name : {"STS_CTMSILVER_ARMSET", "STS_CTMSILVER_CANDIDATE_FAST",
                "STS_CTMSILVER_CANDIDATE_STANDARD", "STS_CTM_RESEARCH_CANDIDATE_MANIFEST",
                "STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256", "STS_CTMSILVER_MLP_PRIOR",
                "STS_SILVER_ROOT_PRIOR", "STS_SILVER_ROOT_PRIOR_WEIGHT"})
            manifest["environment"][name] = env(name);
        if (teacherLarge) manifest["environment"]["STS_CTMSILVER_LARGE_ANCHOR"] = env("STS_CTMSILVER_LARGE_ANCHOR");
        manifest["integrity"]["capturedStates"] = capturedStates;
        manifest["integrity"]["selectedStates"] = nStates;
        manifest["integrity"]["ctmUnsupported"] = nStates - ctmSupported;
        manifest["integrity"]["unsupportedReasons"] = unsupportedReasons;
        manifest["outputs"]["statesPath"] = std::filesystem::absolute(statesPath).string();
        manifest["outputs"]["armsPath"] = std::filesystem::absolute(armsPath).string();
        manifest["outputs"]["samplesPath"] = std::filesystem::absolute(samplesPath).string();
        manifest["outputs"]["progressPath"] = std::filesystem::absolute(progressPath).string();
        manifest["outputs"]["progressSha256"] = fileSha256(progressPath);
    }
    std::ofstream manifestOut(manifestPath);
    if (!manifestOut) throw std::runtime_error("ctm vs silver: cannot write manifest");
    manifestOut << manifest.dump(2) << '\n';
    std::cout << "ctm vs silver teacher=" << teacher.id << " sourceValid=" << validSources << '/' << nSeeds
              << " states=" << nStates << " ctmSupported=" << ctmSupported << " control-replay="
              << controlMatches << '/' << controlMatches + controlMismatches << " -> " << outPrefix << "\n";
}
