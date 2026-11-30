#include "combat_transition_runtime_detail.h"
#include "combat_transition_near_full.h"
#include "compact_tree.h"
#include "run_features.h"
#include "constants/Cards.h"
#include "constants/MonsterEncounters.h"
#include "constants/Potions.h"
#include "constants/Relics.h"
#include "constants/Rooms.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <limits>
#include <memory>
#include <numeric>
#include <openssl/evp.h>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace one_combat {
bool a20HpFinetune() {
    static const bool on=[] {
        const char *raw=std::getenv("STS_CTM_A20_HP_FINETUNE");
        if(!raw || std::string(raw)=="1") return true;
        if(std::string(raw)=="0") return false;
        throw std::runtime_error("STS_CTM_A20_HP_FINETUNE must be 0 or 1 when set");
    }();
    return on;
}
const std::string &a20FastCtmArtifact() {
    static const std::string path=a20HpFinetune()?"models/candidates/ctm_finetune_hp_pathb_a20_v1.native":
        "selfplay/models/combat_transition_deepsets_pathb_a20_lizard.native";
    return path;
}
namespace combat_transition_runtime_detail {
void require(bool value,const char *why) { if(!value) throw std::runtime_error(why); }
std::string sha256File(const std::string &path) {
    std::ifstream file(path,std::ios::binary);
    require(bool(file),"cannot open combat artifact for SHA256");
    std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(),EVP_MD_CTX_free);
    require(bool(context) && EVP_DigestInit_ex(context.get(),EVP_sha256(),nullptr)==1,
        "cannot initialize combat artifact SHA256");
    char buffer[64*1024];
    while(file) {
        file.read(buffer,sizeof(buffer));
        const auto count=file.gcount();
        if(count>0) require(EVP_DigestUpdate(context.get(),buffer,static_cast<std::size_t>(count))==1,
            "cannot update combat artifact SHA256");
    }
    require(file.eof(),"cannot read combat artifact for SHA256");
    unsigned char digest[EVP_MAX_MD_SIZE];unsigned int length=0;
    require(EVP_DigestFinal_ex(context.get(),digest,&length)==1 && length==32,
        "cannot finalize combat artifact SHA256");
    std::ostringstream result;
    result << std::hex << std::setfill('0');
    for(unsigned int i=0;i<length;++i) result << std::setw(2) << unsigned(digest[i]);
    return result.str();
}
std::string sha256Text(const std::string &text) {
    unsigned char digest[EVP_MAX_MD_SIZE];unsigned int length=0;
    require(EVP_Digest(text.data(),text.size(),digest,&length,EVP_sha256(),nullptr)==1 && length==32,
        "cannot compute combat domain SHA256");
    std::ostringstream result;
    result << std::hex << std::setfill('0');
    for(unsigned int i=0;i<length;++i) result << std::setw(2) << unsigned(digest[i]);
    return result.str();
}
// §527 Act-4 survival model (tools/ctm_act4_survival.py, which mirrors these features; keep them in lockstep).
constexpr int kAct4Cards=400,kAct4Relics=200,kAct4Potions=50;
// ADR-0048: the Act-4 survival model the pathb-a20 stack uses when STS_CTM_ACT4_SURVIVAL_MODEL is unset.
constexpr char kDefaultAct4SurvivalModel[]="models/candidates/ctm_act4_survival_trees.txt";
const char *const kAct4Scalars[]={"heart","cur_hp","max_hp","hp_frac","gold","potion_capacity","potion_count",
    "deck_size","upgraded"};
constexpr int kAct4ScalarCount=int(sizeof(kAct4Scalars)/sizeof(kAct4Scalars[0]));
static_assert(int(sts::CardId::ZAP)<kAct4Cards && int(sts::RelicId::INVALID)<kAct4Relics &&
    int(sts::Potion::WEAK_POTION)<kAct4Potions,"Act-4 survival feature bounds");
