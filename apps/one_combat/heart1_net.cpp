// heart1 network: weight loading, FixedVec memo, map DAG features, forward pass.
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
namespace {

struct Tensor { std::vector<int> shape; std::vector<float> data; };


void rmsNorm(const float *x, const std::vector<float> &w, float *y) {
    const int dim = int(w.size());
    float ss = 0;
    for (int i = 0; i < dim; ++i) ss += x[i] * x[i];
    const float inv = 1.0f / std::sqrt(ss / dim + kNormEps);
    for (int i = 0; i < dim; ++i) y[i] = x[i] * inv * w[i];
}

void addEmbedding(const Net::Embedding &e, int idx, float *out) {
    if (idx < 0 || idx >= e.rows) throw std::runtime_error("heart1: embedding index out of range");
    const float *row = e.w.data() + std::size_t(idx) * e.dim;
    for (int i = 0; i < e.dim; ++i) out[i] += row[i];
}

// Projected FixedVec rows (sinusoidal features, projection, bias) by weights
// and input bits. A row's projection does not depend on the other rows of its
// call, so adding the remembered row is the same addition linear() makes.
// Per thread and shared by every loaded net, whose row widths can differ (a
// width-64 student serving next to a width-256 teacher), so the index stores
// each row's float offset. Dropped whole when full.
struct FixedVecMemo {
    struct Key {
        std::uint64_t id;
        std::array<std::uint32_t, 4> bits;
        bool operator==(const Key &o) const { return id == o.id && bits == o.bits; }
    };
    struct Hash {
        std::size_t operator()(const Key &k) const {
            std::uint64_t h = k.id * 0x9E3779B97F4A7C15ull;
            for (auto b : k.bits) h = (h ^ b) * 0x100000001B3ull;
            return std::size_t(h ^ (h >> 29));
        }
    };
    static constexpr std::size_t kMaxFloats = std::size_t(1) << 20;
    std::unordered_map<Key, std::size_t, Hash> index;  // offset into rows
    std::vector<float> rows;
};
thread_local FixedVecMemo fixedVecMemo;

std::uint64_t newMemoId() {
    static std::atomic<std::uint64_t> next{1};
    return next++;
}

void sinusoids(const Net::FixedVec &f, const float *x, float *s) {
    const int half = int(f.invFreq.size()), dim = 2 * half;
    for (int k = 0; k < f.features; ++k)
        for (int j = 0; j < half; ++j) {
            const float a = x[k] * f.invFreq[j];
            s[std::size_t(k) * dim + j] = std::sin(a);
            s[std::size_t(k) * dim + half + j] = std::cos(a);
        }
}

// addFixedVecRows through the memo (weights with at most four features; off
// under STS_OOC_HEART1_SCALAR=1).
void addFixedVecRowsMemo(const Net::FixedVec &f, const float *x, int n, float *out) {
    auto &m = fixedVecMemo;
    const int dim = f.proj.out, sdim = 2 * int(f.invFreq.size());
    if (m.rows.size() + std::size_t(n) * dim > FixedVecMemo::kMaxFloats) { m.index.clear(); m.rows.clear(); }
    std::vector<std::size_t> offset(n);
    std::vector<int> missRows;
    for (int r = 0; r < n; ++r) {
        FixedVecMemo::Key key{f.memoId, {0, 0, 0, 0}};
        std::memcpy(key.bits.data(), x + std::size_t(r) * f.features, sizeof(float) * f.features);
        const auto [it, inserted] = m.index.emplace(key, m.rows.size());
        if (inserted) { m.rows.resize(m.rows.size() + dim); missRows.push_back(r); }
        offset[r] = it->second;
    }
    if (!missRows.empty()) {
        const std::size_t width = std::size_t(f.features) * sdim;
        std::vector<float> s(width * missRows.size()), proj(std::size_t(dim) * missRows.size());
        for (std::size_t i = 0; i < missRows.size(); ++i)
            sinusoids(f, x + std::size_t(missRows[i]) * f.features, s.data() + i * width);
        linear(f.proj, s.data(), int(missRows.size()), proj.data());
        for (std::size_t i = 0; i < missRows.size(); ++i)
            std::copy_n(proj.data() + i * dim, dim, m.rows.data() + offset[missRows[i]]);
    }
    for (int r = 0; r < n; ++r) {
        const float *v = m.rows.data() + offset[r];
        float *o = out + std::size_t(r) * dim;
        for (int d = 0; d < dim; ++d) o[d] = o[d] + v[d];
    }
}

// FixedVecEmbedding: sinusoidal features then a projection.
void addFixedVec(const Net::FixedVec &f, const float *x, float *out) {
    if (f.memoId && f.features <= 4 && useAvx()) return addFixedVecRowsMemo(f, x, 1, out);
    const int half = int(f.invFreq.size()), dim = 2 * half;
    std::vector<float> s(std::size_t(f.features) * dim);
    for (int k = 0; k < f.features; ++k)
        for (int j = 0; j < half; ++j) {
            const float a = x[k] * f.invFreq[j];
            s[std::size_t(k) * dim + j] = std::sin(a);
            s[std::size_t(k) * dim + half + j] = std::cos(a);
        }
    linear(f.proj, s.data(), 1, out, /*accumulate=*/true);
}

// addFixedVec for n consecutive rows (x: n x features) in one projection call:
// every row gets the same additions in the same order.
void addFixedVecRows(const Net::FixedVec &f, const float *x, int n, float *out) {
    if (n == 0) return;
    if (f.memoId && f.features <= 4 && useAvx()) return addFixedVecRowsMemo(f, x, n, out);
    const int half = int(f.invFreq.size()), dim = 2 * half;
    const std::size_t width = std::size_t(f.features) * dim;
    std::vector<float> s(width * n);
    for (int r = 0; r < n; ++r)
        for (int k = 0; k < f.features; ++k)
            for (int j = 0; j < half; ++j) {
                const float a = x[std::size_t(r) * f.features + k] * f.invFreq[j];
                s[r * width + std::size_t(k) * dim + j] = std::sin(a);
                s[r * width + std::size_t(k) * dim + half + j] = std::cos(a);
            }
    linear(f.proj, s.data(), n, out, /*accumulate=*/true);
}

struct DagFeatures {
    std::vector<int> minE, maxE, dR;
    std::vector<bool> reach;
    std::vector<int> destRooms;
    std::vector<std::array<int, 3>> optCone;
    std::vector<int> optBurn;
};

// map_dag_features.
DagFeatures mapDagFeatures(const Record &r) {
    const int n = int(r.mapXs.size());
    std::map<std::pair<int, int>, int> idx;
    for (int j = 0; j < n; ++j) idx.emplace(std::make_pair(r.mapXs[j], r.mapYs[j]), j);
    const auto find = [&](int x, int y) {
        const auto it = idx.find({x, y});
        return it == idx.end() ? -1 : it->second;
    };
    std::vector<std::vector<int>> succ(n);
    for (int j = 0; j < n; ++j)
        for (int e : r.mapPathXs[j]) {
            const int k = find(e, r.mapYs[j] + 1);
            if (e >= 0 && k >= 0) succ[j].push_back(k);
        }
    const int ELITE = static_cast<int>(Room::ELITE), REST = static_cast<int>(Room::REST);
    DagFeatures d;
    d.minE.assign(n, 0); d.maxE.assign(n, 0); d.dR.assign(n, kMapAggCap);
    std::vector<int> order(n);
    for (int j = 0; j < n; ++j) order[j] = j;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return -r.mapYs[a] < -r.mapYs[b]; });
    for (int j : order) {
        const int e = r.mapRooms[j] == ELITE ? 1 : 0;
        int mn = 0, mx = 0, dr = std::numeric_limits<int>::max();
        if (!succ[j].empty()) {
            mn = std::numeric_limits<int>::max(); mx = std::numeric_limits<int>::min();
            for (int k : succ[j]) { mn = std::min(mn, d.minE[k]); mx = std::max(mx, d.maxE[k]); dr = std::min(dr, d.dR[k]); }
        }
        d.minE[j] = e + mn;
        d.maxE[j] = e + mx;
        if (r.mapRooms[j] == REST) d.dR[j] = 0;
        else if (!succ[j].empty()) d.dR[j] = std::min(kMapAggCap, 1 + dr);
    }
    std::vector<bool> reachesBurn(n, false);
    const int bn = r.burningEliteX >= 0 ? find(r.burningEliteX, r.burningEliteY) : -1;
    if (bn >= 0)
        for (int j : order) {
            bool any = j == bn;
            for (int k : succ[j]) any = any || reachesBurn[k];
            reachesBurn[j] = any;
        }
    const int cur = find(r.mapX, r.mapY);
    std::vector<int> frontier;
    if (cur >= 0) frontier = succ[cur];
    else for (int j = 0; j < n; ++j) if (r.mapYs[j] == 0) frontier.push_back(j);
    for (int px : r.paths) {
        const int k = find(px, r.mapY + 1);
        if (k >= 0 && std::find(frontier.begin(), frontier.end(), k) == frontier.end()) frontier.push_back(k);
    }
    d.reach.assign(n, false);
    std::vector<int> stack = frontier;
    while (!stack.empty()) {
        const int j = stack.back();
        stack.pop_back();
        if (!d.reach[j]) {
            d.reach[j] = true;
            stack.insert(stack.end(), succ[j].begin(), succ[j].end());
        }
    }
    for (int px : r.paths) {
        const int k = find(px, r.mapY + 1);
        d.destRooms.push_back(k >= 0 ? r.mapRooms[k] : 0);
        if (k >= 0) {
            d.optCone.push_back({d.minE[k], d.maxE[k], d.dR[k]});
            d.optBurn.push_back(reachesBurn[k] ? 1 : 0);
        } else {
            d.optCone.push_back({0, 0, kMapAggCap});
            d.optBurn.push_back(0);
        }
    }
    return d;
}

}  // namespace

