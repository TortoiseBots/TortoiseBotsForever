#pragma once

// Where a guild order's auction leg goes when no counter stands in reach:
// the order bot can be anywhere in the world, so the leg picks the nearest
// auctioneer of the house it buys from and travels there. Header-only and
// free of core types on purpose: exercised standalone in
// forever/tools/test_guild_order_auction_travel.cpp.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace TortoiseBots
{
namespace GuildOrders
{

// One auctioneer spawn the leg may travel to, tagged with the house it sells
// in (the core's house id: the same number AuctionHouseObject carries) so a
// bot only ever goes to a counter it can actually buy from. The faction group
// keeps a cross-faction auction house from flying a bot into a hostile city.
struct AuctioneerSpawn
{
    uint32_t mapId = 0;
    uint32_t houseId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float o = 0.0f;
    uint32_t factionGroupMask = 0; // FACTION_MASK_ALLIANCE / FACTION_MASK_HORDE bits; 0 = neutral
};

// The counter a bot without one in reach travels to: the nearest spawn of its
// house on the bot's own map, else the nearest of its house anywhere (a
// teleport carries it across the sea). Spawns of the opposite faction are
// never picked (their city guards would eat the bot); a neutral (goblin)
// counter stays open to both sides. nullopt when the house has no spawn.
inline std::optional<std::size_t> NearestAuctioneerSpawn(std::vector<AuctioneerSpawn> const& spawns,
    uint32_t botMapId, uint32_t houseId, uint32_t botFactionMask, float botX, float botY)
{
    std::optional<std::size_t> best;
    bool bestSameMap = false;
    float bestDistance = 0.0f;
    for (std::size_t i = 0; i < spawns.size(); ++i)
    {
        AuctioneerSpawn const& spawn = spawns[i];
        if (!houseId || spawn.houseId != houseId)
            continue;
        if (spawn.factionGroupMask && !(spawn.factionGroupMask & botFactionMask))
            continue;
        bool const sameMap = spawn.mapId == botMapId;
        if (best && bestSameMap && !sameMap)
            continue;
        float const dx = spawn.x - botX;
        float const dy = spawn.y - botY;
        float const distance = dx * dx + dy * dy;
        if (!best || (sameMap && !bestSameMap) || (sameMap == bestSameMap && distance < bestDistance))
        {
            best = i;
            bestSameMap = sameMap;
            bestDistance = distance;
        }
    }
    return best;
}

} // namespace GuildOrders
} // namespace TortoiseBots
