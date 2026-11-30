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
const std::string &CombatTransitionRuntime::calibrationPath() const {
    static const std::string none;
    return calibration_?calibration_->path:none;
}
void CombatTransitionRuntime::requireCurrentStandardFallbackArtifact(const std::string &path) {
    static const std::string expected=productionIdentity().at("standard").at("artifactSha256");
    require(sha256File(path)==expected,
        "Brew fallback artifact SHA256 differs from the pinned pre-#418 standard Attention CTM");
}
CombatTransitionRuntime::CombatTransitionRuntime(const std::string &path) {
    std::ifstream f(path,std::ios::binary);
    require(bool(f),"combat runtime cannot open requested artifact");
    auto read=[&](void *p,size_t n) { require(bool(f.read(static_cast<char*>(p),n)),"truncated combat runtime"); };
    auto u32=[&]() { unsigned char b[4];read(b,4);return uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16)|(uint32_t(b[3])<<24); };
    constexpr char magic[]="COMBAT_TRANSITION_RUNTIME_V1";
    char actual[sizeof(magic)];read(actual,sizeof(actual));
    const bool full=std::memcmp(actual,"COMBAT_TRANSITION_RUNTIME_V2",sizeof(magic))==0;
    require(full || std::memcmp(actual,magic,sizeof(magic))==0,"combat runtime magic");
    require(u32()==(full?2u:1u),"combat runtime version");
    uint32_t length=u32();require(length>0 && length<=1024*1024,"combat runtime header size");
    std::string header(length,'\0');read(header.data(),length);metadata_=nlohmann::json::parse(header);
    require(metadata_.at("schema")==std::string(full?"COMBAT_TRANSITION_RUNTIME_V2":magic) && metadata_.at("version")== (full?2:1),"combat runtime schema");
    const bool deepSurvival=metadata_.contains("experimentalSurvival");
    const bool deepsetStack=metadata_.contains("experimentalDeepSets");
    const bool candidate=metadata_.contains("researchCandidate");
    if(candidate) {
        const auto *candidateIdentity=researchCandidateIdentity();
        auto declares=[&](const nlohmann::json &pins) {
            return metadata_.at("researchCandidate")==nlohmann::json({{"candidateId",pins.at("candidateId")}});
        };
        // The promoted production candidate loads without a manifest, and beside another
        // candidate's manifest; a manifest for the same candidate id takes precedence. Among the
        // built-in manifests, the one listing this artifact's bytes wins, else the current one.
        if(!candidateIdentity || !declares(*candidateIdentity)) {
            const std::string bytes=sha256File(path);
            const nlohmann::json *production=nullptr;
            for(const auto *identity:productionCandidateIdentities()) {
                if(!declares(*identity)) continue;
                const auto &role=identity->at(deepsetStack?"fast":"standard");
                const bool listed=!role.is_null() && role.at("artifactSha256")==bytes;
                if(!production || listed) production=identity;
                if(listed) break;
            }
            if(production) {
                candidateIdentity=production;
                productionCandidate_=true;
            } else if(declares(a20CandidateIdentity())) {
                candidateIdentity=&a20CandidateIdentity();
                const auto &role=candidateIdentity->at(deepsetStack?"fast":"standard");
                if(!role.is_null() && role.at("artifactSha256")!=bytes)
                    throw std::runtime_error("combat runtime: "+path+" (sha256 "+bytes+") is not an artifact of the "
                        "built-in A20 CTM stack: "+(a20HpFinetune()?"the ADR-0059 HP-head fine-tune, fast artifact "+
                        a20FastCtmArtifact()+" (STS_CTM_A20_HP_FINETUNE=0 restores the §470 stack)":
                        "the §470 stack under STS_CTM_A20_HP_FINETUNE=0, fast artifact "+a20FastCtmArtifact()));
            }
        }
        require(candidateIdentity!=nullptr,
            "combat runtime research candidate requires STS_CTM_RESEARCH_CANDIDATE_MANIFEST");
        require(full && metadata_.at("researchCandidate")==
            nlohmann::json({{"candidateId",candidateIdentity->at("candidateId")}}),
            "combat runtime research candidate identity");
        identity_=*candidateIdentity;
        const auto &role=identity_.at(deepsetStack?"fast":"standard");
        require(!role.is_null() && (deepsetStack || !deepSurvival) &&
            sha256File(path)==role.at("artifactSha256").get<std::string>(),
            "combat runtime research candidate artifact bytes are not listed in its manifest");
        require(!metadata_.value("defaultForOocMcts",false),
            "combat runtime research candidate cannot claim production default");
    } else identity_=productionIdentity();
    if(identity_.contains("bossSurvivalLogitShift"))
        bossDeathLogitShift_=identity_.at("bossSurvivalLogitShift").get<float>();
    if(const auto *act4=act4SurvivalModel(identity_.at("candidateId")=="pathb-a20")) {
        act4Survival_=act4->net.get();
        act4SurvivalPath_=act4->path;
    }
    // A bundled table corrects exactly the stack it was fitted on, with the ADR-0048 Act-4 model: either built-in A20
    // manifest, also when a research manifest has the same content.
    const auto builtInA20Stack=std::getenv("STS_CTM_ACT4_SURVIVAL_MODEL")?BuiltInA20Stack::None:
        identity_==a20HpFinetuneIdentity()?BuiltInA20Stack::HpFinetune:
        identity_==a20Boss470Identity()?BuiltInA20Stack::Boss470:BuiltInA20Stack::None;
    if(const auto *calibration=ctmCalibration(builtInA20Stack);
       calibration && identity_.at("candidateId")==calibration->candidateId) {
        require(nearFull(),"STS_CTM_CALIBRATION applies to near-full artifacts only");
        calibration_=calibration;
    }
    const auto &capabilities=identity_.at("capabilities").at(deepsetStack?"fast":"standard");
    require(metadata_.value("capabilities",nlohmann::json::object())==capabilities,
        "combat runtime capabilities are not listed in its manifest");
    escape_=capabilities.contains("escape");
    writhingRitual_=capabilities.contains("writhingRitual");
    lizardFairy_=capabilities.contains("lizardFairy");
    if(capabilities.contains("lizardBrew")) lizardBrewRModel_=capabilities.at("lizardBrew").at("rModel");
    require(!(escape_ || writhingRitual_) || full,"combat runtime capabilities require a near-full artifact");
    const auto &standardIdentity=identity_.at("standard");
    const auto &fastIdentity=identity_.at("fast");
    const auto phase1Survival=fastIdentity.is_null()?nlohmann::json():nlohmann::json({
        {"architecture","deepset64_phase1_v1"},
        {"checkpointSha256",fastIdentity.at("survival").at("checkpointSha256")},
        {"controlSha256",standardIdentity.at("artifactSha256")},
        {"preparedSha256",fastIdentity.at("survival").at("preparedSha256")},
        {"preparedManifestSha256",fastIdentity.at("survival").at("preparedManifestSha256")},
        {"scalarMeanSha256",fastIdentity.at("survival").at("scalarMeanSha256")},
        {"scalarInvSha256",fastIdentity.at("survival").at("scalarInvSha256")},
        {"qualified",false}});
    const auto strongWdSurvival=nlohmann::json({
        {"architecture","deepset64_linear_strongWd"},
        {"checkpointSha256","3689593db85974f13b6313c495e7fde4ec4b4fa7d87f3442c8604a47f5e0f05b"},
        {"controlSha256","e9a18951710fdfe9e1a81a2703090a41f039067c670a1d8a0393b5e7e8e0ddfd"},
        {"qualified",false}});
    if(deepSurvival) require(full && (metadata_.at("experimentalSurvival")==phase1Survival ||
        (!candidate && metadata_.at("experimentalSurvival")==strongWdSurvival)),"combat runtime experimental survival identity");
    const auto legacyDeepSets=nlohmann::json({
        {"architecture","deepset64_shared_transition"},
        {"controlSha256","e9a18951710fdfe9e1a81a2703090a41f039067c670a1d8a0393b5e7e8e0ddfd"},
        {"maxHpHpCheckpointSha256","bee6800dd7230b180c2b4894c0f01763efca4b7799e3f36a805333c3003dc663"},
        {"downstreamCheckpointSha256","c00ed677b8b2b2854fb62982247853982bc58d9fc20afdd96c593bcc6c07423a"},
        {"potionCheckpointSha256","06eda953b523ed6b3b9dbc3031bf44408c3bc67f0bc8b7862d28c150448819c1"},
        {"potionOfflineDecision","DEEPSET_POTION_REJECTED"},
        {"qualified",false}});
    const auto specialistDeepSets=fastIdentity.is_null()?nlohmann::json():nlohmann::json({
        {"architecture","deepset64_shared_hp_with_dedicated_potion_specialist"},
        {"controlSha256",standardIdentity.at("artifactSha256")},
        {"maxHpHpCheckpointSha256",fastIdentity.at("maxHpHpCheckpointSha256")},
        {"downstreamCheckpointSha256",fastIdentity.at("downstreamCheckpointSha256")},
        {"potionSpecialistCheckpointSha256",fastIdentity.at("potionSpecialistCheckpointSha256")},
        {"potionOfflineDecision","POTION_DEEPSET_SPECIALIST_REJECTED"},
        {"requiresEntropicBrewFallback",true},{"qualified",false},{"defaultChanged",false}});
    auto qualifiedDeepSets=specialistDeepSets;
    qualifiedDeepSets["qualified"]=true;
    qualifiedDeepSets["defaultChanged"]=true;
    const auto productionPromotionEvidence=nlohmann::json({
        {"gate2Classification","GATE2_ACTIVE_LIZARD_COMPOSED_RUNTIME_CANARY_PASS"},
        {"gate2ResultsSha256","1ecd285c78e69249b6e5f46943d84cc10bc4bb86eea4e912f1c0abe774fef1d9"},
        {"gate2FrozenImplementationSha","5c818c0e30aa20fb178bfde19355c01852afef84"},
        {"deepsetsQualificationClassification","OOC_HYBRID_QUALITY_CONFIRMED"},
        {"deepsetsQualificationSummarySha256","0afa5319c21706ef380b76825035514c76dbe694bbafa4ed6293a75ce48b98ce"},
        {"lizardCandidateManifestSha256","15da76f4ab3d8bdf74f04f17176fcdc4f6a1fe5ea792497a2e3cf12b29964617"}});
    const bool lizardCandidate=metadata_.contains("activeLizardCorrection");
    const bool promotedLizard= lizardCandidate &&
        metadata_.at("activeLizardCorrection").value("status",std::string{})=="production_default_when_ooc_enabled";
    require(!candidate || !promotedLizard,"combat runtime research candidate cannot claim production default");
    if(lizardCandidate) {
        const auto &c=metadata_.at("activeLizardCorrection");
        const auto &lizardIdentity=identity_.at("activeLizard");
        require(!lizardIdentity.is_null(),"combat runtime frozen active-Lizard candidate identity");
        const auto &expectedModel=lizardIdentity.at("rModel");
        require(c.value("candidateId",std::string{})==lizardIdentity.at("candidateId").get<std::string>() &&
            c.value("candidateManifestSha256",std::string{})==lizardIdentity.at("candidateManifestSha256").get<std::string>() &&
            c.value("frozenQrArtifactSha256",std::string{})==lizardIdentity.at("frozenQrArtifactSha256").get<std::string>() &&
            c.value("rModelSha256",std::string{})==lizardIdentity.at("rModelSha256").get<std::string>() &&
            c.value("qMode",std::string{})=="mechanical_b1" &&
            c.value("qDefinition",std::string{})=="q = 1 - pOrdinaryWin" &&
            c.value("rMode",std::string{})=="frozen_learned_r" &&
            c.value("rFeatureOrder",nlohmann::json::array())==nlohmann::json({"pReserveWin"}) &&
            c.value("treatment",std::string{})=="T2_revive" &&
            c.value("t2Rule",std::string{})=="T2_revive: curHp = floor(maxHP/2) for WIN_CONSUMED conditional CTM heads" &&
            c.value("rModel",nlohmann::json::object())==expectedModel,
            "combat runtime frozen active-Lizard candidate identity");
        const bool statusOk=c.value("status",std::string{})=="integration_candidate" || promotedLizard;
        require(statusOk && c.value("qualified",false)==promotedLizard &&
            c.value("defaultChanged",false)==promotedLizard,
            "combat runtime active-Lizard promotion status");
        if(promotedLizard) {
            require(sha256File(path)==
                    "abb2a9ead6efd6b97ee64192e0459eb08ceff7fd93f2b5f4b87a0bf379e571ab",
                "combat runtime production artifact bytes differ from the Gate 2-reviewed package");
            require(metadata_.value("defaultForOocMcts",false) &&
                metadata_.at("qualification").value("classification",std::string{})=="DEEPSETS_BREW_LIZARD_T2_PRODUCTION_QUALIFIED",
                "combat runtime production default qualification");
            require(c.value("gate2ResultsSha256",std::string{})==
                    productionPromotionEvidence.at("gate2ResultsSha256") &&
                c.value("gate2Classification",std::string{})==
                    productionPromotionEvidence.at("gate2Classification") &&
                c.value("gate2FrozenImplementationSha",std::string{})==
                    productionPromotionEvidence.at("gate2FrozenImplementationSha") &&
                metadata_.value("productionPromotionEvidence",nlohmann::json::object())==
                    productionPromotionEvidence,
                "combat runtime production Gate 2 provenance");
        } else
            require(!metadata_.value("defaultForOocMcts",false),
                "combat runtime candidate cannot claim production default");
        lizardCorrection_=c;
    }
    require(!(lizardFairy_ || lizardBrewCapable()) || lizardCandidate,
        "combat runtime Lizard capabilities require an active-Lizard artifact");
    if(deepsetStack) require(full && ((!candidate && metadata_.at("experimentalDeepSets")==legacyDeepSets) ||
        metadata_.at("experimentalDeepSets")==specialistDeepSets ||
        (promotedLizard && metadata_.at("experimentalDeepSets")==qualifiedDeepSets)),
        "combat runtime experimental DeepSets identity");
    const bool dedicatedPotion=deepsetStack &&
        (metadata_.at("experimentalDeepSets")==specialistDeepSets ||
         (promotedLizard && metadata_.at("experimentalDeepSets")==qualifiedDeepSets));
    if(deepsetStack) require(deepSurvival && metadata_.at("experimentalSurvival")==phase1Survival,
        "combat runtime DeepSets stack requires Phase-1 survival");
    require(metadata_.at("predictorSchema")==CombatPredictorInputV1::SCHEMA && metadata_.at("predictorHash")==combatPredictorInputFieldSchemaHash()
        && metadata_.at("predictorFieldSchema")==CombatPredictorInputV1::FIELD_SCHEMA,"combat runtime predictor schema");
    require(metadata_.at("width")==64 && metadata_.at("layers")==2 && metadata_.at("heads")==4 && metadata_.at("feedForward")==128,"combat runtime encoder dimensions");
    require(metadata_.at("cardCount")==kNumCardIds && metadata_.at("relicCount")==kNumRelics && metadata_.at("potionCount")==kNumPotions,"combat runtime vocab");
    if(!full) require(metadata_.at("sources")==nlohmann::json(sourceHashes),"combat runtime source identities");
    else {
        auto hashes=standardIdentity.at("sources").get<std::map<std::string,std::string>>();
        if(deepSurvival) hashes["survival"]=metadata_.at("experimentalSurvival").at("checkpointSha256").get<std::string>();
        if(deepsetStack) {
            hashes["maxHP"]=fastIdentity.at("maxHpHpCheckpointSha256").get<std::string>();
            hashes["HP"]=hashes["maxHP"];
            hashes["potion"]=dedicatedPotion ? fastIdentity.at("potionSpecialistCheckpointSha256").get<std::string>()
                                             : "06eda953b523ed6b3b9dbc3031bf44408c3bc67f0bc8b7862d28c150448819c1";
            hashes["downstream"]=fastIdentity.at("downstreamCheckpointSha256").get<std::string>();
        }
        require(metadata_.at("sources")==nlohmann::json(hashes),"combat runtime near-full source identities");
        require(metadata_.at("supportExclusions")==supportExclusions(escape_,writhingRitual_),"combat runtime support exclusions");
        const auto qualification=metadata_.at("qualification").value("classification",std::string{});
        // §443: a research candidate (never production or a built-in manifest) may carry a
        // final-support exposure gate waived by a recorded override (export --exposure-override).
        const bool overridden=qualification=="FINAL_SUPPORT_EXPOSURE_DEVELOPMENT_PASS_BY_OVERRIDE" &&
            researchCandidate() && isSha256(metadata_.at("qualification").value("exposureOverrideSha256",nlohmann::json{}));
        require(qualification=="FINAL_SUPPORT_EXPOSURE_DEVELOPMENT_PASS" || overridden ||
            (promotedLizard && qualification=="DEEPSETS_BREW_LIZARD_T2_PRODUCTION_QUALIFIED"),
            "combat runtime qualification");
        const auto &census=identity_.at("supportCensus");
        require(metadata_.at("supportCensus").at("all").at("supportedIndexSha256")==census.at("allSupportedIndexSha256") && metadata_.at("supportCensus").at("TEST").at("supportedIndexSha256")==census.at("testSupportedIndexSha256"),"combat runtime qualified cohort");
    }
    require(metadata_.at("maxHpClasses")==nlohmann::json({0,3,4,5,6,7,8,9,10,11,12}),"combat runtime maxHP classes");
    const auto &domain=metadata_.at("domain");
    std::vector<int> classes;
    if(identity_.at("domainSha256").is_null()) {
        for(int i=-160;i<=143;++i) classes.push_back(i);
        require(domain.at("preCurHpRange")==nlohmann::json({1,161}) && domain.at("preMaxHpRange")==nlohmann::json({24,172}) && domain.at("maxHpDeltaValues")==metadata_.at("maxHpClasses") && domain.at("min")==-160 && domain.at("max")==143 && domain.at("classes")==304 && domain.at("sha256")=="f812c16ab1d220cd60e8a8915ebb368bcd7e6d9e48915eb8cce5c760fad78eec","combat runtime frozen envelope");
    } else {
        classes=declaredHpClasses(domain,metadata_.at("maxHpClasses"));
        require(domain.at("sha256")==identity_.at("domainSha256"),
            "combat runtime research candidate HP domain is not listed in its manifest");
    }
    require(metadata_.at("hpClasses")==classes,"combat runtime HP classes");
    hpMin_=classes.front();
    const int hpClassCount=static_cast<int>(classes.size());
    // Input encoding: absent is the original v1 encoding of every shipped artifact; only
    // "ctm_input_v2" may be declared (act as a category beside raw floor, log-scaled card
    // misc, no potionKeepValue input).
    require(!metadata_.contains("inputEncoding") || metadata_.at("inputEncoding")==kInputEncodingV2,
        "combat runtime input encoding");
    inputV2_=metadata_.contains("inputEncoding");
    require(metadata_.at("continuousFields")==(inputV2_?
        nlohmann::json({"ascension","floor","curHp","maxHp","gold","potionCount","potionCapacity","isBurningElite"}):
        nlohmann::json({"ascension","act","floor","curHp","maxHp","gold","potionCount","potionCapacity","potionKeepValue","isBurningElite"})),
        "combat runtime global fields");
    require(metadata_.at("globalCategoryCounts")==(inputV2_?nlohmann::json({4,64,10,10,4}):nlohmann::json({4,64,10,10})),
        "combat runtime global vocab");
    const int scalarCount=inputV2_?8:10,categoryCount=inputV2_?5:4,globalInputs=scalarCount+8*categoryCount;
    // Exact shape graph, including historical unused heads: reject missing/extra tensors.
    std::map<std::string,std::vector<int>> expected;
    auto shape=[&](std::string name,std::vector<int> dims) { expected.emplace(std::move(name),std::move(dims)); };
    auto lin=[&](std::string name,int out,int in) { shape(name+".weight",{out,in});shape(name+".bias",{out}); };
    // The escape capability adds the escape bit as the HP head's last input and a 1x64 escape head.
    const int hpInputs=escape_?73:72;
    if(escape_) lin("escape.escape",1,64);
    for(std::string group:{"survival","max_hp","hp","potion_encoder"}) {
        std::string p=group+".encoder.";
        if((group=="survival" && deepSurvival) || (deepsetStack && (group=="max_hp" || group=="hp" || group=="potion_encoder"))) {
            shape(p+"scalar_mean",{scalarCount});shape(p+"scalar_inv",{scalarCount});
            shape(p+"card_id.weight",{kNumCardIds,48});shape(p+"relic_id.weight",{kNumRelics,48});
            shape(p+"potion_id.weight",{kNumPotions,32});shape(p+"potion_slot.weight",{5,8});
            auto categories=metadata_.at("globalCategoryCounts").get<std::vector<int>>();
            for(int category=0;category<categoryCount;++category) shape(p+"global_category."+std::to_string(category)+".weight",{categories[category],8});
            for(const auto &entry:std::map<std::string,int>{{"card_mlp",51},{"relic_mlp",50},{"potion_mlp",40}}) {
                lin(p+entry.first+".0",64,entry.second);lin(p+entry.first+".2",64,64);
            }
            lin(p+"global_mlp.0",64,globalInputs);lin(p+"trunk.0",128,256);lin(p+"trunk.2",64,128);
            if(group=="survival") lin("survival.survival",1,64);
            else if(group=="max_hp") lin("max_hp.max_hp_delta",11,64);
            else if(group=="hp") {shape("hp.delta_embedding.weight",{11,8});lin("hp.hp.0",64,hpInputs);lin("hp.hp.2",hpClassCount,64);}
            continue;
        }
        shape(p+"scalar_mean",{scalarCount});shape(p+"scalar_inv",{scalarCount});
        shape(p+"card_id.weight",{kNumCardIds,64});shape(p+"relic_id.weight",{kNumRelics,64});shape(p+"potion_id.weight",{kNumPotions,64});shape(p+"type_embedding.weight",{4,64});
        auto cats=metadata_.at("globalCategoryCounts").get<std::vector<int>>();
        for(int i=0;i<categoryCount;++i) shape(p+"global_category."+std::to_string(i)+".weight",{cats[i],8});
        lin(p+"global_proj",64,globalInputs);lin(p+"card_fields",64,3);lin(p+"relic_fields",64,2);shape(p+"potion_slot.weight",{5,64});
        for(int i=0;i<2;++i) {
            auto l=p+"encoder.layers."+std::to_string(i)+".";
            shape(l+"self_attn.in_proj_weight",{192,64});shape(l+"self_attn.in_proj_bias",{192});lin(l+"self_attn.out_proj",64,64);
            lin(l+"linear1",128,64);lin(l+"linear2",64,128);
            for(auto n:{"norm1","norm2"}) {shape(l+n+".weight",{64});shape(l+n+".bias",{64});}
        }
        lin(p+"trunk.0",64,64);
        if(group=="hp") {shape(group+".delta_embedding.weight",{11,8});lin(group+".hp.0",64,hpInputs);lin(group+".hp.2",hpClassCount,64);}
        else {lin(group+".survival",1,64);if(group!="max_hp") lin(group+".hp",1,64);}
        if(group=="max_hp") {
            lin(group+".max_hp_delta",11,64);shape(group+".hp_delta_embedding.weight",{11,8});lin(group+".hp.0",64,72);lin(group+".hp.2",101,64);
            shape(group+".potion_slot.weight",{5,8});lin(group+".potion",kNumPotions,72);shape(group+".relic_token_id.weight",{kNumRelics,16});lin(group+".relic.0",64,82);
            // Historical relic class count is frozen by its shape, below.
            shape(group+".relic.2.weight",{19,64});
            shape(group+".relic.2.bias",{expected.at(group+".relic.2.weight")[0]});
        }
    }
    shape("potion.delta.weight",{11,8});shape("potion.potion.weight",{kNumPotions,8});shape("potion.slot.weight",{5,4});lin("potion.mlp.0",64,133);lin("potion.mlp.2",full?64:32,64);
    shape("relic.delta.weight",{hpClassCount,16});shape("relic.mask.weight",{32,8});lin("relic.shared.0",64,full?90:89);
    for(auto entry:std::map<std::string,int>{{"turns",6},{"attacks",10},{"cards",10},{"shuffles",3},{"lizard",2}}) lin("relic.heads."+entry.first,entry.second,64);
    if(full) {
        for(std::string g:{"writhing","ritual"}) {lin(g+".context.0",64,80);lin(g+".context.2",32,64);lin(g+".event.0",32,3);}
        lin("gold.condition.0",64,87);lin("gold.condition.2",32,64);lin("gold.candidates.0",32,6);lin("gold.bias",1,6);
    }
    require(metadata_.at("tensors")==nlohmann::json(expected),"combat runtime tensor graph/dimensions");
    for(const auto &entry:expected) {
        Tensor t;t.shape=entry.second;size_t count=1;for(int dim:t.shape) { require(dim>0 && dim<=4096,"combat tensor dimension");count*=dim; }
        t.values.resize(count);
        for(float &value:t.values) { uint32_t bits=u32();std::memcpy(&value,&bits,4);require(std::isfinite(value),"combat runtime nonfinite weight"); }
        if(t.shape.size()==2) {
            const int rows=t.shape[0],cols=t.shape[1];t.transposed.resize(count);
            for(int i=0;i<rows;++i)for(int j=0;j<cols;++j)t.transposed[size_t(j)*rows+i]=t.values[size_t(i)*cols+j];
        }
        weights.emplace(entry.first,std::move(t));
    }
    require(f.peek()==std::char_traits<char>::eof(),"combat runtime trailing bytes");
    if(deepsetStack) {
        size_t twins=0;sharedHpEncoder_=true;
        for(const auto &[name,t]:weights) {
            if(name.rfind("max_hp.encoder.",0)!=0) continue;
            auto twin=weights.find("hp"+name.substr(6));
            sharedHpEncoder_&=twin!=weights.end() && twin->second.shape==t.shape && twin->second.values.size()==t.values.size() &&
                std::memcmp(twin->second.values.data(),t.values.data(),t.values.size()*sizeof(float))==0;
            ++twins;
        }
        for(const auto &entry:weights) twins-=entry.first.rfind("hp.encoder.",0)==0;
        sharedHpEncoder_&=twins==0;
    }
    static std::atomic<std::uint64_t> instances{0};
    instance_=++instances;
}
const CombatTransitionRuntime::Tensor &CombatTransitionRuntime::tensor(const std::string &name) const {return weights.at(name);}
Vec CombatTransitionRuntime::linear(const std::string &name,const Vec &x) const {
    const auto &w=tensor(name+".weight"),&b=tensor(name+".bias");require(w.shape.size()==2 && size_t(w.shape[1])==x.size(),"combat linear dimension");
    // Bit-identical to sum_j w[i][j]*x[j] per row (same order, starting at 0,
    // then added to the bias), but vectorizable across rows.
    const size_t rows=w.shape[0];Vec sum(rows,0.f);const float *wt=w.transposed.data();
    for(size_t j=0;j<x.size();++j) {const float xj=x[j];const float *col=wt+j*rows;for(size_t i=0;i<rows;++i) sum[i]+=col[i]*xj;}
    Vec out=b.values;
    for(size_t i=0;i<rows;++i) out[i]+=sum[i];
    return out;
}
Vec CombatTransitionRuntime::embedding(const std::string &name,int index) const {
    const auto &w=tensor(name+".weight");require(w.shape.size()==2 && index>=0 && index<w.shape[0],"combat embedding domain");
    return Vec(w.values.begin()+index*w.shape[1],w.values.begin()+(index+1)*w.shape[1]);
}
namespace {
// Per-thread memo of the DeepSets per-token MLP outputs. A token's output depends only on
// the key below (the integer fields its embedding index and float inputs are built from),
// so a hit returns the exact floats a fresh computation would; pools still add them in
// token order. Keyed by runtime instance and encoder group; cleared when a table fills.
using TokenKey=std::array<int,4>;
struct TokenKeyHash {
    size_t operator()(const TokenKey &k) const {
        std::uint64_t h=1469598103934665603ull;
        for(int v:k) { h^=std::uint32_t(v);h*=1099511628211ull; }
        return size_t(h);
    }
};
using TokenMemo=std::unordered_map<TokenKey,Vec,TokenKeyHash>;
struct EncoderMemo { TokenMemo card,relic,potion; };
constexpr size_t kTokenMemoLimit=1<<13;
std::atomic<bool> encoderMemoEnabled{true};
EncoderMemo &encoderMemo(std::uint64_t instance,const std::string &group) {
    // A destroyed runtime's entries stay until the thread exits; runtimes live for the process in practice.
    thread_local std::map<std::pair<std::uint64_t,std::string>,EncoderMemo> memos;
    return memos[{instance,group}];
}
template<class Compute>
const Vec &memoized(TokenMemo &memo,const TokenKey &key,Compute compute) {
    if(!encoderMemoEnabled.load(std::memory_order_relaxed)) {
        thread_local Vec reference;
        reference=compute();
        return reference;
    }
    auto found=memo.find(key);
    if(found!=memo.end()) return found->second;
    if(memo.size()>=kTokenMemoLimit) memo.clear();
    return memo.emplace(key,compute()).first->second;
}
}
void CombatTransitionRuntime::setEncoderMemoForTesting(bool enabled) { encoderMemoEnabled=enabled; }
int CombatTransitionRuntime::cardMiscKey(int misc,bool inputV2) {
    return inputV2?std::clamp(misc,-kInputV2MiscBound,kInputV2MiscBound):std::clamp(misc,-20,20);
}
float CombatTransitionRuntime::cardMiscFeature(int key,bool inputV2) {
    if(!inputV2) return float(key)/20;
    // sign(m)*log(1+|m|)/log(101): 1 at |m|=100, still distinct well beyond it.
    const double magnitude=std::log1p(double(std::abs(key)))/std::log1p(100.0);
    return float(key<0?-magnitude:magnitude);
}
Vec CombatTransitionRuntime::encode(const std::string &group,const CombatPredictorInputV1 &input) const {
    require(input.cards.size()<=128 && input.relics.size()<=64 && input.potions.size()==5,"combat input token bound");
    const auto &g=input.globals;const std::string p=group+".encoder.";
    Vec global;std::vector<int> cats={g.characterClass,g.encounter,g.roomClass,g.lastRoom};
    if(inputV2_) {
        require(g.act>=1 && g.act<=4,"combat input act outside the v2 act categories");
        global={float(g.ascension),float(g.floor),float(g.curHp),float(g.maxHp),float(g.gold),float(g.potionCount),float(g.potionCapacity),float(g.isBurningElite)};
        cats.push_back(g.act-1);
    } else global={float(g.ascension),float(g.act),float(g.floor),float(g.curHp),float(g.maxHp),float(g.gold),float(g.potionCount),float(g.potionCapacity),float(g.potionKeepValue),float(g.isBurningElite)};
    const auto &mean=tensor(p+"scalar_mean").values,&inv=tensor(p+"scalar_inv").values;
    for(size_t i=0;i<global.size();++i) global[i]=(global[i]-mean[i])*inv[i];
    for(size_t i=0;i<cats.size();++i) append(global,embedding(p+"global_category."+std::to_string(i),cats[i]));
    if((group=="survival" && metadata_.contains("experimentalSurvival")) ||
       (metadata_.contains("experimentalDeepSets") && (group=="max_hp" || group=="hp" || group=="potion_encoder"))) {
        auto transform=[&](const std::string &name,const Vec &fields) {
            return relu(linear(p+name+".2",relu(linear(p+name+".0",fields))));
        };
        Vec cardPool(64),relicPool(64),potionPool(64);
        auto &memo=encoderMemo(instance_,group);
        for(const auto &card:input.cards) {
            const int misc=cardMiscKey(card.misc,inputV2_);
            add(cardPool,memoized(memo.card,{card.cardId,int(card.upgraded),misc,card.bottleBinding},[&] {
                auto fields=embedding(p+"card_id",card.cardId);
                append(fields,{float(card.upgraded),cardMiscFeature(misc,inputV2_),float(card.bottleBinding+1)/3});
                return transform("card_mlp",fields);
            }));
        }
        for(const auto &relic:input.relics) {
            add(relicPool,memoized(memo.relic,{relic.relicId,relic.data,relic.orderIndex,0},[&] {
                auto fields=embedding(p+"relic_id",relic.relicId);
                append(fields,{float(relic.data)/10,float(relic.orderIndex)/64});
                return transform("relic_mlp",fields);
            }));
        }
        for(const auto &potion:input.potions) {
            add(potionPool,memoized(memo.potion,{potion.potionId,potion.slot,0,0},[&] {
                auto fields=embedding(p+"potion_id",potion.potionId);
                append(fields,embedding(p+"potion_slot",potion.slot));
                return transform("potion_mlp",fields);
            }));
        }
        append(cardPool,relicPool);append(cardPool,potionPool);
        append(cardPool,relu(linear(p+"global_mlp.0",global)));
        return relu(linear(p+"trunk.2",relu(linear(p+"trunk.0",cardPool))));
    }
    std::vector<Vec> tokens;
    auto token=linear(p+"global_proj",global);add(token,embedding(p+"type_embedding",0));tokens.push_back(token);
    for(const auto &c:input.cards) {token=embedding(p+"card_id",c.cardId);add(token,linear(p+"card_fields",{float(c.upgraded),cardMiscFeature(cardMiscKey(c.misc,inputV2_),inputV2_),float(c.bottleBinding+1)/3}));add(token,embedding(p+"type_embedding",1));tokens.push_back(token);}
    for(const auto &r:input.relics) {token=embedding(p+"relic_id",r.relicId);add(token,linear(p+"relic_fields",{float(r.data)/10,float(r.orderIndex)/64}));add(token,embedding(p+"type_embedding",2));tokens.push_back(token);}
    for(const auto &pot:input.potions) {token=embedding(p+"potion_id",pot.potionId);add(token,embedding(p+"potion_slot",pot.slot));add(token,embedding(p+"type_embedding",3));tokens.push_back(token);}
    auto norm=[&](Vec x,const std::string &name) {float mean=0;for(float v:x)mean+=v;mean/=64;float variance=0;for(float v:x)variance+=(v-mean)*(v-mean);variance/=64;float scale=1/std::sqrt(variance+1e-5f);const auto &w=tensor(name+".weight").values,&b=tensor(name+".bias").values;for(int i=0;i<64;++i)x[i]=(x[i]-mean)*scale*w[i]+b[i];return x;};
    for(int layer=0;layer<2;++layer) {
        auto l=p+"encoder.layers."+std::to_string(layer)+".";
        const auto &w=tensor(l+"self_attn.in_proj_weight").values,&b=tensor(l+"self_attn.in_proj_bias").values;
        std::vector<Vec> qkv(tokens.size(),Vec(192));
        for(size_t t=0;t<tokens.size();++t) {
            // The final encoder layer returns only the global token. Its query
            // uses every token's K/V, but no other token's Q is consumed.
            const int firstOutput=(layer==1 && t>0)?64:0;
            for(int i=firstOutput;i<192;++i){float sum=0;for(int j=0;j<64;++j)sum+=w[i*64+j]*tokens[t][j];qkv[t][i]=sum+b[i];}
        }
        std::vector<Vec> next;
        const size_t queryCount=layer==1?1:tokens.size();
        for(size_t t=0;t<queryCount;++t) {
            Vec attention(64,0);
            for(int head=0;head<4;++head) {
                Vec score(tokens.size());
                for(size_t k=0;k<tokens.size();++k) {float sum=0;for(int j=head*16;j<(head+1)*16;++j)sum+=qkv[t][j]*qkv[k][64+j];score[k]=sum*.25f;}
                auto prob=softmax(score);
                for(size_t k=0;k<tokens.size();++k)for(int j=head*16;j<(head+1)*16;++j)attention[j]+=prob[k]*qkv[k][128+j];
            }
            auto x=tokens[t];add(x,linear(l+"self_attn.out_proj",attention));x=norm(x,l+"norm1");
            auto ff=linear(l+"linear1",x);for(auto &v:ff)v=.5f*v*(1+std::erf(v/std::sqrt(2.f)));
            add(x,linear(l+"linear2",ff));next.push_back(norm(x,l+"norm2"));
        }
        tokens=std::move(next);
    }
    return relu(linear(p+"trunk.0",tokens[0]));
}
bool CombatTransitionRuntime::requiresEntropicBrewFallback() const {
    return metadata_.contains("experimentalDeepSets") &&
        metadata_.at("experimentalDeepSets").value("requiresEntropicBrewFallback",false);
}
double CombatTransitionRuntime::activeLizardReserveProbability(double pReserveWin) const {
    require(hasActiveLizardCorrection(),"active-Lizard parameters missing from combat artifact");
    return reserveProbability(lizardCorrection_.at("rModel"),pReserveWin);
}
double CombatTransitionRuntime::lizardBrewReserveProbability(double pReserveWin) const {
    require(lizardBrewCapable(),"Brew r model on an artifact without the lizardBrew capability");
    return reserveProbability(lizardBrewRModel_,pReserveWin);
}
float CombatTransitionRuntime::survival(const CombatPredictorInputV1 &p) const {
    const float base=uncalibratedSurvival(p);
    if(!calibration_) return base;
    const float shift=calibration_->at(p).deathLogitShift;
    if(shift==0 || !(base>0 && base<1)) return base;
    // STS_CTM_CALIBRATION: the shift moves the logit of the death probability, after §470 and the Act-4 model.
    const double death=1-double(base);
    return float(1/(1+std::exp(std::log(death/(1-death))+shift)));
}
float CombatTransitionRuntime::uncalibratedSurvival(const CombatPredictorInputV1 &p) const {
    // §527: the Act-4 model replaces the survival of the two Act-4 fights (the CTM never trained on Act 4); other
    // heads are unchanged. Default on for the pathb-a20 stack (ADR-0048).
    if(act4Survival_ && (p.globals.encounter==int(sts::MonsterEncounter::THE_HEART) ||
       p.globals.encounter==int(sts::MonsterEncounter::SHIELD_AND_SPEAR)))
        return float(1-act4Survival_->predict(act4SurvivalFeatures(p)));
    float logit=linear("survival.survival",encode("survival",p))[0];
    require(std::isfinite(logit),"nonfinite survival");
    // §470: boss calibration from the manifest, as a shift on the death logit (absent: no change).
    if(bossDeathLogitShift_!=0 && sts::isBossEncounter(static_cast<sts::MonsterEncounter>(p.globals.encounter)))
        logit-=bossDeathLogitShift_;
    return 1/(1+std::exp(-logit));
}
Vec CombatTransitionRuntime::maxHpEncoding(const CombatPredictorInputV1 &p) const {return encode("max_hp",p);}
Vec CombatTransitionRuntime::maxHp(const CombatPredictorInputV1 &p) const {return softmax(linear("max_hp.max_hp_delta",encode("max_hp",p)));}
Vec CombatTransitionRuntime::maxHp(const Vec &encoding) const {return softmax(linear("max_hp.max_hp_delta",encoding));}
Vec CombatTransitionRuntime::hpEncoding(const CombatPredictorInputV1 &p) const {return encode("hp",p);}
bool CombatTransitionRuntime::escapeEligible(const std::array<int,5> &potions,int capacity,bool boss) {
    if(boss) return false;
    for(int slot=0;slot<5 && slot<capacity;++slot) if(potions[slot]==int(sts::Potion::SMOKE_BOMB)) return true;
    return false;
}
nlohmann::json CombatTransitionRuntime::supportExclusions(bool escape,bool writhingRitual) {
    auto out=nlohmann::json::array();
    if(!escape) out.push_back("smoke_bomb");
    out.push_back("pre_smoke_bomb_used");
    if(!writhingRitual) out.push_back("writhing_ritual_intersection");
    return out;
}
float CombatTransitionRuntime::escapeProbability(const Vec &z) const {
    require(escape_,"escape head on an artifact without the escape capability");
    const float logit=linear("escape.escape",z)[0];require(std::isfinite(logit),"nonfinite escape logit");
    return 1/(1+std::exp(-logit));
}
Vec CombatTransitionRuntime::signedHp(const Vec &z,int delta,int preHp,int maximum,int escaped) const {auto x=z;append(x,embedding("hp.delta_embedding",delta));
    if(escape_){require(escaped==0 || escaped==1,"escape-capable HP head needs the escape bit");x.push_back(float(escaped));}
    else require(escaped==-1,"escape bit on an artifact without the escape capability");
    auto logits=linear("hp.hp.2",relu(linear("hp.hp.0",x)));for(int i=0;i<int(logits.size());++i)if(preHp+i+hpMin_<1 || preHp+i+hpMin_>maximum)logits[i]=-std::numeric_limits<float>::infinity();return softmax(logits);}
