// heart1 projection and attention kernels (CPU-dispatched AVX, AVX-512, AVX2+FMA) and their selftest.
// Split from heart1_policy.cpp; declarations shared by the heart1_*.cpp files are in heart1_detail.h.
#include "heart1_policy.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <immintrin.h>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <iostream>
#include <utility>

#include "constants/Events.h"
#include "game/Map.h"
#include "game/Neow.h"
#include "sim/search/RunGoal.h"

using namespace sts;
using GA = sts::search::GameAction;
using RT = sts::search::GameAction::RewardsActionType;
#include "heart1_detail.h"  // after the using-declarations it relies on

namespace one_combat::heart1 {

// ---------------------------------------------------------------- network

namespace detail {
float dot(const float *a, const float *b, int n) {
    float s[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    int i = 0;
    for (; i + 8 <= n; i += 8)
        for (int k = 0; k < 8; ++k) s[k] += a[i + k] * b[i + k];
    float t = ((s[0] + s[1]) + (s[2] + s[3])) + ((s[4] + s[5]) + (s[6] + s[7]));
    for (; i < n; ++i) t += a[i] * b[i];
    return t;
}
}  // namespace detail
namespace {

// y[t] (+)= W x[t] + b for n tokens.
void linearScalar(const Net::Linear &l, const float *x, int n, float *y, bool accumulate) {
    for (int t = 0; t < n; ++t) {
        const float *xt = x + std::size_t(t) * l.in;
        float *yt = y + std::size_t(t) * l.out;
        for (int o = 0; o < l.out; ++o) {
            const float v = dot(l.w.data() + std::size_t(o) * l.in, xt, l.in) + (l.b.empty() ? 0.f : l.b[o]);
            yt[o] = accumulate ? yt[o] + v : v;
        }
    }
}

// The same arithmetic as linearScalar, bit for bit: each output keeps dot()'s
// eight partial sums (one AVX lane each, separate multiply and add, no FMA)
// and its reduction order. Tiles of 3 tokens x 4 outputs reuse every load.
__attribute__((target("avx"), always_inline)) inline float reduce8(__m256 v) {
    // ((s0 + s1) + (s2 + s3)) + ((s4 + s5) + (s6 + s7)), as in dot().
    const __m128 pairs = _mm_hadd_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1));
    const __m128 quads = _mm_hadd_ps(pairs, pairs);
    return _mm_cvtss_f32(_mm_add_ss(quads, _mm_shuffle_ps(quads, quads, 1)));
}

// reduce8 of four vectors at once: lane k of the result is reduce8(vk), with the
// same pair, quad and final additions.
__attribute__((target("avx"), always_inline)) inline __m128 reduce4(__m256 a, __m256 b, __m256 c, __m256 d) {
    const __m256 quads = _mm256_hadd_ps(_mm256_hadd_ps(a, b), _mm256_hadd_ps(c, d));
    return _mm_add_ps(_mm256_castps256_ps128(quads), _mm256_extractf128_ps(quads, 1));
}

__attribute__((target("avx"))) void linearAvx(const Net::Linear &l, const float *x, int n, float *y, bool accumulate) {
    constexpr int TT = 3, OO = 4;
    const int in = l.in;
    const float *w = l.w.data();
    const auto store = [&](int t, int o, float v) {
        v += l.b.empty() ? 0.f : l.b[o];
        float &out = y[std::size_t(t) * l.out + o];
        out = accumulate ? out + v : v;
    };
    const auto single = [&](int t, int o) {
        store(t, o, dot(w + std::size_t(o) * in, x + std::size_t(t) * in, in));
    };
    const int fullT = n / TT * TT, fullO = l.out / OO * OO;
    for (int t = 0; t < fullT; t += TT) {
        for (int o = 0; o < fullO; o += OO) {
            __m256 acc[OO][TT];
            for (auto &row : acc) for (auto &a : row) a = _mm256_setzero_ps();
            for (int i = 0; i < in; i += 8) {
                __m256 v[TT];
                for (int q = 0; q < TT; ++q) v[q] = _mm256_loadu_ps(x + std::size_t(t + q) * in + i);
                for (int p = 0; p < OO; ++p) {
                    const __m256 r = _mm256_loadu_ps(w + std::size_t(o + p) * in + i);
                    for (int q = 0; q < TT; ++q) acc[p][q] = _mm256_add_ps(acc[p][q], _mm256_mul_ps(r, v[q]));
                }
            }
            // reduce4 gives store()'s four sums at once; the bias and accumulate
            // additions are the same per-element operations.
            const __m128 bias = l.b.empty() ? _mm_setzero_ps() : _mm_loadu_ps(l.b.data() + o);
            for (int q = 0; q < TT; ++q) {
                float *out = y + std::size_t(t + q) * l.out + o;
                __m128 v = _mm_add_ps(reduce4(acc[0][q], acc[1][q], acc[2][q], acc[3][q]), bias);
                if (accumulate) v = _mm_add_ps(_mm_loadu_ps(out), v);
                _mm_storeu_ps(out, v);
            }
        }
        for (int o = fullO; o < l.out; ++o)
            for (int q = 0; q < TT; ++q) single(t + q, o);
    }
    // Leftover tokens one at a time, four outputs per tile.
    for (int t = fullT; t < n; ++t) {
        const float *xt = x + std::size_t(t) * in;
        for (int o = 0; o < fullO; o += OO) {
            __m256 acc[OO];
            for (auto &a : acc) a = _mm256_setzero_ps();
            for (int i = 0; i < in; i += 8) {
                const __m256 v = _mm256_loadu_ps(xt + i);
                for (int p = 0; p < OO; ++p)
                    acc[p] = _mm256_add_ps(acc[p], _mm256_mul_ps(_mm256_loadu_ps(w + std::size_t(o + p) * in + i), v));
            }
            const __m128 bias = l.b.empty() ? _mm_setzero_ps() : _mm_loadu_ps(l.b.data() + o);
            float *out = y + std::size_t(t) * l.out + o;
            __m128 r = _mm_add_ps(reduce4(acc[0], acc[1], acc[2], acc[3]), bias);
            if (accumulate) r = _mm_add_ps(_mm_loadu_ps(out), r);
            _mm_storeu_ps(out, r);
        }
        for (int o = fullO; o < l.out; ++o) single(t, o);
    }
}

// linearAvx with two tokens per 512-bit register (low half token t, high half
// token t + 1), bit for bit: every lane keeps its token's and output's partial
// sum, with separate multiply and add. The explicitly rounded intrinsics (round
// to nearest, as the default) keep the compiler from fusing them into FMAs,
// which AVX-512 would allow. Tiles of 6 tokens x 4 outputs; leftover tokens go
// to linearAvx.
__attribute__((target("avx512f,avx512dq"))) void linearAvx512(const Net::Linear &l, const float *x, int n, float *y,
                                                               bool accumulate) {
    constexpr int PP = 3, OO = 4, rounding = _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC;
    const int in = l.in;
    const float *w = l.w.data();
    const int fullT = n / (2 * PP) * (2 * PP), fullO = l.out / OO * OO;
    for (int t = 0; t < fullT; t += 2 * PP) {
        for (int o = 0; o < fullO; o += OO) {
            __m512 acc[OO][PP];
            for (auto &row : acc) for (auto &a : row) a = _mm512_setzero_ps();
            for (int i = 0; i < in; i += 8) {
                __m512 v[PP];
                for (int q = 0; q < PP; ++q)
                    v[q] = _mm512_insertf32x8(_mm512_castps256_ps512(_mm256_loadu_ps(x + std::size_t(t + 2 * q) * in + i)),
                                              _mm256_loadu_ps(x + std::size_t(t + 2 * q + 1) * in + i), 1);
                for (int p = 0; p < OO; ++p) {
                    const __m512 r = _mm512_broadcast_f32x8(_mm256_loadu_ps(w + std::size_t(o + p) * in + i));
                    for (int q = 0; q < PP; ++q)
                        acc[p][q] = _mm512_add_round_ps(acc[p][q], _mm512_mul_round_ps(r, v[q], rounding), rounding);
                }
            }
            const __m128 bias = l.b.empty() ? _mm_setzero_ps() : _mm_loadu_ps(l.b.data() + o);
            for (int q = 0; q < PP; ++q)
                for (int half = 0; half < 2; ++half) {
                    __m256 part[OO];
                    for (int p = 0; p < OO; ++p)
                        part[p] = half ? _mm512_extractf32x8_ps(acc[p][q], 1) : _mm512_castps512_ps256(acc[p][q]);
                    float *out = y + std::size_t(t + 2 * q + half) * l.out + o;
                    __m128 r = _mm_add_ps(reduce4(part[0], part[1], part[2], part[3]), bias);
                    if (accumulate) r = _mm_add_ps(_mm_loadu_ps(out), r);
                    _mm_storeu_ps(out, r);
                }
        }
        for (int o = fullO; o < l.out; ++o)
            for (int q = 0; q < 2 * PP; ++q) {
                float v = dot(w + std::size_t(o) * in, x + std::size_t(t + q) * in, in) + (l.b.empty() ? 0.f : l.b[o]);
                float &out = y[std::size_t(t + q) * l.out + o];
                out = accumulate ? out + v : v;
            }
    }
    if (fullT < n) linearAvx(l, x + std::size_t(fullT) * in, n - fullT, y + std::size_t(fullT) * l.out, accumulate);
}
}  // namespace
namespace detail {

// STS_OOC_HEART1_SCALAR=1 forces the reference loop (for the bit-equality check).
bool useAvx() {
    static const bool avx = __builtin_cpu_supports("avx") && !std::getenv("STS_OOC_HEART1_SCALAR");
    return avx;
}
}  // namespace detail
namespace {

bool useAvx512() {
    static const bool avx512 = useAvx() && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512dq");
    return avx512;
}
}  // namespace
namespace detail {

void linear(const Net::Linear &l, const float *x, int n, float *y, bool accumulate) {
    if (l.in % 8 == 0 && useAvx512()) linearAvx512(l, x, n, y, accumulate);
    else if (l.in % 8 == 0 && useAvx()) linearAvx(l, x, n, y, accumulate);
    else linearScalar(l, x, n, y, accumulate);
}
}  // namespace detail
namespace {

// std::exp(float) for an array, four lanes at a time. The lanes repeat glibc's
// __expf_fma fast path (sysdeps/ieee754/flt-32/e_expf.c, EXP2F_TABLE_BITS 5,
// the same constants, table and fused operations); its special-case inputs
// (|x| >= ~88, inf, nan) go to std::exp. Used only after a start-up self-test
// finds it bitwise equal to this process's std::exp, so a libm or CPU with a
// different expf keeps the scalar calls.
namespace expf4 {
constexpr std::uint64_t kTable[32] = {
    0x3ff0000000000000, 0x3fefd9b0d3158574, 0x3fefb5586cf9890f, 0x3fef9301d0125b51, 0x3fef72b83c7d517b,
    0x3fef54873168b9aa, 0x3fef387a6e756238, 0x3fef1e9df51fdee1, 0x3fef06fe0a31b715, 0x3feef1a7373aa9cb,
    0x3feedea64c123422, 0x3feece086061892d, 0x3feebfdad5362a27, 0x3feeb42b569d4f82, 0x3feeab07dd485429,
    0x3feea47eb03a5585, 0x3feea09e667f3bcd, 0x3fee9f75e8ec5f74, 0x3feea11473eb0187, 0x3feea589994cce13,
    0x3feeace5422aa0db, 0x3feeb737b0cdc5e5, 0x3feec49182a3f090, 0x3feed503b23e255d, 0x3feee89f995ad3ad,
    0x3feeff76f2fb5e47, 0x3fef199bdd85529c, 0x3fef3720dcef9069, 0x3fef5818dcfba487, 0x3fef7c97337b9b5f,
    0x3fefa4afa2a490da, 0x3fefd0765b6e4540};
constexpr std::uint64_t kShift = 0x4338000000000000, kInvLn2N = 0x40471547652b82fe, kC0 = 0x3ebc6af84b912394,
                        kC1 = 0x3f2ebfce50fac4f3, kC2 = 0x3f962e42ff0c52d6;

__attribute__((target("avx2,fma"))) void apply(float *v, int n) {
    const auto bcast = [](std::uint64_t bits) { double d; std::memcpy(&d, &bits, 8); return d; };
    const __m256d shift = _mm256_set1_pd(bcast(kShift)), invLn2N = _mm256_set1_pd(bcast(kInvLn2N));
    const __m256d c0 = _mm256_set1_pd(bcast(kC0)), c1 = _mm256_set1_pd(bcast(kC1)), c2 = _mm256_set1_pd(bcast(kC2));
    const __m256d one = _mm256_set1_pd(1.0);
    const __m256i mask = _mm256_set1_epi64x(31);
    const __m128i abstopLimit = _mm_set1_epi32(0x42a), abstopMask = _mm_set1_epi32(0x7ff);
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        const __m128 x = _mm_loadu_ps(v + i);
        const __m128i abstop = _mm_and_si128(_mm_srli_epi32(_mm_castps_si128(x), 20), abstopMask);
        const int special = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(abstop, abstopLimit)));
        const __m256d xd = _mm256_cvtps_pd(x);
        __m256d kd = _mm256_fmadd_pd(invLn2N, xd, shift);
        const __m256i ki = _mm256_castpd_si256(kd);
        kd = _mm256_sub_pd(kd, shift);
        const __m256d r = _mm256_fmsub_pd(invLn2N, xd, kd);
        const __m256i t = _mm256_add_epi64(
            _mm256_i64gather_epi64(reinterpret_cast<const long long *>(kTable), _mm256_and_si256(ki, mask), 8),
            _mm256_slli_epi64(ki, 47));
        const __m256d z = _mm256_fmadd_pd(r, c0, c1);
        const __m256d r2 = _mm256_mul_pd(r, r);
        __m256d y = _mm256_fmadd_pd(r, c2, one);
        y = _mm256_fmadd_pd(z, r2, y);
        y = _mm256_mul_pd(y, _mm256_castsi256_pd(t));
        float out[4];
        _mm_storeu_ps(out, _mm256_cvtpd_ps(y));
        for (int k = 0; k < 4; ++k) v[i + k] = (special >> k) & 1 ? std::exp(v[i + k]) : out[k];
    }
    for (; i < n; ++i) v[i] = std::exp(v[i]);
}

