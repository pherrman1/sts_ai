// vwinrefreshgen, the counterfactual OOC label pilot and the boss-arm runner.
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

void vwinRefreshGen(int nSeeds, int sims, int asc, const std::string &outPrefix,
                    long long seedOffset, const std::string &teacherPath,
                    int samplesPerType, int parityPercent,
                    int diagMaxBranches, const std::string &diagMarkerPath) {
    // Diagnostic-only crash localisation (vwinrefreshcrashdiag). Production
    // vwinrefreshgen passes no marker path and no branch limit.
    std::FILE *diagMarkers = nullptr;
    if (!diagMarkerPath.empty()) {
        diagMarkers = std::fopen(diagMarkerPath.c_str(), "a");
        if (!diagMarkers) throw std::runtime_error("vwin refresh: cannot open diagnostic marker log");
    }
    auto marker = [&](const std::string &branchId, const char *phase) {
        if (!diagMarkers) return;
        std::fprintf(diagMarkers, "%s %s\n", branchId.c_str(), phase);
        std::fflush(diagMarkers);
    };
    if (nSeeds < 1 || sims != 10000 || asc != 0 || samplesPerType < 1
        || parityPercent < 0 || parityPercent > 100 || seedOffset < 0
        || seedOffset > std::numeric_limits<long long>::max() - (nSeeds - 1LL))
        throw std::runtime_error("vwin refresh: requires N>0, exact 10k, Ascension 0, K>0, parity rate 0..100, and a nonnegative nonoverflowing seed range");
    const char *decisionSinkEnv = std::getenv("STS_VWIN_DECISION_SINK");
    const bool captureDecisionSink = decisionSinkEnv && std::string(decisionSinkEnv) == "1";
    if (decisionSinkEnv && std::string(decisionSinkEnv) != "0"
        && std::string(decisionSinkEnv) != "1")
        throw std::runtime_error("vwin refresh: STS_VWIN_DECISION_SINK must be 0 or 1");
    trainingCampaignStart();
    const auto teacher = loadWholeCombatTeacher(teacherPath, sims, false, true);
    vwinRequireProductionPolicy(teacher);
    search::g_richCombatFeatures = true;
    std::vector<std::string> suffixes = {
        ".map.csv", ".win_raw.csv", ".decisions.csv", ".branches.csv",
        ".combat.csv", ".runout.csv", ".manifest.json"};
    if (captureDecisionSink) suffixes.push_back(".decision.csv");
    for (const auto &suffix : suffixes)
        if (std::filesystem::exists(outPrefix + suffix))
            throw std::runtime_error("vwin refresh: refusing to overwrite existing output "
                                     + outPrefix + suffix);
    std::ofstream mapOut(outPrefix + ".map.csv");
    std::ofstream rawOut(outPrefix + ".win_raw.csv");
    std::ofstream decisionOut(outPrefix + ".decisions.csv");
    std::ofstream decisionSinkOut;
    if (captureDecisionSink) decisionSinkOut.open(outPrefix + ".decision.csv");
    std::ofstream branchOut(outPrefix + ".branches.csv");
    std::ofstream combatOut(outPrefix + ".combat.csv");
    std::ofstream runoutOut(outPrefix + ".runout.csv");
    if (!mapOut || !rawOut || !decisionOut || (captureDecisionSink && !decisionSinkOut)
        || !branchOut || !combatOut || !runoutOut)
        throw std::runtime_error("vwin refresh: cannot open one or more outputs");
    mapOut << vwinMapHeader() << '\n';
    rawOut << vwinRawHeader() << '\n';
    decisionOut << vwinDecisionHeader() << '\n';
    if (captureDecisionSink) decisionSinkOut << vwinDecisionSinkHeader() << '\n';
    branchOut << vwinBranchHeader() << '\n';
    combatOut << vwinCombatHeader() << '\n';
    runoutOut << vwinRunoutHeader() << ",branchParity\n";

    nlohmann::json branchSummary = nlohmann::json::array();
    nlohmann::json decisionTrajectories = nlohmann::json::array();
    nlohmann::json decisionScreens = {{"source", nlohmann::json::object()},
                                     {"branch", nlohmann::json::object()}};
    auto recordDecisionSink = [&](const VwinCollector &capture) {
        if (!captureDecisionSink) return;
        decisionTrajectories.push_back({
            {"sourceSeed", capture.sourceSeed}, {"branchId", capture.branchId},
            {"deviationIdx", capture.deviationIdx}, {"rows", capture.decisionSinkRows.size()},
            {"decisionLog", capture.decisionSinkLog}
        });
        auto &screens = decisionScreens[capture.branchId == "source" ? "source" : "branch"];
        for (const auto &row : capture.decisionSinkRows)
            screens[row.screen] = screens.value(row.screen, std::uint64_t{0}) + 1;
    };
    struct VwinTypeSummary {
        std::uint64_t decisions = 0, unsupported = 0, incomplete = 0;
        std::uint64_t eligible = 0, candidateOptions = 0, sampled = 0, branches = 0;
        double branchCpuSeconds = 0.0;
    };
    std::map<std::string, VwinTypeSummary> typeSummary;
    std::uint64_t sourceMapRows = 0, sourceRawRows = 0, branchMapRows = 0,
                  branchRawRows = 0, decisionRows = 0, decisionSinkRows = 0, branchRows = 0;
    int completedSources = 0, validSources = 0, parityChecks = 0, parityFailures = 0;
    for (int index = 0; index < nSeeds; ++index) {
        const std::uint64_t seed = static_cast<std::uint64_t>(seedOffset + index);
        VwinCollector source;
        source.sourceSeed = seed;
        source.samplesPerType = samplesPerType;
        source.branchId = "source";
        source.deviationIdx = 0;
        source.captureRefresh = true;
        source.allowSampling = true;
        source.captureDecisionSink = captureDecisionSink;
        marker("source", "before_runCombatEvalGenSeed");
        const auto generated = runCombatEvalGenSeed(seed, sims, asc, teacher, true, &source);
        marker("source", "after_runCombatEvalGenSeed");
        for (const auto &decision : source.decisions) {
            if (decision.branchId != "source") continue;
            auto &summary = typeSummary[decision.type];
            ++summary.decisions;
            if (!decision.supported) ++summary.unsupported;
            if (!decision.complete) ++summary.incomplete;
            const bool eligible = decision.supported && decision.complete
                && decision.candidateKeys.size() >= 2 && !decision.chosenKey.empty()
                && std::find(decision.candidateKeys.begin(), decision.candidateKeys.end(),
                             decision.chosenKey) != decision.candidateKeys.end();
            if (eligible) {
                ++summary.eligible;
                summary.candidateOptions += decision.candidateKeys.size();
            }
            if (vwinSelectedDecision(source, decision.decisionIdx)) ++summary.sampled;
        }
        vwinWriteCollector(mapOut, rawOut, decisionOut,
                           captureDecisionSink ? &decisionSinkOut : nullptr, combatOut,
                           seed, source, combatEvalFinalWon(generated.finalOutcome), teacher);
        vwinWriteRunout(runoutOut, seed, source, generated, teacher, "NA");
        sourceMapRows += source.mapRows.size();
        sourceRawRows += source.rawRows.size();
        decisionRows += source.decisions.size();
        decisionSinkRows += source.decisionSinkRows.size();
        recordDecisionSink(source);
        if (generated.trajectoryComplete) ++completedSources;
        if (generated.trajectoryValid) ++validSources;
        marker("source", "source_bookkeeping_done");

        bool diagStop = false;
        for (auto *sample : vwinSamplesInSourceOrder(source)) {
            if (diagStop) break;
            for (const auto &option : sample->options) {
                if (diagStop) break;
                std::string diagBranchId;
                {  // branch-local scope: the destroyed marker follows its destructors
                const bool chosen = option.key == sample->chosenKey;
                const std::string branchId = "s" + std::to_string(seed) + "-d"
                    + std::to_string(sample->decisionIdx) + "-" + vwinSha256(option.key).substr(0, 12);
                VwinBranchStart start{sample, option, branchId};
                VwinCollector branch;
                branch.sourceSeed = seed;
                branch.branchId = branchId;
                branch.deviationIdx = 1;
                branch.captureRefresh = true;
                branch.allowSampling = false;
                branch.captureDecisionSink = captureDecisionSink;
                diagBranchId = branchId;
                marker(branchId, "before_runCombatEvalGenSeed");
                const auto branchCpuStart = vwinThreadCpuNanos();
                const auto branched = runCombatEvalGenSeed(seed, sims, asc, teacher, true,
                                                            &branch, &start);
                marker(branchId, "after_runCombatEvalGenSeed");
                const double branchCpuSeconds = static_cast<double>(
                    vwinThreadCpuNanos() - branchCpuStart) / 1.0e9;
                auto &summary = typeSummary[sample->type];
                ++summary.branches;
                summary.branchCpuSeconds += branchCpuSeconds;
                bool parity = false;
                bool parityApplicable = false;
                const auto parityHash = vwinSha256("vwin-branch-parity-334-v1:"
                    + std::to_string(seed) + ":" + std::to_string(sample->decisionIdx));
                const int parityBucket = static_cast<int>(std::stoul(parityHash.substr(0, 8), nullptr, 16) % 100);
                if (chosen && generated.trajectoryValid && parityBucket < parityPercent) {
                    parityApplicable = true;
                    const auto first = source.trace.begin()
                        + static_cast<std::ptrdiff_t>(sample->sourceTraceIndex);
                    const std::vector<std::string> expected(first, source.trace.end());
                    parity = expected == branch.trace
                        && branched.finalOutcome == generated.finalOutcome
                        && branched.finalFloor == generated.finalFloor
                        && branched.finalHp == generated.finalHp;
                    ++parityChecks;
                    if (!parity) ++parityFailures;
                }
                marker(branchId, "before_vwinWriteCollector");
                vwinWriteCollector(mapOut, rawOut, decisionOut,
                                   captureDecisionSink ? &decisionSinkOut : nullptr, combatOut,
                                   seed, branch, combatEvalFinalWon(branched.finalOutcome), teacher);
                marker(branchId, "after_vwinWriteCollector");
                marker(branchId, "before_vwinWriteRunout");
                vwinWriteRunout(runoutOut, seed, branch, branched, teacher,
                    parityApplicable ? (parity ? "PASS" : "FAIL") : "NA");
                marker(branchId, "after_vwinWriteRunout");
                marker(branchId, "before_branch_summary");
                branchMapRows += branch.mapRows.size();
                branchRawRows += branch.rawRows.size();
                decisionRows += branch.decisions.size();
                decisionSinkRows += branch.decisionSinkRows.size();
                recordDecisionSink(branch);
                ++branchRows;
                branchOut << seed << ',' << sample->decisionIdx << ',' << sample->type << ','
                          << csvQuote(option.key) << ',' << (chosen ? 1 : 0) << ','
                          << branchId << ',' << combatEvalFinalWon(branched.finalOutcome) << ','
                          << branched.finalFloor << ',' << branched.finalHp << ','
                          << ((branched.trajectoryValid && (!parityApplicable || parity)
                               && (!chosen || generated.trajectoryValid)) ? 1 : 0) << '\n';
                branchSummary.push_back({{"sourceSeed", seed},
                    {"decisionIdx", sample->decisionIdx}, {"type", sample->type},
                    {"optionKey", option.key}, {"chosen", chosen}, {"branchId", branchId},
                    {"cpuSeconds", branchCpuSeconds},
                    {"trajectoryValid", branched.trajectoryValid},
                    {"chosenReplayParity", parityApplicable ? nlohmann::json(parity)
                                                             : nlohmann::json(nullptr)}});
                marker(branchId, "after_branch_summary");
                marker(branchId, "end_of_branch_iteration");
                }
                marker(diagBranchId, "branch_locals_destroyed");
                if (diagMaxBranches > 0 && branchRows >= static_cast<std::uint64_t>(diagMaxBranches))
                    diagStop = true;
            }
        }
        mapOut.flush(); rawOut.flush(); decisionOut.flush(); branchOut.flush();
        if (captureDecisionSink) decisionSinkOut.flush();
        combatOut.flush(); runoutOut.flush();
        if (diagStop) {
            marker("diag", "branch_limit_reached_stop");
            std::fclose(diagMarkers);
            std::cout << "vwin refresh crash diagnostic: stopped after " << branchRows
                      << " branches (no manifest written)\n";
            return;
        }
    }
    if (diagMarkers) std::fclose(diagMarkers);
    mapOut.close(); rawOut.close(); decisionOut.close(); branchOut.close();
    if (captureDecisionSink) decisionSinkOut.close();
    combatOut.close(); runoutOut.close();
    nlohmann::json outputHashes = nlohmann::json::object();
    for (const auto &suffix : {".map.csv", ".win_raw.csv", ".decisions.csv", ".branches.csv",
                               ".combat.csv", ".runout.csv"})
        outputHashes[std::string(suffix).substr(1)] = fileSha256(outPrefix + suffix);
    if (captureDecisionSink)
        outputHashes["decision.csv"] = fileSha256(outPrefix + ".decision.csv");
    nlohmann::json perType = nlohmann::json::object();
    for (const auto &[type, summary] : typeSummary) {
        perType[type] = {
            {"decisions", summary.decisions},
            {"unsupported", summary.unsupported},
            {"incomplete", summary.incomplete},
            {"eligible", summary.eligible},
            {"candidateOptions", summary.candidateOptions},
            {"sampled", summary.sampled},
            {"branches", summary.branches},
            {"branchCpuSeconds", summary.branchCpuSeconds},
            {"meanBranchCpuSeconds", summary.branches > 0
                ? summary.branchCpuSeconds / static_cast<double>(summary.branches) : 0.0},
        };
    }
    nlohmann::json manifest = {
        {"schemaVersion", "vwin_refresh_334_v1"},
        {"producerGitSha", trainingExecutableGitSha()},
        {"producerExecutableSha256", fileSha256(g_mainBinaryPath)},
        {"teacherPath", std::filesystem::absolute(teacherPath).string()},
        {"teacherManifestSha256", fileSha256(teacherPath)},
        {"teacherId", teacher.id}, {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()},
        {"policy", effectiveOocPolicySpecification()},
        {"seedSpec", {{"start", seedOffset}, {"count", nSeeds}, {"ascension", asc}}},
        {"sampling", {{"schema", "outcome_blind_reservoir_per_type_v1"},
                       {"samplesPerType", samplesPerType}, {"optionCap", 6},
                       {"capRule", "chosen_plus_five_sha256_ranked"},
                       {"capDomain", "vwin-option-cap-334-v1:{seed}:{decisionIdx}:{optionKey}"}}},
        {"split", {{"rule", "source_seed_sha256_prefix_v1"},
                    {"domain", "vwin-refresh-334-v1:{seed}"},
                    {"prefixBytes", 4}, {"trainLt", 0.70}, {"validationLt", 0.85},
                    {"branchesInheritSourceSeed", true}}},
        {"branchParity", {{"percent", parityPercent},
                           {"rule", "sha256_bucket_decision_v1"},
                           {"domain", "vwin-branch-parity-334-v1:{seed}:{decisionIdx}"},
                           {"checks", parityChecks}, {"failures", parityFailures}}},
        {"stateFeatures", {{"schema", "rich_state_v1"}, {"header", richStateHeader()},
                           {"headerSha256", vwinSha256(richStateHeader())}, {"count", 1017}}},
        {"integrity", {{"completedSources", completedSources}, {"validSources", validSources},
            {"sourceMapRows", sourceMapRows}, {"sourceWinRawRows", sourceRawRows},
            {"branchMapRows", branchMapRows}, {"branchWinRawRows", branchRawRows},
            {"decisionRows", decisionRows}, {"branches", branchRows},
            {"chosenReplayChecks", parityChecks}, {"chosenReplayFailures", parityFailures}}},
        {"outputs", outputHashes}, {"perType", std::move(perType)},
        {"branchRows", std::move(branchSummary)}
    };
    if (captureDecisionSink) {
        manifest["decisionSink"] = {
            {"schema", "vwin_decision_334_v1"}, {"enabled", true},
            {"rows", decisionSinkRows},
            {"screenContentsEncoding", "canonical_json_public_state_v1"},
            {"candidatesEncoding", "canonical_semantic_keys_with_chosen_v1"},
            {"label", "trajectory_finalWon"},
            {"decisionIdxJoin", "legacy_decisions_csv_or_minus_one_for_capture_only"},
            {"trajectories", std::move(decisionTrajectories)},
            {"byScreen", std::move(decisionScreens)},
            {"bytes", std::filesystem::file_size(outPrefix + ".decision.csv")},
            {"bytesPerRow", decisionSinkRows ? static_cast<double>(
                std::filesystem::file_size(outPrefix + ".decision.csv")) / decisionSinkRows : 0.0},
            {"projectedA2Bytes", static_cast<double>(
                std::filesystem::file_size(outPrefix + ".decision.csv")) * 4096.0 / nSeeds},
            {"projectionSourceSeeds", nSeeds}, {"projectionTargetSeeds", 4096}
        };
        manifest["integrity"]["decisionSinkRows"] = decisionSinkRows;
    }
    std::ofstream manifestOut(outPrefix + ".manifest.json");
    if (!manifestOut) throw std::runtime_error("vwin refresh: cannot write manifest");
    manifestOut << manifest.dump(2) << '\n';
    if (!manifestOut) throw std::runtime_error("vwin refresh: manifest write failed");
    if (parityFailures != 0)
        throw std::runtime_error("vwin refresh: chosen replay parity failed for "
                                 + std::to_string(parityFailures) + " branches");
    std::cout << "vwin refresh teacher=" << teacher.id << " completed=" << completedSources
              << '/' << nSeeds << " valid=" << validSources << " branches=" << branchRows
              << " chosenParity=" << parityChecks << '/' << parityChecks
              << " map=" << sourceMapRows + branchMapRows << " win_raw="
              << sourceRawRows + branchRawRows << " -> " << outPrefix << "\n";
}