void CombatTransitionRuntime::calibrateHpLoss(const CombatPredictorInputV1 &p,Vec &hp,int preHp,int maximum) const {
    if(!calibration_) return;
    const double scale=calibration_->at(p).hpLossScale;
    if(scale==1) return;
    const int classes=int(hp.size()),low=std::max(hpMin_,1-preHp),high=std::min(hpMin_+classes-1,maximum-preHp);
    require(low<=high,"calibrated HP classes are empty");
    std::vector<double> out(hp.size(),0.0);
    auto add=[&](int delta,double mass) { out[std::size_t(std::clamp(delta,low,high)-hpMin_)]+=mass; };
    for(int cls=0;cls<classes;++cls) {
        const double mass=hp[std::size_t(cls)],delta=cls+hpMin_;
        if(mass<=0) continue;
        if(delta>=0) { out[std::size_t(cls)]+=mass; continue; }
        const double target=scale*delta,lower=std::floor(target),up=target-lower;
        add(int(lower),mass*(1-up));
        if(up>0) add(int(lower)+1,mass*up);
    }
    for(int cls=0;cls<classes;++cls) hp[std::size_t(cls)]=float(out[std::size_t(cls)]);
}
Vec CombatTransitionRuntime::potion(const CombatPredictorInputV1 &p,int delta,float fraction) const {
    return potion(potionEncoding(p),p,delta,fraction);
}
Vec CombatTransitionRuntime::potionEncoding(const CombatPredictorInputV1 &p) const {return encode("potion_encoder",p);}
Vec CombatTransitionRuntime::potion(const Vec &encoding,const CombatPredictorInputV1 &p,int delta,float fraction) const {
    if(nearFull()){std::array<int,5> inventory;for(int i=0;i<5;++i)inventory[i]=p.potions.at(i).potionId;return potionInventory(encoding,inventory,p.globals.potionCapacity,delta,fraction,sts::isBossEncounter(static_cast<sts::MonsterEncounter>(p.globals.encounter)));}
    auto x=encoding;append(x,embedding("potion.delta",delta));x.push_back(fraction);
    for(const auto &pot:p.potions) {append(x,embedding("potion.potion",pot.potionId));append(x,embedding("potion.slot",pot.slot));}
    auto logits=linear("potion.mlp.2",relu(linear("potion.mlp.0",x)));
    // #174 first normalizes all 32 logits, then masks and normalizes again.
    float largest=*std::max_element(logits.begin(),logits.end());float total=0;for(float value:logits)total+=std::exp(value-largest);float logTotal=std::log(total);for(auto &value:logits)value=value-largest-logTotal;
    for(int mask=0;mask<32;++mask)for(int slot=0;slot<5;++slot)if((mask&(1<<slot)) && (slot>=p.globals.potionCapacity || p.potions.at(slot).potionId<=1))logits[mask]=-std::numeric_limits<float>::infinity();
    return softmax(logits);
}
std::map<std::string,Vec> CombatTransitionRuntime::relic(const Vec &z,int hpClass,float fraction,int mask,bool escaped) const {auto x=z;append(x,embedding("relic.delta",hpClass));x.push_back(fraction);append(x,embedding("relic.mask",mask));if(nearFull())x.push_back(float(escaped));auto shared=relu(linear("relic.shared.0",x));std::map<std::string,Vec> out;for(auto g:{"turns","attacks","cards","shuffles"})out.emplace(g,softmax(linear(std::string("relic.heads.")+g,shared)));return out;}
Vec CombatTransitionRuntime::potionInventory(const Vec &encoding,const std::array<int,5>& inventory,int capacity,int delta,float fraction,bool boss,int escape) const {
    require(nearFull(),"near-full potion interface on legacy artifact");
    require(escape==-1 || (escape_ && (escape==0 || escape==1)),"potion escape condition");
    auto x=encoding;append(x,embedding("potion.delta",delta));x.push_back(fraction);
    for(int slot=0;slot<5;++slot){append(x,embedding("potion.potion",inventory[slot]));append(x,embedding("potion.slot",slot));}
    auto logits=linear("potion.mlp.2",relu(linear("potion.mlp.0",x)));
    for(int a=0;a<64;++a){int mask=a&31,triggers=0;bool valid=true,smoke=false;
        for(int slot=0;slot<5;++slot)if(mask&(1<<slot)){
            valid&=slot<capacity && inventory[slot]>1;
            triggers+=inventory[slot]==int(sts::Potion::ENTROPIC_BREW)||inventory[slot]==int(sts::Potion::SMOKE_BOMB);
            smoke|=inventory[slot]==int(sts::Potion::SMOKE_BOMB);
        }
        valid&=triggers<=1 && (a<32 || (triggers==1 && !(boss&&smoke)));
        // Escape drawn earlier: 0 forbids using a Smoke Bomb; 1 forbids stopping or
        // discarding one, so the trajectory ends with its use.
        if(escape==0) valid&=!(smoke && a>=32);
        if(escape==1) valid&=mask!=0 && !(smoke && a<32);
        if(!valid)logits[a]=-std::numeric_limits<float>::infinity();
    }return softmax(logits);
}
Vec CombatTransitionRuntime::event(const std::string &group,const Vec &context,const std::vector<std::vector<Vec>>& candidates,const std::vector<bool>& legal) const {
    auto state=linear(group+".context.2",relu(linear(group+".context.0",context)));Vec logits;
    require(candidates.size()==legal.size(),"event legality dimensions");
    for(size_t i=0;i<candidates.size();++i){Vec embedded(32,0.f);
        for(const auto &card:candidates[i]){auto value=linear(group+".event.0",card);for(int j=0;j<32;++j)embedded[j]+=std::tanh(value[j]);}
        float score=0;for(int j=0;j<32;++j)score+=embedded[j]*state[j];
        logits.push_back(legal[i]?score/std::sqrt(32.f):-std::numeric_limits<float>::infinity());
    }return softmax(logits);
}
Vec CombatTransitionRuntime::gold(const Vec &context,const std::vector<Vec>& candidates) const {
    auto state=linear("gold.condition.2",relu(linear("gold.condition.0",context)));Vec logits;
    for(const auto &candidate:candidates){auto value=linear("gold.candidates.0",candidate);float score=0;
        for(int j=0;j<32;++j)score+=std::tanh(value[j])*state[j];
        logits.push_back(score/std::sqrt(32.f)+linear("gold.bias",candidate)[0]);
    }return softmax(logits);
}

}
