#pragma once

// Internal header of the live Silver importer split (live_silver_importer.cpp,
// _flags.cpp, _legacy.cpp, _runic_dome.cpp). Not part of the public interface;
// include live_silver_importer.h from other code.

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "constants/Cards.h"
#include "live_silver_importer.h"

namespace one_combat::advisor {
namespace live_silver_importer_detail {

using json = nlohmann::json;

struct CardRecord {
    std::string uuid;
    silver_bridge::CardWire wire;
};

std::string fail(const char *reason);
std::uint64_t fnv1a(const std::string &value, std::uint64_t hash = 1469598103934665603ULL);
bool requiredInt(const json &object, const char *name, int &out);
bool requiredBool(const json &object, const char *name, bool &out);
bool hasForbiddenRngField(const json &object);
int monsterId(const std::string &id);
int moveId(const std::string &id, int nextMove);
bool cardLess(const silver_bridge::CardWire &a, const silver_bridge::CardWire &b);
bool isStrike(const silver_bridge::CardWire &wire);
bool isBlood(const silver_bridge::CardWire &wire);
bool isNormality(const silver_bridge::CardWire &wire);
bool isPain(const silver_bridge::CardWire &wire);
bool isOffColorIroncladCard(sts::CardId id);
bool isOffColorIroncladCard(const silver_bridge::CardWire &wire);
bool parseCards(const json &array, const std::string &location, std::vector<CardRecord> &out);

// The one importer fix toggle left (live_silver_importer_flags.cpp); it reads
// its environment variable on every call.
bool championBeltWeakQueue();

template <typename T>
bool parseEnumId(const json &item, const char *name, T &out) {
    if (!item.contains(name) || !item.at(name).is_string()) return false;
    try { out = item.at(name).get<T>(); return out != T::INVALID; } catch (...) { return false; }
}

} // namespace live_silver_importer_detail

using namespace live_silver_importer_detail;

// live_silver_importer_legacy.cpp
SilverRootImportResult importSilverRootLegacy(const json &observation);

// Runic Dome Act 4 move cycle (live_silver_importer_flags.cpp)
int domeAct4Cycle(const std::string &id,int done,int last);

// live_silver_importer_runic_dome.cpp
std::string importBoundedRunicDome(const json &combat, silver_bridge::BattleStateWire &wire, bool burningElite);

} // namespace one_combat::advisor
