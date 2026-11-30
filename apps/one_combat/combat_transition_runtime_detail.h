// Internal to the CTM runtime translation units (combat_transition_runtime.cpp, ctm_calibration.cpp,
// ctm_manifests.cpp, combat_transition_samplers.cpp), split from one file: declarations of what they
// share, which was the file's anonymous namespace before. Not part of the public interface.
#pragma once
#include "combat_transition_runtime.h"
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>
#include "compact_tree.h"
#include "constants/Potions.h"
#include "constants/Relics.h"

namespace one_combat {
// STS_CTM_CALIBRATION (default for the built-in A20 stack: ADR-0058, ADR-0059): per-fight corrections of the CTM fitted
// to real combats (tools/ctm_calibration.py, docs/experiments/evidence/ctm_calibration_20261023). See ctmCalibration.
struct CtmCalibration {
    struct Entry { float deathLogitShift=0,hpLossScale=1; };
    std::string path,candidateId;
    // Indexed [act][encounter][room]: each fight's group resolved at load.
    std::vector<Entry> entries;
    const Entry &at(const CombatPredictorInputV1 &) const;
};
namespace combat_transition_runtime_detail {
using Vec=std::vector<float>;
struct Act4SurvivalModel { std::unique_ptr<CompactTreeNet> net; std::string path; };
enum class BuiltInA20Stack { None, Boss470, HpFinetune };
using R=sts::RelicId;
using P=sts::Potion;
void require(bool value,const char *why);
std::string sha256File(const std::string &path);
std::string sha256Text(const std::string &text);
std::vector<float> act4SurvivalFeatures(const CombatPredictorInputV1 &p);
const Act4SurvivalModel *act4SurvivalModel(bool a20Stack);
const CtmCalibration *ctmCalibration(BuiltInA20Stack stack);
bool hasEntropicBrew(const CombatPredictorInputV1 &input);
int lizardId();
int bloomId();
bool hasRelic(const CombatPredictorInputV1 &input,int id);
bool predictorHasActiveLizard(const CombatPredictorInputV1 &input);
bool hasFairyPotion(const CombatPredictorInputV1 &input);
CombatPredictorInputV1 withoutLizard(CombatPredictorInputV1 input);
std::pair<CombatTransitionPersistentState,std::size_t> withoutLizard(
    CombatTransitionPersistentState input);
std::pair<CombatTransitionPersistentState,CombatPredictorInputV1> withHeadInputHp(
    CombatTransitionPersistentState pre,CombatPredictorInputV1 input,int hp);
void restoreLizard(CombatTransitionPersistentState &post,
    const CombatTransitionPersistentState &original,std::size_t position,int tailData);
void withoutFairy(CombatPredictorInputV1 &input);
void withoutFairy(CombatTransitionPersistentState &state);
std::pair<CombatTransitionPersistentState,CombatPredictorInputV1> consumedBranch(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &input,
    const ActiveLizardPrediction &prediction);
void append(Vec &a,const Vec &b);
Vec relu(Vec x);
void add(Vec &a,const Vec &b);
Vec softmax(Vec x);
const nlohmann::json &productionIdentity();
bool isSha256(const nlohmann::json &value);
void requireObject(const nlohmann::json &value,const std::set<std::string> &keys,const char *why);
double reserveProbability(const nlohmann::json &model,double pReserveWin);
std::unique_ptr<const nlohmann::json> parseResearchCandidateIdentity(const std::string &text);
std::unique_ptr<const nlohmann::json> loadResearchCandidateIdentity();
const std::vector<const nlohmann::json *> &productionCandidateIdentities();
std::vector<int> declaredHpClasses(const nlohmann::json &domain,const nlohmann::json &maxHpClasses);
const nlohmann::json &a20Boss470Identity();
const nlohmann::json &a20HpFinetuneIdentity();
const nlohmann::json &a20CandidateIdentity();
const nlohmann::json *researchCandidateIdentity();
extern const std::map<std::string,std::string> sourceHashes;
}
using namespace combat_transition_runtime_detail;
}