bool Net::load(const std::string &file, std::string *error) {
    forwardId_ = 0;
    const auto fail = [&](const std::string &why) {
        if (error) *error = why;
        return false;
    };
    std::ifstream in(file, std::ios::binary);
    if (!in) return fail("cannot open " + file);
    char magic[8];
    in.read(magic, 8);
    if (!in || std::memcmp(magic, "HEART1W\x01", 8) != 0) return fail("bad magic in " + file);
    std::uint32_t count = 0;
    in.read(reinterpret_cast<char *>(&count), 4);
    std::map<std::string, Tensor> tensors;
    for (std::uint32_t i = 0; in && i < count; ++i) {
        std::uint32_t len = 0, ndim = 0;
        in.read(reinterpret_cast<char *>(&len), 4);
        std::string name(len, '\0');
        in.read(name.data(), len);
        in.read(reinterpret_cast<char *>(&ndim), 4);
        Tensor t;
        std::size_t total = 1;
        for (std::uint32_t d = 0; d < ndim; ++d) {
            std::uint32_t dim = 0;
            in.read(reinterpret_cast<char *>(&dim), 4);
            t.shape.push_back(int(dim));
            total *= dim;
        }
        t.data.resize(total);
        in.read(reinterpret_cast<char *>(t.data.data()), std::streamsize(total * sizeof(float)));
        tensors.emplace(std::move(name), std::move(t));
    }
    if (!in) return fail("truncated weights file " + file);

    // Sizes come from the tensors (heart1: dim 256, hidden 1024, 4 layers). The
    // head count is not in a state dict: the export's meta.n_heads, else
    // silverbot's ModelHP default 8. meta.trim_map != 0: the network was trained
    // on records without the map rows below the current floor (see forward).
    const auto shapeOf = [&](const std::string &name) {
        const auto it = tensors.find(name);
        return it == tensors.end() ? std::vector<int>{} : it->second.shape;
    };
    const auto meta = [&](const std::string &name, float fallback) {
        const auto it = tensors.find(name);
        if (it == tensors.end()) return fallback;
        return it->second.data.size() == 1 ? it->second.data[0] : std::numeric_limits<float>::quiet_NaN();
    };
    const auto normShape = shapeOf("norm.w"), hiddenShape = shapeOf("layers.0.mlp.w1.weight");
    if (normShape.size() != 1 || hiddenShape.size() != 2) return fail("cannot read the network size from " + file);
    const int dim = normShape[0], hidden = hiddenShape[0];
    const float headsMeta = meta("meta.n_heads", 8.f), trimMeta = meta("meta.trim_map", 0.f);
    const int heads = int(headsMeta);
    int layers = 0;
    while (tensors.count("layers." + std::to_string(layers) + ".norm1.w")) ++layers;
    if (!(float(heads) == headsMeta) || heads < 1 || dim < 2 || dim % 2 != 0 || dim % heads != 0 || layers < 1
        || hidden < 1 || !(trimMeta == 0.f || trimMeta == 1.f))
        return fail("bad network size or meta tensors in " + file);
    dim_ = dim; heads_ = heads; hidden_ = hidden; trimMap_ = trimMeta != 0.f;

    std::string missing;
    const auto take = [&](const std::string &name, std::vector<int> shape) -> std::vector<float> {
        const auto it = tensors.find(name);
        if (it == tensors.end()) { missing += " " + name; return {}; }
        if (!shape.empty() && shape[0] < 0) shape[0] = it->second.shape.empty() ? 0 : it->second.shape[0];
        if (it->second.shape != shape) { missing += " shape:" + name; return {}; }
        return it->second.data;
    };
    const auto embedding = [&](const std::string &name) {
        Embedding e;
        e.w = take(name, {-1, dim});
        e.rows = int(e.w.size() / dim);
        e.dim = dim;
        return e;
    };
    const auto lin = [&](const std::string &prefix, int out, int inDim, bool bias) {
        Linear l;
        l.out = out; l.in = inDim;
        l.w = take(prefix + ".weight", {out, inDim});
        if (bias) l.b = take(prefix + ".bias", {out});
        return l;
    };
    const auto fixedVec = [&](const std::string &prefix, int features) {
        FixedVec f;
        f.features = features;
        f.invFreq = take(prefix + ".num_embed.inv_freq", {dim / 2});
        f.proj = lin(prefix + ".proj", dim, features * dim, true);
        f.memoId = newMemoId();
        return f;
    };
    const std::string O = "obs_embed.component_embeddings.";
    const std::string F = O + "fixed_obs.scalar_embedding.component_embeddings.";
    const std::string M = O + "map_nodes.element_embedding.component_embeddings.";
    const std::string C = "choice_embed.component_embeddings.";
    const std::string FX = C + "fixed.element_embedding.component_embeddings.";
    const std::string PA = C + "paths.element_embedding.component_embeddings.";
    card_ = embedding(O + "deck.element_embedding.component_embeddings.0.embedding.weight");
    upgrade_ = embedding(O + "deck.element_embedding.component_embeddings.1.weight");
    relic_ = embedding(O + "relics.element_embedding.embedding.weight");
    potion_ = embedding(O + "potions.element_embedding.embedding.weight");
    fixedObs_ = fixedVec(F + "fixed_observation", 5);
    boss_ = embedding(F + "boss.weight");
    ascension_ = embedding(F + "ascension.weight");
    keyRuby_ = embedding(F + "key_ruby.weight");
    keyEmerald_ = embedding(F + "key_emerald.weight");
    keySapphire_ = embedding(F + "key_sapphire.weight");
    screen_ = embedding(F + "screen_state.embedding.weight");
    mapRoom_ = embedding(M + "room.embedding.weight");
    isCurrent_ = embedding(M + "is_current.embedding.weight");
    pos_ = fixedVec(M + "pos", 2);
    pathXs_ = fixedVec(M + "path_xs", 3);
    rel_ = fixedVec(M + "rel", 2);
    reachable_ = embedding(M + "reachable.embedding.weight");
    agg_ = fixedVec(M + "agg", 3);
    burning_ = embedding(M + "burning.weight");
    obsPosition_ = embedding("obs_embed.position_embedding.weight");
    // The choice-side card/upgrade/relic/potion tables are the same modules
    // as the observation's (silverbot EmbedCache); the export checks that.
    selectScreen_ = embedding(C + "cards.element_embedding.component_embeddings.2.embedding.weight");
    fixedAction_ = embedding(FX + "action.embedding.weight");
    gold_ = fixedVec(FX + "gold", 1);
    info_ = embedding(FX + "info.embedding.weight");
    pathX_ = fixedVec(PA + "x", 1);
    pathRoom_ = embedding(PA + "room.embedding.weight");
    cone_ = fixedVec(PA + "cone", 3);
    reachesBurn_ = embedding(PA + "reaches_burn.weight");
    choicePosition_ = embedding("choice_embed.position_embedding.weight");
    extraInputs_ = tensors.count("x_act.weight") > 0;
    if (extraInputs_) {
        deckMisc_ = fixedVec("x_deck_misc", 1);
        relicCounter_ = fixedVec("x_relic_counter", 1);
        act_ = embedding("x_act.weight");
    }
    extraInputsV3_ = tensors.count("x3_deck.proj.weight") > 0;
    if (extraInputsV3_) deckAgg_ = fixedVec("x3_deck", kDeckAggCount);
    extraInputsV2_ = tensors.count("x2_run.proj.weight") > 0;
    if (extraInputsV2_) {
        runCounters_ = fixedVec("x2_run", kRunCounterCount);
        offerPrice_ = fixedVec("x2_price", 1);
        fought_ = embedding("x2_fought.weight");
    }
    blocks_.assign(layers, {});
    for (int i = 0; i < layers; ++i) {
        const std::string L = "layers." + std::to_string(i) + ".";
        auto &b = blocks_[i];
        b.norm1 = take(L + "norm1.w", {dim});
        b.norm2 = take(L + "norm2.w", {dim});
        b.inProj.out = 3 * dim; b.inProj.in = dim;
        b.inProj.w = take(L + "attn.in_proj_weight", {3 * dim, dim});
        b.inProj.b = take(L + "attn.in_proj_bias", {3 * dim});
        b.outProj = lin(L + "attn.out_proj", dim, dim, true);
        b.w1 = lin(L + "mlp.w1", hidden, dim, true);
        b.w2 = lin(L + "mlp.w2", dim, hidden, false);
        b.v = lin(L + "mlp.v", hidden, dim, false);
    }
    finalNorm_ = take("norm.w", {dim});
    valueNorm_ = take("value_head_norm.w", {dim});
    choiceLogits_ = lin("choice_logits", 1, dim, true);
    valueHead_ = lin("value_head", 1, dim, true);
    if (!missing.empty()) return fail("missing or misshaped tensors:" + missing);
    for (auto &b : blocks_) {
        b.inProjKV.out = 2 * dim; b.inProjKV.in = dim;
        b.inProjKV.w.assign(b.inProj.w.begin() + std::ptrdiff_t(dim) * dim, b.inProj.w.end());
        b.inProjKV.b.assign(b.inProj.b.begin() + dim, b.inProj.b.end());
    }
    constexpr int kCardCount = int(sizeof(cardStringIds) / sizeof(cardStringIds[0]));
    if (card_.rows != kCardCount || relic_.rows != kRelicInvalid + 1
        || screen_.rows != static_cast<int>(ScreenState::BATTLE) + 1)
        return fail("enum sizes differ from this engine");
    path_ = file;
    forwardId_ = newMemoId();
    return true;
}

