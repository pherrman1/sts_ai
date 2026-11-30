// one_combat/card_cf_maps.cpp -- Card-counterfactual companion map export (exportCardCfMaps).
// Moved verbatim from apps/one_combat.cpp (Refactor G8, move-only split).

#include "one_combat/driver_shared.h"
#include "one_combat/one_combat_internal.h"

using namespace sts;

// ---------------------------------------------------------------------------
// CAUSAL LABELS: at each card reward, CRN-fork "take card i" vs "skip", play the
// next N fights with common random numbers, and label the card's ADVANTAGE =
// score(take) - score(skip). This measures the true causal effect of the card
// (not just "what losing decks look like"). One row per candidate card.
// ---------------------------------------------------------------------------
// Raw representation (no hand-crafted synergy features): deck as per-card-id
// counts d0..d(kNumCardIds-1) + the candidate card's id; the model (GBM) learns
// which (candidate, deck-card) combinations matter. Plus a few cheap scalars.
// (kNumCardIds / deckCountsCsv defined above featureRow for reuse by datagen.)

// Export one deterministic full-map graph per (seed, ascension, act) present
// in a card-counterfactual CSV.  The source CSV repeats the state once per
// available action; de-duplicating here keeps the companion graph table small.
// Each node stores its room id and a seven-bit mask of outgoing destination x
// coordinates.  Row/column are implicit in the fixed 15x7 layout.
void exportCardCfMaps(const std::string &inputPath, const std::string &outputPath) {
    std::ifstream in(inputPath);
    if (!in) throw std::runtime_error("cannot open card-CF CSV: " + inputPath);
    std::ofstream out(outputPath);
    if (!out) throw std::runtime_error("cannot create map CSV: " + outputPath);

    std::string line;
    if (!std::getline(in, line)) throw std::runtime_error("empty card-CF CSV: " + inputPath);
    std::stringstream header(line);
    std::vector<std::string> columns;
    std::string headerField;
    while (std::getline(header, headerField, ',')) columns.push_back(headerField);
    auto columnIndex = [&](const char *name) {
        auto it = std::find(columns.begin(), columns.end(), name);
        if (it == columns.end()) throw std::runtime_error("map source CSV missing column " + std::string(name));
        return static_cast<int>(it - columns.begin());
    };
    const int seedCol = columnIndex("seed");
    const int ascCol = columnIndex("ascension");
    const int actCol = columnIndex("act");
    const int lastNeededCol = std::max({seedCol, ascCol, actCol});

    out << "seed,ascension,act,burningEliteX,burningEliteY,burningEliteBuff";
    for (int i = 0; i < 15 * 7; ++i) out << ",room" << i;
    for (int i = 0; i < 15 * 7; ++i) out << ",edges" << i;
    out << '\n';

    std::set<std::tuple<std::uint64_t, int, int>> seen;
    std::size_t rows = 0;
    while (std::getline(in, line)) {
        std::stringstream ss(line);
        std::string field;
        std::uint64_t seed = 0;
        int ascension = 0, act = 0;
        for (int col = 0; col <= lastNeededCol; ++col) {
            if (!std::getline(ss, field, ',')) {
                throw std::runtime_error("short row in map source CSV");
            }
            if (col == seedCol) seed = std::stoull(field);
            else if (col == ascCol) ascension = std::stoi(field);
            else if (col == actCol) act = std::stoi(field);
        }
        if (!seen.emplace(seed, ascension, act).second) continue;

        Map map = act == 4 ? Map::act4Map() : Map::fromSeed(seed, ascension, act, true);
        out << seed << ',' << ascension << ',' << act << ','
            << map.burningEliteX << ',' << map.burningEliteY << ',' << map.burningEliteBuff;
        for (int y = 0; y < 15; ++y) for (int x = 0; x < 7; ++x) {
            out << ',' << static_cast<int>(map.getNode(x, y).room);
        }
        for (int y = 0; y < 15; ++y) for (int x = 0; x < 7; ++x) {
            const MapNode &node = map.getNode(x, y);
            int edgeMask = 0;
            for (int i = 0; i < node.edgeCount; ++i) edgeMask |= 1 << node.edges[i];
            out << ',' << edgeMask;
        }
        out << '\n';
        ++rows;
    }
    std::cout << "exported " << rows << " unique (seed, ascension, act) maps to "
              << outputPath << '\n';
}