VwinCfTarget vwinParseCfTarget(const nlohmann::json &doc,
                                      std::uint64_t sourceSeed, bool preflight) {
    if (!doc.is_object() || doc.value("schemaVersion", std::string{}) != "ooc_cf_target_v1"
        || doc.at("sourceSeed").get<std::uint64_t>() != sourceSeed
        || doc.value("screen", std::string{}) != "REST")
        throw std::runtime_error("ooc cf target: schema, sourceSeed or REST screen mismatch");
    VwinCfTarget target;
    target.act = doc.at("act").get<int>();
    target.floor = doc.at("floor").get<int>();
    target.decisionIdx = doc.value("decisionIdx", -1);
    target.publicStateSha256 = doc.value("publicStateSha256", std::string{});
    target.preflightReceiptPath = doc.value("preflightReceiptPath", std::string{});
    target.preflightReceiptSha256 = doc.value("preflightReceiptSha256", std::string{});
    target.optionKeys = doc.at("optionKeys").get<std::vector<std::string>>();
    const auto isHash = [](const std::string &s) {
        return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
    };
    if (target.act < 1 || target.act > 3 || target.floor < 1 || target.decisionIdx < -1
        || (!target.publicStateSha256.empty() && !isHash(target.publicStateSha256))
        || (!target.preflightReceiptSha256.empty() && !isHash(target.preflightReceiptSha256)))
        throw std::runtime_error("ooc cf target: invalid act/floor/decision/hash");
    std::set<std::string> unique;
    for (const auto &key : target.optionKeys)
        if (key.empty() || !unique.insert(key).second)
            throw std::runtime_error("ooc cf target: empty or duplicate option key");
    if (!preflight && (target.decisionIdx < 0 || !isHash(target.publicStateSha256)
        || target.preflightReceiptPath.empty() || !isHash(target.preflightReceiptSha256)
        || target.optionKeys.empty()))
        throw std::runtime_error("ooc cf target: positive futures require decisionIdx, publicStateSha256, "
                                 "preflight receipt path/hash and explicit optionKeys");
    return target;
}

