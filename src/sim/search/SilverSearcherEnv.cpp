// Environment-flag readers of SilverSearcher (split out of SilverSearcher.cpp;
// each value is parsed once, on first use). See SilverSearcher.h.

#include "sim/search/SilverSearcher.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "sim/search/SilverRolloutCardTable.h"
#include "sim/search/SilverDominance.h"

using namespace sts;

int search::SilverSearcher::envMaxBackupMinVisits() {
    static const int value = [] {
        const char *raw = std::getenv("STS_SILVER_MAX_BACKUP");
        if (!raw || !*raw) return 0;
        // Strict: a typo must not silently run as off (or "4x" as 4).
        char *end = nullptr;
        const long v = std::strtol(raw, &end, 10);
        if (end == raw || *end != '\0' || v < 0 || v > 1000000)
            throw std::runtime_error("STS_SILVER_MAX_BACKUP must be an integer in [0, 1000000]");
        return static_cast<int>(v);
    }();
    return value;
}

namespace {

    unsigned parseDominanceMask(const char *name) {
        const char *raw = std::getenv(name);
        if (!raw || !*raw) return 0;
        char *end = nullptr;
        const unsigned long value = std::strtoul(raw, &end, 10);
        if (raw[0] < '0' || raw[0] > '9' || *end != '\0' || value > search::DOM_ALL)
            throw std::runtime_error(std::string(name) + " must be a rule mask 0..63 (SilverDominance.h DOM_*)");
        return static_cast<unsigned>(value);
    }

}

unsigned search::SilverSearcher::envOrderDominance() {
    static const unsigned value = parseDominanceMask("STS_SILVER_ORDER_DOMINANCE");
    return value;
}

int search::SilverSearcher::envDominanceMinVisits() {
    static const int value = [] {
        const char *raw = std::getenv("STS_SILVER_DOMINANCE_MIN_VISITS");
        if (!raw || !*raw) return 0;
        char *end = nullptr;
        const long v = std::strtol(raw, &end, 10);
        if (raw[0] < '0' || raw[0] > '9' || *end != '\0' || v > 1000000)
            throw std::runtime_error("STS_SILVER_DOMINANCE_MIN_VISITS must be an integer 0..1000000");
        return static_cast<int>(v);
    }();
    return value;
}

unsigned search::SilverSearcher::envDominanceObserve() {
    static const unsigned value = parseDominanceMask("STS_SILVER_DOMINANCE_OBSERVE");
    return value;
}

const search::SilverSearcher::RolloutConfig &search::SilverSearcher::envRolloutConfig() {
    static const RolloutConfig config = [] {
        RolloutConfig c;
        // ADR-0040: the gen-6-fitted card-play table is the default; "0" restores the hand-written
        // priority list, any other value is a table file path.
        c.cardTable = kSilverRolloutCardTableG6;
        if (const char *path = std::getenv("STS_SILVER_ROLLOUT_CARD_TABLE"); path && *path)
            c.cardTable = std::string(path) == "0" ? nullptr : SilverRolloutAgent::loadPlayTable(path);
        // #544: "0" restores the uncapped zero-cost-first rollout priority.
        if (const char *raw = std::getenv("STS_SILVER_ROLLOUT_ZERO_COST_CAP"); raw && *raw)
            c.zeroCostCap = std::max(0, std::atoi(raw));
        // #544/#579: "0" restores uncapped playouts.
        if (const char *raw = std::getenv("STS_SILVER_ROLLOUT_ACTION_CAP"); raw && *raw)
            c.actionCap = std::max(0, std::atoi(raw));
        return c;
    }();
    return config;
}
