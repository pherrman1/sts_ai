// one_combat/training_provenance.cpp -- Training-dataset provenance sidecar (writeTrainingProvenance) and its git/sha helpers.
// Moved verbatim from apps/one_combat.cpp (Refactor G8, move-only split).

#include "one_combat/driver_shared.h"
#include "one_combat/one_combat_internal.h"

using namespace sts;

static std::string jsonEscape(const std::string &value) {
    std::string out;
    for (const unsigned char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char buf[7]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); out += buf; }
                else out += (char)c;
        }
    }
    return out;
}

static std::string trainingGitValue(const char *command) {
    std::string value;
    FILE *pipe = popen(command, "r");
    if (!pipe) return value;
    char buf[256];
    if (std::fgets(buf, sizeof(buf), pipe)) value = buf;
    pclose(pipe);
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) value.pop_back();
    return value;
}

std::string trainingExecutableGitSha() {
    const char *declared = std::getenv("STS_EXECUTABLE_GIT_SHA");
    if (declared && *declared) {
        const std::string sha(declared);
        const bool valid = sha.size() == 40 && std::all_of(sha.begin(), sha.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
        if (!valid) throw std::runtime_error("invalid STS_EXECUTABLE_GIT_SHA");
        return sha;
    }
    return trainingGitValue("git rev-parse HEAD");
}

std::string fileSha256(const std::string &path) {
    // Model paths are operator-provided and may contain spaces.  Quote for the
    // repository's POSIX execution environments; a missing utility/file is
    // represented explicitly as an empty provenance value rather than guessed.
    std::string safe;
    for (char c : path) { if (c == '\'') safe += "'\\\"'\\\"'"; else safe += c; }
    const std::string line = trainingGitValue(("sha256sum '" + safe + "' 2>/dev/null").c_str());
    const size_t cut = line.find_first_of(" \t");
    return cut == std::string::npos ? line : line.substr(0, cut);
}

void writeTrainingProvenance(const std::string &output, const char *mode,
                                    int requested, int completed, int invalid,
                                    int healthFailures, long long rows,
                                    long long seedOffset, int sims, int asc,
                                    double epsilon) {
    std::ofstream p(output + ".provenance.json");
    if (!p) return;
    const char *envs[] = {"STS_FAIR", "STS_REUSE_MAX_SEARCHES",
                          "STS_REUSE_STATS_MODE", "STS_REUSE_ALWAYS_Q", "STS_REUSE_DIAG",
                          "STS_REUSE_OBS_STABLE", "STS_REUSE_RECONCILE_ROOT",
                          "STS_REUSE_CARRY_DIAG", "STS_REUSE_CPU_DIAG",
                          "STS_REUSE_CPU_DIAG_FILE", "STS_LIVE_VALID", "STS_STOP_AFTER_ACT",
                          "STS_FORCED_MOVE",
                          "STS_VNET", "STS_VNET_ALPHA", "STS_OOC_STRATEGIC_TOK_NN",
                          "STS_OOC_STRATEGIC_TOK_CONST_GUARD", "STS_OOC_GBM_RANKER",
                          "STS_CF_ALT_BOOT_FLOOR_TREES", "STS_CF_ALT_BOOT_WIN_TREES",
                          "STRATEGIC_BRANCH_FUTURE_OFFSET", "STRATEGIC_BRANCH_RESEED",
                          "STS_OOC_STRATEGIC_MARGIN", "STS_OOC_STRATEGIC_CARD",
                          "STS_OOC_STRATEGIC_REST", "STS_OOC_STRATEGIC_EVENT",
                          "STS_OOC_STRATEGIC_SHOP", "STS_OOC_STRATEGIC_TREASURE",
                          "STS_OOC_STRATEGIC_BOSS_RELIC", "STS_COLLECT_KEYS",
                          "STRATEGIC_SAMPLE_ALL", "STRATEGIC_SAMPLES_PER_RUN",
                          "STRATEGIC_BRANCH_FIGHTS", "STRATEGIC_BRANCH_SIMS",
                          "STRATEGIC_BRANCH_FUTURES"};
    p << "{\n  \"dataset_path\": \"" << jsonEscape(output) << "\",\n"
      << "  \"timestamp_utc\": \"" << jsonEscape(trainingGitValue("date -u +%Y-%m-%dT%H:%M:%SZ")) << "\",\n"
      << "  \"git_sha\": \"" << jsonEscape(trainingExecutableGitSha()) << "\",\n"
      << "  \"git_dirty\": " << (trainingGitValue("git status --porcelain --untracked-files=all") != "" ? "true" : "false") << ",\n"
      << "  \"generator\": \"" << jsonEscape(mode) << "\",\n"
      << "  \"argv\": [";
    for (size_t i = 0; i < g_mainArgv.size(); ++i) {
        if (i) p << ',';
        p << "\"" << jsonEscape(g_mainArgv[i]) << "\"";
    }
    p << "],\n  \"command\": \"one_combat";
    for (const auto &arg : g_mainArgv) {
        p << ' ' << jsonEscape(arg);
    }
    p << "\",\n"
      << "  \"seed_offset\": " << seedOffset << ",\n"
      << "  \"requested_seeds\": " << requested << ",\n"
      << "  \"completed_seeds\": " << completed << ",\n"
      << "  \"invalid_or_quarantined_seeds\": " << invalid << ",\n"
      << "  \"invalid_or_quarantined_branches\": " << g_trainingInvalidBranches.load() << ",\n"
      << "  \"simulator_health_hard_failures\": " << healthFailures << ",\n"
      << "  \"rows_written\": " << rows << ",\n"
      << "  \"simulations\": " << sims << ",\n"
      << "  \"ascension\": " << asc << ",\n"
      << "  \"epsilon\": " << epsilon << ",\n"
      << "  \"models\": {\n    \"STS_VNET\": ";
    if (const char *v = std::getenv("STS_VNET")) p << "\"" << jsonEscape(v) << "\""; else p << "null";
    p << ",\n    \"STS_OOC_STRATEGIC_TOK_NN\": ";
    if (const char *v = std::getenv("STS_OOC_STRATEGIC_TOK_NN")) p << "\"" << jsonEscape(v) << "\""; else p << "null";
    p << "\n  },\n  \"environment\": {";
    for (int i = 0; i < (int)(sizeof(envs) / sizeof(envs[0])); ++i) {
        if (i) p << ',';
        const char *value = std::getenv(envs[i]);
        p << "\n    \"" << envs[i] << "\": ";
        if (value) p << '"' << jsonEscape(value) << '"'; else p << "null";
    }
    p << "\n  },\n  \"silver_leaf\": " << effectiveSilverLeafSpecification().dump() << "\n}\n";
}