std::vector<VwinOption> vwinCfTargetOptions(const std::vector<VwinOption> &options,
        const std::string &chosenKey, const std::vector<std::string> &requested,
        bool inventoryOnly) {
    std::map<std::string, VwinOption> legal;
    for (const auto &option : options)
        if (!legal.emplace(option.key, option).second)
            throw std::runtime_error("ooc cf target: duplicate legal semantic key");
    if (!legal.count(chosenKey)) throw std::runtime_error("ooc cf target: captured baseline key is absent");
    std::set<std::string> keep{chosenKey};
    for (const auto &key : requested) {
        if (!legal.count(key)) throw std::runtime_error("ooc cf target: requested option not legal: " + key);
        keep.insert(key);
    }
    std::vector<VwinOption> result;
    for (const auto &[key, option] : legal)
        if ((inventoryOnly && requested.empty()) || keep.count(key)) result.push_back(option);
    return result;
}

nlohmann::json vwinCfPublicTargetState(const VwinSampledDecision &sample) {
    const auto &gc = *sample.pre;
    auto values = one_combat::richFeatureVec(gc, sample.path);
    const auto &idx = richIdxMap();
    for (const char *name : {"nextEliteId", "nextFight0", "nextFight1", "nextFight2",
                            "remElites", "remFights", "monOffset", "eliteOffset"})
        values[idx.at(name)] = -1;
    nlohmann::json state = {
        {"schemaVersion", "ooc_cf_public_rest_state_v1"},
        {"richHeader", richStateHeader()}, {"richValues", values},
        {"screenContents", vwinDecisionScreenContents(gc, sample.options)},
        {"pathLastNodeKey", sample.path.lastNodeKey},
        {"deck", nlohmann::json::array()}, {"relics", nlohmann::json::array()},
        {"potionSlots", nlohmann::json::array()}, {"map", nlohmann::json::array()}};
    for (int i = 0; i < gc.deck.size(); ++i)
        state["deck"].push_back({{"card", vwinCardContents(gc.deck.cards[i])},
                                 {"bottled", gc.deck.isCardBottled(i)}});
    for (const auto &relic : gc.relics.relics)
        state["relics"].push_back({{"id", static_cast<int>(relic.id)}, {"data", relic.data}});
    for (int i = 0; i < gc.potionCapacity; ++i)
        state["potionSlots"].push_back(static_cast<int>(gc.potions[i]));
    if (gc.map) {
        for (const auto &row : gc.map->nodes) for (const auto &node : row) {
            std::vector<int> edges(node.edges.begin(), node.edges.begin() + node.edgeCount);
            state["map"].push_back({{"x", node.x}, {"y", node.y},
                {"room", static_cast<int>(node.room)}, {"edges", edges}});
        }
        state["burningElitePosition"] = {gc.map->burningEliteX, gc.map->burningEliteY};
    }
    return state;
}

