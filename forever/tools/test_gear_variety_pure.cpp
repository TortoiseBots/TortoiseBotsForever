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

    // --- A tier slot wearing its table item: a normal pass keeps it, and a regear redraws it from the alternatives.
    // The decision is taken after the draw (TierSlotPick), so a regear can never skip the slot before its candidates
    // exist. `items` holds the table item first; the slot's worn entry stays when the draw returns it.
    {
        std::vector<V::VarietyItem> const items = { Item(600, 100, 60, 3), Item(601, 98, 61, 3), Item(602, 96, 59, 3) };
        std::vector<std::size_t> const set = V::VarietyCandidateSet(items, V::kTierVarietyIlvlBand,
            V::kTierVarietyScorePercent, true);
        CHECK("the tier set is the table item and its alternatives", set.size() == 3);
        V::VarietyBudget budget;
        V::TierSlotChoice const normal = V::TierSlotPick(items, set, 1001, 11, 0, budget, 600, false);
        CHECK("a normal pass keeps the worn table item", normal.keepWorn && items[normal.index].itemId == 600);
        V::TierSlotChoice const redraw = V::TierSlotPick(items, set, 1001, 11, 1795701925, budget, 600, true);
        CHECK("a regear redraws the worn table item", !redraw.keepWorn && items[redraw.index].itemId != 600);
        V::TierSlotChoice const landed = V::TierSlotPick(items, set, 1001, 11, 2, budget, 601, true);
        CHECK("a worn piece the draw lands on stays", landed.keepWorn && items[landed.index].itemId == 601);
        V::TierSlotChoice const single = V::TierSlotPick({ Item(610, 100, 60, 3) }, { 0 }, 1001, 11, 1795701925,
            budget, 610, true);
        CHECK("a slot with one candidate never changes", single.keepWorn && single.index == 0);
        V::TierSlotChoice const empty = V::TierSlotPick(items, set, 1001, 11, 0, budget, 0, true);
        CHECK("an empty slot is dressed", !empty.keepWorn);
        CHECK("empty candidates keep the worn piece", V::TierSlotPick({}, {}, 1001, 11, 0, budget, 600, true).keepWorn);
    }

    // --- `.bot regear` on a hire's contract slots: the hire pass (salt 0) dresses the bot, then every regear draws
    // afresh. The kit is a tier-3 rogue's live rows: the slot's table item first, then the alternatives the tier offers.
    // Before the decision moved after the draw, every slot wearing its table item was skipped and a regear changed
    // nothing; the fixed salt sequence below changes at least one slot per regear, and the guard still bounds the picks.
    {
        struct TierSlot
        {
            std::uint8_t slot;
            std::vector<V::VarietyItem> items;
        };
        std::vector<TierSlot> const kit = {
            { 11, { Item(13098, 100, 63, 3), Item(13001, 99, 65, 3), Item(13178, 97, 61, 3) } },
            { 12, { Item(11815, 100, 60, 3), Item(12930, 98, 62, 3), Item(11810, 96, 58, 3) } },
            { 13, { Item(13965, 100, 63, 3), Item(13966, 99, 66, 3), Item(12931, 97, 61, 3) } },
            { 14, { Item(13340, 100, 63, 3), Item(13397, 99, 65, 3), Item(13386, 96, 61, 3) } },
            { 15, { Item(15806, 100, 61, 3) } },
        };
        std::vector<std::uint32_t> const salts = { 0, 1795701925, 1795701930, 1795701935, 1795701939 };
        for (std::uint64_t guid : { 62ull, 63ull })
        {
            std::vector<std::uint32_t> worn(kit.size(), 0);
            for (std::size_t pass = 0; pass < salts.size(); ++pass)
            {
                V::VarietyBudget budget;
                std::vector<std::uint32_t> next = worn;
                std::uint32_t changed = 0;
                std::uint32_t pickIlvl = 0, baseIlvl = 0, pickScore = 0, baseScore = 0;
                for (std::size_t i = 0; i < kit.size(); ++i)
                {
                    std::vector<std::size_t> const set = V::VarietyCandidateSet(kit[i].items,
                        V::kTierVarietyIlvlBand, V::kTierVarietyScorePercent, true);
                    V::TierSlotChoice const choice = V::TierSlotPick(kit[i].items, set, guid, kit[i].slot,
                        salts[pass], budget, worn[i], pass > 0);
                    V::VarietyItem const& held = kit[i].items[choice.index];
                    next[i] = held.itemId;
                    if (held.itemId != kit[i].items[0].itemId)
                    {
                        pickIlvl += held.itemLevel;
                        baseIlvl += kit[i].items[0].itemLevel;
                        pickScore += held.score;
                        baseScore += kit[i].items[0].score;
                        V::VarietyCommit(budget, kit[i].items[0], held);
                    }
                    if (next[i] != worn[i])
                        ++changed;
                }
                CHECK(pass == 0 ? "the hire pass dresses every contract slot" : "a regear changes at least one slot",
                    pass == 0 ? changed == kit.size() : changed > 0);
                CHECK("no contract slot is left empty",
                    std::all_of(next.begin(), next.end(), [](std::uint32_t id) { return id != 0; }));
                int const drift = int(pickIlvl) - int(baseIlvl);
                CHECK("the guard keeps the picked item levels within one average item level",
                    drift <= int(V::kGuardIlvlTotal) && drift >= -int(V::kGuardIlvlTotal));
                CHECK("the guard keeps the picked score within 96%",
                    std::uint64_t(pickScore) * 100 >= std::uint64_t(baseScore) * V::kGuardScorePercent);
                worn = next;
            }
        }
    }

    // --- The composition a hire's regear must make: the contract slots the set fills are drawn within the tier, the
    // levelled slots it cannot fill (no row for them, or an item the server's level rules refuse, as the live tier-3
    // rogue showed) are drawn from the levelled pool. With one candidate per contract slot and no levelled pass, a
    // regear of such a hire changed nothing at all; every regear below changes slots and the guard still holds.
    {
        struct KitSlot
        {
            std::uint8_t slot;
            std::vector<V::VarietyItem> items;
        };
        // The live tier-3 rogue: the tier offers one candidate in these four slots (a table item, or the table item of
        // the other ring/trinket slot), so the contract draw alone can never change them.
        std::vector<KitSlot> const contract = {
            { 11, { Item(13098, 79, 63, 3) } },
            { 12, { Item(11815, 24, 58, 3) } },
            { 13, { Item(13965, 0, 63, 3) } },
            { 14, { Item(13340, 100, 63, 3) } },
        };
        // The levelled slots the contract set does not fill: the generated pool with its own band and score.
        std::vector<KitSlot> const levelled = {
            { 0, { Item(5000, 100, 60, 3), Item(5001, 98, 62, 3), Item(5002, 96, 58, 3) } },
            { 2, { Item(5020, 100, 60, 3), Item(5021, 98, 62, 3), Item(5022, 96, 58, 3) } },
            { 4, { Item(5040, 100, 60, 3), Item(5041, 98, 62, 3), Item(5042, 96, 58, 3) } },
            { 5, { Item(5050, 100, 60, 3), Item(5051, 98, 62, 3), Item(5052, 96, 58, 3) } },
            { 6, { Item(5060, 100, 60, 3), Item(5061, 98, 62, 3), Item(5062, 96, 58, 3) } },
            { 7, { Item(5070, 100, 60, 3), Item(5071, 98, 62, 3), Item(5072, 96, 58, 3) } },
            { 9, { Item(5090, 100, 60, 3), Item(5091, 98, 62, 3), Item(5092, 96, 58, 3) } },
        };
        std::vector<std::uint32_t> const salts = { 0, 1795701925, 1795701930, 1795701935, 1795701939 };
        for (std::uint64_t guid : { 62ull, 63ull })
        {
            std::vector<std::uint32_t> worn(18, 0);
            for (std::size_t pass = 0; pass < salts.size(); ++pass)
            {
                bool const regear = pass > 0;
                V::VarietyBudget tierBudget;
                std::uint32_t changed = 0;
                for (KitSlot const& s : contract)
                {
                    std::vector<std::size_t> const set = V::VarietyCandidateSet(s.items, V::kTierVarietyIlvlBand,
                        V::kTierVarietyScorePercent, true);
                    V::TierSlotChoice const choice = V::TierSlotPick(s.items, set, guid, s.slot, salts[pass],
                        tierBudget, worn[s.slot], regear);
                    std::uint32_t const held = s.items[choice.index].itemId;
                    CHECK("a contract slot with one candidate keeps its piece", held == s.items[0].itemId);
                    if (worn[s.slot] != 0 && worn[s.slot] != held)
                        ++changed;
                    worn[s.slot] = held;
                }
                V::VarietyBudget levelledBudget;
                std::uint32_t pickIlvl = 0, baseIlvl = 0, pickScore = 0, baseScore = 0;
                for (KitSlot const& s : levelled)
                {
                    std::vector<std::size_t> const set = V::VarietyCandidateSet(s.items, V::kVarietyIlvlBand,
                        V::kVarietyScorePercent, false);
                    std::size_t const pick = V::ChooseVaried(s.items, set, guid, s.slot, salts[pass], levelledBudget);
                    V::VarietyItem const& cand = s.items[pick];
                    std::uint32_t wornScore = 0;
                    for (V::VarietyItem const& vi : s.items)
                        if (vi.itemId == worn[s.slot])
                            wornScore = vi.score;
                    if (regear && worn[s.slot] != 0 &&
                        !V::RegearReplaces(true, worn[s.slot], wornScore, s.items[0].score, cand.itemId))
                        continue;
                    if (worn[s.slot] != 0 && worn[s.slot] != cand.itemId)
                        ++changed;
                    worn[s.slot] = cand.itemId;
                    if (cand.itemId != s.items[0].itemId)
                    {
                        pickIlvl += cand.itemLevel;
                        baseIlvl += s.items[0].itemLevel;
                        pickScore += cand.score;
                        baseScore += s.items[0].score;
                        V::VarietyCommit(levelledBudget, s.items[0], cand);
                    }
                }
                CHECK(pass == 0 ? "the hire pass dresses the levelled slots" : "a regear redraws the levelled slots",
                    pass == 0 ? std::all_of(levelled.begin(), levelled.end(),
                                    [&worn](KitSlot const& s) { return worn[s.slot] != 0; })
                              : changed > 0);
                CHECK("no kit slot is left empty",
                    std::all_of(contract.begin(), contract.end(),
                        [&worn](KitSlot const& s) { return worn[s.slot] != 0; }) &&
                        std::all_of(levelled.begin(), levelled.end(),
                            [&worn](KitSlot const& s) { return worn[s.slot] != 0; }));
                int const drift = int(pickIlvl) - int(baseIlvl);
                CHECK("the levelled guard keeps the picked item levels within one average item level",
                    drift <= int(V::kGuardIlvlTotal) && drift >= -int(V::kGuardIlvlTotal));
                CHECK("the levelled guard keeps the picked score within 96%",
                    std::uint64_t(pickScore) * 100 >= std::uint64_t(baseScore) * V::kGuardScorePercent);
            }
        }
    }

    // --- A regear of the ring pair where one ring already wears an alternative and the draw lands back on it: the kept
    // piece stays out of the other ring's candidates, and the guard counts it against the table item.
    {
        std::vector<V::VarietyItem> const ring1 = { Item(900, 100, 60, 3), Item(901, 99, 63, 3), Item(902, 97, 59, 3) };
        std::vector<std::size_t> const set1 = V::VarietyCandidateSet(ring1, V::kTierVarietyIlvlBand,
            V::kTierVarietyScorePercent, true);
        V::VarietyBudget uncounted;
        uncounted.ilvlDelta = V::kGuardIlvlTotal - 3;
        std::vector<V::VarietyItem> const ring2 = { Item(910, 100, 60, 3), Item(911, 98, 62, 3) };
        CHECK("a +2 ring fits while the kept piece is uncounted", V::VarietyFits(uncounted, ring2[0], ring2[1]));

        V::VarietyBudget budget = uncounted;
        V::TierSlotChoice const choice = V::TierSlotPick(ring1, set1, 1001, 10, 2, budget, 901, true);
        CHECK("a ring keeps the alternative the draw lands on", choice.keepWorn && ring1[choice.index].itemId == 901);
        V::VarietyCommit(budget, ring1[0], ring1[choice.index]);
        CHECK("the kept alternative counts against the guard", budget.ilvlDelta == V::kGuardIlvlTotal);
        CHECK("a +2 ring no longer fits once the kept piece is counted", !V::VarietyFits(budget, ring2[0], ring2[1]));

        std::vector<std::uint32_t> const placed = { ring1[choice.index].itemId };
        std::vector<std::uint32_t> const ids = V::TierSlotItems(910, placed, { 901, 911 });
        CHECK("the kept ring is no candidate for the other ring",
            std::find(ids.begin(), ids.end(), 901) == ids.end() && ids.size() == 2 && ids[0] == 910);
    }

    // --- The regear salt: two calls in one second still differ, and the clock moves it.
    CHECK("two regears in one second draw differently", V::RegearSalt(1795701925, 1) != V::RegearSalt(1795701925, 2));
    CHECK("the regear salt follows the clock", V::RegearSalt(1795701925, 1) != V::RegearSalt(1795701926, 1));

    CHECK("autogear keeps a -9% piece", !V::AutoPassSwap(true, 100, 109));
    CHECK("autogear takes a +10% piece", V::AutoPassSwap(true, 100, 110));
    CHECK("autogear fills an empty slot", V::AutoPassSwap(false, 0, 1));
    CHECK("autogear leaves a zero for a zero", !V::AutoPassSwap(false, 0, 0));

    std::printf("test_gear_variety_pure: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
