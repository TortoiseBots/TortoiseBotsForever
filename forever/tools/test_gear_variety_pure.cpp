// Pure unit tests for forever/src/host/gear/TbGearVarietyPure.h.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_gear_variety_pure.cpp -o /tmp/test_gear_variety_pure && /tmp/test_gear_variety_pure
#include "forever/src/host/gear/TbGearVarietyPure.h"

#include <algorithm>
#include <cstdio>
#include <set>

namespace V = TortoiseBots::gear;

static int g_checks = 0;
static int g_failed = 0;

static void Check(bool ok, char const* name, int line)
{
    ++g_checks;
    if (ok)
        return;
    ++g_failed;
    std::printf("FAIL %s (line %d)\n", name, line);
}

#define CHECK(name, cond) Check((cond), (name), __LINE__)

// The FNV-1a 32 reference of the header, written out byte by byte.
static uint32_t ReferenceHash(uint64_t guid, uint8_t slot, uint32_t salt)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < 8; ++i)
    {
        h ^= static_cast<uint8_t>((guid >> (8 * i)) & 0xffu);
        h *= 16777619u;
    }
    h ^= slot;
    h *= 16777619u;
    for (int i = 0; i < 4; ++i)
    {
        h ^= static_cast<uint8_t>((salt >> (8 * i)) & 0xffu);
        h *= 16777619u;
    }
    return h;
}

static V::VarietyItem Item(uint32_t id, uint32_t score, uint16_t ilvl, uint8_t quality, bool inSet = false)
{
    return { id, score, ilvl, quality, inSet };
}

// Deterministic LCG for the simulation.
struct Lcg
{
    uint32_t state;
    uint32_t next() { state = state * 1664525u + 1013904223u; return state; }
    uint32_t below(uint32_t n) { return n ? next() % n : 0; }
};

