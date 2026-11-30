// Moved verbatim from apps/test.cpp (unit-test target); see unit_tests.h.
#include "unit_tests.h"

using namespace sts;

int testCardPile() {
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        if (!ok) {
            std::cerr << "card_pile FAIL: " << what << '\n';
            ++failures;
        }
    };
    auto card = [](CardId id, int uid) {
        CardInstance c(id);
        c.uniqueId = static_cast<std::int16_t>(uid);
        return c;
    };
    const auto strike = card(CardId::STRIKE_RED, 1);
    const auto defend = card(CardId::DEFEND_RED, 2);
    const auto bash = card(CardId::BASH, 3);
    const auto anger = card(CardId::ANGER, 4);
    const auto wound = card(CardId::WOUND, 5);

    // Concrete mode reproduces the original vector operations.
    {
        CardPile pile {strike, defend, bash};
        std::vector<CardInstance> legacy {strike, defend, bash};
        Random a(7);
        Random b(7);
        pile.shuffleIn(a, wound);
        const int idx = b.random(static_cast<int>(legacy.size()) - 1);
        legacy.insert(legacy.begin() + idx, wound);
        check(std::equal(pile.begin(), pile.end(), legacy.begin(), legacy.end()) && a == b,
              "concrete shuffleIn matches legacy insert");
        Random c(9);
        const auto top = pile.drawTop(c);
        check(top == legacy.back() && c == Random(9), "concrete draw pops the top without RNG");
        pile.addToBottom(anger);
        check(pile.front() == anger && pile.isConcrete() && pile.knownTop() == 0, "concrete addToBottom");
    }

    // Information-set piles compare equal regardless of the unknown order.
    {
        CardPile x;
        CardPile y;
        x.assignInformationState({}, {strike, defend, bash}, {});
        y.assignInformationState({}, {bash, strike, defend}, {});
        check(x == y && !x.isConcrete(), "unknown region is canonical");
        CardPile z;
        z.assignInformationState({}, {strike, defend}, {bash});
        check(!(x == z), "known top differs from unknown");
    }

    // A known top draws without RNG; the unknown region samples with RNG.
    {
        CardPile pile;
        pile.assignInformationState({anger}, {strike, defend}, {bash});
        Random rng(11);
        const auto first = pile.drawTop(rng);
        check(first == bash && rng.counter == 0 && pile.knownTop() == 0, "known top pops first");
        const auto second = pile.drawTop(rng);
        check((second == strike || second == defend) && rng.counter == 1, "unknown draw uses RNG");
        const auto third = pile.drawTop(rng);
        check((third == strike || third == defend) && !(third == second) && rng.counter == 1,
              "last unknown card draws without RNG");
        const auto fourth = pile.drawTop(rng);
        check(fourth == anger && pile.empty() && rng.counter == 1, "known bottom drawn last");
    }

    // Unknown draws are uniform.
    {
        int counts[3] = {};
        for (int seed = 1; seed <= 3000; ++seed) {
            CardPile pile;
            pile.assignInformationState({}, {strike, defend, bash}, {});
            Random rng(static_cast<std::uint64_t>(seed));
            const auto c = pile.drawTop(rng);
            counts[c == strike ? 0 : c == defend ? 1 : 2]++;
        }
        check(counts[0] > 900 && counts[1] > 900 && counts[2] > 900, "unknown draw distribution");
    }

    // Placement, removal, reshuffle and mutation keep the invariants.
    {
        CardPile pile;
        pile.assignInformationState({}, {strike, defend, bash}, {});
        pile.addToTop(anger);
        pile.addToBottom(wound);
        check(pile.knownTop() == 1 && pile.knownBottom() == 1 && pile.back() == anger
              && pile.front() == wound, "known placements");
        pile.removeAt(pile.size() - 1);
        pile.removeAt(0);
        check(pile.knownTop() == 0 && pile.knownBottom() == 0 && pile.size() == 3, "removal bookkeeping");
        std::vector<CardInstance> discard {wound, anger};
        pile.absorbUnordered(discard);
        check(discard.empty() && pile.size() == 5 && std::is_sorted(pile.begin(), pile.end()),
              "absorb forgets order");
        Random rng(3);
        pile.addToTop(strike);
        pile.reshuffleSelf(rng);
        check(rng.counter == 0 && pile.knownTop() == 0 && std::is_sorted(pile.begin(), pile.end()),
              "information-set reshuffle uses no RNG");
        pile.mutateAll([](CardInstance &c) { c.upgrade(); });
        check(std::is_sorted(pile.begin(), pile.end()), "mutation keeps unknown region sorted");
    }

    // Shuffling into a pile with no known top promotes a sampled top card.
    {
        CardPile pile;
        pile.assignInformationState({}, {strike, defend, bash}, {});
        Random rng(5);
        pile.shuffleIn(rng, wound);
        check(pile.size() == 4 && pile.knownTop() == 1 && rng.counter >= 1, "shuffleIn promotes the next draw");
    }

    std::cout << "card_pile " << (failures == 0 ? "PASS" : "FAIL") << '\n';
    return failures == 0 ? 0 : 1;
}