// Every 4093rd bit pattern (1.05M floats, all signs and exponents) plus the
// special-case boundaries.
bool selfTest() {
    std::vector<float> in, got;
    for (std::uint64_t b = 0; b <= 0xffffffffull; b += 4093) {
        float f;
        const std::uint32_t u = std::uint32_t(b);
        std::memcpy(&f, &u, 4);
        in.push_back(f);
    }
    for (std::uint32_t u : {0x42b17217u, 0x42b17218u, 0xc2cff1b4u, 0xc2cff1b5u, 0xc2ce8ecfu, 0xc2ce8ed0u,
                            0x42a00000u, 0x42afffffu, 0xc2afffffu, 0x80000000u, 0x0u, 0x7f800000u, 0xff800000u}) {
        float f;
        std::memcpy(&f, &u, 4);
        in.push_back(f);
    }
    got = in;
    apply(got.data(), int(got.size()));
    for (std::size_t k = 0; k < in.size(); ++k) {
        const float want = std::exp(in[k]);
        if (std::memcmp(&want, &got[k], 4) != 0 && !(std::isnan(want) && std::isnan(got[k]))) return false;
    }
    return true;
}

bool usable() {
    static const bool ok = useAvx() && __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && selfTest();
    return ok;
}
}  // namespace expf4
}  // namespace
namespace detail {

// v[k] = std::exp(v[k]).
void expInPlace(float *v, int n) {
    if (expf4::usable()) return expf4::apply(v, n);
    for (int k = 0; k < n; ++k) v[k] = std::exp(v[k]);
}
}  // namespace detail
namespace {

// dot()'s eight partial sums of q (in registers) and k.
__attribute__((target("avx"), always_inline)) inline __m256 scorePartial(const __m256 *q, const float *k, int chunks) {
    __m256 s = _mm256_setzero_ps();
    for (int c = 0; c < chunks; ++c) s = _mm256_add_ps(s, _mm256_mul_ps(q[c], _mm256_loadu_ps(k + 8 * c)));
    return s;
}
}  // namespace
namespace detail {

// One attention head for queries [q0, n), bit for bit the scalar loop in
// forwardRecord: each score keeps dot()'s partial sums and reduction (eight
// keys reduced at once), max/exp/sum stay sequential, and each output
// dimension sums p * v over the keys in key order. Needs headDim % 8 == 0, <= 32.
__attribute__((target("avx"))) void attendHeadAvx(const float *qkv, int n, int q0, int dim, int off, int headDim,
                                                  float scale, float *scores, float *att) {
    const std::size_t stride = std::size_t(3) * dim;
    const int chunks = headDim / 8;
    for (int i = q0; i < n; ++i) {
        const float *q = qkv + std::size_t(i) * stride + off;
        __m256 qc[4];
        for (int c = 0; c < chunks; ++c) qc[c] = _mm256_loadu_ps(q + 8 * c);
        const float *keys = qkv + dim + off;
#define PARTIAL(j) scorePartial(qc, keys + std::size_t(j) * stride, chunks)
        int j = 0;
        for (; j + 8 <= n; j += 8) {
            const __m128 lo = reduce4(PARTIAL(j), PARTIAL(j + 1), PARTIAL(j + 2), PARTIAL(j + 3));
            const __m128 hi = reduce4(PARTIAL(j + 4), PARTIAL(j + 5), PARTIAL(j + 6), PARTIAL(j + 7));
            _mm256_storeu_ps(scores + j, _mm256_mul_ps(_mm256_set_m128(hi, lo), _mm256_set1_ps(scale)));
        }
        for (; j < n; ++j) scores[j] = reduce8(PARTIAL(j)) * scale;
#undef PARTIAL
        float mx = -std::numeric_limits<float>::infinity();
        for (int t = 0; t < n; ++t) mx = std::max(mx, scores[t]);
        float sum = 0;
        for (int t = 0; t < n; ++t) scores[t] -= mx;
        expInPlace(scores, n);
        for (int t = 0; t < n; ++t) sum += scores[t];
        // The same divisions, eight at a time.
        int t = 0;
        for (; t + 8 <= n; t += 8) _mm256_storeu_ps(scores + t, _mm256_div_ps(_mm256_loadu_ps(scores + t), _mm256_set1_ps(sum)));
        for (; t < n; ++t) scores[t] = scores[t] / sum;
        __m256 o[4];
        for (int c = 0; c < chunks; ++c) o[c] = _mm256_setzero_ps();
        for (int t = 0; t < n; ++t) {
            const __m256 p = _mm256_set1_ps(scores[t]);
            const float *v = qkv + std::size_t(t) * stride + 2 * dim + off;
            for (int c = 0; c < chunks; ++c) o[c] = _mm256_add_ps(o[c], _mm256_mul_ps(p, _mm256_loadu_ps(v + 8 * c)));
        }
        float *out = att + std::size_t(i) * dim + off;
        for (int c = 0; c < chunks; ++c) _mm256_storeu_ps(out + 8 * c, o[c]);
    }
}
}  // namespace detail

void linearSelfTest() {
    // Every projection kernel this CPU uses against the reference loop, bitwise,
    // over token counts that hit the full tiles and each leftover path.
    Net::Linear l;
    l.out = 68;
    l.in = 64;
    std::uint32_t state = 7;
    const auto next = [&state] { state = state * 1664525u + 1013904223u; return float(state >> 8) / float(1 << 24) - 0.5f; };
    l.w.resize(std::size_t(l.out) * l.in);
    for (float &w : l.w) w = next();
    l.b.resize(l.out);
    for (float &b : l.b) b = next();
    for (int n : {1, 2, 3, 5, 6, 7, 12, 13, 17})
        for (bool accumulate : {false, true}) {
            std::vector<float> x(std::size_t(n) * l.in);
            for (float &v : x) v = next() * 8;
            std::vector<float> want(std::size_t(n) * l.out), got;
            for (float &v : want) v = next();
            got = want;
            linearScalar(l, x.data(), n, want.data(), accumulate);
            linear(l, x.data(), n, got.data(), accumulate);
            if (std::memcmp(got.data(), want.data(), sizeof(float) * got.size()) != 0)
                throw std::runtime_error("heart1 linear selftest: vector projection differs from the reference loop");
        }
}

}  // namespace one_combat::heart1