std::vector<float> act4SurvivalFeatures(const CombatPredictorInputV1 &p) {
    std::vector<float> x(kAct4ScalarCount+kAct4Cards+kAct4Relics+kAct4Potions,0.f);
    const auto &g=p.globals;
    int upgraded=0;
    for(const auto &c:p.cards) upgraded+=c.upgraded;
    const float scalars[]={float(g.encounter==int(sts::MonsterEncounter::THE_HEART)),float(g.curHp),float(g.maxHp),
        float(g.curHp)/float(g.maxHp),float(g.gold),float(g.potionCapacity),float(g.potionCount),
        float(p.cards.size()),float(upgraded)};
    std::copy(std::begin(scalars),std::end(scalars),x.begin());
    for(const auto &c:p.cards) {
        require(c.cardId>=0 && c.cardId<kAct4Cards,"Act-4 survival card id");x[kAct4ScalarCount+c.cardId]+=1;
    }
    for(const auto &r:p.relics) {
        require(r.relicId>=0 && r.relicId<kAct4Relics,"Act-4 survival relic id");
        x[kAct4ScalarCount+kAct4Cards+r.relicId]=1;
    }
    for(const auto &q:p.potions) {
        require(q.potionId>=0 && q.potionId<kAct4Potions,"Act-4 survival potion id");
        if(q.slot<g.potionCapacity && q.potionId>int(sts::Potion::EMPTY_POTION_SLOT))
            x[kAct4ScalarCount+kAct4Cards+kAct4Relics+q.potionId]+=1;
    }
    return x;
}
// STS_CTM_ACT4_SURVIVAL_MODEL: a CompactTreeNet of death in the fight, loaded once per process. A path applies to
// every runtime; unset applies kDefaultAct4SurvivalModel to the pathb-a20 stack only; 0 turns it off.
Act4SurvivalModel loadAct4SurvivalModel(const std::string &path) {
    std::unordered_map<std::string,int> index;
    for(int i=0;i<kAct4ScalarCount;++i) index[kAct4Scalars[i]]=i;
    for(int i=0;i<kAct4Cards;++i) index["card_"+std::to_string(i)]=kAct4ScalarCount+i;
    for(int i=0;i<kAct4Relics;++i) index["relic_"+std::to_string(i)]=kAct4ScalarCount+kAct4Cards+i;
    for(int i=0;i<kAct4Potions;++i) index["potion_"+std::to_string(i)]=kAct4ScalarCount+kAct4Cards+kAct4Relics+i;
    auto net=std::make_unique<CompactTreeNet>();
    // CompactTreeNet reports loads on stdout; the live advisor's stdout is a strict JSONL protocol, so the banner is
    // dropped here and the [ctm-act4-survival] line below goes to stderr.
    std::ostringstream banner;
    auto *const stdoutBuffer=std::cout.rdbuf(banner.rdbuf());
    bool loaded=false;
    try { loaded=net->load(path,index,"ctm-act4-survival"); } catch(...) { std::cout.rdbuf(stdoutBuffer); throw; }
    std::cout.rdbuf(stdoutBuffer);
    if(!loaded || !net->logistic)
        throw std::runtime_error("STS_CTM_ACT4_SURVIVAL_MODEL: "+path+" is not a logistic CompactTreeNet over the "
            "Act-4 survival features (=0 turns the Act-4 survival model off)");
    std::cerr << "[ctm-act4-survival] model=" << path << " sha256=" << sha256File(path)
              << " scope=SHIELD_AND_SPEAR,THE_HEART\n";
    return {std::move(net),path};
}
// A bundled model file: next to this executable (an installed release's models/), else under the working directory.
std::string bundledPath(const char *relative) {
    std::error_code error;
    const auto beside=std::filesystem::read_symlink("/proc/self/exe",error).parent_path()/relative;
    return !error && std::filesystem::is_regular_file(beside,error) ? beside.string() : std::string(relative);
}
const Act4SurvivalModel *act4SurvivalModel(bool a20Stack) {
    const char *raw=std::getenv("STS_CTM_ACT4_SURVIVAL_MODEL");
    if(raw) {
        require(*raw!=0,"STS_CTM_ACT4_SURVIVAL_MODEL is empty");
        if(std::string(raw)=="0") return nullptr;
        static const auto model=loadAct4SurvivalModel(raw);
        return &model;
    }
    if(!a20Stack) return nullptr;
    static const auto model=loadAct4SurvivalModel(bundledPath(kDefaultAct4SurvivalModel));
    return &model;
}
constexpr int kCalibrationEncounters=int(sizeof(sts::monsterEncounterEnumNames)/sizeof(sts::monsterEncounterEnumNames[0]));
constexpr const char *kCalibrationRooms[]={"NORMAL","ELITE","BOSS","OTHER"};
constexpr int kCalibrationRoomCount=int(sizeof(kCalibrationRooms)/sizeof(kCalibrationRooms[0]));
int calibrationRoom(int roomClass) {
    switch(static_cast<sts::Room>(roomClass)) {
    case sts::Room::MONSTER: return 0;
    case sts::Room::ELITE: return 1;
    case sts::Room::BOSS: return 2;
    default: return 3;
    }
}
// The tables the built-in A20 stacks apply when STS_CTM_CALIBRATION is unset, pinned by their bytes: ADR-0058's for
// the §470 stack, and ADR-0059's, refitted on the HP-head fine-tune's predictions, for that stack.
constexpr char kDefaultCtmCalibration[]="models/candidates/ctm_calibration_pathb_a20_v1.json";
constexpr char kDefaultCtmCalibrationSha256[]="359619f713677de60b86144e275ad37874718951c6964b63811f55c77181cb42";
constexpr char kHpFinetuneCtmCalibration[]="models/candidates/ctm_calibration_pathb_a20_ft_hp_v1.json";
constexpr char kHpFinetuneCtmCalibrationSha256[]="8c226f23d80ff1cd2d9d1f87a14af3b5098a710ef88c6428f3fe0e70b3283653";
// A ctm_calibration_v1 JSON table applies to the runtimes of the stack it names (candidateId) only. A fight's group is
// "<act>:<ENCOUNTER>" in an elite or boss room when the table has it, else "<act>:<ROOM>" (the predictor room class:
// MONSTER is NORMAL, then ELITE, BOSS, and OTHER for every other room); a fight in neither keeps the CTM's prediction.
std::unique_ptr<CtmCalibration> loadCtmCalibration(const std::string &path) {
    std::ifstream file(path);
    if(!file) throw std::runtime_error("STS_CTM_CALIBRATION: cannot open "+path);
    const auto table=nlohmann::json::parse(file);
    if(!table.is_object() || table.value("schema",std::string{})!="ctm_calibration_v1" ||
       !table.contains("candidateId") || !table.at("candidateId").is_string() ||
       !table.contains("groups") || !table.at("groups").is_object())
        throw std::runtime_error("STS_CTM_CALIBRATION: "+path+" is not a ctm_calibration_v1 table");
    std::set<std::string> known;
    for(int act=1;act<=4;++act) {
        for(const char *room:kCalibrationRooms) known.insert(std::to_string(act)+":"+room);
        for(int encounter=1;encounter<kCalibrationEncounters;++encounter)
            known.insert(std::to_string(act)+":"+sts::monsterEncounterEnumNames[encounter]);
    }
    std::map<std::string,CtmCalibration::Entry> groups;
    for(const auto &[key,value]:table.at("groups").items()) {
        const CtmCalibration::Entry entry{value.at("deathLogitShift").get<float>(),value.at("hpLossScale").get<float>()};
        if(!known.count(key) || !std::isfinite(entry.deathLogitShift) || std::abs(entry.deathLogitShift)>5 ||
           !std::isfinite(entry.hpLossScale) || entry.hpLossScale<0 || entry.hpLossScale>4)
            throw std::runtime_error("STS_CTM_CALIBRATION: "+path+" group "+key+
                " needs a known name, |deathLogitShift| <= 5 and hpLossScale in [0, 4]");
        groups.emplace(key,entry);
    }
    auto calibration=std::make_unique<CtmCalibration>();
    calibration->path=path;
    calibration->candidateId=table.at("candidateId").get<std::string>();
    calibration->entries.assign(std::size_t(5*kCalibrationEncounters*kCalibrationRoomCount),{});
    for(int act=1;act<=4;++act) for(int encounter=0;encounter<kCalibrationEncounters;++encounter)
        for(int room=0;room<kCalibrationRoomCount;++room) {
            auto found=groups.end();
            if(room==1 || room==2) found=groups.find(std::to_string(act)+":"+sts::monsterEncounterEnumNames[encounter]);
            if(found==groups.end()) found=groups.find(std::to_string(act)+":"+kCalibrationRooms[room]);
            if(found!=groups.end())
                calibration->entries[std::size_t((act*kCalibrationEncounters+encounter)*kCalibrationRoomCount+room)]=found->second;
        }
    std::cerr << "[ctm-calibration] table=" << path << " sha256=" << sha256File(path) << " groups=" << groups.size()
              << " scope=" << calibration->candidateId << "\n";
    return calibration;
}
std::unique_ptr<CtmCalibration> loadBundledCtmCalibration(const char *relative,const char *expected,const char *adr) {
    const auto path=bundledPath(relative);
    if(!std::ifstream(path) || sha256File(path)!=expected)
        throw std::runtime_error("STS_CTM_CALIBRATION unset needs the bundled table "+path+" with sha256 "+expected+
            " ("+adr+"; =0 turns the calibration off)");
    return loadCtmCalibration(path);
}
// STS_CTM_CALIBRATION, loaded once per process: a path is a research table; unset applies the built-in A20 stack's
// own table to that stack only (ADR-0058, ADR-0059); 0 turns the calibration off.
const CtmCalibration *ctmCalibration(BuiltInA20Stack stack) {
    const char *raw=std::getenv("STS_CTM_CALIBRATION");
    if(raw) {
        require(*raw!=0,"STS_CTM_CALIBRATION is empty");
        if(std::string(raw)=="0") return nullptr;
        static const auto calibration=loadCtmCalibration(raw);
        return calibration.get();
    }
    if(stack==BuiltInA20Stack::Boss470) {
        static const auto calibration=loadBundledCtmCalibration(kDefaultCtmCalibration,kDefaultCtmCalibrationSha256,
            "ADR-0058");
        return calibration.get();
    }
    if(stack==BuiltInA20Stack::HpFinetune) {
        static const auto calibration=loadBundledCtmCalibration(kHpFinetuneCtmCalibration,
            kHpFinetuneCtmCalibrationSha256,"ADR-0059");
        return calibration.get();
    }
    return nullptr;
}
bool hasEntropicBrew(const CombatPredictorInputV1 &input) {
    return std::any_of(input.potions.begin(),input.potions.end(),[](const auto &p) {
        return p.potionId==int(sts::Potion::ENTROPIC_BREW);
    });
}
int lizardId() { return static_cast<int>(R::LIZARD_TAIL); }
int bloomId() { return static_cast<int>(R::MARK_OF_THE_BLOOM); }
bool hasRelic(const CombatPredictorInputV1 &input,int id) {
    return std::any_of(input.relics.begin(),input.relics.end(),[&](const auto &r){return r.relicId==id;});
}
bool predictorHasActiveLizard(const CombatPredictorInputV1 &input) {
    return std::any_of(input.relics.begin(),input.relics.end(),[](const auto &r) {
        return r.relicId==static_cast<int>(R::LIZARD_TAIL) && r.data==1;
    });
}
bool hasFairyPotion(const CombatPredictorInputV1 &input) {
    return std::any_of(input.potions.begin(),input.potions.end(),[](const auto &p) {
        return p.potionId==static_cast<int>(P::FAIRY_POTION);
    });
}
CombatPredictorInputV1 withoutLizard(CombatPredictorInputV1 input) {
    input.relics.erase(std::remove_if(input.relics.begin(),input.relics.end(),[](const auto &r) {
        return r.relicId==static_cast<int>(R::LIZARD_TAIL);
    }),input.relics.end());
    for(std::size_t i=0;i<input.relics.size();++i)
        input.relics[i].orderIndex=static_cast<int>(i);
    return input;
}
std::pair<CombatTransitionPersistentState,std::size_t> withoutLizard(
    CombatTransitionPersistentState input) {
    const auto it=std::find_if(input.relics.begin(),input.relics.end(),[](const auto &r) {
        return r.id==static_cast<int>(R::LIZARD_TAIL);
    });
    const std::size_t position=it==input.relics.end()?input.relics.size():
        static_cast<std::size_t>(it-input.relics.begin());
    input.relics.erase(std::remove_if(input.relics.begin(),input.relics.end(),[](const auto &r) {
        return r.id==static_cast<int>(R::LIZARD_TAIL);
    }),input.relics.end());
    constexpr int id=static_cast<int>(R::LIZARD_TAIL);
    input.relicBits.at(id/64)&=~(std::uint64_t{1}<<(id%64));
    return {std::move(input),position};
}
std::pair<CombatTransitionPersistentState,CombatPredictorInputV1> withHeadInputHp(
    CombatTransitionPersistentState pre,CombatPredictorInputV1 input,int hp) {
    require(hp>=1 && hp<=pre.maxHp,"conditional-head HP treatment outside legal state domain");
    pre.curHp=hp;
    input.globals.curHp=hp;
    return {std::move(pre),std::move(input)};
}
void restoreLizard(CombatTransitionPersistentState &post,
    const CombatTransitionPersistentState &original,std::size_t position,int tailData) {
    const auto it=std::find_if(original.relics.begin(),original.relics.end(),[](const auto &r) {
        return r.id==static_cast<int>(R::LIZARD_TAIL);
    });
    require(it!=original.relics.end() && it->data==1,"active Lizard post-state restoration identity");
    const auto insertAt=post.relics.begin()+static_cast<std::ptrdiff_t>(std::min(position,post.relics.size()));
    auto restored=*it;
    require(tailData==0 || tailData==1,"invalid Lizard post-state data");
    restored.data=tailData;
    post.relics.insert(insertAt,restored);
    constexpr int id=static_cast<int>(R::LIZARD_TAIL);
    post.relicBits.at(id/64)|=(std::uint64_t{1}<<(id%64));
}
// Every Fairy Potion fires before the Tail (Player::wouldDie), so the Tail-consumed branch has none.
void withoutFairy(CombatPredictorInputV1 &input) {
    for(auto &potion:input.potions) if(potion.potionId==static_cast<int>(P::FAIRY_POTION)) {
        potion.potionId=static_cast<int>(P::EMPTY_POTION_SLOT);
        --input.globals.potionCount;
    }
}
void withoutFairy(CombatTransitionPersistentState &state) {
    for(auto &potion:state.potions) if(potion==static_cast<int>(P::FAIRY_POTION)) {
        potion=static_cast<int>(P::EMPTY_POTION_SLOT);
        --state.potionCount;
    }
}
std::pair<CombatTransitionPersistentState,CombatPredictorInputV1> consumedBranch(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &input,
    const ActiveLizardPrediction &prediction) {
    auto branch=withHeadInputHp(pre,input,prediction.t2HeadInputHp);
    if(prediction.fairy) { withoutFairy(branch.first); withoutFairy(branch.second); }
    return branch;
}
void append(Vec &a,const Vec &b) { a.insert(a.end(),b.begin(),b.end()); }
Vec relu(Vec x) { for(auto &v:x) v=std::max(0.f,v); return x; }
void add(Vec &a,const Vec &b) { require(a.size()==b.size(),"runtime add dimensions"); for(size_t i=0;i<a.size();++i) a[i]+=b[i]; }
Vec softmax(Vec x) {
    require(!x.empty(),"empty runtime distribution");
    float maximum=*std::max_element(x.begin(),x.end());
    require(std::isfinite(maximum),"empty/nonfinite legal support");
    float sum=0;
    for(auto &v:x) { require(!std::isnan(v) && v!=std::numeric_limits<float>::infinity(),"invalid logit"); v=std::exp(v-maximum); sum+=v; }
    require(std::isfinite(sum) && sum>0,"invalid softmax");
    for(auto &v:x) v/=sum;
    return x;
}
const std::map<std::string,std::string> sourceHashes={
 {"survival","2447b2daf1a48a619a5f071488908afd6f0fb83bfd855ee9f379c04120efeaef"},
 {"max_hp","66ac8f70da69e29bf9b1364243f6f903e4f74dda1ec8a909ef54a7ea97dc6479"},
 {"hp","a667a3cfa7d7eca3cb07b46f50321e443c75e8a58f7627becb1fd69bf90f08c9"},
 {"potion","8e04bcd5265fb11b8fa91b4553a84690915f437e7b3afee0b93358e312de3ad6"},
 {"potion_encoder","2085010f1aeef7a7957cdc45c851b2424d640037fd0fa981eb7ae7274190f6ef"},
 {"relic","e07e79d487152ae294f4915ef4aecd0e8bd38b8dec8d0133a57b6b58af92bd71"}};