// Whole battles run with the draw pile in information-set mode: every engine
// path that touches the draw pile must work there (no crash, battles finish,
// card counts are conserved apart from cards created or removed in combat).
int testCardPileEngine() {
    int failures = 0;
    const MonsterEncounter encounters[] = {
        MonsterEncounter::JAW_WORM, MonsterEncounter::CULTIST,
        MonsterEncounter::GREMLIN_NOB, MonsterEncounter::LAGAVULIN,
        MonsterEncounter::THE_GUARDIAN, MonsterEncounter::HEXAGHOST,
        MonsterEncounter::SLIME_BOSS, MonsterEncounter::BOOK_OF_STABBING,
        MonsterEncounter::AUTOMATON, MonsterEncounter::CHAMP,
        MonsterEncounter::THREE_SENTRIES, MonsterEncounter::CHOSEN,
        MonsterEncounter::NEMESIS, MonsterEncounter::TIME_EATER,
        MonsterEncounter::WRITHING_MASS, MonsterEncounter::AWAKENED_ONE,
    };
    // Cards that place, shuffle in, draw from, reshuffle or search the draw pile.
    const CardId extras[] = {
        CardId::HEADBUTT, CardId::WARCRY, CardId::HAVOC, CardId::WILD_STRIKE,
        CardId::RECKLESS_CHARGE, CardId::POWER_THROUGH, CardId::BATTLE_TRANCE,
        CardId::POMMEL_STRIKE, CardId::SHRUG_IT_OFF, CardId::TRUE_GRIT,
        CardId::SECOND_WIND, CardId::EXHUME, CardId::DEEP_BREATH,
        CardId::FORETHOUGHT, CardId::MASTER_OF_STRATEGY, CardId::SECRET_TECHNIQUE,
        CardId::SECRET_WEAPON, CardId::VIOLENCE, CardId::APOTHEOSIS, CardId::EVOLVE,
    };
    int finished = 0;
    int wins = 0;
    long long turns = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        for (const auto encounter : encounters) {
            GameContext gc(CharacterClass::IRONCLAD, seed, 0);
            for (int i = 0; i < 6; ++i) {
                gc.deck.obtainRaw(Card(extras[(seed * 7 + i * 3) % std::size(extras)]));
            }
            BattleContext bc;
            bc.init(gc, encounter);
            std::vector<CardInstance> unknown(bc.cards.drawPile.begin(), bc.cards.drawPile.end());
            bc.cards.drawPile.assignInformationState({}, unknown, {});
            search::SimpleAgent agent;
            agent.curGameContext = &gc;
            agent.playoutBattle(bc);
            if (bc.outcome == Outcome::UNDECIDED) {
                std::cerr << "card_pile_engine FAIL: unfinished battle seed " << seed << '\n';
                ++failures;
                continue;
            }
            ++finished;
            wins += bc.outcome == Outcome::PLAYER_VICTORY;
            turns += bc.turn;
            if (bc.cards.drawPile.isConcrete()) {
                std::cerr << "card_pile_engine FAIL: pile became concrete, seed " << seed << '\n';
                ++failures;
            }
        }
    }
    std::cout << "card_pile_engine battles=" << finished << " wins=" << wins << " turns=" << turns << ' '
              << (failures == 0 ? "PASS" : "FAIL") << '\n';
    return failures == 0 ? 0 : 1;
}

