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
namespace {
CombatTransitionExpectation calculateForecastExpectation(
    const CombatTransitionRuntime &runtime, const NativeComposedDomain &domain,
    const CombatPredictorInputV1 &p) {
    const float survival = runtime.survival(p);
    const auto maxHp = runtime.maxHp(p), z = runtime.hpEncoding(p);
    // An escape-capable artifact mixes the escape-conditioned HP heads by the escape head.
    double escape = 0;
    if (runtime.escapeCapable()) {
        std::array<int,5> potions{};
        for (int i = 0; i < 5; ++i) potions[i] = p.potions.at(i).potionId;
        if (CombatTransitionRuntime::escapeEligible(potions, p.globals.potionCapacity,
                sts::isBossEncounter(static_cast<sts::MonsterEncounter>(p.globals.encounter))))
            escape = runtime.escapeProbability(z);
    }
    double expectedFraction = 0;
    int maximumHp = p.globals.maxHp;
    for (const int delta : domain.maxHpClasses)
        maximumHp = std::max(maximumHp, p.globals.maxHp + delta);
    std::vector<float> histogram(static_cast<size_t>(maximumHp + 1), 0.0f);
    for (size_t delta = 0; delta < maxHp.size(); ++delta) {
        const int maximum = p.globals.maxHp + domain.maxHpClasses.at(delta);
        auto hp = runtime.escapeCapable()
            ? runtime.signedHp(z, int(delta), p.globals.curHp, maximum, 0)
            : runtime.signedHp(z, int(delta), p.globals.curHp, maximum);
        if (escape > 0) {
            const auto escaped = runtime.signedHp(z, int(delta), p.globals.curHp, maximum, 1);
            for (size_t cls = 0; cls < hp.size(); ++cls)
                hp[cls] = float((1 - escape) * hp[cls] + escape * escaped[cls]);
        }
        runtime.calibrateHpLoss(p, hp, p.globals.curHp, maximum);
        double conditional = 0;
        for (size_t cls = 0; cls < hp.size(); ++cls) {
            const int finalHp = p.globals.curHp + domain.hpClasses.at(cls);
            conditional += hp[cls] * double(finalHp) / maximum;
            if (finalHp >= 0 && finalHp < static_cast<int>(histogram.size()))
                histogram.at(static_cast<size_t>(finalHp)) += maxHp.at(delta) * hp.at(cls);
        }
        expectedFraction += maxHp[delta] * conditional;
    }
    return {true, 1 - survival, float(expectedFraction), 0, std::move(histogram)};
}
CombatTransitionExpectation combineLizardExpectation(
    const CombatTransitionExpectation &ordinary,const CombatTransitionExpectation &consumed,
    const ActiveLizardPrediction &prediction) {
    const double ordinaryWin=prediction.classProbabilities[0];
    const double consumedWin=prediction.classProbabilities[1];
    const double totalWin=ordinaryWin+consumedWin;
    require(totalWin>0.0 && ordinary.supported && consumed.supported,
        "active-Lizard winning expectation is empty");
    std::vector<float> histogram(std::max(ordinary.winningHpHistogram.size(),
        consumed.winningHpHistogram.size()),0.0f);
    for(std::size_t i=0;i<histogram.size();++i) {
        const double ordinaryMass=i<ordinary.winningHpHistogram.size()?
            ordinary.winningHpHistogram[i]:0.0;
        const double consumedMass=i<consumed.winningHpHistogram.size()?
            consumed.winningHpHistogram[i]:0.0;
        histogram[i]=static_cast<float>((ordinaryWin*ordinaryMass+consumedWin*consumedMass)/totalWin);
    }
    const double expected=(ordinaryWin*ordinary.winningHpFraction+
        consumedWin*consumed.winningHpFraction)/totalWin;
    return {true,static_cast<float>(prediction.classProbabilities[2]),
        static_cast<float>(expected),0,std::move(histogram)};
}
}

