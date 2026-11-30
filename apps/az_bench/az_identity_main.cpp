// Behaviour-identity probe of the stage 1 run driver (2026-11-30; tools/agent/behaviour_identity.py tiers A2-live,
// A2-bench, A2-leaf). Plays --runs runs from --seed-base with one worker and one game in flight, answering every
// batch with the row-hash fake net of az_test_harness.h (a pure function of the row's live input), and prints one
// JSON line per finished run plus one summary line. Two builds of the driver that play alike print byte-identical
// lines, apart from the "advisory" object (wall time and throughput), which the tool drops before comparing.
//
// Configurations (RunConfig as tools/az_bench/selfplay.py builds it from the flag sets below; --map-tokens 48 is
// STS_AZ_MAP_TOKENS=48, set here before the first encoding):
//   live   the live training flags (ledger §875 FLAGS_CUR): amber2-root, merge-cards, no fast noise, rng-fix,
//          parallel nodes 4, value EMA (half-life 20, search, full moves) + HP EMA, q-rescale, c-scale 0.1,
//          explore-amber + clean keys, pick-target 0.01, Amber search rules, eval cache, force keys / rewards /
//          potions, ooc-canon, candidates 8 / 8, sims 64 / 16 at full-prob 0.25, compact samples, aux fights, enemy
//          tokens, consequences, root target policy, lazy leaf state, max-pending 0, heart log 0.1, stall log,
//          death log; keep-full 1 / keep-fast 1 (the keep draws happen either way, so play is that of the live run).
//   bench  the bench flags (amber_combat_gap_20261127/results/provenance.txt): the live rules without exploration,
//          compact samples, aux fights, root target and lazy leaf state; full-prob 0, fast sims 128, fast
//          candidates 8, keep 0 / 0; death log and stall log on (logging only).
//   leaf   bench + leaf-rollout lambda 0.5 (leaf_rollout_mix_20261129/run_arms.sh arm L50).
//
// usage: az-identity --config live|bench|leaf --seed-base N --runs R --ascension A [--search-seed S]
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "az_run_driver.h"
#include "az_test_harness.h"

using namespace sts;

namespace {

    azbench::RunConfig liveRules() {
        azbench::RunConfig c;
        c.workers = 1;
        c.gamesPerWorker = 1;
        c.utility = azbench::Utility::AMBER2_ROOT;
        c.mergeCards = true;
        c.fastNoise = false;
        c.rngFix = true;
        c.parallelNodes = 4;
        c.qRescale = true;
        c.cScale = 0.1;
        c.cVisit = 50.0;
        c.searchEmaLambda = std::pow(0.5, 1.0 / 20.0);
        c.searchEmaFullOnly = true;
        c.searchEmaHp = true;
        c.chanceOnReveal = c.crossCombat = c.simHelp = true;
        c.evalCache = true;
        c.evalCacheCap = 1024;
        c.forceKeys = true;
        c.forceRewards = true;
        c.forcePotions = true;
        c.oocCanon = true;
        c.maxPendingSamples = 0;
        c.hpWeightCombat = c.hpWeightOoc = 1.0;
        c.maxMovesPerFight = 400;
        c.pickTarget = 0.01;
        c.exploreC = 0;
        c.exploreT = 4.0;
        c.wideningC = 3.7028;
        c.wideningAlpha = 0.52389;
        c.enemyTokens = true;
        c.consequences = true;
        c.deathLog = true;
        c.stallLog = true;
        return c;
    }

    bool makeConfig(const std::string &name, azbench::RunConfig &c) {
        c = liveRules();
        if (name == "live") {
            c.fullSims = 64; c.fastSims = 16; c.fullProb = 0.25;
            c.fullCandidates = 8; c.fastCandidates = 8;
            c.keepFull = 1.0; c.keepFast = 1.0;
            c.exploreAmber = true;
            c.exploreCleanKeys = true;
            c.compactSamples = true;
            c.auxFights = true;
            c.rootTarget = 1;
            c.lazyLeafState = true;
            c.heartLogRate = 0.1;
            return true;
        }
        if (name == "bench" || name == "leaf") {
            c.fullSims = 64; c.fastSims = 128; c.fullProb = 0;
            c.fullCandidates = 16; c.fastCandidates = 8;
            c.keepFull = 0; c.keepFast = 0;
            if (name == "leaf") c.leafRolloutLambda = 0.5;
            return true;
        }
        return false;
    }