// distill.py trim(): drop the map rows below the current floor (none before the
// first map node).
static Record trimmedMap(const Record &in) {
    Record r = in;
    r.mapXs.clear(); r.mapYs.clear(); r.mapRooms.clear(); r.mapPathXs.clear();
    for (std::size_t j = 0; j < in.mapYs.size(); ++j)
        if (in.mapYs[j] >= in.mapY) {
            r.mapXs.push_back(in.mapXs[j]);
            r.mapYs.push_back(in.mapYs[j]);
            r.mapRooms.push_back(in.mapRooms[j]);
            r.mapPathXs.push_back(in.mapPathXs[j]);
        }
    return r;
}

namespace {
// FNV-1a over every Record field (equality decides a hit; this only picks the slot).
std::uint64_t recordHash(const Record &r) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto mix = [&h](std::int64_t v) { h = (h ^ std::uint64_t(v)) * 0x100000001b3ull; };
    const auto ints = [&mix](const std::vector<int> &v) { mix(std::int64_t(v.size())); for (int x : v) mix(x); };
    ints(r.fixedObservation); ints(r.deckCards); ints(r.deckUpgrades); ints(r.deckMisc); mix(r.act);
    ints(r.relics); ints(r.relicCounters); ints(r.potions); ints(r.mapXs); ints(r.mapYs); ints(r.mapRooms);
    mix(std::int64_t(r.mapPathXs.size()));
    for (const auto &a : r.mapPathXs) for (int x : a) mix(x);
    mix(r.burningEliteX); mix(r.burningEliteY); mix(r.mapX); mix(r.mapY);
    ints(r.offeredCards); ints(r.offeredUpgrades); ints(r.offeredRelics); ints(r.offeredPotions);
    mix(std::int64_t(r.fixedActions.size()));
    for (const auto &f : r.fixedActions) { mix(f.action); mix(f.gold); mix(f.card); mix(f.relic); mix(f.info); mix(f.potion); }
    ints(r.paths); mix(r.screenState); mix(r.selectScreenType);
    ints(r.runCounters); ints(r.foughtEncounters); ints(r.offerPrices);
    return h;
}

