#pragma once
// Internal to the one_combat executable: declarations shared between
// apps/one_combat.cpp and the files split out of it (Refactor G8, move-only).
// Every object declared here is defined in apps/one_combat.cpp, which keeps
// all of the driver's namespace-scope globals in their original order.

#include "one_combat/driver_shared.h"

#include <cstdint>
#include <string>
#include <vector>

extern std::vector<std::string> g_mainArgv;
extern thread_local int t_trainingBranchHealthFailures;
extern thread_local bool t_trainingRunActive;
extern WinNet g_altBootFloorNet;
extern WinNet g_altBootWinNet;
int nativeFloorCardPick(sts::GameContext &, int);

// apps/one_combat/bestbench.cpp
bool bestBench(int sims, int nSeeds, int asc, std::uint64_t seedOffset = 0,
               const std::string &resultsFile = "", const std::string &objective = "bestbench");
// apps/one_combat/card_cf_maps.cpp
void exportCardCfMaps(const std::string &inputPath, const std::string &outputPath);
