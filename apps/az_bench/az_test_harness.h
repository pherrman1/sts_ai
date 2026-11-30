// Test harness shared by az-eval-cache-test and az-identity (2026-11-30, factored out of az_eval_cache_test.cpp
// without a change of behaviour: its 21 CTest digests are byte-identical before and after).
//
// - RowHashNet: a fake net whose outputs are a pure function of each row's live input (tokens and legal actions)
//   and of the weights version: a 64-bit hash of the row drives logits, F, ehp, per-floor HP, the outcome
//   distribution and the floor HP distribution.
// - driveRowHashNet: plays a RunDriver to cfg.maxRuns finished runs, answering every batch with that net.
// - mixSampleCore / mixSampleEma / mixSampleHpQ: the per-sample digest pieces az-eval-cache-test has always used;
//   mixSampleAll: every field of a sample (az-identity).
//
// Determinism: with one worker and one game in flight the search's RNG sequence does not depend on batch timing,
// so the samples and their digest depend only on the configuration and the code.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "az_run_driver.h"

namespace azharness {

    namespace azbench = sts::azbench;

    inline std::uint64_t mix(std::uint64_t h, std::uint64_t w) {
        h ^= w + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
        h ^= h >> 31;
        h *= 0xbf58476d1ce4e5b9ull;
        return h ^ (h >> 29);
    }

    inline float unit(std::uint64_t h) { return static_cast<float>((h >> 11) * (1.0 / 9007199254740992.0)); }

    inline std::uint64_t mixFloat(std::uint64_t h, float x) {
        std::uint32_t u;
        std::memcpy(&u, &x, 4);
        return mix(h, u);
    }

    // The fake net: input buffers for up to R rows (one FlatBuffers view of them) and its outputs for the last batch.
    struct RowHashNet {
        int R;
        std::vector<std::int8_t> tokType;
        std::vector<std::int16_t> ids;
        std::vector<std::uint16_t> f;
        std::vector<std::uint8_t> mask, aMask;
        std::vector<std::int16_t> aType, aSrc, aTgt;
        std::vector<std::uint16_t> aF;
        azbench::FlatBuffers fb;
        std::vector<float> logits, F, ehp, hpf, dist, hpd;

        explicit RowHashNet(int rows) : R(rows) {
            using namespace sts;
            const int T = search::kAmberMaxTokens, A = search::kAmberMaxActions;
            tokType.resize(static_cast<std::size_t>(R) * T);
            ids.resize(static_cast<std::size_t>(R) * T * search::kAmberCat);
            f.resize(static_cast<std::size_t>(R) * T * search::kAmberFloat);
            mask.resize(static_cast<std::size_t>(R) * T);
            aMask.resize(static_cast<std::size_t>(R) * A);
            aType.resize(static_cast<std::size_t>(R) * A);
            aSrc.resize(aType.size());
            aTgt.resize(aType.size());
            aF.resize(static_cast<std::size_t>(R) * A * search::kAmberActFeat);
            fb = azbench::FlatBuffers{tokType.data(), ids.data(), f.data(), mask.data(), aType.data(), aSrc.data(),
                                      aTgt.data(), aF.data(), aMask.data()};
        }
        RowHashNet(const RowHashNet &) = delete;
        RowHashNet &operator=(const RowHashNet &) = delete;

        // The hash of row r's live input (seeded with the weights version).
        std::uint64_t rowHash(int r, int Tn, int An, std::uint32_t version) const {
            using namespace sts;
            std::uint64_t h = version;
            for (int t = 0; t < Tn; ++t) {
                const std::size_t q = static_cast<std::size_t>(r) * Tn + t;
                if (!mask[q]) continue;
                h = mix(h, static_cast<std::uint64_t>(t) << 8 | static_cast<std::uint8_t>(tokType[q]));
                for (int c = 0; c < search::kAmberCat; ++c) h = mix(h, static_cast<std::uint16_t>(ids[q * search::kAmberCat + c]));
                for (int c = 0; c < search::kAmberFloat; ++c) h = mix(h, f[q * search::kAmberFloat + c]);
            }
            for (int a = 0; a < An; ++a) {
                const std::size_t q = static_cast<std::size_t>(r) * An + a;
                if (!aMask[q]) continue;
                h = mix(h, static_cast<std::uint64_t>(static_cast<std::uint16_t>(aType[q])) << 32 |
                               static_cast<std::uint64_t>(static_cast<std::uint16_t>(aSrc[q])) << 16 |
                               static_cast<std::uint16_t>(aTgt[q]));
                for (int c = 0; c < search::kAmberActFeat; ++c) h = mix(h, aF[q * search::kAmberActFeat + c]);
            }
            return h;
        }

