// one_combat/bestbench.cpp -- bestbench: the single-arm readout of the deployed out-of-combat stack (BenchProgress, bestBench).
// Moved verbatim from apps/one_combat.cpp (Refactor G8, move-only split).

#include "one_combat/driver_shared.h"
#include "one_combat/one_combat_internal.h"
#include "one_combat/heart1_policy.h"

using namespace sts;

// ---------------------------------------------------------------------------
// Live progress line for long parallel benches. Threads call tick() as each run
// finishes; it prints an in-place (\r) status to stderr -- completed/total,
// running win%/floor/HP, elapsed + ETA -- throttled to ~4 Hz. Only draws when
// stderr is a TTY, so redirected A/B logs stay clean. Call done() at the end.
struct BenchProgress {
    int total; const char *label;
    std::atomic<int> n{0}, wins{0};
    std::atomic<long long> floor{0}, hp{0};
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    std::atomic<double> lastDraw{-1.0};
    bool tty = isatty(fileno(stderr));
    BenchProgress(int total_, const char *label_) : total(total_), label(label_) {}
    void tick(bool won, int fl, int h) {
        int d = ++n; wins += won; floor += fl; hp += h;
        if (!tty) return;
        double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        double last = lastDraw.load();
        if (d != total && (el - last) < 0.25) return;         // throttle
        if (!lastDraw.compare_exchange_strong(last, el)) return;
        double eta = d ? el / d * (total - d) : 0;
        std::fprintf(stderr, "\r  %s [%d/%d] %.0f%%  win%%=%.1f floor=%.1f hp=%.1f  %.0fs eta %.0fs      ",
                     label, d, total, 100.0 * d / total,
                     100.0 * wins / d, (double)floor / d, (double)hp / d, el, eta);
        std::fflush(stderr);
    }
    void done() { if (tty) std::fprintf(stderr, "\r\033[K"); }  // clear the line
};


// Single-arm readout of the CURRENT BEST out-of-combat stack: native floor-V
// card picks (skip@g_cardSkipThresh, default -0.5) + heuristic path + shop-V,
// with the default win-rate rest layer (g_restWin, heal-vs-upgrade in P(win)
// units) and optional legacy rest-V via STS_REST_V=1. Use this as the baseline
// arm for new experiments. Serverless under default native OOC.
static std::string benchTimestampUtc() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    char buf[32] = {};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

