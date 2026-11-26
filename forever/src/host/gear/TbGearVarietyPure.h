#pragma once

// Varied companion gear (issue #26): companions of one class and spec get different pieces of the same strength.
//
// Every path ranks the slots' candidates best first. `VarietyCandidateSet` narrows that list to items of the same
// quality, within a small item-level band and close enough in stat score; `ChooseVaried` picks one from the set by a
// stable hash of the bot (and, for `.bot regear`, a fresh salt). A per-bot budget keeps the summed item level within
// one average item level of the unvaried kit and the summed score within a few percent, so no hire is clearly weaker
// or stronger than its twin.
//
// Pure and core-free, so forever/tools/test_gear_variety_pure.cpp exercises it directly.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace TortoiseBots
{
namespace gear
{

inline constexpr std::size_t kVarietyMaxCandidates = 3;      // the best + up to 2 others
inline constexpr std::uint32_t kVarietyIlvlBand = 4;         // generated kit: |ilvl - best ilvl| <= 4
inline constexpr std::uint32_t kVarietyScorePercent = 92;    // generated kit: score >= 92% of the best
inline constexpr std::uint32_t kTierVarietyIlvlBand = 3;     // tier sets: |ilvl - table ilvl| <= 3
inline constexpr std::uint32_t kTierVarietyScorePercent = 95; // tier sets: score >= 95% of the table item
inline constexpr std::int32_t kGuardIlvlTotal = 16;          // |sum(pick ilvl) - sum(baseline ilvl)| <= 16 (= 1.0 avg over 16 slots)
inline constexpr std::uint32_t kGuardScorePercent = 96;      // sum(pick score) >= 96% of sum(baseline score)
inline constexpr std::uint32_t kAutoSwapPercent = 110;       // automatic pass: replace a worn piece only at >= +10%

struct VarietyItem
{
    std::uint32_t itemId;
    std::uint32_t score;
    std::uint16_t itemLevel;
    std::uint8_t quality;
    bool inItemSet;
};

// FNV-1a 32 over guid (8 bytes little endian), slot (1 byte), salt (4 bytes little endian). Never std::hash: the pick
// must be stable across builds (and across the three paths that use it), or a companion's kit would change on restart.
inline std::uint32_t VarietyHash(std::uint64_t guid, std::uint8_t slot, std::uint32_t salt)
{
    constexpr std::uint32_t kOffset = 2166136261u;
    constexpr std::uint32_t kPrime = 16777619u;
    std::uint32_t h = kOffset;
    auto mix = [&h](std::uint8_t byte) { h = (h ^ byte) * kPrime; };
    for (int i = 0; i < 8; ++i)
        mix(static_cast<std::uint8_t>((guid >> (8 * i)) & 0xffu));
    mix(slot);
    for (int i = 0; i < 4; ++i)
        mix(static_cast<std::uint8_t>((salt >> (8 * i)) & 0xffu));
    return h;
}

// Indexes into `ranked` (sorted best first; ranked[0] is the baseline) that form the candidate set: ranked[0] always,
// then in order every item with quality == ranked[0].quality, |ilvl - ranked[0].ilvl| <= ilvlBand and
// score*100 >= ranked[0].score*scorePercent, until kVarietyMaxCandidates. ranked[0].score == 0 -> {0} only.
// lockSets: when ranked[0].inItemSet the set is {0}; an item with inItemSet is never added.
inline std::vector<std::size_t> VarietyCandidateSet(std::vector<VarietyItem> const& ranked, std::uint32_t ilvlBand,
    std::uint32_t scorePercent, bool lockSets)
{
    std::vector<std::size_t> set;
    if (ranked.empty())
        return set;
    set.push_back(0);
    if (ranked[0].score == 0)
        return set;
    if (lockSets && ranked[0].inItemSet)
        return set;

    std::uint16_t const bestIlvl = ranked[0].itemLevel;
    for (std::size_t i = 1; i < ranked.size() && set.size() < kVarietyMaxCandidates; ++i)
    {
        VarietyItem const& c = ranked[i];
        if (lockSets && c.inItemSet)
            continue;
        if (c.quality != ranked[0].quality)
            continue;
        std::uint32_t const distance = c.itemLevel > bestIlvl ? c.itemLevel - bestIlvl : bestIlvl - c.itemLevel;
        if (distance > ilvlBand)
            continue;
        if (std::uint64_t(c.score) * 100 < std::uint64_t(ranked[0].score) * scorePercent)
            continue;
        set.push_back(i);
    }
    return set;
}

struct VarietyBudget
{
    std::int32_t ilvlDelta = 0;
    std::uint64_t baseScore = 0;
    std::uint64_t pickScore = 0;
};

// Would taking `pick` instead of `base` keep both guards?
inline bool VarietyFits(VarietyBudget const& b, VarietyItem const& base, VarietyItem const& pick)
{
    std::int64_t const delta = std::int64_t(b.ilvlDelta) + std::int64_t(pick.itemLevel) - std::int64_t(base.itemLevel);
    if (delta > kGuardIlvlTotal || delta < -kGuardIlvlTotal)
        return false;
    std::uint64_t const baseScore = b.baseScore + base.score;
    std::uint64_t const pickScore = b.pickScore + pick.score;
    return pickScore * 100 >= baseScore * kGuardScorePercent;
}

inline void VarietyCommit(VarietyBudget& b, VarietyItem const& base, VarietyItem const& picked)
{
    b.ilvlDelta += std::int32_t(picked.itemLevel) - std::int32_t(base.itemLevel);
    b.baseScore += base.score;
    b.pickScore += picked.score;
}

// The chosen index into ranked: set[VarietyHash(guid, slot, salt) % set.size()], or 0 when it does not fit the budget.
inline std::size_t ChooseVaried(std::vector<VarietyItem> const& ranked, std::vector<std::size_t> const& set,
    std::uint64_t guid, std::uint8_t slot, std::uint32_t salt, VarietyBudget const& b)
{
    if (ranked.empty() || set.size() < 2)
        return 0;
    std::size_t const pick = set[VarietyHash(guid, slot, salt) % set.size()];
    if (pick >= ranked.size() || pick == 0)
        return 0;
    if (!VarietyFits(b, ranked[0], ranked[pick]))
        return 0;
    return pick;
}

// Regear replacement: empty slot -> true; worn == pick -> false; worn score > set best score (earned/better gear)
// -> false; else true.
inline bool RegearReplaces(bool occupied, std::uint32_t wornEntry, std::uint32_t wornScore,
    std::uint32_t setBestScore, std::uint32_t pickEntry)
{
    if (!occupied)
        return true;
    if (wornEntry == pickEntry)
        return false;
    if (wornScore > setBestScore)
        return false;
    return true;
}

// `.bot regear`'s salt: the wall clock alone repeats within one second, and a GameMaster (exempt from the wait) can run
// two regears in a row, so a per-call sequence is mixed in. Two calls never draw the same picks.
inline std::uint32_t RegearSalt(std::uint32_t seconds, std::uint32_t sequence)
{
    return seconds ^ (sequence * 2654435769u);
}

// The tier pass's per-slot decision, taken after the slot's candidates are built. `items` holds the table item (or the
// best free alternative, when the table item went to the other ring/trinket slot) first and the alternatives behind it.
// A slot keeps the piece the draw lands back on, and a normal pass keeps the tier item it already wears; a `.bot
// regear` redraws that item from the alternatives. `index` names the piece the slot holds afterwards in both cases, so
// a kept alternative still reaches the caller's ring/trinket ledger and the guard.
struct TierSlotChoice
{
    bool keepWorn = false;   // true: the slot keeps `items[index]`; false: it takes `items[index]`
    std::size_t index = 0;
};

inline TierSlotChoice TierSlotPick(std::vector<VarietyItem> const& items, std::vector<std::size_t> const& set,
    std::uint64_t guid, std::uint8_t slot, std::uint32_t salt, VarietyBudget const& budget, std::uint32_t wornEntry,
    bool regear)
{
    if (items.empty())
        return { true, 0 };
    std::size_t const pick = ChooseVaried(items, set, guid, slot, salt, budget);
    if (wornEntry != 0)
    {
        if (items[pick].itemId == wornEntry)
            return { true, pick };
        if (!regear && items[0].itemId == wornEntry)
            return { true, 0 };
    }
    return { false, pick };
}

// The ids a tier slot may wear, best first: the slot's own table item unless another slot of its kind already placed
// it, then every alternative that is not placed. Rings and trinkets are two slots of one kind, so keeping a placed
// item here would let both slots take it (a unique-equipped refusal that leaves the levelled piece, or two identical
// rings). An empty list means the table item is on the other slot and nothing else is free.
inline std::vector<std::uint32_t> TierSlotItems(std::uint32_t tableId, std::vector<std::uint32_t> const& placed,
    std::vector<std::uint32_t> const& alternatives)
{
    auto const isPlaced = [&placed](std::uint32_t id) {
        return std::find(placed.begin(), placed.end(), id) != placed.end();
    };
    std::vector<std::uint32_t> out;
    out.reserve(alternatives.size() + 1);
    if (tableId != 0 && !isPlaced(tableId))
        out.push_back(tableId);
    for (std::uint32_t id : alternatives)
        if (id != tableId && !isPlaced(id))
            out.push_back(id);
    return out;
}

// Automatic pass (autogear, hire re-kit): empty -> cand > 0; else cand*100 >= current*kAutoSwapPercent. A zero-score
// candidate never replaces a worn piece that also scores zero.
inline bool AutoPassSwap(bool occupied, std::uint32_t currentScore, std::uint32_t candScore)
{
    if (candScore == 0)
        return false;
    if (!occupied)
        return true;
    return std::uint64_t(candScore) * 100 >= std::uint64_t(currentScore) * kAutoSwapPercent;
}

} // namespace gear
} // namespace TortoiseBots
