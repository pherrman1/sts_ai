// bossheadroom347gen (boss headroom and rescue, ledger #347).
// Split out of apps/one_combat/combat_datasets.cpp.

#include "one_combat/datasets/combat_datasets_internal.h"

void bossHeadroom347Gen(int nSeeds, int sims, int asc, const std::string &outPrefix,
                        long long seedOffset, const std::string &teacherPath) {
    constexpr int kPilotSeeds = 128;
    constexpr long long kPilotStart = 13000000;
    if (nSeeds != kPilotSeeds || sims != 10000 || asc != 0 || seedOffset != kPilotStart)
        throw std::runtime_error("boss headroom #347: fixed cohort is 128 seeds from 13000000, exact 10k, Ascension 0");
    trainingCampaignStart();
    const auto teacher = loadWholeCombatTeacher(teacherPath, sims, false, true);
    vwinRequireProductionPolicy(teacher);
    const std::string statesPath = outPrefix + ".states.csv";
    const std::string armsPath = outPrefix + ".arms.csv";
    const std::string manifestPath = outPrefix + ".manifest.json";
    for (const auto &path : {statesPath, armsPath, manifestPath})
        if (std::filesystem::exists(path))
            throw std::runtime_error("boss headroom #347: refusing to overwrite existing output " + path);

    std::vector<VwinBossEntry> entries;
    int completeSources = 0, validSources = 0;
    for (int i = 0; i < nSeeds; ++i) {
        VwinCollector capture;
        capture.sourceSeed = static_cast<std::uint64_t>(seedOffset + i);
        capture.captureBoss = true;
        const auto source = runCombatEvalGenSeed(capture.sourceSeed, sims, asc, teacher,
                                                  false, &capture);
        if (source.trajectoryComplete) ++completeSources;
        if (source.trajectoryValid) ++validSources;
        for (auto &entry : capture.bossEntries) entries.push_back(std::move(entry));
    }

    std::vector<VwinBossEntry *> selected;
    const int quotas[3] = {11, 11, 10};
    nlohmann::json selection = nlohmann::json::array();
    for (int act = 1; act <= 3; ++act) {
        std::vector<VwinBossEntry *> inAct;
        for (auto &entry : entries)
            if (entry.act == act && entry.sourceTrajectoryValid && entry.labelValid
                && entry.sourceWon >= 0 && entry.terminalHp >= 0 && entry.postAfterBattleHp >= 0)
                inAct.push_back(&entry);
        std::sort(inAct.begin(), inAct.end(), [](const auto *a, const auto *b) {
            const auto ka = vwinSha256("boss-headroom-347-v1:" + std::to_string(a->pre->seed)
                                      + ":" + std::to_string(a->fightIdx));
            const auto kb = vwinSha256("boss-headroom-347-v1:" + std::to_string(b->pre->seed)
                                      + ":" + std::to_string(b->fightIdx));
            return ka == kb ? std::tie(a->pre->seed, a->fightIdx)
                            < std::tie(b->pre->seed, b->fightIdx) : ka < kb;
        });
        const std::size_t take = std::min<std::size_t>(quotas[act - 1], inAct.size());
        for (std::size_t i = 0; i < take; ++i) {
            selected.push_back(inAct[i]);
            selection.push_back({{"seed", inAct[i]->pre->seed}, {"fightIdx", inAct[i]->fightIdx},
                                 {"act", act}, {"rank", i + 1},
                                 {"selectionHash", vwinSha256("boss-headroom-347-v1:"
                                     + std::to_string(inAct[i]->pre->seed) + ":"
                                     + std::to_string(inAct[i]->fightIdx))}});
        }
    }

    std::ofstream states(statesPath), arms(armsPath);
    if (!states || !arms) throw std::runtime_error("boss headroom #347: cannot open outputs");
    states << "stateId,sourceSeed,fightIdx,act,floor,roomClass,encounter,sourceWon,sourceSignedOutcome,"
              "sourceTerminalHp,sourcePostAfterBattleHp,sourceFirstActionBits,trajectoryValid\n";
    arms << "stateId,sourceSeed,fightIdx,act,encounter,arm,budget,outcome,won,signedOutcome,"
            "terminalHp,postAfterBattleHp,firstActionBits,firstDecisionAgreement,cpuSeconds,"
            "simulations,decisions,valid,sourceReplayMatch,quarantineReason\n";
    int sourceReplayMatches = 0, sourceReplayMismatches = 0, validStates = 0;
    for (auto *entry : selected) {
        const auto stateId = "s" + std::to_string(entry->pre->seed) + "-f"
            + std::to_string(entry->fightIdx);
        states << stateId << ',' << entry->pre->seed << ',' << entry->fightIdx << ','
               << entry->act << ',' << entry->floor << ',' << entry->roomClass << ','
               << csvQuote(entry->encounter) << ',' << entry->sourceWon << ','
               << std::setprecision(17) << entry->signedOutcome << ',' << entry->terminalHp << ','
               << entry->postAfterBattleHp << ',' << entry->firstActionBits << ','
               << (entry->sourceTrajectoryValid ? 1 : 0) << '\n';
        bool baselineMatches = false;
        for (const auto &[armName, budget] : std::vector<std::pair<std::string, int>>{
                 {"A", 10000}, {"B100", 100000}, {"B30", 30000}}) {
            const auto result = vwinRunBossArm(*entry, budget);
            const bool sourceMatch = armName == "A"
                && result.valid && result.won == entry->sourceWon
                && result.terminalHp == entry->terminalHp;
            if (armName == "A") {
                baselineMatches = sourceMatch;
                if (sourceMatch) ++sourceReplayMatches;
                else ++sourceReplayMismatches;
            }
            const bool firstAgreement = result.firstActionBits >= 0
                && result.firstActionBits == entry->firstActionBits;
            const bool valid = result.valid && (armName != "A" || sourceMatch)
                && (armName == "A" || baselineMatches);
            if (armName == "A" && valid) ++validStates;
            std::string reason = result.quarantineReason;
            if (armName == "A" && result.valid && !sourceMatch) reason = "baseline_replay_mismatch";
            if (armName != "A" && !baselineMatches) reason = "baseline_state_invalid";
            arms << stateId << ',' << entry->pre->seed << ',' << entry->fightIdx << ','
                 << entry->act << ',' << csvQuote(entry->encounter) << ',' << armName << ','
                 << budget << ',' << result.outcome << ',' << result.won << ','
                 << std::setprecision(17) << result.signedOutcome << ',' << result.terminalHp << ','
                 << result.postAfterBattleHp << ',' << result.firstActionBits << ','
                 << (firstAgreement ? 1 : 0) << ',' << std::setprecision(9) << result.cpuSeconds
                 << ',' << result.simulations << ',' << result.decisions << ',' << (valid ? 1 : 0)
                 << ',' << (armName == "A" ? (sourceMatch ? 1 : 0) : -1) << ','
                 << csvQuote(reason) << '\n';
        }
    }
    states.close(); arms.close();
    nlohmann::json manifest = {
        {"schemaVersion", "boss_headroom_347_stage1_v1"},
        {"producerGitSha", trainingExecutableGitSha()},
        {"producerExecutableSha256", fileSha256(g_mainBinaryPath)},
        {"teacherId", teacher.id}, {"teacherManifestSha256", fileSha256(teacherPath)},
        {"combatTeacher", teacher.specification}, {"silverLeaf", effectiveSilverLeafSpecification()}, {"policy", effectiveOocPolicySpecification()},
        {"seedSpec", {{"start", seedOffset}, {"count", nSeeds}, {"ascension", asc}}},
        {"selection", {{"rule", "per_act_sha256_rank"},
                        {"domain", "boss-headroom-347-v1:{seed}:{fightIdx}"},
                        {"quotas", {11, 11, 10}}, {"selected", std::move(selection)}}},
        {"arms", {{"A", 10000}, {"B100", 100000}, {"B30", 30000}}},
        {"integrity", {{"completeSources", completeSources}, {"validSources", validSources},
            {"candidateBossEntries", entries.size()}, {"selectedStates", selected.size()},
            {"sourceReplayMatches", sourceReplayMatches},
            {"sourceReplayMismatches", sourceReplayMismatches}, {"validStates", validStates}}},
        {"outputs", {{"statesSha256", fileSha256(statesPath)},
                     {"armsSha256", fileSha256(armsPath)}}}
    };
    std::ofstream manifestOut(manifestPath);
    if (!manifestOut) throw std::runtime_error("boss headroom #347: cannot write manifest");
    manifestOut << manifest.dump(2) << '\n';
    std::cout << "boss headroom #347 teacher=" << teacher.id << " sourceValid=" << validSources
              << '/' << nSeeds << " selected=" << selected.size() << " A-replay="
              << sourceReplayMatches << '/' << sourceReplayMatches + sourceReplayMismatches
              << " -> " << outPrefix << "\n";
}