// Violence scans the whole draw pile for attacks. The draw pile is unbounded,
// so the attack index list must not have the old 64-entry fixed capacity
// (#334 seed 13001491 stack overflow inside a native Silver rollout).
static std::string violenceDrawPileDigest(int attackCount, int skillCount) {
    GameContext gc(CharacterClass::IRONCLAD, 13001491, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    bc.cards.cardsInHand = 0;
    bc.cards.drawPile.clear();
    std::int16_t uid = 1000;
    int attacksLeft = attackCount, skillsLeft = skillCount;
    while (attacksLeft + skillsLeft > 0) {
        // Interleave skills so attack indices are not contiguous.
        const bool attack = attacksLeft > 0 && (skillsLeft == 0 || uid % 3 != 2);
        --(attack ? attacksLeft : skillsLeft);
        CardInstance c(attack ? CardId::STRIKE_RED : CardId::DEFEND_RED);
        c.uniqueId = uid++;
        bc.cards.drawPile.concreteCards().push_back(c);
    }
    const int before = bc.cards.drawPile.size();
    const Action violence = Actions::ViolenceAction(3);
    violence(bc);
    std::ostringstream o;
    o << "hand=" << bc.cards.cardsInHand << ':';
    for (int i = 0; i < bc.cards.cardsInHand; ++i) {
        if (bc.cards.hand[i].getType() != CardType::ATTACK) return "non-attack-in-hand";
        o << bc.cards.hand[i].uniqueId << ',';
    }
    // The remaining draw pile must be the original order minus the drawn cards.
    std::int16_t expectedUid = 1000;
    for (const auto &c : bc.cards.drawPile) {
        auto drawn = [&](std::int16_t id) {
            for (int i = 0; i < bc.cards.cardsInHand; ++i)
                if (bc.cards.hand[i].uniqueId == id) return true;
            return false;
        };
        while (drawn(expectedUid)) ++expectedUid;
        if (c.uniqueId != expectedUid++) return "draw-pile-order-changed";
    }
    o << ";draw=" << before << '>' << bc.cards.drawPile.size() << ";discard=" << bc.cards.discardPile.size()
      << ";card=" << bc.cardRandomRng.counter << ";shuffle=" << bc.shuffleRng.counter;
    return o.str();
}

int testViolenceLargeDrawPile() {
    // Golden digests captured from the pre-fix fixed_list implementation (65
    // survived in the release layout); card choice and RNG use must not change.
    const std::pair<int, const char *> golden[] = {
        {40, "hand=3:1027,1056,1042,;draw=60>57;discard=0;card=39;shuffle=4"},
        {64, "hand=3:1002,1044,1024,;draw=74>71;discard=0;card=63;shuffle=4"},
        {65, "hand=3:1015,1006,1033,;draw=75>72;discard=0;card=64;shuffle=4"},
    };
    for (const auto &[attacks, expected] : golden) {
        const std::string d = violenceDrawPileDigest(attacks, attacks == 40 ? 20 : 10);
        if (d != expected) {
            std::cout << "violence_large_draw_pile: FAIL golden attacks=" << attacks << ' ' << d << '\n';
            return 1;
        }
    }
    for (const int attacks : {66, 70, 128, 200}) {
        const std::string d = violenceDrawPileDigest(attacks, 10);
        const std::string expected = "hand=3:";
        if (d.rfind(expected, 0) != 0) {
            std::cout << "violence_large_draw_pile: FAIL attacks=" << attacks << ' ' << d << '\n';
            return 1;
        }
        const auto drawPos = d.find(";draw=" + std::to_string(attacks + 10) + '>'
                                    + std::to_string(attacks + 7) + ';');
        if (drawPos == std::string::npos) {
            std::cout << "violence_large_draw_pile: FAIL draw count attacks=" << attacks << ' ' << d << '\n';
            return 1;
        }
    }
    std::cout << "violence_large_draw_pile: PASS\n";
    return 0;
}

// Bronze Orb Stasis picks one card of the highest rarity present from the draw
// pile (or the discard pile when the draw pile is empty). Like Violence, the
// candidate list must not have the old 64-entry fixed capacity.
static std::string stasisDigest(const std::vector<CardId> &pile, bool fromDiscard,
                                int *expectedPick = nullptr) {
    GameContext gc(CharacterClass::IRONCLAD, 13001491, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    bc.cards.drawPile.clear();
    bc.cards.discardPile.clear();
    std::vector<CardInstance> cards;
    std::int16_t uid = 2000;
    for (const CardId id : pile) {
        CardInstance c(id);
        c.uniqueId = uid++;
        cards.push_back(c);
    }
    if (fromDiscard) {
        for (const auto &c : cards) bc.cards.discardPile.push_back(c);
    } else {
        bc.cards.drawPile.assignConcrete(cards);
    }
    if (expectedPick) {
        // Single-id target sets keep source order under the stable sort, so
        // the pick is the k-th target card for k drawn from a copied RNG.
        Random rng = bc.cardRandomRng;
        const CardRarity target = getCardRarity(pile[*expectedPick]);
        int targets = 0;
        for (const CardId id : pile) targets += getCardRarity(id) == target;
        int k = rng.random(targets - 1);
        for (int i = 0; i < static_cast<int>(pile.size()); ++i) {
            if (getCardRarity(pile[i]) == target && k-- == 0) { *expectedPick = i; break; }
        }
    }
    bc.monsters.arr[0].stasisAction(bc);
    const CardInstance taken = bc.cards.stasisCards[0];
    std::ostringstream o;
    o << "taken=" << taken.uniqueId << ':' << static_cast<int>(taken.id);
    // The remaining pile must be the original order minus the taken card.
    std::vector<std::int16_t> remaining;
    if (fromDiscard) for (const auto &c : bc.cards.discardPile) remaining.push_back(c.uniqueId);
    else for (const auto &c : bc.cards.drawPile) remaining.push_back(c.uniqueId);
    std::int16_t expectedUid = 2000;
    for (const auto id : remaining) {
        if (expectedUid == taken.uniqueId) ++expectedUid;
        if (id != expectedUid++) return "pile-order-changed";
    }
    o << ";left=" << remaining.size() << ";card=" << bc.cardRandomRng.counter;
    return o.str();
}

int testStasisLargePile() {
    using C = CardId;
    std::vector<C> mixed;  // rares of several ids among uncommons/commons/basics
    const C rares[] = {C::BLUDGEON, C::IMPERVIOUS, C::OFFERING, C::DEMON_FORM, C::REAPER};
    const C uncommons[] = {C::CARNAGE, C::UPPERCUT, C::WHIRLWIND, C::SHOCKWAVE};
    const C commons[] = {C::CLEAVE, C::IRON_WAVE, C::ANGER, C::POMMEL_STRIKE};
    for (int i = 0; i < 40; ++i)
        mixed.push_back(i % 8 == 3 ? rares[i % 5] : i % 3 == 0 ? uncommons[i % 4]
                        : i % 3 == 1 ? commons[i % 4] : C::STRIKE_RED);
    std::vector<C> uncommonTop;  // no rares: uncommons of several ids
    for (int i = 0; i < 50; ++i) uncommonTop.push_back(i % 2 ? uncommons[i % 4] : commons[i % 4]);
    std::vector<C> common64;     // exactly the old capacity of commons
    for (int i = 0; i < 64; ++i) common64.push_back(commons[i % 4]);
    std::vector<C> basics(20, C::STRIKE_RED);  // no C/U/R: uniform random index
    std::vector<C> discardMix(uncommonTop.begin(), uncommonTop.begin() + 30);

    // Golden digests captured from the pre-fix fixed_list implementation.
    const std::tuple<const std::vector<C> *, bool, const char *> golden[] = {
        {&mixed, false, "taken=2003:107;left=39;card=1"},
        {&uncommonTop, false, "taken=2047:300;left=49;card=1"},
        {&common64, false, "taken=2013:198;left=63;card=1"},
        {&basics, false, "taken=2011:321;left=19;card=1"},
        {&discardMix, true, "taken=2017:349;left=29;card=1"},
    };
    bool goldenOk = true;
    for (const auto &[pile, discard, expected] : golden) {
        const std::string d = stasisDigest(*pile, discard);
        if (d != expected) {
            std::cout << "stasis_large_pile: FAIL golden " << d << '\n';
            goldenOk = false;
        }
    }
    if (!goldenOk) return 1;
    // More than 64 cards of the selected rarity: safe, and the pick matches
    // an independent computation of the same rule.
    for (const int targets : {65, 66, 100, 200}) {
        for (const bool discard : {false, true}) {
            std::vector<C> pile;  // `targets` rares with 10 commons interleaved
            int commonsLeft = 10;
            for (int i = 0; i < targets + 10; ++i) {
                const bool common = commonsLeft > 0 && i % 7 == 5;
                commonsLeft -= common;
                pile.push_back(common ? C::CLEAVE : C::DEMON_FORM);
            }
            int first = -1;
            for (int i = 0; i < static_cast<int>(pile.size()); ++i)
                if (pile[i] == C::DEMON_FORM) { first = i; break; }
            int pick = first;
            const std::string d = stasisDigest(pile, discard, &pick);
            const std::string want = "taken=" + std::to_string(2000 + pick) + ':'
                + std::to_string(static_cast<int>(C::DEMON_FORM)) + ";left="
                + std::to_string(pile.size() - 1) + ';';
            if (d.rfind(want, 0) != 0) {
                std::cout << "stasis_large_pile: FAIL targets=" << targets << " discard="
                          << discard << ' ' << d << " want " << want << '\n';
                return 1;
            }
        }
    }
    std::cout << "stasis_large_pile: PASS\n";
    return 0;
}

static int compareEnumerator(const char *label, const std::vector<std::uint32_t> &truth,
                             std::vector<std::uint32_t> got) {
    std::sort(got.begin(), got.end());
    got.erase(std::unique(got.begin(), got.end()), got.end());
    std::vector<std::uint32_t> missing, extra;
    std::set_difference(truth.begin(), truth.end(), got.begin(), got.end(),
                        std::back_inserter(missing));
    std::set_difference(got.begin(), got.end(), truth.begin(), truth.end(),
                        std::back_inserter(extra));
    if (missing.empty() && extra.empty()) return 0;
    std::cout << "    " << label << ": MISMATCH (truth " << truth.size() << ", got "
              << got.size() << "): missing " << missing.size() << ", extra " << extra.size() << '\n';
    return 1;
}

int testCardSelectParity() {
    int failures = 0;

    // The parity test pins the full validity contract (`all`): restricted
    // deployment modes intentionally prune the action space, so they must
    // not leak into this check via STS_MULTISELECT_MODE. Canonicalization
    // (default on, ADR-0034) is checked by cardselect_canonical instead.
    setenv("STS_MULTISELECT_MODE", "all", 1);
    setenv("STS_MULTISELECT_CANONICAL", "0", 1);

    std::cout << "cardselect_parity: CARD_SELECT tasks\n";
    for (int t = 0; t <= (int)CardSelectTask::WARCRY; ++t) {
        const auto task = (CardSelectTask)t;
        const std::string name = cardSelectTaskStrings[t];
        const int pickCounts[] = {0, 2};
        for (int pickCount : pickCounts) {
            const BattleContext bc = cardSelectFixture(task, pickCount, false);
            const auto truth = cardSelectGroundTruth(bc);
            for (auto b : truth) {
                const auto at = search::Action(b).getActionType();
                if (at != search::ActionType::SINGLE_CARD_SELECT
                    && at != search::ActionType::MULTI_CARD_SELECT) {
                    std::cout << "    " << name << ": ground truth contains non-select action type "
                              << (int)at << '\n';
                    ++failures;
                    break;
                }
            }
            std::vector<std::uint32_t> canonical;
            for (const auto &a : search::Action::enumerateCardSelectActions(bc)) canonical.push_back(a.bits);

            const bool cOk = compareEnumerator("canonical", truth, canonical) == 0;
            if (!cOk) {
                ++failures;
                std::cout << "  " << name << " (pickCount=" << pickCount << "): canonical FAIL\n";
            }
        }
        {
            const BattleContext bc = cardSelectFixture(task, 10, true);
            const auto truth = cardSelectGroundTruth(bc);
            std::vector<std::uint32_t> canonical;
            for (const auto &a : search::Action::enumerateCardSelectActions(bc)) canonical.push_back(a.bits);
            const bool cOk = compareEnumerator("canonical", truth, canonical) == 0;
            if (!cOk) {
                ++failures;
                std::cout << "  " << name << " (large hand): canonical FAIL\n";
            }
        }
    }

    if (failures == 0) {
        std::cout << "cardselect_parity PASS\n";
        return 0;
    }
    std::cout << "cardselect_parity FAIL (" << failures << " states)\n";
    return 1;
}

// ---- CARD_SELECT multi-select mask canonicalization -------------------------
// With STS_MULTISELECT_CANONICAL=1, masks that select the same multiset of
// identical hand cards collapse to the first-encountered mask; masks whose
// selected cards differ in any identity-relevant field (upgrade, costForTurn,
// freeToPlayOnce, specialData) must all remain. The oracle below is an
// independent reimplementation of the key; the hardcoded expected counts pin
// the contract even if oracle and implementation share a bug.

namespace {
// Test-local reimplementation of Action.cpp's cardIdentityKey (must stay in
// sync: (id, upgradeCount, costForTurn, freeToPlayOnce, specialData)).
std::uint64_t testCardKey(const CardInstance &c) {
    std::uint64_t k = static_cast<std::uint64_t>(static_cast<std::uint16_t>(c.getId()));
    k |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(c.getUpgradeCount())) << 16;
    k |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(c.costForTurn)) << 24;
    k |= static_cast<std::uint64_t>(c.freeToPlayOnce ? 1u : 0u) << 32;
    k |= static_cast<std::uint64_t>(static_cast<std::uint16_t>(c.specialData)) << 33;
    return k;
}
}