// Counterfactual OOC label pilot. The source trajectory and its outcome-blind
// per-type reservoir are exactly vwinrefreshgen's (K=1). Per seed, one sampled
// CARD_REWARD, REST, SHOP or BOSS_RELIC decision is selected by hash; every
// retained option (chosen plus at most five) is forced FUTURES times. Run k of
// every option redraws the hidden future from the same seed (common random
// numbers across siblings), then the production chain plays until the first
// boss fight after the branch ends. Label: boss beaten, HP after it.
//
// GEN=2 (after review, ACTION-PLAN E2): the label is the final run outcome;
// the future is redrawn before the forced option, so the option's own
// randomness is sampled too; features are also recorded at the first MAP
// screen after the branch screen is finished (`.map.csv`, one row per run);
// the option cap deduplicates identical cards at other deck positions and
// always keeps the chosen and skip/leave options; states are selected only
// from `types`, sha256-ranked in a v2 domain.
void oocCounterfactualPilotGen(int nSeeds, const std::string &outPrefix,
                               long long seedOffset, const std::string &teacherPath,
                               int futures, int statesPerSeed, int cardRewardBosses,
                               int generation, const std::string &typeList,
                               const std::string &targetPath, int futureStart, int asc) {
    constexpr int sims = 10000;
    if (asc < 0 || asc > 20) throw std::runtime_error("ooc cf pilot: ASCENSION must be 0..20");
    if (nSeeds < 1 || futures < 0 || (futures == 0 && targetPath.empty())
        || statesPerSeed < 1 || cardRewardBosses < 1 || cardRewardBosses > 2
        || generation < 1 || generation > 2
        || futureStart < 0 || futureStart > std::numeric_limits<int>::max() - futures
        || seedOffset < 0
        || seedOffset > std::numeric_limits<long long>::max() - (nSeeds - 1LL))
        throw std::runtime_error("ooc cf pilot: requires N>0, FUTURES>0, STATES>0, CARD_BOSSES 1..2, GEN 1..2 and a nonnegative seed range");
    const bool v2 = generation == 2;
    std::set<std::string> inScope = {"BOSS_RELIC", "CARD_REWARD", "REST", "SHOP"};
    if (v2 && !typeList.empty()) {
        std::set<std::string> requested;
        std::stringstream types(typeList);
        for (std::string type; std::getline(types, type, ',');) {
            if (!inScope.count(type)) throw std::runtime_error("ooc cf pilot: unsupported type " + type);
            requested.insert(type);
        }
        if (requested.empty()) throw std::runtime_error("ooc cf pilot: empty TYPES");
        inScope = requested;
    } else if (!v2 && !typeList.empty()) {
        throw std::runtime_error("ooc cf pilot: TYPES requires GEN=2");
    }
    if (!v2 && futureStart != 0) throw std::runtime_error("ooc cf pilot: FUTURE_START requires GEN=2");
    std::optional<VwinCfTarget> target;
    nlohmann::json targetDocument, preflightReceipt;
    if (!targetPath.empty()) {
        if (!v2 || nSeeds != 1 || statesPerSeed != 1 || inScope != std::set<std::string>{"REST"})
            throw std::runtime_error("ooc cf target: requires GEN=2, N=1, STATES=1, TYPES=REST");
        std::ifstream input(targetPath);
        if (!input) throw std::runtime_error("ooc cf target: cannot read target file");
        input >> targetDocument;
        target = vwinParseCfTarget(targetDocument, seedOffset, futures == 0);
        if (futures > 0) {
            if (fileSha256(target->preflightReceiptPath) != target->preflightReceiptSha256)
                throw std::runtime_error("ooc cf target: preflight receipt SHA256 mismatch");
            std::ifstream prior(target->preflightReceiptPath);
            prior >> preflightReceipt;
            if (preflightReceipt.value("schemaVersion", std::string{}) != "ooc_cf_target_receipt_v1"
                || !preflightReceipt.value("preflightOnly", false))
                throw std::runtime_error("ooc cf target: reference must be a zero-future preflight receipt");
        }
    }
    trainingCampaignStart();
    const auto teacher = loadWholeCombatTeacher(teacherPath, sims, false, true, true);
    vwinRequireProductionPolicy(teacher);
    const nlohmann::json targetBinding = target ? nlohmann::json{
        {"producerGitSha", trainingExecutableGitSha()},
        {"producerExecutableSha256", fileSha256(g_mainBinaryPath)},
        {"teacherManifestSha256", fileSha256(teacherPath)},
        {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()}, {"policy", effectiveOocPolicySpecification()},
        {"sourceSeed", seedOffset}, {"ascension", asc}}
        : nlohmann::json{};
    if (target && futures > 0 && preflightReceipt.at("binding") != targetBinding)
        throw std::runtime_error("ooc cf target: preflight producer/teacher/policy binding changed");
    search::g_richCombatFeatures = true;
    std::vector<std::string> suffixes = {".labels.csv", ".options.csv", ".sources.csv",
                                         ".manifest.json"};
    if (v2) suffixes.push_back(".map.csv");
    if (target) suffixes.push_back(".target.json");
    for (const auto &suffix : suffixes)
        if (std::filesystem::exists(outPrefix + suffix))
            throw std::runtime_error("ooc cf pilot: refusing to overwrite " + outPrefix + suffix);
    std::ofstream labelOut(outPrefix + ".labels.csv"), optionOut(outPrefix + ".options.csv"),
        sourceOut(outPrefix + ".sources.csv");
    std::ofstream mapOut;
    if (v2) mapOut.open(outPrefix + ".map.csv");
    if (!labelOut || !optionOut || !sourceOut || (v2 && !mapOut))
        throw std::runtime_error("ooc cf pilot: cannot open outputs");
    labelOut << "sourceSeed,decisionIdx,type,act,floor,optionIdx,optionKey,chosen,k,futureSeed,"
                "valid,diedBeforeBoss,bossWon,hp,maxHp,horizonAct,horizonFloor,fights,cpuSeconds,error,"
                "horizonBosses,bossesBeaten";
    if (v2) labelOut << ",finalWon,firstBossWon,firstBossHp,firstBossMaxHp,firstBossAct,mapAct,mapFloor";
    labelOut << '\n';
    if (v2) mapOut << "sourceSeed,decisionIdx,type,optionIdx,optionKey,chosen,k,mapAct,mapFloor,"
                   << richStateHeader() << '\n';
    optionOut << "sourceSeed,decisionIdx,type,optionIdx,optionKey,chosen," << richStateHeader() << '\n';
    sourceOut << "sourceSeed,outcome,finalFloor,trajectoryValid,inScopeSamples,decisionIdx,type,"
                 "act,floor,options,sourceCpuSeconds\n";
    std::uint64_t labelRows = 0, validRows = 0;
    std::map<std::string, int> statesByTypeAct;
    int selectedStates = 0;
    for (int index = 0; index < nSeeds; ++index) {
        const std::uint64_t seed = static_cast<std::uint64_t>(seedOffset + index);
        VwinCollector source;
        source.sourceSeed = seed;
        source.samplesPerType = 1;
        source.branchId = "source";
        source.captureRefresh = true;
        source.allowSampling = true;
        source.cfOptionCapV2 = v2;
        source.cfTarget = target;
        const auto sourceCpuStart = vwinThreadCpuNanos();
        const auto generated = runCombatEvalGenSeed(seed, sims, asc, teacher, true, &source);
        const double sourceCpu = static_cast<double>(vwinThreadCpuNanos() - sourceCpuStart) / 1.0e9;
        std::vector<VwinSampledDecision *> candidates;
        for (auto &[type, samples] : source.sampled)
            if (inScope.count(type))
                for (auto &sample : samples) candidates.push_back(&sample);
        // One state keeps the v1 pilot rule; more states take the next
        // candidates in sha256-ranked order (distinct decision types).
        std::vector<VwinSampledDecision *> selected;
        if (v2) {
            std::vector<std::pair<std::string, VwinSampledDecision *>> ranked;
            for (auto *candidate : candidates)
                ranked.emplace_back(vwinSha256("ooc-cf-pilot-v2-select:" + std::to_string(seed) + ":"
                                               + candidate->type), candidate);
            std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            for (const auto &[hash, candidate] : ranked) {
                if (static_cast<int>(selected.size()) >= statesPerSeed) break;
                selected.push_back(candidate);
            }
        } else if (!candidates.empty()) {
            const auto digest = vwinSha256("ooc-cf-pilot-v1-select:" + std::to_string(seed));
            const std::size_t first = std::stoull(digest.substr(0, 15), nullptr, 16) % candidates.size();
            selected.push_back(candidates[first]);
            std::vector<std::pair<std::string, VwinSampledDecision *>> rest;
            for (std::size_t i = 0; i < candidates.size(); ++i)
                if (i != first)
                    rest.emplace_back(vwinSha256("ooc-cf-pilot-v2-select:" + std::to_string(seed) + ":"
                                                 + candidates[i]->type), candidates[i]);
            std::sort(rest.begin(), rest.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            for (const auto &[hash, extra] : rest) {
                if (static_cast<int>(selected.size()) >= statesPerSeed) break;
                selected.push_back(extra);
            }
        }
        if (target) {
            if (!generated.trajectoryValid || selected.size() != 1)
                throw std::runtime_error("ooc cf target: source invalid or target not reached exactly once");
            auto &sample = *selected.front();
            const auto publicState = vwinCfPublicTargetState(sample);
            const std::string publicHash = vwinSha256(publicState.dump());
            if (!target->publicStateSha256.empty() && target->publicStateSha256 != publicHash)
                throw std::runtime_error("ooc cf target: public source-state SHA256 mismatch");
            nlohmann::json identity = {{"act", sample.pre->act}, {"floor", sample.pre->floorNum},
                {"screen", "REST"}, {"decisionIdx", sample.decisionIdx},
                {"publicStateSha256", publicHash}, {"chosenKey", sample.chosenKey}};
            if (futures > 0 && preflightReceipt.at("identity") != identity)
                throw std::runtime_error("ooc cf target: captured identity differs from preflight");
            const auto retained = vwinCfTargetOptions(sample.options, sample.chosenKey,
                                                     target->optionKeys, futures == 0);
            nlohmann::json legalKeys = nlohmann::json::array(), retainedKeys = nlohmann::json::array();
            for (const auto &option : sample.options) legalKeys.push_back(option.key);
            for (const auto &option : retained) retainedKeys.push_back(option.key);
            nlohmann::json receipt = {{"schemaVersion", "ooc_cf_target_receipt_v1"},
                {"preflightOnly", futures == 0}, {"binding", targetBinding},
                {"targetPath", std::filesystem::absolute(targetPath).string()},
                {"targetSha256", fileSha256(targetPath)}, {"identity", identity},
                {"publicState", publicState}, {"legalOptionKeys", legalKeys},
                {"retainedOptionKeys", retainedKeys},
                {"futureStart", futureStart}, {"futureCount", futures}};
            std::ofstream targetOut(outPrefix + ".target.json");
            targetOut << receipt.dump(2) << '\n';
            targetOut.close();
            if (!targetOut) throw std::runtime_error("ooc cf target: receipt write failed");
            sample.options = retained;
        }
        if (selected.empty())
            sourceOut << seed << ',' << combatEvalGameOutcome(generated.finalOutcome) << ','
                      << generated.finalFloor << ',' << (generated.trajectoryValid ? 1 : 0) << ','
                      << candidates.size() << ",-1,,-1,-1,0," << sourceCpu << '\n';
        for (auto *sample : selected) {
        sourceOut << seed << ',' << combatEvalGameOutcome(generated.finalOutcome) << ','
                  << generated.finalFloor << ',' << (generated.trajectoryValid ? 1 : 0) << ','
                  << candidates.size() << ',';
        sourceOut << sample->decisionIdx << ',' << sample->type << ',' << sample->pre->act << ','
                  << sample->pre->floorNum << ',' << sample->options.size() << ',' << sourceCpu << '\n';
        ++selectedStates;
        ++statesByTypeAct[sample->type + ":act" + std::to_string(sample->pre->act)];
        const int bosses = v2 ? 1000 : sample->type == "CARD_REWARD" ? cardRewardBosses : 1;
        for (std::size_t optionIdx = 0; optionIdx < sample->options.size(); ++optionIdx) {
            const auto &option = sample->options[optionIdx];
            const bool chosen = option.key == sample->chosenKey;
            for (int j = 0; j < futures; ++j) {
                const int k = futureStart + j;
                const auto futureDigest = vwinSha256(std::string(v2 ? "ooc-cf-pilot-v2-future:" : "ooc-cf-pilot-v1-future:") + std::to_string(seed)
                    + ":" + std::to_string(sample->decisionIdx) + ":" + std::to_string(k));
                const std::uint64_t futureSeed = std::stoull(futureDigest.substr(0, 16), nullptr, 16);
                CfHorizon horizon;
                horizon.bosses = bosses;
                horizon.fullRun = v2;
                VwinBranchStart start{sample, option,
                    "cf" + std::to_string(seed) + "-d" + std::to_string(sample->decisionIdx)
                    + "-o" + std::to_string(optionIdx) + "-k" + std::to_string(k),
                    futureSeed, &horizon, v2};
                VwinCollector branch;
                branch.sourceSeed = seed;
                branch.branchId = start.branchId;
                branch.deviationIdx = 1;
                branch.captureRefresh = true;
                branch.allowSampling = false;
                std::string error;
                bool valid = false;
                const auto cpuStart = vwinThreadCpuNanos();
                try {
                    const auto branched = runCombatEvalGenSeed(seed, sims, asc, teacher, true,
                                                               &branch, &start);
                    valid = horizon.reached && !branched.fatalFailure
                        && branched.simulatorHealthFailures == 0
                        && (!v2 || (horizon.finalWon >= 0 && horizon.mapRecorded));
                    if (!valid)
                        error = !horizon.reached ? "horizon_not_reached"
                            : v2 && horizon.finalWon < 0 ? "run_not_finished"
                            : v2 && !horizon.mapRecorded ? "no_map_after_branch" : "health_or_fatal";
                } catch (const std::exception &e) {
                    error = e.what();
                }
                const double cpu = static_cast<double>(vwinThreadCpuNanos() - cpuStart) / 1.0e9;
                if (j == 0)
                    optionOut << seed << ',' << sample->decisionIdx << ',' << sample->type << ','
                              << optionIdx << ',' << csvQuote(option.key) << ',' << (chosen ? 1 : 0)
                              << ',' << horizon.afterFeatures << '\n';
                labelOut << seed << ',' << sample->decisionIdx << ',' << sample->type << ','
                         << sample->pre->act << ',' << sample->pre->floorNum << ',' << optionIdx << ','
                         << csvQuote(option.key) << ',' << (chosen ? 1 : 0) << ',' << k << ','
                         << futureSeed << ',' << (valid ? 1 : 0) << ','
                         << (horizon.diedBeforeBoss ? 1 : 0) << ',' << horizon.bossWon << ','
                         << horizon.hp << ',' << horizon.maxHp << ',' << horizon.act << ','
                         << horizon.floor << ',' << horizon.fights << ',' << cpu << ','
                         << csvQuote(error) << ',' << bosses << ',' << horizon.bossesBeaten;
                if (v2)
                    labelOut << ',' << horizon.finalWon << ',' << horizon.firstBossWon << ','
                             << horizon.firstBossHp << ',' << horizon.firstBossMaxHp << ','
                             << horizon.firstBossAct << ',' << horizon.mapAct << ','
                             << horizon.mapFloor;
                labelOut << '\n';
                if (v2 && horizon.mapRecorded)
                    mapOut << seed << ',' << sample->decisionIdx << ',' << sample->type << ','
                           << optionIdx << ',' << csvQuote(option.key) << ',' << (chosen ? 1 : 0)
                           << ',' << k << ',' << horizon.mapAct << ',' << horizon.mapFloor << ','
                           << horizon.mapFeatures << '\n';
                ++labelRows;
                if (valid) ++validRows;
            }
        }
        }
        labelOut.flush(); optionOut.flush(); sourceOut.flush();
        if (v2) mapOut.flush();
    }
    labelOut.close(); optionOut.close(); sourceOut.close();
    if (v2) mapOut.close();
    nlohmann::json outputs = nlohmann::json::object();
    for (const auto &suffix : suffixes)
        if (suffix != ".manifest.json")
            outputs[suffix.substr(1)] = fileSha256(outPrefix + suffix);
    nlohmann::json manifest = {
        {"schemaVersion", v2 ? "ooc_cf_pilot_v2" : "ooc_cf_pilot_v1"},
        {"producerGitSha", trainingExecutableGitSha()},
        {"producerExecutableSha256", fileSha256(g_mainBinaryPath)},
        {"teacherPath", std::filesystem::absolute(teacherPath).string()},
        {"teacherManifestSha256", fileSha256(teacherPath)},
        {"teacherId", teacher.id}, {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()},
        {"policy", effectiveOocPolicySpecification()},
        {"seedSpec", {{"start", seedOffset}, {"count", nSeeds}, {"ascension", asc}}},
        {"selection", {{"reservoir", "vwinrefreshgen outcome_blind_reservoir_per_type_v1, K=1"},
                       {"types", inScope},
                       {"rule", "sha256(ooc-cf-pilot-v1-select:{seed})[:15] mod in-scope samples"},
                       {"optionCap", "chosen_plus_five_sha256_ranked (vwin-option-cap-334-v1)"}}},
        {"futures", {{"count", futures},
                     {"seedRule", "sha256(ooc-cf-pilot-v1-future:{seed}:{decisionIdx}:{k})[:16]"},
                     {"redraw", "sampleNoncombatFuture after the forced option, before continuation"}}},
        {"statesPerSeed", statesPerSeed},
        {"horizon", {{"rule", "the first N boss fights after the branch, or death or run end before"},
                     {"cardRewardBosses", cardRewardBosses}, {"otherBosses", 1}}},
        {"integrity", {{"selectedStates", selectedStates}, {"labelRows", labelRows},
                       {"validLabelRows", validRows}, {"statesByTypeAct", statesByTypeAct}}},
        {"outputs", outputs},
    };
    if (v2) {
        manifest["selection"]["rule"] = "candidates of TYPES, sha256(ooc-cf-pilot-v2-select:{seed}:{type}) ascending, first STATES_PER_SEED";
        manifest["selection"]["optionCap"] = "ooc-cf-option-cap-v2: dedupe by key with occurrence=*, keep chosen and skip/leave, fill to 6 by sha256(ooc-cf-option-cap-v2:{seed}:{decisionIdx}:{canonicalKey})";
        manifest["futures"]["seedRule"] = "sha256(ooc-cf-pilot-v2-future:{seed}:{decisionIdx}:{k})[:16]";
        manifest["futures"]["redraw"] = "sampleNoncombatFuture before the forced option; published screen and rich row checked unchanged";
        manifest["horizon"] = {{"rule", "whole run; label finalWon; first-boss result and HP after it as diagnostics"}};
        manifest["features"] = {{"options.csv", "rich row right after the forced option (k=0)"},
                                {"map.csv", "rich row at the first MAP screen after the branch, per run"}};
    }
    if (futureStart != 0 || target) {
        manifest["futures"]["start"] = futureStart;
        manifest["features"]["options.csv"] = "rich row right after the forced option (k=FUTURE_START)";
    }
    if (target) {
        manifest["selection"]["reservoir"] = "disabled: one exact initial REST screen";
        manifest["selection"]["rule"] = "sourceSeed, act, floor and REST screen; expected decisionIdx is mandatory for positive futures and optional for preflight";
        manifest["selection"]["optionCap"] = "none: baseline chosen key plus exact requested canonical keys; preflight may inventory all";
        manifest["target"] = {{"path", std::filesystem::absolute(targetPath).string()},
                              {"sha256", fileSha256(targetPath)}, {"specification", targetDocument}};
        manifest["preflightOnly"] = futures == 0;
    }
    std::ofstream manifestOut(outPrefix + ".manifest.json");
    manifestOut << manifest.dump(2) << '\n';
    if (!manifestOut) throw std::runtime_error("ooc cf pilot: manifest write failed");
    std::cout << "ooc cf pilot teacher=" << teacher.id << " states=" << selectedStates << '/' << nSeeds
              << " labels=" << validRows << '/' << labelRows << " -> " << outPrefix << "\n";
}

VwinArmResult vwinRunBossArm(const VwinBossEntry &entry, int budget,
                                    const search::NativeSilverSearchParams *params) {
    struct ParamScope {
        explicit ParamScope(const search::NativeSilverSearchParams *p) {
            if (p) search::g_nativeSilverSearchParamOverride = *p;
        }
        ~ParamScope() { search::g_nativeSilverSearchParamOverride.reset(); }
    } paramScope(params);
    trainingRunStart();
    GameContext gc = detachedCounterfactualCopy(*entry.pre);
    PathHistory path = entry.path;
    search::ScumSearchAgent2 agent = entry.agent;
    agent.simulationCountBase = budget;
    agent.recordActions = true;
    agent.gameActionHistory.clear();
    one_combat::restoreOocPolicyThreadState(entry.policy);
    t_curPath = &path;
    const int healthBefore = search::g_simHealthFailureCount;
    const std::int64_t simulationsBefore = agent.simulationCountTotal;
    CombatEvalDecisionScope decisionScope(true);
    BattleContext bc;
    const std::uint64_t cpuStart = vwinThreadCpuNanos();
    agent.playoutBattle(gc, bc);
    const std::uint64_t cpuEnd = vwinThreadCpuNanos();
    const bool initializationTerminal = decisionScope.hooks == 0
        && bc.turn == 0 && bc.outcome != Outcome::UNDECIDED;
    const auto label = combatEvalTerminal(bc, entry.pre->info.encounter,
        decisionScope.hooks, healthBefore, search::g_simHealthFailureCount,
        initializationTerminal);
    VwinArmResult result;
    result.outcome = bc.outcome == Outcome::PLAYER_VICTORY ? "PLAYER_VICTORY"
        : bc.outcome == Outcome::PLAYER_LOSS ? "PLAYER_LOSS" : "UNDECIDED";
    result.won = bc.outcome == Outcome::PLAYER_VICTORY ? 1
        : bc.outcome == Outcome::PLAYER_LOSS ? 0 : -1;
    result.terminalHp = bc.player.curHp;
    result.postAfterBattleHp = -1;
    result.firstActionBits = agent.gameActionHistory.empty()
        ? -1 : agent.gameActionHistory.front();
    result.signedOutcome = label.signedOutcome;
    result.cpuSeconds = static_cast<double>(cpuEnd - cpuStart) / 1.0e9;
    result.simulations = static_cast<std::uint64_t>(std::max<std::int64_t>(0,
        agent.simulationCountTotal - simulationsBefore));
    result.decisions = static_cast<std::uint64_t>(decisionScope.hooks);
    result.lockStops = search::g_nativeSilverCombatStats.lockStops;
    result.modelStops = search::g_nativeSilverCombatStats.modelStops;
    result.rolloutPlayouts = search::g_nativeSilverCombatStats.rolloutPlayouts;
    result.rolloutActions = search::g_nativeSilverCombatStats.rolloutActions;
    result.valid = label.labelValid && bc.outcome != Outcome::UNDECIDED;
    if (!result.valid) result.quarantineReason = !label.healthOk ? "simulator_health_failure"
        : decisionScope.hooks == 0 && !initializationTerminal ? "missing_combat_decision_hook"
        : bc.outcome == Outcome::UNDECIDED ? "undecided_combat" : label.reason;
    bc.exitBattle(gc);
    result.postAfterBattleHp = gc.curHp;
    result.potionsAfter = gc.potionCount;
    t_curPath = nullptr;
    return result;
}

int vwinRefreshPolicySpec(const std::string &outputPath) {
    std::ofstream out(outputPath);
    if (!out) throw std::runtime_error("vwin policy export: cannot open output");
    out << effectiveOocPolicySpecification().dump(2) << '\n';
    if (!out) throw std::runtime_error("vwin policy export: write failed");
    std::cout << "vwin policy export: PASS\n";
    return 0;
}
