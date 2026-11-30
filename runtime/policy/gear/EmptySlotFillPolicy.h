#pragma once

// Empty-slot backstop for the host gear pass. After the normal pass, a slot
// that is still empty takes the best candidate that passes the same hard
// gates the normal pass applies to that bot: required level, item-level cap,
// quality band, source provenance, no second copy in the paired ring/trinket
// slot, a real effect (novelty items do nothing when worn) and the core's own
// equip check. Stat weight and spec scoring are the soft preference and are
// relaxed here.
//
// Pure and core-free, so tools/test_gear_empty_slot_policy.cpp includes it
// directly.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace TortoiseBots
{
namespace gear
{

struct EmptySlotCandidate
{
    std::uint32_t itemId = 0;
    std::uint32_t itemLevel = 0;
    std::uint32_t requiredLevel = 0;
    std::uint32_t quality = 0;
    bool passesProvenance = true;  // the source gate, the blacklist and any seed provenance
    bool pairedDuplicate = false;  // the same entry is already worn in the paired ring/trinket slot
    bool equippable = false;       // the core's own equip check answered EQUIP_ERR_OK
    bool hasEffect = true;         // a stat, armor, weapon damage, resistance or item spell; novelty items have none
};

// Item level may sit at most this far above the bot's level: many rings, necks
// and trinkets require level 1-5 yet carry item level 30+, and the ranking
// below would otherwise hand them to a fresh bot.
inline constexpr std::uint32_t kEmptySlotItemLevelWindow = 10;

struct EmptySlotGates
{
    std::uint32_t botLevel = 0;
    std::uint32_t maxItemLevel = 0;
    std::uint32_t minQuality = 0;
    std::uint32_t maxQuality = 0;
};

// True when the candidate passes every hard gate for an empty slot.
inline bool EmptySlotAccepts(EmptySlotGates const& g, EmptySlotCandidate const& c)
{
    return c.requiredLevel <= g.botLevel
        && c.itemLevel <= g.maxItemLevel
        && c.itemLevel <= g.botLevel + kEmptySlotItemLevelWindow
        && c.quality >= g.minQuality
        && c.quality <= g.maxQuality
        && c.passesProvenance
        && !c.pairedDuplicate
        && c.equippable
        && c.hasEffect;
}

// Indices of the accepted candidates, best first: highest item level, then
// higher quality, then lowest item id. The order never depends on input order.
inline std::vector<std::size_t> RankEmptySlotCandidates(EmptySlotGates const& g,
    std::vector<EmptySlotCandidate> const& cands)
{
    std::vector<std::size_t> ranked;
    for (std::size_t i = 0; i < cands.size(); ++i)
        if (EmptySlotAccepts(g, cands[i]))
            ranked.push_back(i);
    std::sort(ranked.begin(), ranked.end(), [&cands](std::size_t a, std::size_t b)
    {
        EmptySlotCandidate const& x = cands[a];
        EmptySlotCandidate const& y = cands[b];
        if (x.itemLevel != y.itemLevel)
            return x.itemLevel > y.itemLevel;
        if (x.quality != y.quality)
            return x.quality > y.quality;
        return x.itemId < y.itemId;
    });
    return ranked;
}

} // namespace gear
} // namespace TortoiseBots