    std::string hex(std::uint64_t h) {
        char b[17];
        std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h));
        return b;
    }

    struct Json {
        std::string s = "{";
        bool first = true;
        void key(const char *k) { if (!first) s += ", "; first = false; s += '"'; s += k; s += "\": "; }
        void i(const char *k, long long v) { key(k); s += std::to_string(v); }
        void str(const char *k, const std::string &v) { key(k); s += '"' + v + '"'; }
        void raw(const char *k, const std::string &v) { key(k); s += v; }
        template <class A> void arr(const char *k, const A &a) {
            key(k);
            s += '[';
            bool f = true;
            for (auto x : a) { if (!f) s += ", "; f = false; s += std::to_string(static_cast<long long>(x)); }
            s += ']';
        }
        std::string done() { return s + "}"; }
    };

    std::string progressJson(const azbench::RunProgress &p) {
        Json j;
#define P(f) j.i(#f, p.f)
        P(ruby); P(emerald); P(sapphire); P(allKeys); P(campfires); P(recallOffered); P(rest); P(smith); P(recall);
        P(otherCampfire); P(elites); P(burningElites); P(act4); P(heart); P(keylessVictories); P(keylessNoSapphire);
        P(keylessNoRuby); P(keylessNoEmerald); P(keylessHungryFace); P(heartHpSum); P(heartEntryHpSum);
        P(heartTurnsSum); P(relicsSum); P(deckSizeSum); P(chests); P(chestsSkipped); P(chestsSkippedCursedKey);
        P(relicsTakenElite); P(relicsTakenChest); P(relicsTakenOther); P(relicsLeftElite); P(relicsLeftChest);
        P(relicsLeftOther); P(shops); P(shopCards); P(shopRelics); P(shopPotions); P(shopRemoves); P(bossRelicSkips);
        P(goldGained); P(goldLost); P(sapphireRelicForfeits); P(oocPotionDiscards); P(oocPotionDrinks);
        P(act1HallFights); P(act1HallPotionFights); P(act1BossFights); P(act1BossPotions); P(hallDrinks);
        P(hallDrinkQGapMicro); P(hallDrinkQTies); P(endTurnsEnergy); P(endTurnsEnergyCard);
        P(endTurnsEnergyCardBestQ); P(endTurns); P(endTurnsAll);
#undef P
        j.arr("heartHpHist", p.heartHpHist);
        return j.done();
    }

    // RunStats without the CPU timers (stepCpu, encodeCpu, searchCpu, packSeconds, leafRolloutCpu) and the memory
    // gauges (mem*: sampled about once a second, so timing-dependent).
    std::string statsJson(const azbench::RunStats &st) {
        Json j;
#define S(f) j.i(#f, st.f)
        S(evals); S(moves); S(searchedMoves); S(runsStarted); S(runsDone); S(wins); S(floorsSum); S(stalls);
        S(terminalLeaves); S(unsupported); S(fightsEndedAtStart); S(hpTargetBadRows); S(hpTargetFallbacks);
        S(invalidActions); S(knowledgeFailures); S(encodeCut); S(encodeCutOoc); S(samplesDone); S(samplesPending);
        S(batches); S(batchRows); S(oocRoots); S(exploreRoots); S(forcedPicks); S(exploreAttempts); S(exploreCZero);
        S(exploreCInf); S(exploreNatural); S(exploreNaturalUnplayed); S(cacheHits); S(lazyDrops); S(lazyRebuilds);
        S(leafRollouts); S(leafRolloutDeaths); S(leafRolloutWins); S(leafRolloutCapped); S(leafRolloutActions);
        S(leafRolloutEvals); S(auxFights); S(waves); S(waveFlights); S(simCollisions); S(treeFightStarts);
        S(treeFightExits); S(autoGold); S(keyRouteMasked); S(rewardRelicDeferred); S(rewardRelicOnLeave);
        S(oocCanonScreens); S(oocCanonRemoved); S(forcedPotions); S(savescumRuns); S(savescumChecks);
        S(savescumMismatches); S(heartHpMin);
#undef S
#define A(f) j.arr(#f, st.f)
        A(stallsByType); A(outcomes); A(runsDoneAsc); A(winsAsc); A(floorsSumAsc); A(oocSearched); A(oocNotBestQ);
        A(oocSpreadN); A(oocEdgeKinds); A(forcedKeys); A(exploreAttemptsByClass); A(forcedByClass); A(forcedRewards);
#undef A
        {   // the spread sums are doubles: exact bits
            std::string v = "[";
            for (std::size_t k = 0; k < st.oocSpreadSum.size(); ++k) {
                char b[40];
                std::snprintf(b, sizeof b, "%s\"%a\"", k ? ", " : "", st.oocSpreadSum[k]);
                v += b;
            }
            j.raw("oocSpreadSum", v + "]");
        }
        std::string prog = "{";
        bool f = true;
        for (int a = 0; a < azbench::kAscensions; ++a) {
            if (st.runsDoneAsc[a] == 0) continue;
            prog += std::string(f ? "" : ", ") + "\"" + std::to_string(a) + "\": " + progressJson(st.progressAsc[a]);
            f = false;
        }
        j.raw("progressAsc", prog + "}");
        return j.done();
    }

    std::string heartJson(const azbench::HeartRunLog &r) {
        Json j;
        j.i("seed", static_cast<long long>(r.seed)); j.i("asc", r.asc); j.i("win", r.win); j.i("floor", r.floor);
        j.i("heartHp", r.heartHp); j.i("heartMaxHp", r.heartMaxHp); j.i("entryHp", r.entryHp);
        j.i("entryMaxHp", r.entryMaxHp); j.i("endHp", r.endHp); j.i("turns", r.turns); j.i("gold", r.gold);
        j.arr("floorAt", r.floorAt);
        j.arr("floorHp", r.floorHp);
        j.arr("relics", r.relics);
        j.arr("potions", r.potions);
        std::uint64_t h = 0;   // the float roots, exact bits
        for (const auto *a : {&r.netPWin, &r.netPHeartDeath, &r.netEFloor, &r.netValue, &r.searchPWin, &r.searchValue})
            for (float x : *a) h = azharness::mixFloat(h, x);
        for (const auto &c : r.deck) h = azharness::mix(h, static_cast<std::uint64_t>(c.first) << 8 | static_cast<std::uint64_t>(c.second));
        j.str("roots_deck_digest", hex(h));
        j.i("elites", r.elites); j.i("rest", r.rest); j.i("smith", r.smith);
        return j.done();
    }

}