        // Evaluates the packed batch. distNet: F is the outcome distribution's E[final floor] / 57 (and dist is
        // filled); hpDist: the floor HP distribution is filled; hpNanEvery N > 0: about one row in N gives a NaN
        // floor HP distribution (a broken net row).
        void evaluate(const azbench::FlatShape &shape, std::uint32_t version, bool distNet, bool hpDist, int hpNanEvery) {
            auto floorValue = [](int k) { return (k == 0 ? 57.0 : k) / 57.0; };
            const int B = shape.rows, Tn = shape.tokens, An = shape.actions;
            logits.assign(static_cast<std::size_t>(B) * An, 0.f);
            F.resize(B);
            ehp.resize(B);
            hpf.resize(static_cast<std::size_t>(B) * azbench::kFloors);
            dist.resize(static_cast<std::size_t>(B) * azbench::kOutcomeClasses);
            if (hpDist) hpd.resize(static_cast<std::size_t>(B) * azbench::kHpClasses);
            for (int r = 0; r < B; ++r) {
                const std::uint64_t h = rowHash(r, Tn, An, version);
                for (int a = 0; a < An; ++a) logits[static_cast<std::size_t>(r) * An + a] = 4.f * unit(mix(h, 1000 + a)) - 2.f;
                F[r] = unit(mix(h, 1));
                ehp[r] = 80.f * unit(mix(h, 2));
                for (int k = 0; k < azbench::kFloors; ++k) hpf[static_cast<std::size_t>(r) * azbench::kFloors + k] = unit(mix(h, 3 + k));
                if (distNet) {
                    float *p = dist.data() + static_cast<std::size_t>(r) * azbench::kOutcomeClasses;
                    double z = 0, Fr = 0;
                    for (int k = 0; k < azbench::kOutcomeClasses; ++k) { p[k] = unit(mix(h, 100 + k)) + 1e-3f; z += p[k]; }
                    for (int k = 0; k < azbench::kOutcomeClasses; ++k) { p[k] = static_cast<float>(p[k] / z); Fr += p[k] * floorValue(k); }
                    F[r] = static_cast<float>(Fr);
                }
                if (hpDist) {   // a peaked distribution around a hashed HP
                    float *p = hpd.data() + static_cast<std::size_t>(r) * azbench::kHpClasses;
                    const double c = 100.0 * unit(mix(h, 500));
                    double z = 0;
                    for (int k = 0; k < azbench::kHpClasses; ++k) { p[k] = static_cast<float>(std::exp(-0.02 * (k - c) * (k - c)) * (0.5 + unit(mix(h, 600 + k)))); z += p[k]; }
                    for (int k = 0; k < azbench::kHpClasses; ++k) p[k] = static_cast<float>(p[k] / z);
                    if (hpNanEvery > 0 && mix(h, 700) % static_cast<std::uint64_t>(hpNanEvery) == 0)   // a broken net row
                        std::fill(p, p + azbench::kHpClasses, std::numeric_limits<float>::quiet_NaN());
                }
            }
        }
    };

    struct DriveOptions {
        int rows = 8;                  // batch rows (the net's capacity)
        bool versionPerBatch = false;  // bump the weights version before every batch
        bool distNet = false;          // see RowHashNet::evaluate
        bool hpDist = false;           // ... and submit the floor HP distribution
        int hpNanEvery = 0;
        bool submitHpf = false;        // submit per-floor HP (utility AMBER / AMBER2)
        bool submitDist = false;       // submit the outcome distribution (needs distNet)
    };

    // Starts d, answers its batches with a RowHashNet until maxRuns runs are done, stops it and moves every sample
    // into samples. afterBatch() runs after each answered batch. Returns the number of answered batches.
    template <class AfterBatch>
    int driveRowHashNet(azbench::RunDriver &d, std::int64_t maxRuns, const DriveOptions &o,
                        std::vector<azbench::Sample> &samples, AfterBatch afterBatch) {
        RowHashNet net(o.rows);
        std::uint32_t version = 0;
        int batches = 0;
        d.start();
        while (d.stats().runsDone < maxRuns) {
            if (o.versionPerBatch) d.setWeightsVersion(++version);
            azbench::FlatShape shape;
            const auto tickets = d.nextBatchFlat(net.R, 1, 5, {}, {}, {}, net.fb, shape, 1);
            if (tickets.empty()) continue;
            ++batches;
            net.evaluate(shape, version, o.distNet, o.hpDist, o.hpNanEvery);
            d.submit(tickets.data(), shape.rows, shape.actions, net.logits.data(), net.F.data(), net.ehp.data(),
                     o.submitHpf ? net.hpf.data() : nullptr, version, o.submitDist ? net.dist.data() : nullptr,
                     o.hpDist ? net.hpd.data() : nullptr);
            d.takeSamples(1 << 20, samples);
            afterBatch();
        }
        d.stop();
        d.takeSamples(1 << 20, samples);
        return batches;
    }