bool bestBench(int sims, int nSeeds, int asc, std::uint64_t seedOffset,
                      const std::string &resultsFile, const std::string &objective) {
    const bool restV = deployedRestV();
    std::cout << "BEST stack config: skip@" << g_cardSkipThresh
              << "  rest=" << (g_restWin ? "win-rate" : "default")
              << (restV ? "+legacy-rest-V" : "")
              << "  shop-V=ON  path=" << (g_pathV ? "model-driven" : "heuristic")
              << "  shop-beam=" << (g_oocShopBeam ? "ON" : "off")
              << "  native-OOC=" << (g_nativeOoc ? "ON" : "OFF")
              << "  keys=" << (g_collectKeys ? "collect" : "skip")
              << "  searcher=" << "Silver"
              << "  fair-play"
              << "  seeds " << seedOffset << ".." << seedOffset + nSeeds - 1
              << "  asc " << asc << "  sims " << sims << "  threads " << numThreads() << "\n";
    std::cout << "BEST models: floor=" << (g_floorNet.ok ? g_floorNet.path : "MISSING")
              << "  win=" << (g_winNet.ok ? g_winNet.path : "not loaded")
              << "\n";
    // Optional per-seed output powers the adaptive self-play gate. Rows are
    // flushed as runs finish, so the dashboard gets live progress and a killed
    // benchmark leaves valid results. The caller owns truncation; batches append.
    std::ofstream results;
    if (!resultsFile.empty()) {
        results.open(resultsFile, std::ios::app);
        if (!results) {
            // An unwritable path used to drop every row and exit 0.
            std::cerr << "bestbench: cannot open results file " << resultsFile << " for append\n";
            return false;
        }
        if (results.tellp() == 0) {
            results << "seed,won,floor,act,hpEnd,maxHp,fightsLost,deathCombat,deathEncounter,sec\n";
            results.flush();
        }
        sts::BenchConfigSidecar meta;
        meta.objective = objective;
        meta.argv = g_mainArgv;
        meta.timestamp = benchTimestampUtc();
        meta.seedLo = seedOffset;
        meta.seedHi = seedOffset + (std::uint64_t)(nSeeds > 0 ? nSeeds - 1 : 0);
        meta.nSeeds = nSeeds; meta.asc = asc; meta.sims = sims; meta.threads = numThreads();
        meta.cardSkipThresh = g_cardSkipThresh;
        meta.restPolicy = g_restWin ? "win-rate" : "default";
        meta.restV = restV; meta.shopV = true; meta.nativeOoc = g_nativeOoc;
        meta.pathMode = g_pathV ? "model-driven" : "heuristic";
        meta.shopBeam = g_oocShopBeam; meta.collectKeys = g_collectKeys;
        meta.fairPlay = true;
        // Native Silver is the only combat backend (ADR-0022); the vendored-era
        // keys keep their schema with the native values.
        meta.silverSearchEnabled = search::nativeSilverBackendInstalled();
        meta.stsSilverSearchEffective = meta.silverSearchEnabled;
        meta.effectiveCombatBackend = "native_silver";
        meta.silverReuseCapMode = "allocated";
        meta.silverReuseCap = search::nativeSilverReuseCap();
        meta.silverUpstreamSha = "";
        meta.executableGitSha = trainingExecutableGitSha();
        meta.silverScalingDiagnosticFile = "";
        meta.silverStickyQualityFile = "";
        meta.silverAdaptiveEnabled = search::nativeSilverAdaptiveEnabled();
        meta.silverAdaptiveRetainedOnly = meta.silverAdaptiveEnabled;
        meta.silverAdaptiveTopShare = meta.silverAdaptiveEnabled ? search::nativeSilverAdaptiveTopGap() : 0.0;
        meta.silverExactRootBudgets = search::nativeSilverExactRootBudgets();
        meta.silverExactVisitLock = false;
        meta.silverRhoRacing = false;
        if (search::nativeSilverLearnedStopEnabled()) {
            meta.silverLearnedStopModel = search::nativeSilverStopModelId();
            meta.silverLearnedStopThreshold = search::nativeSilverLearnedStopThreshold();
            meta.silverLearnedStopBossFallback = search::nativeSilverLearnedStopBossFallback();
            meta.silverLearnedStopBossMax = search::nativeSilverLearnedStopBossMax();
        }
        if (!search::nativeSilverRootPriorPath().empty()) {
            meta.silverRootPrior = search::nativeSilverRootPriorPath();
            meta.silverRootPriorSha256 = fileSha256(meta.silverRootPrior);
            meta.silverRootPriorWeight = search::nativeSilverRootPriorWeight();
            meta.silverTreePriorMinVisits = search::nativeSilverTreePriorMinVisits();
        }
        if (g_oocStrategicTokNet.ok) {
            meta.oocStrategicTokNet = g_oocStrategicTokNet.path;
            meta.oocStrategicTokNetSha256 = fileSha256(meta.oocStrategicTokNet);
            meta.oocStrategicTokConstGuard = g_oocStrategicTokNet.constGuard;
        }
        if (one_combat::oocGbmRankerEnabled()) {
            meta.oocGbmRanker = std::getenv("STS_OOC_GBM_RANKER");
            meta.oocGbmRankerSha256 = fileSha256(meta.oocGbmRanker);
        }
        meta.oocMcts = one_combat::liveOocMctsEnabled();
        meta.heart1WingBootsCounter = one_combat::heart1::wingBootsCounter() ? 1 : 0;
        meta.stopAfterAct = g_stopAfterAct;
        if (g_forceRelic != RelicId::INVALID)
            meta.forceRelic = relicEnumNames[static_cast<int>(g_forceRelic)];
        meta.oocPolicy = effectiveOocPolicySpecification().dump();
        meta.floorModel = g_floorNet.ok ? g_floorNet.path : "MISSING";
        meta.winModel = g_winNet.ok ? g_winNet.path : "not loaded";
        meta.combatVNet = "off";
        meta.policyNet = "off";
        meta.pvNet = "off";
        meta.distVNet = "off";
        std::ofstream sidecar(resultsFile + ".meta.json", std::ios::app);
        if (!sidecar) std::cerr << "[bestbench] warning: cannot open " << resultsFile << ".meta.json\n";
        else sidecar << sts::benchConfigSidecarLine(meta) << '\n';
    }
    int wins = 0, completed = 0; long long floor = 0, hp = 0; double sec = 0;
    std::vector<std::pair<std::uint64_t, std::string>> failures;
    // A seed whose combat aborts (CombatAbort: the backend threw search::CombatStateFailure at a stall, a
    // knowledge-tracker inconsistency, a root conversion or an invalid action) is a completed LOSS row at the floor of the abort with
    // deathEncounter=kDeathEncounterCombatAbort, not a missing row: a missing row would drop the seed from the
    // paired analysis of both arms, biasing the comparison toward the arm that aborts (benchmark protocol:
    // "an unresolved battle is a loss, not a victory"). The abort is still reported on stderr and counted here. Any other exception (a configuration or
    // I/O error, e.g. a missing model) is a seed failure: no row, [bestbench-seed-failure], exit 1.
    std::vector<std::tuple<std::uint64_t, int, std::string>> aborts;
    BenchProgress prog(nSeeds, "BEST");
    auto wall0 = std::chrono::steady_clock::now();
    const auto writeRow = [&](std::uint64_t seed, const RunResult &r) {
        #pragma omp critical(bestbench_results)
        if (results.is_open()) {
            results << seed << ',' << (r.won ? 1 : 0) << ',' << r.floor << ','
                    << r.act << ',' << r.hpEnd << ',' << r.maxHp << ','
                    << r.fightsLost << ',' << r.deathCombat << ',' << r.deathEncounter << ',' << r.sec << '\n';
            results.flush();
        }
    };
    #pragma omp parallel for reduction(+:wins,floor,hp,sec,completed) schedule(dynamic)
    for (int s = 0; s < nSeeds; ++s) {
        const std::uint64_t seed = seedOffset + (std::uint64_t)s;
        try {
            RunResult r = runFullRunOOC(seed, sims, asc, restV, true);
            wins += r.won; floor += r.floor; hp += r.hpEnd; sec += r.sec; ++completed;
            writeRow(seed, r);
            prog.tick(r.won, r.floor, r.hpEnd);
        } catch (const CombatAbort &e) {
            const RunResult &r = e.partial;
            floor += r.floor; hp += r.hpEnd; sec += r.sec; ++completed;
            writeRow(seed, r);
            #pragma omp critical(bestbench_failures)
            aborts.emplace_back(seed, r.floor, e.what());
            prog.tick(false, r.floor, r.hpEnd);
        } catch (const std::exception &e) {
            #pragma omp critical(bestbench_failures)
            failures.emplace_back(seed, e.what());
        } catch (...) {
            #pragma omp critical(bestbench_failures)
            failures.emplace_back(seed, "unknown non-standard exception");
        }
    }
    prog.done();
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();
    if (completed > 0) {
        std::printf("BEST                    win%%=%5.1f   avg_floor=%5.1f   avg_hp_end=%5.1f   cpu_sec/run=%.2f   wall=%.1fs\n",
                    100.0 * wins / completed, (double)floor / completed,
                    (double)hp / completed, sec / completed, wall);
    }
    if (!aborts.empty()) {
        std::sort(aborts.begin(), aborts.end());
        for (const auto &[seed, abortFloor, message] : aborts) {
            std::cerr << "[bestbench-combat-abort] seed=" << seed << " floor=" << abortFloor
                      << " recorded as loss (deathEncounter=" << kDeathEncounterCombatAbort << ") error=" << message << '\n';
        }
        std::cerr << "bestbench: " << aborts.size() << " combat abort(s) recorded as loss rows\n";
    }
    if (!failures.empty()) {
        std::sort(failures.begin(), failures.end());
        for (const auto &[seed, message] : failures) {
            std::cerr << "[bestbench-seed-failure] seed=" << seed << " error=" << message << '\n';
        }
        std::cerr << "bestbench: FAILED requested=" << nSeeds << " completed=" << completed
                  << " failed=" << failures.size() << '\n';
        return false;
    }
    return true;
}