NativeCombatTransitionSampler::NativeCombatTransitionSampler(const std::string &path):runtime_(path) {
    const auto &m=runtime_.metadata(),&d=m.at("domain");
    domain_.preCurHpRange=d.at("preCurHpRange").get<std::array<int,2>>();
    domain_.preMaxHpRange=d.at("preMaxHpRange").get<std::array<int,2>>();
    domain_.hpClasses=m.at("hpClasses").get<std::vector<int>>();domain_.maxHpClasses=m.at("maxHpClasses").get<std::vector<int>>();
    domain_.maxHpDeltaValues=d.at("maxHpDeltaValues").get<std::vector<int>>();
    domain_.trainedGroups={"turns","attacks","cards","shuffles"};domain_.nearFull=runtime_.nearFull();domain_.escape=runtime_.escapeCapable();domain_.writhingRitual=runtime_.writhingRitualCapable();domain_.ready=true;
}
CombatRuntimeSupport NativeCombatTransitionSampler::support(const sts::GameContext &gc,const CombatPredictorInputV1 &p) const {
    return supportState(captureCombatTransitionState(gc),p);
}
CombatRuntimeSupport NativeCombatTransitionSampler::supportState(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &p) const {
    if(runtime_.requiresEntropicBrewFallback() && hasEntropicBrew(p))
        return {false,"entropic_brew_requires_standard_ctm"};
    auto reasons=nativeComposedSupportReasons(p,pre,domain_);
    return {reasons.empty(),reasons.empty()?"supported":reasons.front()};
}
CombatRuntimeSupport NativeCombatTransitionSampler::forecastSupport(const CombatPredictorInputV1 &p) const {
    if(runtime_.requiresEntropicBrewFallback() && hasEntropicBrew(p))
        return {false,"entropic_brew_requires_standard_ctm"};
    auto reasons = nativeComposedForecastSupportReasons(p, domain_);
    return {reasons.empty(), reasons.empty() ? "supported" : reasons.front()};
}
CombatTransitionExpectation NativeCombatTransitionSampler::forecastExpectation(
    const CombatPredictorInputV1 &p) const {
    if (!forecastSupport(p).supported) return {};
    return calculateForecastExpectation(runtime_, domain_, p);
}
CombatTransitionExpectation NativeCombatTransitionSampler::expectation(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p) const {
    return expectationState(captureCombatTransitionState(gc),p);
}
CombatTransitionExpectation NativeCombatTransitionSampler::expectationState(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &p) const {
    if(!supportState(pre,p).supported)return {};
    return calculateForecastExpectation(runtime_, domain_, p);
}
CombatRuntimeSample NativeCombatTransitionSampler::sample(const sts::GameContext &gc,const CombatPredictorInputV1 &p,std::mt19937_64 &rng) const {
    if(!support(gc,p).supported)return {};
    if(runtime_.nearFull())return sampleNearFull(runtime_,domain_,captureCombatTransitionState(gc),p,rng,runtime_.survival(p),{},{},{});
    auto uniform=[&]() {return std::generate_canonical<double,53>(rng);};
    auto category=[&](const Vec &prob) {double draw=uniform(),sum=0;int last=-1;for(size_t i=0;i<prob.size();++i){require(std::isfinite(prob[i]) && prob[i]>=0,"invalid sampler probability");sum+=prob[i];if(prob[i]>0)last=int(i);if(draw<sum)return int(i);}require(last>=0 && std::abs(sum-1)<1e-6,"invalid sampler total");return last;};
    if(uniform()>=runtime_.survival(p))return {CombatRuntimeSample::Outcome::DEATH,{}};
    auto post=captureCombatTransitionState(gc);
    int delta=category(runtime_.maxHp(p));post.maxHp+=domain_.maxHpClasses.at(delta);
    auto z=runtime_.hpEncoding(p);int signedClass=category(runtime_.signedHp(z,delta,post.curHp,post.maxHp));post.curHp+=domain_.hpClasses.at(signedClass);
    float fraction=float(post.curHp)/post.maxHp;int mask=category(runtime_.potion(p,delta,fraction));
    for(int slot=0;slot<5;++slot)if(mask&(1<<slot))post.potions[slot]=1;
    post.potionCount=0;for(int potion:post.potions)post.potionCount+=potion>1;
    std::map<std::string,int> residues;auto probs=runtime_.relic(z,signedClass,fraction,mask);
    // Preserve the Python decoder ModuleDict draw order, independent of map ordering.
    for(auto group:{"turns","attacks","cards","shuffles"})residues.emplace(group,category(probs.at(group)));
    post.relics=reconstructNativeComposedRelics(post.relics,residues,p.globals.encounter);
    post.combatRng[2]=replayNativeComposedMisc(post.combatRng[2],p.globals.encounter);
    return {CombatRuntimeSample::Outcome::VICTORY,std::move(post)};
}
// Keep sample() above as the uncached reference. This object owns only one
// immutable pre-combat edge; conditional heads and draws remain uncached.
std::unique_ptr<PreparedCombatTransition> NativeCombatTransitionSampler::prepare(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p) const {
    return prepareState(captureCombatTransitionState(gc),p);
}
std::unique_ptr<PreparedCombatTransition> NativeCombatTransitionSampler::prepareState(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &p) const {
    class NativePrepared final : public PreparedCombatTransition {
        const CombatTransitionRuntime &runtime_;
        const NativeComposedDomain &domain_;
        CombatRuntimeSupport support_;
        CombatTransitionPersistentState pre_;
        CombatPredictorInputV1 input_;
        float survival_ = 0;
        Vec maxHp_,hpEncoding_,potionEncoding_;
    public:
        NativePrepared(const CombatTransitionRuntime &runtime,const NativeComposedDomain &domain,
            CombatRuntimeSupport support,const CombatTransitionPersistentState &pre,
            const CombatPredictorInputV1 &p)
            :runtime_(runtime),domain_(domain),support_(std::move(support)),
             pre_(pre),input_(p) {
            if(support_.supported) {
                survival_=runtime_.survival(p);
                if(runtime_.metadata().contains("experimentalDeepSets")) {
                    auto transition=runtime_.hpEncoding(p);
                    maxHp_=runtime_.maxHp(transition);
                    hpEncoding_=transition;
                    if(runtime_.requiresEntropicBrewFallback()) potionEncoding_=runtime_.potionEncoding(p);
                    else potionEncoding_=std::move(transition);
                } else {
                    maxHp_=runtime_.maxHp(p);
                    hpEncoding_=runtime_.hpEncoding(p);
                    potionEncoding_=runtime_.potionEncoding(p);
                }
            }
        }
        const CombatRuntimeSupport &support() const override { return support_; }
        CombatRuntimeSample sample(std::mt19937_64 &rng) const override {
            if(!support_.supported)return {};
            if(runtime_.nearFull())return sampleNearFull(runtime_,domain_,pre_,input_,rng,survival_,maxHp_,hpEncoding_,potionEncoding_);
            auto uniform=[&]() {return std::generate_canonical<double,53>(rng);};
            auto category=[&](const Vec &prob) {double draw=uniform(),sum=0;int last=-1;for(size_t i=0;i<prob.size();++i){require(std::isfinite(prob[i]) && prob[i]>=0,"invalid sampler probability");sum+=prob[i];if(prob[i]>0)last=int(i);if(draw<sum)return int(i);}require(last>=0 && std::abs(sum-1)<1e-6,"invalid sampler total");return last;};
            if(uniform()>=survival_)return {CombatRuntimeSample::Outcome::DEATH,{}};
            auto post=pre_;
            int delta=category(maxHp_);post.maxHp+=domain_.maxHpClasses.at(delta);
            int signedClass=category(runtime_.signedHp(hpEncoding_,delta,post.curHp,post.maxHp));post.curHp+=domain_.hpClasses.at(signedClass);
            float fraction=float(post.curHp)/post.maxHp;int mask=category(runtime_.potion(potionEncoding_,input_,delta,fraction));
            for(int slot=0;slot<5;++slot)if(mask&(1<<slot))post.potions[slot]=1;
            post.potionCount=0;for(int potion:post.potions)post.potionCount+=potion>1;
            std::map<std::string,int> residues;auto probs=runtime_.relic(hpEncoding_,signedClass,fraction,mask);
            for(auto group:{"turns","attacks","cards","shuffles"})residues.emplace(group,category(probs.at(group)));
            post.relics=reconstructNativeComposedRelics(post.relics,residues,input_.globals.encounter);
            post.combatRng[2]=replayNativeComposedMisc(post.combatRng[2],input_.globals.encounter);
            return {CombatRuntimeSample::Outcome::VICTORY,std::move(post)};
        }
        CombatRuntimeSample sampleConditionedVictory(std::mt19937_64 &rng) const override {
            if(!support_.supported || !runtime_.nearFull())return {};
            return sampleNearFull(runtime_,domain_,pre_,input_,rng,1.f,maxHp_,hpEncoding_,
                potionEncoding_,true);
        }
    };
    return std::make_unique<NativePrepared>(runtime_,domain_,supportState(pre,p),pre,p);
}