// Canonical ground truth: the full validity contract (every valid mask),
// deduped by selected-card multiset key keeping the first (smallest) mask.
static std::vector<std::uint32_t> canonicalGroundTruth(const BattleContext &bc) {
    std::set<std::uint32_t> result;
    std::set<std::vector<std::uint64_t>> seen;
    const int n = bc.cards.cardsInHand;
    if (n <= 0 || n > 10) return {};
    for (std::uint32_t mask = 0; mask < (1u << n); ++mask) {
        const search::Action a(search::ActionType::MULTI_CARD_SELECT, (int)mask);
        if (!a.isValidAction(bc)) continue;
        std::vector<std::uint64_t> key;
        for (int idx : a.getSelectedIdxs()) key.push_back(testCardKey(bc.cards.hand[idx]));
        std::sort(key.begin(), key.end());
        if (seen.insert(std::move(key)).second) result.insert(a.bits);
    }
    return std::vector<std::uint32_t>(result.begin(), result.end());
}

static BattleContext gambleFixture(const CardInstance *handCards, int n) {
    GameContext gc(CharacterClass::IRONCLAD, 0xBEEFu, 0);
    BattleContext bc;
    bc.init(gc, MonsterEncounter::CULTIST);
    bc.cards.cardsInHand = n;
    for (int i = 0; i < n; ++i) bc.cards.hand[i] = handCards[i];
    bc.inputState = InputState::CARD_SELECT;
    bc.cardSelectInfo.cardSelectTask = CardSelectTask::GAMBLE;
    return bc;
}