// Recent outputs per thread, direct-mapped by record hash. A slot holds the
// whole record, so a hit is an equal input to the same net and pass.
struct ForwardMemo {
    struct Slot { std::uint64_t net = 0; bool logitsOnly = false; std::uint64_t hash = 0; Record record; Output out; };
    static constexpr std::size_t kSlots = 4096;
    std::vector<Slot> slots = std::vector<Slot>(kSlots);
};
thread_local ForwardMemo forwardMemo;
}  // namespace

Output Net::forward(const Record &record, bool logitsOnly, bool memo) const {
    const auto run = [&] {
        return trimMap_ && record.mapY >= 0 ? forwardRecord(trimmedMap(record), logitsOnly)
                                            : forwardRecord(record, logitsOnly);
    };
    if (!memo || !forwardId_) return run();
    const std::uint64_t h = recordHash(record);
    auto &slot = forwardMemo.slots[h % ForwardMemo::kSlots];
    if (slot.net == forwardId_ && slot.logitsOnly == logitsOnly && slot.hash == h && slot.record == record) return slot.out;
    Output out = run();
    slot.net = forwardId_; slot.logitsOnly = logitsOnly; slot.hash = h; slot.record = record; slot.out = out;
    return out;
}

Output Net::forwardRecord(const Record &r, bool logitsOnly) const {
    const int kDim = dim_, kHeads = heads_, kHeadDim = dim_ / heads_, kHidden = hidden_;
    const DagFeatures dag = mapDagFeatures(r);
    const int nDeck = int(r.deckCards.size()), nRelic = int(r.relics.size()), nPot = int(r.potions.size());
    const int nMap = int(r.mapXs.size());
    const int nObs = nDeck + nRelic + nPot + 1 + nMap;
    const int nChoice = r.choiceCount();
    const int n = nObs + nChoice;
    // Choice-less records still have a value (pooled observation tokens); callers that need logits check choiceCount.
    // Per-thread scratch, reused across calls: x starts zeroed, every other
    // buffer is written before it is read.
    thread_local struct { std::vector<float> x, xn, qkv, kv, att, h1, h2, scores, silu; } scratch;
    auto &x = scratch.x;
    x.assign(std::size_t(n) * kDim, 0.f);
    int t = 0;
    const auto row = [&](int i) { return x.data() + std::size_t(i) * kDim; };
    const auto position = [&](const Embedding &e, int key) { addEmbedding(e, key, row(t)); ++t; };

    // student_inputs.py clamps: misc and relic counters to [-1, 999], act to [0, 4];
    // the extra inputs are added after silverbot's token sum (position included).
    const auto clampInput = [](int v, int lo, int hi) { return float(std::min(std::max(v, lo), hi)); };
    for (int i = 0; i < nDeck; ++i) {
        addEmbedding(card_, r.deckCards[i], row(t));
        addEmbedding(upgrade_, r.deckUpgrades[i], row(t));
        if (extraInputs_) {
            addEmbedding(obsPosition_, 0, row(t));
            const float misc = clampInput(i < int(r.deckMisc.size()) ? r.deckMisc[i] : 0, -1, 999);
            addFixedVec(deckMisc_, &misc, row(t));
            ++t;
        } else {
            position(obsPosition_, 0);
        }
    }
    for (int i = 0; i < nRelic; ++i) {
        addEmbedding(relic_, r.relics[i], row(t));
        if (extraInputs_) {
            addEmbedding(obsPosition_, 1, row(t));
            const float counter = clampInput(i < int(r.relicCounters.size()) ? r.relicCounters[i] : 0, -1, 999);
            addFixedVec(relicCounter_, &counter, row(t));
            ++t;
        } else {
            position(obsPosition_, 1);
        }
    }
    for (int i = 0; i < nPot; ++i) { addEmbedding(potion_, r.potions[i], row(t)); position(obsPosition_, 2); }
    {
        const auto &fo = r.fixedObservation;
        const float scalars[5] = {float(fo[0]), float(fo[1]), float(fo[2]), float(fo[3]), float(fo[5])};
        addFixedVec(fixedObs_, scalars, row(t));
        addEmbedding(boss_, fo[4], row(t));
        addEmbedding(ascension_, fo[6], row(t));
        addEmbedding(keyRuby_, fo[7], row(t));
        addEmbedding(keyEmerald_, fo[8], row(t));
        addEmbedding(keySapphire_, fo[9], row(t));
        addEmbedding(screen_, r.screenState, row(t));
        if (extraInputs_) {
            addEmbedding(obsPosition_, 3, row(t));
            addEmbedding(act_, int(clampInput(r.act, 0, 4)), row(t));
        } else {
            addEmbedding(obsPosition_, 3, row(t));
        }
        if (extraInputsV2_) {
            // v2 (student_inputs.py --v2): run counters clamped to [-1, 999]; a record
            // without them (older captures) reads all -1. Fought encounters are summed.
            float run[kRunCounterCount];
            for (int k = 0; k < kRunCounterCount; ++k)
                run[k] = clampInput(k < int(r.runCounters.size()) ? r.runCounters[k] : -1, -1, 999);
            addFixedVec(runCounters_, run, row(t));
            const int nFought = std::min<int>(r.foughtEncounters.size(), kMaxFoughtEncounters);
            for (int i = 0; i < nFought; ++i) addEmbedding(fought_, r.foughtEncounters[i], row(t));
        }
        if (extraInputsV3_) {
            float agg[kDeckAggCount];
            deckAggregates(r, agg);
            addFixedVec(deckAgg_, agg, row(t));
        }
        ++t;
    }
    // Map tokens: the per-token additions of silverbot's order, one feature at a
    // time over all map rows so each projection runs batched.
    {
        const int m0 = t;
        std::vector<float> f2(std::size_t(nMap) * 2), f3(std::size_t(nMap) * 3);
        for (int j = 0; j < nMap; ++j) {
            float *out = row(m0 + j);
            addEmbedding(mapRoom_, r.mapRooms[j], out);
            addEmbedding(isCurrent_, r.mapXs[j] == r.mapX && r.mapYs[j] == r.mapY ? 1 : 0, out);
        }
        for (int j = 0; j < nMap; ++j) { f2[2 * j] = float(r.mapXs[j]); f2[2 * j + 1] = float(r.mapYs[j]); }
        addFixedVecRows(pos_, f2.data(), nMap, row(m0));
        for (int j = 0; j < nMap; ++j)
            for (int k = 0; k < 3; ++k) f3[3 * j + k] = float(r.mapPathXs[j][k]);
        addFixedVecRows(pathXs_, f3.data(), nMap, row(m0));
        for (int j = 0; j < nMap; ++j) { f2[2 * j] = float(r.mapXs[j] - r.mapX); f2[2 * j + 1] = float(r.mapYs[j] - r.mapY); }
        addFixedVecRows(rel_, f2.data(), nMap, row(m0));
        for (int j = 0; j < nMap; ++j) addEmbedding(reachable_, dag.reach[j] ? 1 : 0, row(m0 + j));
        // collate_fn divides in Python floats, then stores float32.
        for (int j = 0; j < nMap; ++j) {
            f3[3 * j] = float(double(dag.minE[j]) / kMapAggCap);
            f3[3 * j + 1] = float(double(dag.maxE[j]) / kMapAggCap);
            f3[3 * j + 2] = float(double(dag.dR[j]) / kMapAggCap);
        }
        addFixedVecRows(agg_, f3.data(), nMap, row(m0));
        for (int j = 0; j < nMap; ++j) {
            const bool burning = r.burningEliteX >= 0 && r.mapXs[j] == r.burningEliteX && r.mapYs[j] == r.burningEliteY;
            addEmbedding(burning_, burning ? 1 : 0, row(m0 + j));
            position(obsPosition_, 4);
        }
    }
    // v2 shop prices (clamped to [-1, 999]) on the tokens that have one (shop offers),
    // added after the token's position embedding like the other extra inputs.
    int priceIdx = 0;
    const auto price = [&] {
        if (!extraInputsV2_) return;
        const int i = priceIdx++;
        if (i >= int(r.offerPrices.size()) || r.offerPrices[i] < 0) return;
        const float p = clampInput(r.offerPrices[i], -1, 999);
        addFixedVec(offerPrice_, &p, row(t - 1));
    };
    for (std::size_t i = 0; i < r.offeredCards.size(); ++i) {
        addEmbedding(card_, r.offeredCards[i], row(t));
        addEmbedding(upgrade_, r.offeredUpgrades[i], row(t));
        addEmbedding(selectScreen_, r.selectScreenType, row(t));
        position(choicePosition_, 0);
        price();
    }
    for (int id : r.offeredRelics) { addEmbedding(relic_, id, row(t)); position(choicePosition_, 1); price(); }
    for (int id : r.offeredPotions) { addEmbedding(potion_, id, row(t)); position(choicePosition_, 2); price(); }
    for (const auto &f : r.fixedActions) {
        float *out = row(t);
        // PPO tokens (ids kFaDiscardPotion..kFaCount-1) beyond a shorter table read as
        // zero rows; any other out-of-range id stays fatal.
        if (f.action < fixedAction_.rows || f.action < kFaDiscardPotion || f.action >= kFaCount)
            addEmbedding(fixedAction_, f.action, out);
        const float gold = float(f.gold);
        addFixedVec(gold_, &gold, out);
        addEmbedding(card_, f.card, out);
        addEmbedding(relic_, f.relic, out);
        addEmbedding(info_, f.info, out);
        if (f.potion >= 0) addEmbedding(potion_, f.potion, out);
        position(choicePosition_, 3);
    }
    {
        const int p0 = t, nPath = int(r.paths.size());
        std::vector<float> px(nPath), cone(std::size_t(nPath) * 3);
        for (int i = 0; i < nPath; ++i) px[i] = float(r.paths[i]);
        addFixedVecRows(pathX_, px.data(), nPath, row(p0));
        for (int i = 0; i < nPath; ++i) addEmbedding(pathRoom_, dag.destRooms[i], row(p0 + i));
        // collate_fn divides the float32 tensor by MAP_AGG_CAP.
        for (int i = 0; i < nPath; ++i)
            for (int k = 0; k < 3; ++k) cone[3 * i + k] = float(dag.optCone[i][k]) / float(kMapAggCap);
        addFixedVecRows(cone_, cone.data(), nPath, row(p0));
        for (int i = 0; i < nPath; ++i) {
            addEmbedding(reachesBurn_, dag.optBurn[i], row(p0 + i));
            position(choicePosition_, 4);
        }
    }

    // Padding tokens are key-masked in silverbot, so attending over the valid
    // tokens alone gives the same outputs at every valid position.
    auto &xn = scratch.xn, &qkv = scratch.qkv, &att = scratch.att, &h1 = scratch.h1, &h2 = scratch.h2,
         &scores = scratch.scores, &kv = scratch.kv, &silu = scratch.silu;
    xn.resize(std::size_t(n) * kDim); qkv.resize(std::size_t(n) * 3 * kDim); att.resize(std::size_t(n) * kDim);
    h1.resize(std::size_t(n) * kHidden); h2.resize(std::size_t(n) * kHidden); scores.resize(n);
    const float scale = 1.0f / std::sqrt(float(kHeadDim));
    // STS_OOC_HEART1_SCALAR=1 keeps every reference loop below.
    const bool vectorized = useAvx(), attendAvx = vectorized && kHeadDim % 8 == 0 && kHeadDim <= 32;
    for (std::size_t bi = 0; bi < blocks_.size(); ++bi) {
        const auto &b = blocks_[bi];
        // Every row is computed independently after the keys and values, so the
        // last block can skip the rows no logit reads.
        const int q0 = logitsOnly && bi + 1 == blocks_.size() ? nObs : 0, nq = n - q0;
        for (int i = 0; i < n; ++i) rmsNorm(row(i), b.norm1, xn.data() + std::size_t(i) * kDim);
        if (q0 == 0) {
            linear(b.inProj, xn.data(), n, qkv.data());
        } else {
            // Rows before q0 are only keys and values: their query outputs are never read.
            linear(b.inProj, xn.data() + std::size_t(q0) * kDim, nq, qkv.data() + std::size_t(q0) * 3 * kDim);
            kv.resize(std::size_t(q0) * 2 * kDim);
            linear(b.inProjKV, xn.data(), q0, kv.data());
            for (int i = 0; i < q0; ++i)
                std::copy_n(kv.data() + std::size_t(i) * 2 * kDim, 2 * kDim, qkv.data() + std::size_t(i) * 3 * kDim + kDim);
        }
        if (attendAvx)
            for (int hd = 0; hd < kHeads; ++hd)
                attendHeadAvx(qkv.data(), n, q0, kDim, hd * kHeadDim, kHeadDim, scale, scores.data(), att.data());
        else for (int hd = 0; hd < kHeads; ++hd) {
            for (int i = q0; i < n; ++i) {
                const float *q = qkv.data() + std::size_t(i) * 3 * kDim + hd * kHeadDim;
                float mx = -std::numeric_limits<float>::infinity();
                for (int j = 0; j < n; ++j) {
                    const float *k = qkv.data() + std::size_t(j) * 3 * kDim + kDim + hd * kHeadDim;
                    scores[j] = dot(q, k, kHeadDim) * scale;
                    mx = std::max(mx, scores[j]);
                }
                float sum = 0;
                for (int j = 0; j < n; ++j) { scores[j] = std::exp(scores[j] - mx); sum += scores[j]; }
                float *o = att.data() + std::size_t(i) * kDim + hd * kHeadDim;
                std::fill(o, o + kHeadDim, 0.f);
                for (int j = 0; j < n; ++j) {
                    const float p = scores[j] / sum;
                    const float *v = qkv.data() + std::size_t(j) * 3 * kDim + 2 * kDim + hd * kHeadDim;
                    for (int d = 0; d < kHeadDim; ++d) o[d] += p * v[d];
                }
            }
        }
        const std::size_t o0 = std::size_t(q0) * kDim, h0 = std::size_t(q0) * kHidden;
        linear(b.outProj, att.data() + o0, nq, x.data() + o0, /*accumulate=*/true);
        for (int i = q0; i < n; ++i) rmsNorm(row(i), b.norm2, xn.data() + std::size_t(i) * kDim);
        linear(b.w1, xn.data() + o0, nq, h1.data() + h0);
        linear(b.v, xn.data() + o0, nq, h2.data() + h0);
        if (vectorized) {
            // The same SiLU, its exps taken in one pass.
            const std::size_t m = h1.size() - h0;
            silu.resize(m);
            for (std::size_t i = 0; i < m; ++i) silu[i] = -h1[h0 + i];
            expInPlace(silu.data(), int(m));
            for (std::size_t i = 0; i < m; ++i) h1[h0 + i] = h1[h0 + i] / (1.0f + silu[i]) * h2[h0 + i];
        } else {
            for (std::size_t i = h0; i < h1.size(); ++i) {
                const float a = h1[i];
                h1[i] = a / (1.0f + std::exp(-a)) * h2[i];
            }
        }
        linear(b.w2, h1.data() + h0, nq, x.data() + o0, /*accumulate=*/true);
    }

    Output out;
    out.logits.resize(nChoice);
    if (logitsOnly) {
        for (int c = 0; c < nChoice; ++c) {
            float *xc = xn.data() + std::size_t(nObs + c) * kDim;
            rmsNorm(row(nObs + c), finalNorm_, xc);
            out.logits[c] = dot(choiceLogits_.w.data(), xc, kDim) + choiceLogits_.b[0];
        }
        return out;
    }
    for (int i = 0; i < n; ++i) rmsNorm(row(i), finalNorm_, xn.data() + std::size_t(i) * kDim);
    for (int c = 0; c < nChoice; ++c)
        out.logits[c] = dot(choiceLogits_.w.data(), xn.data() + std::size_t(nObs + c) * kDim, kDim) + choiceLogits_.b[0];
    std::vector<float> pooled(kDim, 0.f), vn(kDim);
    for (int i = 0; i < n; ++i) {
        rmsNorm(xn.data() + std::size_t(i) * kDim, valueNorm_, vn.data());
        for (int d = 0; d < kDim; ++d) pooled[d] += vn[d];
    }
    for (int d = 0; d < kDim; ++d) pooled[d] /= float(n);
    out.value = dot(valueHead_.w.data(), pooled.data(), kDim) + valueHead_.b[0];
    out.pooled = std::move(pooled);
    return out;
}