// Identity pins of the pre-#418 production CTM stack (lizard_t2 abb2a9ea + standard e9a18951),
// kept loadable for rollback; the default stack is now productionCandidateIdentities(). A research
// candidate swaps exactly these values; schema, shapes, envelope, exclusions and definitions stay pinned.
const nlohmann::json &productionIdentity() {
    static const nlohmann::json identity={
        {"candidateId",nullptr},
        {"domainSha256",nullptr},
        {"capabilities",{{"standard",nlohmann::json::object()},{"fast",nlohmann::json::object()}}},
        {"standard",{{"artifactSha256","e9a18951710fdfe9e1a81a2703090a41f039067c670a1d8a0393b5e7e8e0ddfd"},
            {"sources",{
                {"survival","ccc3c210060be34b38fe0671d93c6acde4242563c80a25c5978b4190b80010c9"},
                {"maxHP","2c5b54d0a9420a9d0e3ab9a26f32b9900c4869490e4af49627009cde21efb4b0"},
                {"HP","0c8b5aa8c5218d6cd6102b768cc86a474c9ef30953d4b034caedcc41a426109b"},
                {"potion","ae1a1411990d272579de10564edb48c7f2ec1d14f1c72dacf5390a1415a0f1db"},
                {"downstream","d07ead94b3abb9d12f272337e18aece6acd261cc4a39a36b21b82f904236af91"}}}}},
        {"supportCensus",{
            {"allSupportedIndexSha256","969a239845e7638a5797bcf1f2d03dc7c599c83b22e8dd76337cb31c3c20e0ef"},
            {"testSupportedIndexSha256","71f2ca52769aa36a39f5684bf408090deb10edf8c13e55803cc0fd46ce1bfc31"}}},
        {"fast",{{"artifactSha256",nullptr},
            {"survival",{
                {"checkpointSha256","328c65f150ac7daa9db7dc7e2047b77cf8b88ef3c09b3da8ef57d75b7a2fd4c3"},
                {"preparedSha256","a642671d0956f36405b837755cdf3dfb3c4870cde4a1d6f251046ffc8205a1c9"},
                {"preparedManifestSha256","fdf1ca760c971b212e60d9cb86beec78afae6b124958aa53c56a8aea5bb92f51"},
                {"scalarMeanSha256","b210c9834974eb30c80362ae10fbdeb97d15a835915bbbb2239e2b2cc81e18d9"},
                {"scalarInvSha256","48a4f84b2de751a5e49f157b980a3fbb33f31db330e580ecc4c258a3f424be55"}}},
            {"maxHpHpCheckpointSha256","bee6800dd7230b180c2b4894c0f01763efca4b7799e3f36a805333c3003dc663"},
            {"downstreamCheckpointSha256","c00ed677b8b2b2854fb62982247853982bc58d9fc20afdd96c593bcc6c07423a"},
            {"potionSpecialistCheckpointSha256","71d88a71cf7579e1092c3b3c27e000538a6aafe35bbf5228c10c15fa0edd4ace"}}},
        {"activeLizard",{
            {"candidateId","active-lizard-mechanical-q-learned-r-t2"},
            {"candidateManifestSha256","15da76f4ab3d8bdf74f04f17176fcdc4f6a1fe5ea792497a2e3cf12b29964617"},
            {"frozenQrArtifactSha256","9f8fb965b24fbd8da1f9600fc9ca0f243e5e9069c47067123c88e36e9f5ebcf9"},
            {"rModelSha256","fbf29bf742e3c40b18a358386509a74ced54e97a2a7e760ff988de5c14a335a8"},
            {"rModel",{
                {"featureMean",{0.7449433381740863}},
                {"featureScale",{0.24032617420774785}},
                {"standardizedCoefficients",{1.8256833712449918,1.1142687252357397}}}}}}};
    return identity;
}
bool isSha256(const nlohmann::json &value) {
    if(!value.is_string()) return false;
    const auto &text=value.get_ref<const std::string&>();
    return text.size()==64 && std::all_of(text.begin(),text.end(),[](char c) {
        return (c>='0' && c<='9') || (c>='a' && c<='f');
    });
}
void requireObject(const nlohmann::json &value,const std::set<std::string> &keys,const char *why) {
    require(value.is_object() && value.size()==keys.size(),why);
    for(const auto &key:keys) require(value.contains(key),why);
}
void requireShaFields(const nlohmann::json &value,const std::set<std::string> &keys,const char *why) {
    requireObject(value,keys,why);
    for(const auto &key:keys) require(isSha256(value.at(key)),why);
}
void requireFiniteArray(const nlohmann::json &value,size_t size,bool positive,const char *why) {
    require(value.is_array() && value.size()==size,why);
    for(const auto &x:value)
        require(x.is_number() && std::isfinite(x.get<double>()) && (!positive || x.get<double>()>0),why);
}
// The frozen one-feature logistic r model: r = sigmoid(b0 + b1 * (pReserveWin - mean) / scale).
void requireRModel(const nlohmann::json &model,const char *why) {
    requireObject(model,{"featureMean","featureScale","standardizedCoefficients"},why);
    requireFiniteArray(model.at("featureMean"),1,false,why);
    requireFiniteArray(model.at("featureScale"),1,true,why);
    requireFiniteArray(model.at("standardizedCoefficients"),2,false,why);
}
double reserveProbability(const nlohmann::json &model,double pReserveWin) {
    require(std::isfinite(pReserveWin) && pReserveWin>=0.0 && pReserveWin<=1.0,
        "invalid active-Lizard reserve survival probability");
    const auto mean=model.at("featureMean").at(0).get<double>();
    const auto scale=model.at("featureScale").at(0).get<double>();
    const auto &beta=model.at("standardizedCoefficients");
    require(std::isfinite(mean) && std::isfinite(scale) && scale>0.0 && beta.size()==2,
        "malformed frozen active-Lizard r model");
    const double z=std::clamp(beta.at(0).get<double>()+
        beta.at(1).get<double>()*((pReserveWin-mean)/scale),-40.0,40.0);
    return 1.0/(1.0+std::exp(-z));
}
// Per-artifact capabilities a v3 manifest may list. "escape" names the escape fit checkpoint
// (tools/ctm_escape.py) the artifact was extended with; "writhingRitual" ({}) lifts the
// Writhing Mass + Ritual Dagger exclusion (tools/ctm_capabilities.py). On an active-Lizard
// artifact, "lizardFairy" ({}) composes a Fairy Potion before the Tail and "lizardBrew"
// ({"rModel": ...}) routes Brew states to the standard child with that r model (tools/ctm_lizard.py).
void requireCapabilities(const nlohmann::json &value,const char *why) {
    require(value.is_object(),why);
    for(const auto &[name,spec]:value.items()) {
        if(name=="writhingRitual" || name=="lizardFairy") require(spec==nlohmann::json::object(),why);
        else if(name=="lizardBrew") {requireObject(spec,{"rModel"},why);requireRModel(spec.at("rModel"),why);}
        else {require(name=="escape",why);requireShaFields(spec,{"checkpointSha256"},why);}
    }
}
// Validates a ctm_research_candidate_v1/v2/v3 manifest and returns its identity pins.
std::unique_ptr<const nlohmann::json> parseResearchCandidateIdentity(const std::string &text) {
    auto manifest=std::make_unique<nlohmann::json>(nlohmann::json::parse(text));
    const char *why="research candidate manifest schema";
    // Optional v3 field (§470): an additive shift on the death logit of boss encounters, applied by every
    // runtime that loads under this manifest. Checked here and set aside so the key checks below stay exact.
    nlohmann::json bossShift=nullptr;
    if(manifest->is_object() && manifest->contains("bossSurvivalLogitShift")) {
        bossShift=manifest->at("bossSurvivalLogitShift");
        require(manifest->value("schema",std::string{})=="ctm_research_candidate_v3" && bossShift.is_number() &&
            std::isfinite(bossShift.get<double>()) && std::abs(bossShift.get<double>())<=2,why);
        manifest->erase("bossSurvivalLogitShift");
    }
    const auto &m=*manifest;
    // v1 keeps the production HP domain; v2 also pins a declared domain by its SHA256;
    // v3 also lists each artifact's capabilities.
    const std::string schema=m.is_object()?m.value("schema",std::string{}):std::string{};
    const bool v3=schema=="ctm_research_candidate_v3",v2=v3 || schema=="ctm_research_candidate_v2";
    if(v3) requireObject(m,{"schema","candidateId","domainSha256","capabilities","standard","supportCensus","fast","activeLizard"},why);
    else if(v2) requireObject(m,{"schema","candidateId","domainSha256","standard","supportCensus","fast","activeLizard"},why);
    else requireObject(m,{"schema","candidateId","standard","supportCensus","fast","activeLizard"},why);
    require((v2 || schema=="ctm_research_candidate_v1") && m.at("candidateId").is_string() &&
        !m.at("candidateId").get<std::string>().empty() && (!v2 || isSha256(m.at("domainSha256"))),why);
    if(!v2) (*manifest)["domainSha256"]=nullptr;
    if(v3) {
        requireObject(m.at("capabilities"),{"standard","fast"},why);
        requireCapabilities(m.at("capabilities").at("standard"),why);
        requireCapabilities(m.at("capabilities").at("fast"),why);
        require(!m.at("fast").is_null() || m.at("capabilities").at("fast").empty(),why);
    } else (*manifest)["capabilities"]={{"standard",nlohmann::json::object()},{"fast",nlohmann::json::object()}};
    requireObject(m.at("standard"),{"artifactSha256","sources"},why);
    require(isSha256(m.at("standard").at("artifactSha256")),why);
    requireShaFields(m.at("standard").at("sources"),{"survival","maxHP","HP","potion","downstream"},why);
    requireShaFields(m.at("supportCensus"),{"allSupportedIndexSha256","testSupportedIndexSha256"},why);
    const auto &fast=m.at("fast");
    if(!fast.is_null()) {
        requireObject(fast,{"artifactSha256","survival","maxHpHpCheckpointSha256",
            "downstreamCheckpointSha256","potionSpecialistCheckpointSha256"},why);
        for(const char *key:{"artifactSha256","maxHpHpCheckpointSha256","downstreamCheckpointSha256",
                "potionSpecialistCheckpointSha256"})
            require(isSha256(fast.at(key)),why);
        requireShaFields(fast.at("survival"),{"checkpointSha256","preparedSha256","preparedManifestSha256",
            "scalarMeanSha256","scalarInvSha256"},why);
    }
    const auto &lizard=m.at("activeLizard");
    if(!lizard.is_null()) {
        require(!fast.is_null(),"research candidate active Lizard requires a fast artifact");
        requireObject(lizard,{"candidateId","candidateManifestSha256","frozenQrArtifactSha256","rModelSha256","rModel"},why);
        require(lizard.at("candidateId").is_string() && !lizard.at("candidateId").get<std::string>().empty(),why);
        for(const char *key:{"candidateManifestSha256","frozenQrArtifactSha256","rModelSha256"})
            require(isSha256(lizard.at(key)),why);
        requireRModel(lizard.at("rModel"),why);
    }
    if(!bossShift.is_null()) (*manifest)["bossSurvivalLogitShift"]=bossShift;
    return manifest;
}
// Off by default. STS_CTM_RESEARCH_CANDIDATE_MANIFEST names a ctm_research_candidate_v1
// manifest and STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256 pins its bytes. Only artifacts
// whose metadata declares that candidate, and whose bytes the manifest lists, use it.
std::unique_ptr<const nlohmann::json> loadResearchCandidateIdentity() {
    const char *path=std::getenv("STS_CTM_RESEARCH_CANDIDATE_MANIFEST");
    const char *expected=std::getenv("STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256");
    if(!path && !expected) return nullptr;
    require(path && *path && expected && *expected,
        "STS_CTM_RESEARCH_CANDIDATE_MANIFEST and STS_CTM_RESEARCH_CANDIDATE_MANIFEST_SHA256 must be set together");
    require(sha256File(path)==expected,"research candidate manifest SHA256 differs");
    std::ifstream file(path,std::ios::binary);
    std::ostringstream text;text << file.rdbuf();
    return parseResearchCandidateIdentity(text.str());
}
}
const CtmCalibration::Entry &CtmCalibration::at(const CombatPredictorInputV1 &p) const {
    static const Entry none;
    const int act=p.globals.act,encounter=p.globals.encounter;
    if(act<1 || act>4 || encounter<0 || encounter>=kCalibrationEncounters) return none;
    return entries[std::size_t((act*kCalibrationEncounters+encounter)*kCalibrationRoomCount+
        calibrationRoom(p.globals.roomClass))];
}
}