int main()
{
    // --- Five rogues, one slot: the failing case this issue is about. Today every hire gets ranked[0]; the chooser
    // must spread five guids over the qualifying pieces.
    {
        std::vector<V::VarietyItem> const ranked = {
            Item(100, 100, 60, 3),
            Item(101, 98, 61, 3),
            Item(102, 95, 59, 3),
        };
        std::vector<std::size_t> const set = V::VarietyCandidateSet(ranked, V::kVarietyIlvlBand,
            V::kVarietyScorePercent, false);
        CHECK("three qualifying items", set.size() == 3);
        std::set<std::size_t> picks;
        for (uint64_t guid = 1001; guid <= 1005; ++guid)
        {
            V::VarietyBudget budget;
            picks.insert(V::ChooseVaried(ranked, set, guid, 4, 0, budget));
        }
        CHECK("five rogues get at least two different pieces", picks.size() >= 2);
    }

    // --- Hash: the header's hash is the reference FNV-1a over the same bytes, stable, and salt changes the pick.
    CHECK("hash(0,0,0) golden", V::VarietyHash(0, 0, 0) == ReferenceHash(0, 0, 0));
    CHECK("hash(1001,4,0) golden", V::VarietyHash(1001, 4, 0) == ReferenceHash(1001, 4, 0));
    CHECK("hash is stable", V::VarietyHash(1001, 4, 0) == V::VarietyHash(1001, 4, 0));
    CHECK("salt changes the hash", V::VarietyHash(1001, 4, 0) != V::VarietyHash(1001, 4, 1));

    // --- Candidate set: quality, item-level band and score all filter; the set is capped at three and never empty.
    {
        std::vector<V::VarietyItem> const ranked = {
            Item(200, 100, 60, 3),   // baseline
            Item(201, 95, 62, 3),    // in
            Item(202, 91, 60, 3),    // out: below 92% of 100
            Item(203, 99, 65, 3),    // out: five item levels above
            Item(204, 99, 60, 4),    // out: better quality
            Item(205, 99, 60, 3),    // in
            Item(206, 98, 61, 3),    // in, but the set is full
        };
        std::vector<std::size_t> const set = V::VarietyCandidateSet(ranked, 4, 92, false);
        CHECK("candidate set size 3", set.size() == 3);
        CHECK("candidate set members", set[0] == 0 && set[1] == 1 && set[2] == 5);
    }
    {
        std::vector<V::VarietyItem> const ranked = { Item(300, 0, 10, 1), Item(301, 0, 11, 1), Item(302, 0, 12, 1) };
        std::vector<std::size_t> const set = V::VarietyCandidateSet(ranked, 4, 92, false);
        CHECK("zero best -> baseline only", set.size() == 1 && set[0] == 0);
    }
    {
        std::vector<V::VarietyItem> const ranked = { Item(400, 100, 60, 3, true), Item(401, 99, 60, 3) };
        std::vector<std::size_t> const set = V::VarietyCandidateSet(ranked, 4, 92, true);
        CHECK("a set piece keeps its set bonus", set.size() == 1 && set[0] == 0);
    }
    {
        std::vector<V::VarietyItem> const ranked = { Item(500, 100, 60, 3), Item(501, 99, 60, 3, true) };
        std::vector<std::size_t> const set = V::VarietyCandidateSet(ranked, 4, 92, true);
        CHECK("another set's piece never comes in", set.size() == 1 && set[0] == 0);
    }
    CHECK("empty ranked -> empty set", V::VarietyCandidateSet({}, 4, 92, false).empty());

    // --- Guard: summed item level may move by at most one average item level; summed score stays inside 96%.
    {
        V::VarietyBudget budget;
        budget.ilvlDelta = 14;
        CHECK("14 + 3 breaks the item-level guard", !V::VarietyFits(budget, Item(1, 100, 60, 3), Item(2, 100, 63, 3)));
        CHECK("14 + 2 stays inside", V::VarietyFits(budget, Item(1, 100, 60, 3), Item(2, 100, 62, 3)));

        V::VarietyBudget score;
        score.baseScore = 900;
        score.pickScore = 850;
        CHECK("950 of 1000 is below 96%", !V::VarietyFits(score, Item(1, 100, 60, 3), Item(2, 100, 60, 3)));
        CHECK("960 of 1000 is 96%", V::VarietyFits(score, Item(1, 100, 60, 3), Item(2, 110, 60, 3)));
    }
    {
        std::vector<V::VarietyItem> const ranked = { Item(600, 100, 60, 3), Item(601, 100, 64, 3) };
        std::vector<std::size_t> const set = V::VarietyCandidateSet(ranked, 4, 92, false);
        CHECK("two members", set.size() == 2);
        V::VarietyBudget budget;
        budget.ilvlDelta = 16;   // already at the guard: a +4 pick would break it
        uint8_t slot = 0;
        while (V::VarietyHash(1001, slot, 0) % 2 == 0)
            ++slot;
        CHECK("a pick that breaks the guard falls back to the baseline",
              V::ChooseVaried(ranked, set, 1001, slot, 0, budget) == 0);
    }

    // --- Even average: 17 slots x 5 guids, the same ranked lists (twins today), each guid varies within the guards.
    {
        Lcg rng{ 20261126u };
        std::vector<std::vector<V::VarietyItem>> slots;
        for (uint8_t slot = 0; slot < 17; ++slot)
        {
            uint16_t const baseIlvl = static_cast<uint16_t>(58 + (slot % 4));
            uint32_t const baseScore = 100 + slot;
            std::vector<V::VarietyItem> ranked;
            ranked.push_back(Item(1000 + slot * 10, baseScore, baseIlvl, 3));
            for (uint32_t extra = 1; extra <= 3; ++extra)
            {
                int const drift = int(rng.below(9)) - 4;   // -4..+4 item levels
                uint16_t const ilvl = static_cast<uint16_t>(int(baseIlvl) + drift);
                uint32_t const score = baseScore - rng.below(baseScore * 8 / 100 + 1);   // within 8% of the best
                ranked.push_back(Item(1000 + slot * 10 + extra, score, ilvl, 3));
            }
            std::sort(ranked.begin(), ranked.end(), [](V::VarietyItem const& a, V::VarietyItem const& b) {
                if (a.score != b.score)
                    return a.score > b.score;
                return a.itemId < b.itemId;
            });
            slots.push_back(ranked);
        }

        std::vector<double> averages;
        for (uint64_t guid = 2001; guid <= 2005; ++guid)
        {
            V::VarietyBudget budget;
            uint32_t pickSum = 0;
            uint32_t baseSum = 0;
            uint32_t pickScore = 0;
            uint32_t baseScore = 0;
            for (uint8_t slot = 0; slot < 17; ++slot)
            {
                std::vector<V::VarietyItem> const& ranked = slots[slot];
                std::vector<std::size_t> const set = V::VarietyCandidateSet(ranked, V::kVarietyIlvlBand,
                    V::kVarietyScorePercent, false);
                std::size_t const pick = V::ChooseVaried(ranked, set, guid, slot, 0, budget);
                V::VarietyCommit(budget, ranked[0], ranked[pick]);
                pickSum += ranked[pick].itemLevel;
                baseSum += ranked[0].itemLevel;
                pickScore += ranked[pick].score;
                baseScore += ranked[0].score;
            }
            double const pickAvg = double(pickSum) / 17.0;
            double const baseAvg = double(baseSum) / 17.0;
            CHECK("average within one item level of the unvaried kit", (pickAvg - baseAvg) <= 1.0 && (baseAvg - pickAvg) <= 1.0);
            CHECK("summed score at least 96%", uint64_t(pickScore) * 100 >= uint64_t(baseScore) * V::kGuardScorePercent);
            averages.push_back(pickAvg);
        }
        double widest = 0.0;
        for (std::size_t i = 0; i < averages.size(); ++i)
            for (std::size_t j = i + 1; j < averages.size(); ++j)
            {
                double const diff = averages[i] > averages[j] ? averages[i] - averages[j] : averages[j] - averages[i];
                if (diff > widest)
                    widest = diff;
            }
        CHECK("twins end within two average item levels of each other", widest <= 2.0);
    }

    // --- Regear and the automatic pass decisions.
    CHECK("regear fills an empty slot", V::RegearReplaces(false, 0, 0, 100, 700));
    CHECK("regear keeps the worn pick", !V::RegearReplaces(true, 700, 90, 100, 700));
    CHECK("regear keeps better earned gear", !V::RegearReplaces(true, 701, 120, 100, 700));
    CHECK("regear replaces an obsolete piece", V::RegearReplaces(true, 702, 90, 100, 700));

    // --- Tier slots of one kind (two rings, two trinkets): an item the other slot placed is never a candidate, and a
    // slot whose table item went to the other slot starts from the best free alternative instead of the levelled kit.
    {
        std::vector<uint32_t> const placed;
        std::vector<uint32_t> const opts = V::TierSlotItems(800, placed, { 801, 802 });
        CHECK("a free table item leads its slot", opts.size() == 3 && opts[0] == 800 && opts[1] == 801 && opts[2] == 802);
    }
    {
        // FINGER1's row wears ring 800 and drew ring 801; FINGER2's row is ring 801 (the same piece).
        std::vector<uint32_t> const placed = { 801 };
        std::vector<uint32_t> const ring2 = V::TierSlotItems(801, placed, { 800, 802 });
        CHECK("the second ring never lists the first ring's pick", std::find(ring2.begin(), ring2.end(), 801) == ring2.end());
        CHECK("the second ring starts from the best free ring", ring2.size() == 2 && ring2[0] == 800);
        CHECK("the two rings hold two different pieces", ring2[0] != 801);
    }
    {
        // TRINKET1 took 810; TRINKET2's table row is 810 and only 811 is left free.
        std::vector<uint32_t> const placed = { 810 };
        std::vector<uint32_t> const trinket2 = V::TierSlotItems(810, placed, { 810, 811 });
        CHECK("the second trinket takes the free table trinket", trinket2.size() == 1 && trinket2[0] == 811);
    }
    {
        std::vector<uint32_t> const placed = { 820, 821 };
        CHECK("a slot whose table item and alternatives are placed keeps the levelled piece",
              V::TierSlotItems(820, placed, { 821 }).empty());
        CHECK("a table item is never repeated from the alternatives", V::TierSlotItems(830, {}, { 830 }) == std::vector<uint32_t>{ 830 });
    }

    // --- A tier slot wearing its table item: a normal pass keeps it, a regear redraws it, and a regear with no fresh
    // draw keeps it too.
    CHECK("a normal pass keeps the worn table item", V::TierSkipSlot(true, false, false));
    CHECK("a regear redraws the worn table item", !V::TierSkipSlot(true, true, true));
    CHECK("a regear without a fresh draw keeps the table item", V::TierSkipSlot(true, true, false));
    CHECK("a slot not wearing the table item always goes on", !V::TierSkipSlot(false, false, false) &&
        !V::TierSkipSlot(false, true, false));

    CHECK("autogear keeps a -9% piece", !V::AutoPassSwap(true, 100, 109));
    CHECK("autogear takes a +10% piece", V::AutoPassSwap(true, 100, 110));
    CHECK("autogear fills an empty slot", V::AutoPassSwap(false, 0, 1));
    CHECK("autogear leaves a zero for a zero", !V::AutoPassSwap(false, 0, 0));

    std::printf("test_gear_variety_pure: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