EntropicBrewFallbackCombatTransitionSampler::EntropicBrewFallbackCombatTransitionSampler(
    std::string fastPath,std::string standardPath,bool activeLizardEnabled)
    :fast_(std::make_shared<NativeCombatTransitionSampler>(fastPath)),
     standard_(std::make_shared<NativeCombatTransitionSampler>(standardPath)),
     activeLizardEnabled_(activeLizardEnabled) {
    // The fallback is pinned by the fast artifact's identity: production, or its research candidate.
    const auto &pinnedStandard=fast_->runtime().identity().at("standard");
    require(sha256File(standardPath)==pinnedStandard.at("artifactSha256").get<std::string>(),
        "Brew fallback artifact SHA256 differs from the pinned current standard Attention CTM");
    require(fast_->runtime().requiresEntropicBrewFallback(),
        "fast combat artifact must require Entropic Brew fallback");
    const auto &standardMetadata=standard_->runtime().metadata();
    const auto &currentStandardSources=pinnedStandard.at("sources");
    require(!standard_->runtime().requiresEntropicBrewFallback() &&
        standardMetadata.at("version")==2 &&
        !standardMetadata.contains("experimentalSurvival") &&
        !standardMetadata.contains("experimentalDeepSets") &&
        standardMetadata.at("sources")==currentStandardSources &&
        standardMetadata.at("supportExclusions")==CombatTransitionRuntime::supportExclusions(standard_->runtime().escapeCapable(),standard_->runtime().writhingRitualCapable()) &&
        (standardMetadata.at("qualification").at("classification")=="FINAL_SUPPORT_EXPOSURE_DEVELOPMENT_PASS" ||
         (standard_->runtime().researchCandidate() &&
          standardMetadata.at("qualification").at("classification")=="FINAL_SUPPORT_EXPOSURE_DEVELOPMENT_PASS_BY_OVERRIDE")),
        "Brew fallback must be the current standard Attention CTM artifact");
    // A Brew state with a Smoke Bomb falls back to the standard artifact, so both must agree.
    require(fast_->runtime().escapeCapable()==standard_->runtime().escapeCapable(),
        "fast and Brew fallback artifacts disagree on the escape capability");
    require(fast_->runtime().writhingRitualCapable()==standard_->runtime().writhingRitualCapable(),
        "fast and Brew fallback artifacts disagree on the writhingRitual capability");
    require(!activeLizardEnabled_ || fast_->runtime().hasActiveLizardCorrection(),
        "active-Lizard correction enabled without its frozen artifact metadata");
    require(!standard_->runtime().lizardFairyCapable() && !standard_->runtime().lizardBrewCapable(),
        "Lizard capabilities belong to the fast artifact, not the Brew fallback");
}
const NativeCombatTransitionSampler &EntropicBrewFallbackCombatTransitionSampler::lizardChild(
    const ActiveLizardPrediction &prediction) const {
    return prediction.brew?*standard_:*fast_;
}
bool EntropicBrewFallbackCombatTransitionSampler::hasActiveLizard(
    const CombatPredictorInputV1 &p) const {
    return predictorHasActiveLizard(p);
}
ActiveLizardPrediction EntropicBrewFallbackCombatTransitionSampler::predictActiveLizard(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &p,
    bool forecastOnly,bool featuresOnly) const {
    ActiveLizardPrediction result;
    if(!activeLizardEnabled_)return result;
    if(!fast_->runtime().hasActiveLizardCorrection()) {
        result.reason="active_lizard_parameters_missing";
        return result;
    }
    const int lid=lizardId();
    const auto inputCount=std::count_if(p.relics.begin(),p.relics.end(),[&](const auto &r){return r.relicId==lid;});
    const auto inputIt=std::find_if(p.relics.begin(),p.relics.end(),[&](const auto &r){return r.relicId==lid;});
    if(inputCount!=1 || inputIt==p.relics.end() || inputIt->data!=1) {
        result.reason="active_lizard_predictor_state_mismatch";
        return result;
    }
    if(!forecastOnly) {
        const auto stateCount=std::count_if(pre.relics.begin(),pre.relics.end(),[&](const auto &r){return r.id==lid;});
        const auto stateIt=std::find_if(pre.relics.begin(),pre.relics.end(),[&](const auto &r){return r.id==lid;});
        if(stateCount!=1 || stateIt==pre.relics.end() || stateIt->data!=1 ||
            static_cast<std::size_t>(inputIt->orderIndex)>=pre.relics.size() ||
            pre.relics.at(inputIt->orderIndex).id!=lid || pre.relics.at(inputIt->orderIndex).data!=1) {
            result.reason="active_lizard_state_mismatch";
            return result;
        }
    }
    const bool bloom=hasRelic(p,bloomId());
    const bool fairy=hasFairyPotion(p) ||
        (!forecastOnly && std::find(pre.potions.begin(),pre.potions.end(),static_cast<int>(P::FAIRY_POTION))!=pre.potions.end());
    const auto &lizardRuntime=fast_->runtime();
    if(bloom) { result.reason="mark_of_bloom_exact_path"; return result; }
    if(fairy && !featuresOnly && !lizardRuntime.lizardFairyCapable()) { result.reason="fairy_potion_exact_boundary"; return result; }
    if(hasEntropicBrew(p) && !featuresOnly && !lizardRuntime.lizardBrewCapable()) { result.reason="active_lizard_entropic_brew_unsupported"; return result; }
    result.fairy=fairy;
    result.brew=hasEntropicBrew(p);
    const auto &child=lizardChild(result);

    auto ordinaryInput=withoutLizard(p);
    CombatRuntimeSupport ordinarySupport;
    CombatTransitionPersistentState ordinaryState;
    if(forecastOnly) ordinarySupport=child.forecastSupport(ordinaryInput);
    else {
        ordinaryState=withoutLizard(pre).first;
        ordinarySupport=child.supportState(ordinaryState,ordinaryInput);
    }
    if(!ordinarySupport.supported) {
        result.reason="unsupported:"+ordinarySupport.reason;
        return result;
    }
    const int reserveHp=std::min(ordinaryInput.globals.maxHp,
        ordinaryInput.globals.curHp+ordinaryInput.globals.maxHp/2);
    auto reserveInput=ordinaryInput;
    reserveInput.globals.curHp=reserveHp;
    CombatRuntimeSupport reserveSupport;
    if(forecastOnly) reserveSupport=child.forecastSupport(reserveInput);
    else {
        auto reserveHead=withHeadInputHp(ordinaryState,ordinaryInput,reserveHp);
        reserveSupport=child.supportState(reserveHead.first,reserveHead.second);
    }
    if(!reserveSupport.supported) {
        result.reason="reserve_unsupported:"+reserveSupport.reason;
        return result;
    }
    result.t2HeadInputHp=ordinaryInput.globals.maxHp/2;
    if(result.t2HeadInputHp<1) {
        result.reason="t2_revive_hp_outside_legal_domain";
        return result;
    }
    CombatRuntimeSupport consumedSupport;
    if(forecastOnly) {
        auto consumedInput=ordinaryInput;
        consumedInput.globals.curHp=result.t2HeadInputHp;
        if(result.fairy) withoutFairy(consumedInput);
        consumedSupport=child.forecastSupport(consumedInput);
    } else {
        auto consumedHead=consumedBranch(ordinaryState,ordinaryInput,result);
        consumedSupport=child.supportState(consumedHead.first,consumedHead.second);
    }
    if(!consumedSupport.supported) {
        result.reason="t2_unsupported:"+consumedSupport.reason;
        return result;
    }
    result.pOrdinaryWin=child.runtime().survival(ordinaryInput);
    result.pReserveWin=child.runtime().survival(reserveInput);
    result.qTailConsumed=1.0-result.pOrdinaryWin;
    if(featuresOnly) {
        result.reason="supported";
        result.supported=true;
        return result;
    }
    result.rWinGivenConsumed=result.brew?lizardRuntime.lizardBrewReserveProbability(result.pReserveWin):
        lizardRuntime.activeLizardReserveProbability(result.pReserveWin);
    result.classProbabilities={result.pOrdinaryWin,
        result.qTailConsumed*result.rWinGivenConsumed,
        result.qTailConsumed*(1.0-result.rWinGivenConsumed)};
    const double total=std::accumulate(result.classProbabilities.begin(),
        result.classProbabilities.end(),0.0);
    if(!std::isfinite(total) || std::abs(total-1.0)>1e-12 ||
        std::any_of(result.classProbabilities.begin(),result.classProbabilities.end(),
            [](double value){return !std::isfinite(value)||value<0.0||value>1.0;})) {
        result.reason="active_lizard_invalid_class_probabilities";
        return result;
    }
    result.reason="supported";
    result.supported=true;
    return result;
}
bool EntropicBrewFallbackCombatTransitionSampler::useFallback(const CombatPredictorInputV1 &p) const {
    // Recursive Entropic Brew trajectories require Brew in the starting potion
    // inventory. Route the entire transition from predictor-visible pre-state;
    // never inspect sampled or generated potion outcomes to switch models.
    return hasEntropicBrew(p);
}
void EntropicBrewFallbackCombatTransitionSampler::recordBrewState(const CombatPredictorInputV1 &p) const {
    if(!hasEntropicBrew(p))return;
    std::lock_guard<std::mutex> lock(brewStatesMutex_);
    brewStates_.insert(combatPredictorInputJson(p).dump());
}
CombatRuntimeSupport EntropicBrewFallbackCombatTransitionSampler::support(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p) const {
    return supportState(captureCombatTransitionState(gc),p);
}
CombatRuntimeSupport EntropicBrewFallbackCombatTransitionSampler::supportState(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &p) const {
    recordBrewState(p);
    if(activeLizardEnabled_ && hasActiveLizard(p)) {
        auto prediction=predictActiveLizard(pre,p);
        if(prediction.supported)return {true,"supported"};
        if(prediction.reason=="active_lizard_entropic_brew_unsupported") {
            lizardBoundaryExclusions_.fetch_add(1);
            lizardSupportFailures_.fetch_add(1);
            return {false,prediction.reason};
        }
        if(prediction.reason!="mark_of_bloom_exact_path" &&
            prediction.reason!="fairy_potion_exact_boundary") {
            lizardSupportFailures_.fetch_add(1);
            return {false,prediction.reason};
        }
        lizardBoundaryExclusions_.fetch_add(1);
    }
    const bool fallback=useFallback(p);
    auto result=(fallback?standard_:fast_)->supportState(pre,p);
    if(!result.supported)(fallback?fallbackSupportFailures_:fastSupportFailures_).fetch_add(1);
    return result;
}
CombatRuntimeSupport EntropicBrewFallbackCombatTransitionSampler::forecastSupport(
    const CombatPredictorInputV1 &p) const {
    recordBrewState(p);
    if(activeLizardEnabled_ && hasActiveLizard(p)) {
        auto prediction=predictActiveLizard({},p,true);
        if(prediction.supported)return {true,"supported"};
        if(prediction.reason=="active_lizard_entropic_brew_unsupported") {
            lizardBoundaryExclusions_.fetch_add(1);
            lizardSupportFailures_.fetch_add(1);
            return {false,prediction.reason};
        }
        if(prediction.reason!="mark_of_bloom_exact_path" &&
            prediction.reason!="fairy_potion_exact_boundary") {
            lizardSupportFailures_.fetch_add(1);
            return {false,prediction.reason};
        }
        lizardBoundaryExclusions_.fetch_add(1);
    }
    const bool fallback=useFallback(p);
    auto result=(fallback?standard_:fast_)->forecastSupport(p);
    if(!result.supported)(fallback?fallbackSupportFailures_:fastSupportFailures_).fetch_add(1);
    return result;
}
CombatTransitionExpectation EntropicBrewFallbackCombatTransitionSampler::forecastExpectation(
    const CombatPredictorInputV1 &p) const {
    recordBrewState(p);
    if(activeLizardEnabled_ && hasActiveLizard(p)) {
        auto prediction=predictActiveLizard({},p,true);
        if(prediction.supported) {
            const auto &child=lizardChild(prediction);
            auto ordinaryInput=withoutLizard(p);
            auto ordinary=child.forecastExpectation(ordinaryInput);
            auto consumedInput=ordinaryInput;
            consumedInput.globals.curHp=prediction.t2HeadInputHp;
            if(prediction.fairy) withoutFairy(consumedInput);
            auto consumed=child.forecastExpectation(consumedInput);
            return combineLizardExpectation(ordinary,consumed,prediction);
        }
        if(prediction.reason=="active_lizard_entropic_brew_unsupported") {
            lizardBoundaryExclusions_.fetch_add(1);
            lizardSupportFailures_.fetch_add(1);
            return {};
        }
        if(prediction.reason!="mark_of_bloom_exact_path" &&
            prediction.reason!="fairy_potion_exact_boundary") {
            lizardSupportFailures_.fetch_add(1);
            return {};
        }
        lizardBoundaryExclusions_.fetch_add(1);
    }
    const bool fallback=useFallback(p);
    auto result=(fallback?standard_:fast_)->forecastExpectation(p);
    if(!result.supported)(fallback?fallbackSupportFailures_:fastSupportFailures_).fetch_add(1);
    return result;
}
CombatTransitionExpectation EntropicBrewFallbackCombatTransitionSampler::expectation(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p) const {
    return expectationState(captureCombatTransitionState(gc),p);
}
CombatTransitionExpectation EntropicBrewFallbackCombatTransitionSampler::expectationState(
    const CombatTransitionPersistentState &original,const CombatPredictorInputV1 &p) const {
    recordBrewState(p);
    if(activeLizardEnabled_ && hasActiveLizard(p)) {
        auto prediction=predictActiveLizard(original,p);
        if(prediction.supported) {
            const auto &child=lizardChild(prediction);
            auto ordinary=withoutLizard(p);
            auto stripped=withoutLizard(original);
            auto ordinaryExpected=child.expectationState(stripped.first,ordinary);
            auto consumedHead=consumedBranch(stripped.first,ordinary,prediction);
            auto consumedExpected=child.expectationState(consumedHead.first,consumedHead.second);
            return combineLizardExpectation(ordinaryExpected,consumedExpected,prediction);
        }
        if(prediction.reason=="active_lizard_entropic_brew_unsupported") {
            lizardBoundaryExclusions_.fetch_add(1);
            lizardSupportFailures_.fetch_add(1);
            return {};
        }
        if(prediction.reason!="mark_of_bloom_exact_path" &&
            prediction.reason!="fairy_potion_exact_boundary") {
            lizardSupportFailures_.fetch_add(1);
            return {};
        }
        lizardBoundaryExclusions_.fetch_add(1);
    }
    const bool fallback=useFallback(p);
    auto result=(fallback?standard_:fast_)->expectationState(original,p);
    if(!result.supported)(fallback?fallbackSupportFailures_:fastSupportFailures_).fetch_add(1);
    return result;
}
CombatRuntimeSample EntropicBrewFallbackCombatTransitionSampler::sample(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p,std::mt19937_64 &rng) const {
    recordBrewState(p);
    if(activeLizardEnabled_ && hasActiveLizard(p)) {
        auto prepared=prepare(gc,p);
        if(!prepared->support().supported)return {};
        return prepared->sample(rng);
    }
    const bool fallback=useFallback(p);
    (fallback?fallbackSamples_:fastSamples_).fetch_add(1);
    auto result=(fallback?standard_:fast_)->sample(gc,p,rng);
    if(result.outcome==CombatRuntimeSample::Outcome::UNSUPPORTED)
        (fallback?fallbackSupportFailures_:fastSupportFailures_).fetch_add(1);
    return result;
}
std::unique_ptr<PreparedCombatTransition> EntropicBrewFallbackCombatTransitionSampler::prepare(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p) const {
    recordBrewState(p);
    if(activeLizardEnabled_ && hasActiveLizard(p)) {
        const auto original=captureCombatTransitionState(gc);
        auto prediction=predictActiveLizard(original,p);
        const bool existingBoundary=prediction.reason=="mark_of_bloom_exact_path" ||
            prediction.reason=="fairy_potion_exact_boundary";
        if(!prediction.supported && !existingBoundary) {
            preparations_.fetch_add(1);
            lizardPreparations_.fetch_add(1);
            if(prediction.reason=="active_lizard_entropic_brew_unsupported")
                lizardBoundaryExclusions_.fetch_add(1);
            else lizardSupportFailures_.fetch_add(1);
            class RejectedPrepared final : public PreparedCombatTransition {
                CombatRuntimeSupport support_;
            public:
                explicit RejectedPrepared(CombatRuntimeSupport s):support_(std::move(s)){}
                const CombatRuntimeSupport &support() const override{return support_;}
                CombatRuntimeSample sample(std::mt19937_64 &) const override{return {};}
            };
            return std::make_unique<RejectedPrepared>(CombatRuntimeSupport{false,prediction.reason});
        }
        if(prediction.supported) {
            preparations_.fetch_add(1);
            lizardPreparations_.fetch_add(1);
            (prediction.brew?fallbackPreparations_:fastPreparations_).fetch_add(1);
            const auto &child=lizardChild(prediction);
            auto stripped=withoutLizard(original);
            auto ordinaryInput=withoutLizard(p);
            auto ordinaryChild=child.prepareState(stripped.first,ordinaryInput);
            auto consumedHead=consumedBranch(stripped.first,ordinaryInput,prediction);
            auto consumedChild=child.prepareState(consumedHead.first,consumedHead.second);
            if(!ordinaryChild->support().supported || !consumedChild->support().supported) {
                lizardSupportFailures_.fetch_add(1);
                (prediction.brew?fallbackSupportFailures_:fastSupportFailures_).fetch_add(1);
                class RejectedPrepared final : public PreparedCombatTransition {
                    CombatRuntimeSupport support_;
                public:
                    explicit RejectedPrepared(CombatRuntimeSupport s):support_(std::move(s)){}
                    const CombatRuntimeSupport &support() const override{return support_;}
                    CombatRuntimeSample sample(std::mt19937_64 &) const override{return {};}
                };
                return std::make_unique<RejectedPrepared>(!ordinaryChild->support().supported?
                    ordinaryChild->support():consumedChild->support());
            }
            class LizardPrepared final : public PreparedCombatTransition {
                std::unique_ptr<PreparedCombatTransition> ordinaryChild_;
                std::unique_ptr<PreparedCombatTransition> consumedChild_;
                CombatRuntimeSupport support_{true,"supported"};
                CombatTransitionPersistentState original_;
                std::size_t tailPosition_;
                std::array<double,3> probabilities_;
                std::atomic<std::uint64_t> &fastSamples_;
                std::atomic<std::uint64_t> &lizardSamples_;
                std::atomic<std::uint64_t> &ordinaryWins_;
                std::atomic<std::uint64_t> &consumedWins_;
                std::atomic<std::uint64_t> &consumedLosses_;
                std::atomic<std::uint64_t> &supportFailures_;
            public:
                LizardPrepared(std::unique_ptr<PreparedCombatTransition> ordinaryChild,
                    std::unique_ptr<PreparedCombatTransition> consumedChild,
                    CombatTransitionPersistentState original,std::size_t tailPosition,
                    std::array<double,3> probabilities,
                    std::atomic<std::uint64_t> &fastSamples,
                    std::atomic<std::uint64_t> &lizardSamples,
                    std::atomic<std::uint64_t> &ordinaryWins,
                    std::atomic<std::uint64_t> &consumedWins,
                    std::atomic<std::uint64_t> &consumedLosses,
                    std::atomic<std::uint64_t> &supportFailures)
                    :ordinaryChild_(std::move(ordinaryChild)),
                     consumedChild_(std::move(consumedChild)),original_(std::move(original)),
                     tailPosition_(tailPosition),probabilities_(probabilities),
                     fastSamples_(fastSamples),lizardSamples_(lizardSamples),
                     ordinaryWins_(ordinaryWins),consumedWins_(consumedWins),
                     consumedLosses_(consumedLosses),supportFailures_(supportFailures){}
                const CombatRuntimeSupport &support() const override{return support_;}
                CombatRuntimeSample sample(std::mt19937_64 &rng) const override {
                    lizardSamples_.fetch_add(1);
                    fastSamples_.fetch_add(1);
                    const double draw=std::generate_canonical<double,53>(rng);
                    double cumulative=0.0;int outcome=2;
                    for(int i=0;i<3;++i) { cumulative+=probabilities_[i];if(draw<cumulative){outcome=i;break;} }
                    if(outcome==2) {
                        consumedLosses_.fetch_add(1);
                        return {CombatRuntimeSample::Outcome::DEATH,{}};
                    }
                    // A Brew-generated Smoke Bomb can end a conditioned victory in an escape.
                    auto result=(outcome==1?consumedChild_:ordinaryChild_)->sampleConditionedVictory(rng);
                    if(result.outcome!=CombatRuntimeSample::Outcome::VICTORY &&
                        result.outcome!=CombatRuntimeSample::Outcome::ESCAPE) {
                        supportFailures_.fetch_add(1);
                        return {};
                    }
                    restoreLizard(result.rawPost,original_,tailPosition_,outcome==0?1:0);
                    if(outcome==0) ordinaryWins_.fetch_add(1);
                    else consumedWins_.fetch_add(1);
                    return result;
                }
            };
            return std::make_unique<LizardPrepared>(std::move(ordinaryChild),
                std::move(consumedChild),original,stripped.second,
                prediction.classProbabilities,prediction.brew?fallbackSamples_:fastSamples_,lizardSamples_,lizardOrdinaryWins_,
                lizardConsumedWins_,lizardConsumedLosses_,lizardSupportFailures_);
        }
        lizardBoundaryExclusions_.fetch_add(1);
    }
    const bool fallback=useFallback(p);
    preparations_.fetch_add(1);
    (fallback?fallbackPreparations_:fastPreparations_).fetch_add(1);
    auto child=(fallback?standard_:fast_)->prepare(gc,p);
    if(!child->support().supported)
        (fallback?fallbackSupportFailures_:fastSupportFailures_).fetch_add(1);
    class HybridPrepared final : public PreparedCombatTransition {
        std::unique_ptr<PreparedCombatTransition> child_;
        std::atomic<std::uint64_t> &samples_;
    public:
        HybridPrepared(std::unique_ptr<PreparedCombatTransition> child,
            std::atomic<std::uint64_t> &samples):child_(std::move(child)),samples_(samples) {}
        const CombatRuntimeSupport &support() const override { return child_->support(); }
        CombatRuntimeSample sample(std::mt19937_64 &rng) const override {
            samples_.fetch_add(1);
            return child_->sample(rng);
        }
    };
    return std::make_unique<HybridPrepared>(std::move(child),fallback?fallbackSamples_:fastSamples_);
}
ActiveLizardPrediction EntropicBrewFallbackCombatTransitionSampler::activeLizardFeatures(
    const CombatTransitionPersistentState &pre,const CombatPredictorInputV1 &p) const {
    return predictActiveLizard(pre,p,false,true);
}
ActiveLizardPrediction EntropicBrewFallbackCombatTransitionSampler::activeLizardPrediction(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p) const {
    return predictActiveLizard(captureCombatTransitionState(gc),p);
}
CombatRuntimeSample EntropicBrewFallbackCombatTransitionSampler::sampleActiveLizardClass(
    const sts::GameContext &gc,const CombatPredictorInputV1 &p,std::mt19937_64 &rng,
    int outcomeClass) const {
    if(outcomeClass<0 || outcomeClass>2)return {};
    const auto original=captureCombatTransitionState(gc);
    const auto prediction=predictActiveLizard(original,p);
    if(!prediction.supported)return {};
    if(outcomeClass==2)return {CombatRuntimeSample::Outcome::DEATH,{}};
    auto stripped=withoutLizard(original);
    auto ordinaryInput=withoutLizard(p);
    auto branch=outcomeClass==1?consumedBranch(stripped.first,ordinaryInput,prediction):
        std::make_pair(stripped.first,ordinaryInput);
    auto child=lizardChild(prediction).prepareState(branch.first,branch.second);
    if(!child->support().supported)return {};
    auto result=child->sampleConditionedVictory(rng);
    if(result.outcome!=CombatRuntimeSample::Outcome::VICTORY &&
        result.outcome!=CombatRuntimeSample::Outcome::ESCAPE)return {};
    restoreLizard(result.rawPost,original,stripped.second,outcomeClass==0?1:0);
    return result;
}
EntropicBrewFallbackCombatTransitionSampler::Metrics
EntropicBrewFallbackCombatTransitionSampler::takeMetrics() const {
    Metrics result;
    result.preparations=preparations_.exchange(0);
    result.fastPreparations=fastPreparations_.exchange(0);
    result.fallbackPreparations=fallbackPreparations_.exchange(0);
    result.fastSamples=fastSamples_.exchange(0);
    result.fallbackSamples=fallbackSamples_.exchange(0);
    result.fastSupportFailures=fastSupportFailures_.exchange(0);
    result.fallbackSupportFailures=fallbackSupportFailures_.exchange(0);
    result.lizardPreparations=lizardPreparations_.exchange(0);
    result.lizardSamples=lizardSamples_.exchange(0);
    result.lizardOrdinaryWins=lizardOrdinaryWins_.exchange(0);
    result.lizardConsumedWins=lizardConsumedWins_.exchange(0);
    result.lizardConsumedLosses=lizardConsumedLosses_.exchange(0);
    result.lizardBoundaryExclusions=lizardBoundaryExclusions_.exchange(0);
    result.lizardSupportFailures=lizardSupportFailures_.exchange(0);
    {
        std::lock_guard<std::mutex> lock(brewStatesMutex_);
        result.uniqueBrewPredictorStates=brewStates_.size();
        brewStates_.clear();
    }
    result.fallbackRate=result.preparations?
        double(result.fallbackPreparations)/double(result.preparations):0.0;
    return result;
}

}
