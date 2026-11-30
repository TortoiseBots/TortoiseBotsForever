#pragma once

#include <cstdint>

// Pure policy for the organic auction-house seller lift: when a free bot holding sellable stock may be moved
// onto an auctioneer instead of walking there.
//
// Two bounds keep the lift local. The house must stand on the bot's own map: a cross-map house leaves the bot
// with no walk back to the errand it was doing. And the bot must already be on an auction-house trip or be
// standing within kAhSellerLiftNearbyYd of the house: a lift from farther away turns a quest trip into an
// auctioneer stop that then has to walk back.
//
// Data in, decision out, no server headers: the caller owns the map, travel-purpose and distance reads.
// Fail-closed.

namespace ai
{

inline constexpr float kAhSellerLiftNearbyYd = 300.0f;

inline bool AhSellerTeleportAllowed(std::uint32_t botMapId, std::uint32_t houseMapId,
    bool onAuctionTrip, float distanceToHouseYd)
{
    if (houseMapId != botMapId)
        return false;
    if (!onAuctionTrip && distanceToHouseYd > kAhSellerLiftNearbyYd)
        return false;
    return true;
}

} // namespace ai