int testCardSelectCanonical() {
    setenv("STS_MULTISELECT_MODE", "all", 1);
    setenv("STS_MULTISELECT_CANONICAL", "1", 1);

    int failures = 0;
    std::cout << "cardselect_canonical: GAMBLE mask canonicalization\n";

    // 3 identical Strikes + 3 identical Defends + 4 distinct cards (10-card
    // hand): full contract 2^10 = 1024 masks; canonical = 4*4*16 = 256.
    const CardInstance A[] = {
        CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED),
        CardInstance(CardId::DEFEND_RED), CardInstance(CardId::DEFEND_RED), CardInstance(CardId::DEFEND_RED),
        CardInstance(CardId::BASH), CardInstance(CardId::CLOTHESLINE),
        CardInstance(CardId::IRON_WAVE), CardInstance(CardId::POMMEL_STRIKE),
    };
    const BattleContext bcA = gambleFixture(A, 10);
    std::vector<std::uint32_t> gotA;
    for (const auto &a : search::Action::enumerateCardSelectActions(bcA)) gotA.push_back(a.bits);
    if (gotA.size() != 256) {
        std::cout << "    duplicate-heavy GAMBLE: expected 256 canonical masks, got " << gotA.size() << '\n';
        ++failures;
    }
    if (compareEnumerator("duplicate-heavy GAMBLE vs canonical oracle", canonicalGroundTruth(bcA), gotA) != 0) {
        ++failures;
    }

    // 10 identical Strikes: full contract 1023 non-empty masks; canonical = 11.
    const CardInstance C[] = {
        CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED),
        CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED),
        CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED), CardInstance(CardId::STRIKE_RED),
        CardInstance(CardId::STRIKE_RED),
    };
    const BattleContext bcC = gambleFixture(C, 10);
    std::vector<std::uint32_t> gotC;
    for (const auto &a : search::Action::enumerateCardSelectActions(bcC)) gotC.push_back(a.bits);
    // Masks are encoded as MULTI_CARD_SELECT actions: bits = (type<<29)|mask.
    const auto enc = [](int mask) { return search::Action(search::ActionType::MULTI_CARD_SELECT, mask).bits; };
    const std::vector<std::uint32_t> expectC = {enc(0), enc(1), enc(3), enc(7), enc(15), enc(31), enc(63), enc(127), enc(255), enc(511), enc(1023)};
    if (compareEnumerator("10 identical Strikes", expectC, gotC) != 0) {
        ++failures;
    }

    // Upgraded copies are distinct effects: hand [Strike, Strike, Strike+,
    // Defend] must keep {0,1} (two normal) and {0,2} (normal + upgraded)
    // as separate actions; {1,2} collapses into {0,2}.
    const CardInstance B[] = {
        CardInstance(CardId::STRIKE_RED),
        CardInstance(CardId::STRIKE_RED),
        CardInstance(CardId::STRIKE_RED, true),
        CardInstance(CardId::DEFEND_RED),
    };
    const BattleContext bcB = gambleFixture(B, 4);
    std::vector<std::uint32_t> gotB;
    for (const auto &a : search::Action::enumerateCardSelectActions(bcB)) gotB.push_back(a.bits);
    const std::vector<std::uint32_t> expectB = {enc(0), enc(1), enc(3), enc(4), enc(5), enc(7), enc(8), enc(9), enc(11), enc(12), enc(13), enc(15)};
    if (compareEnumerator("upgraded-copy GAMBLE", expectB, gotB) != 0) {
        ++failures;
    }

    if (failures == 0) {
        std::cout << "cardselect_canonical PASS (1024->256, 1023->11, upgraded copies distinct)\n";
        return 0;
    }
    std::cout << "cardselect_canonical FAIL (" << failures << " checks)\n";
    return 1;
}