int main(int argc, char **argv) {
    std::string config;
    long long seedBase = -1, runs = 0;
    int asc = -1;
    unsigned long long searchSeed = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() { if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", a.c_str()); std::exit(2); } return std::string(argv[++i]); };
        if (a == "--config") config = next();
        else if (a == "--seed-base") seedBase = std::stoll(next());
        else if (a == "--runs") runs = std::stoll(next());
        else if (a == "--ascension") asc = std::stoi(next());
        else if (a == "--search-seed") searchSeed = std::stoull(next());
        else { std::fprintf(stderr, "unknown argument %s\n", a.c_str()); return 2; }
    }
    azbench::RunConfig cfg;
    if (!makeConfig(config, cfg)) { std::fprintf(stderr, "--config: live, bench or leaf\n"); return 2; }
    if (seedBase < 0 || runs <= 0 || asc < 0 || asc >= azbench::kAscensions) {
        std::fprintf(stderr, "usage: az-identity --config live|bench|leaf --seed-base N --runs R --ascension A [--search-seed S]\n");
        return 2;
    }
    // --map-tokens 48 of both flag sets; the encoder reads it once, at the first encoding.
    if (const char *e = std::getenv("STS_AZ_MAP_TOKENS"); e && *e && std::string(e) != "48") {
        std::fprintf(stderr, "STS_AZ_MAP_TOKENS=%s differs from the configurations' 48\n", e);
        return 2;
    }
    setenv("STS_AZ_MAP_TOKENS", "48", 1);
    cfg.seedBase = static_cast<std::uint64_t>(seedBase);
    cfg.maxRuns = runs;
    cfg.ascension = asc;
    cfg.searchSeed = searchSeed;

    azbench::RunDriver d(cfg);
    std::vector<azbench::Sample> samples;
    std::vector<azbench::DeathLog> deaths;
    std::vector<azbench::StallLog> stalls;
    std::vector<azbench::HeartRunLog> hearts;
    auto drain = [&] {
        for (auto &r : d.takeDeathLogs()) deaths.push_back(std::move(r));
        for (auto &r : d.takeStallLogs()) stalls.push_back(std::move(r));
        for (auto &r : d.takeHeartRunLogs()) hearts.push_back(std::move(r));
    };
    azharness::DriveOptions o;
    o.rows = 64;
    o.distNet = true;   // AMBER2 needs the outcome distribution (P(win)), the EMA needs it too
    o.hpDist = cfg.searchEmaHp;
    o.submitHpf = azbench::usesAmberH(cfg.utility);
    o.submitDist = true;
    const auto t0 = std::chrono::steady_clock::now();
    const int batches = azharness::driveRowHashNet(d, cfg.maxRuns, o, samples, drain);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    drain();
    const auto st = d.stats();

    // per run (run seed), in the order the runs' samples arrived
    std::map<std::uint64_t, std::pair<std::uint64_t, long long>> perRun;   // seed -> (digest, samples)
    std::uint64_t all = 0;
    for (const auto &s : samples) {
        auto &e = perRun[s.run];
        e.first = azharness::mixSampleAll(e.first, s);
        ++e.second;
        all = azharness::mixSampleAll(all, s);
    }
    std::map<std::uint64_t, std::string> deathBySeed;
    for (const auto &r : deaths) deathBySeed[r.seed] += (deathBySeed[r.seed].empty() ? "" : ", ") + azbench::deathLogJson(r);
    for (std::uint64_t seed = cfg.seedBase; seed < cfg.seedBase + static_cast<std::uint64_t>(runs); ++seed) {
        Json j;
        j.i("run", static_cast<long long>(seed));
        const auto it = perRun.find(seed);
        j.i("samples", it == perRun.end() ? 0 : it->second.second);
        j.str("digest", hex(it == perRun.end() ? 0 : it->second.first));
        j.raw("death_log", "[" + deathBySeed[seed] + "]");
        std::string sl = "[";
        for (const auto &r : stalls) if (r.seed == seed) sl += (sl.size() > 1 ? ", " : "") + azbench::stallLogJson(r);
        j.raw("stall_log", sl + "]");
        std::string hl = "[";
        for (const auto &r : hearts) if (r.seed == seed) hl += (hl.size() > 1 ? ", " : "") + heartJson(r);
        j.raw("heart_log", hl + "]");
        std::printf("%s\n", j.done().c_str());
    }
    Json j;
    j.str("config", config);
    j.i("seed_base", seedBase);
    j.i("runs", runs);
    j.i("ascension", asc);
    j.i("samples", static_cast<long long>(samples.size()));
    j.str("digest", hex(all));
    j.i("answered_batches", batches);
    j.i("death_logs", static_cast<long long>(deaths.size()));
    j.i("explore_state_bytes", static_cast<long long>(d.exploreState().size()));
    j.raw("stats", statsJson(st));
    char adv[160];
    std::snprintf(adv, sizeof adv, "{\"seconds\": %.3f, \"evals_per_s\": %.1f}", seconds,
                  seconds > 0 ? static_cast<double>(st.evals) / seconds : 0.0);
    j.raw("advisory", adv);
    std::printf("%s\n", j.done().c_str());
    int fail = 0;
    if (st.runsDone != runs) { std::fprintf(stderr, "FAIL: %lld runs done, want %lld\n", static_cast<long long>(st.runsDone), runs); fail = 1; }
    if (static_cast<long long>(deaths.size()) != runs) { std::fprintf(stderr, "FAIL: %zu death logs, want %lld\n", deaths.size(), runs); fail = 1; }
    for (const auto &kv : perRun)
        if (kv.first < cfg.seedBase || kv.first >= cfg.seedBase + static_cast<std::uint64_t>(runs)) {
            std::fprintf(stderr, "FAIL: a sample of run %llu outside the seed block\n", static_cast<unsigned long long>(kv.first));
            fail = 1;
        }
    return fail;
}