void fixedVecMemoSelfTest() {
    if (!useAvx()) return;  // the memo is off without AVX
    // Two nets of different row width on one thread, calls interleaved with
    // repeated inputs: every memo row equals the unmemoized projection bitwise.
    const auto make = [](int out, unsigned seed) {
        Net::FixedVec f;
        f.features = 2;
        f.invFreq = {1.0f, 0.37f, 0.11f, 0.029f};
        f.proj.out = out;
        f.proj.in = f.features * 2 * int(f.invFreq.size());
        std::uint32_t state = seed;
        const auto next = [&state] { state = state * 1664525u + 1013904223u; return float(state >> 8) / float(1 << 24) - 0.5f; };
        f.proj.w.resize(std::size_t(f.proj.out) * f.proj.in);
        for (float &w : f.proj.w) w = next();
        f.proj.b.resize(f.proj.out);
        for (float &b : f.proj.b) b = next();
        f.memoId = newMemoId();
        return f;
    };
    const Net::FixedVec narrow = make(64, 1), wide = make(256, 2);
    fixedVecMemo = FixedVecMemo{};
    for (int call = 0; call < 40; ++call) {
        const Net::FixedVec &f = call % 3 == 1 ? wide : narrow;
        const int n = 1 + call % 5;
        std::vector<float> x(std::size_t(n) * f.features);
        for (std::size_t i = 0; i < x.size(); ++i) x[i] = float((call * 7 + int(i) * 3) % 11);
        std::vector<float> got(std::size_t(n) * f.proj.out, 0.25f), want = got;
        addFixedVecRows(f, x.data(), n, got.data());
        Net::FixedVec plain = f;
        plain.memoId = 0;
        addFixedVecRows(plain, x.data(), n, want.data());
        if (std::memcmp(got.data(), want.data(), sizeof(float) * got.size()) != 0)
            throw std::runtime_error("heart1 FixedVec memo selftest: mixed-width rows differ from the plain projection");
    }
    fixedVecMemo = FixedVecMemo{};
}

}  // namespace one_combat::heart1
