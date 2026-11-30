#pragma once
// Heart leaf features (issue #605): the rich run vector plus the state the
// pinned public X2-B cannot see, as written by the OOC MCTS leaf-tail capture
// and fit offline by tools/heart_leaf_fit.py. The native HeartLeafModel and its
// OOC MCTS leaf flag (STS_OOC_MCTS_LEAF_HEART_MODEL) were removed 2026-11-30.
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "compact_tree.h"
#include "run_features.h"

namespace one_combat {
constexpr const char *kHeartLeafAnchorPath = "models/candidates/v_win_x2b_public_trees.txt";
constexpr const char *kHeartLeafAnchorSha256 = "e2d3aa65291df2914119f5d8129fb3aa6b7339ba6fa72eeaf9e86b9402beca90";

// Columns appended after the rich vector, in this order.
const std::vector<std::string> &heartLeafExtraNames();
// Rich names (richIdxMap) followed by heartLeafExtraNames().
const std::unordered_map<std::string, int> &heartLeafIdxMap();
// Floor of the act's boss fight: 16, 33, 50 (the second A20 boss is 51) and the Heart at 56.
int heartLeafBossFloor(int act);
// richFeatureVec(gc, path) followed by the extra columns; x2bMargin is the
// pinned public X2-B margin of the same state.
void appendHeartLeafExtras(std::vector<float> &rich, const sts::GameContext &gc, double x2bMargin);
std::vector<float> heartLeafFeatureVec(const sts::GameContext &gc, const PathHistory &path, double x2bMargin);
std::string fileSha256Hex(const std::string &path);
} // namespace one_combat