    // Tokens (read through Sample::expandToken, so copied and compact samples hash alike), actions, policy, search
    // value and labels.
    inline std::uint64_t mixSampleCore(std::uint64_t h, const azbench::Sample &s) {
        using namespace sts;
        for (std::size_t t = 0; t < s.numTokens(); ++t) {
            std::int8_t type;
            const std::int16_t *id;
            const std::uint16_t *fv;
            s.expandToken(t, type, id, fv);
            h = mix(h, static_cast<std::uint8_t>(type));
            for (int c = 0; c < search::kAmberCat; ++c) h = mix(h, static_cast<std::uint16_t>(id[c]));
            for (int c = 0; c < search::kAmberFloat; ++c) h = mix(h, fv[c]);
        }
        for (std::size_t j = 0; j < s.aType.size(); ++j)
            h = mix(h, static_cast<std::uint64_t>(static_cast<std::uint16_t>(s.aSrc[j])) << 16 |
                           static_cast<std::uint16_t>(s.aTgt[j]));
        for (auto x : s.aF) h = mix(h, x);
        for (auto x : s.hpFloor) h = mix(h, static_cast<std::uint16_t>(x));
        for (auto x : s.aType) h = mix(h, static_cast<std::uint16_t>(x));
        for (auto x : s.policy) h = mixFloat(h, x);
        h = mixFloat(h, s.searchValue);
        h = mix(h, static_cast<std::uint64_t>(s.outcome) << 32 | static_cast<std::uint16_t>(s.hpEnd));
        h = mix(h, s.run);
        return h;
    }

    // The search EMA fields (searchEmaLambda > 0).
    inline std::uint64_t mixSampleEma(std::uint64_t h, const azbench::Sample &s) {
        for (auto x : s.searchDist) h = mixFloat(h, x);
        for (auto x : s.outcomeTarget) h = mixFloat(h, x);
        return mixFloat(h, s.emaRealWeight);
    }

    // The floor HP target (searchEmaHp), without the per-floor targets.
    inline std::uint64_t mixSampleHpQ(std::uint64_t h, const azbench::Sample &s) {
        h = mix(h, static_cast<std::uint64_t>(s.hpTargetLo));
        for (auto q : s.hpTargetQ) h = mix(h, q);
        return h;
    }

    // Every field of a sample, each vector with its length (az-identity): the core, EMA and HP pieces above plus
    // the per-floor HP targets, the remaining labels and the aux fight tokens (read through the dictionary when
    // compact).
    inline std::uint64_t mixSampleAll(std::uint64_t h, const azbench::Sample &s) {
        using namespace sts;
        h = mix(h, s.numTokens());
        h = mix(h, s.aType.size());
        h = mixSampleCore(h, s);
        h = mix(h, s.searchDist.size());
        h = mix(h, s.outcomeTarget.size());
        h = mixSampleEma(h, s);
        h = mix(h, static_cast<std::uint64_t>(static_cast<std::uint32_t>(s.emaMove)));
        h = mix(h, s.hpTargetQ.size());
        h = mixSampleHpQ(h, s);
        h = mix(h, s.hpFloorTarget.size());
        for (auto x : s.hpFloorTarget) h = mixFloat(h, x);
        h = mix(h, static_cast<std::uint64_t>(static_cast<std::uint16_t>(s.maxHp)) << 32 |
                       static_cast<std::uint64_t>(static_cast<std::uint16_t>(s.floor)) << 8 | s.combat);
        h = mix(h, s.policy.size());
        h = mix(h, s.hpFloor.size());
        h = mix(h, s.auxSlot.size());
        for (auto x : s.auxSlot) h = mix(h, x);
        h = mix(h, s.auxTokOff.size());
        for (auto x : s.auxTokOff) h = mix(h, x);
        const bool compact = static_cast<bool>(s.dict) && !s.auxTokIdx.empty();
        const std::size_t auxN = compact ? s.auxTokIdx.size() : s.auxTokType.size();
        h = mix(h, auxN);
        for (std::size_t t = 0; t < auxN; ++t) {
            const std::size_t k = compact ? s.auxTokIdx[t] : t;
            const auto &tt = compact ? s.dict->tokType : s.auxTokType;
            const auto &ii = compact ? s.dict->ids : s.auxIds;
            const auto &ff = compact ? s.dict->f : s.auxF;
            h = mix(h, static_cast<std::uint8_t>(tt[k]));
            for (int c = 0; c < search::kAmberCat; ++c) h = mix(h, static_cast<std::uint16_t>(ii[k * search::kAmberCat + c]));
            for (int c = 0; c < search::kAmberFloat; ++c) h = mix(h, ff[k * search::kAmberFloat + c]);
        }
        return h;
    }

}
