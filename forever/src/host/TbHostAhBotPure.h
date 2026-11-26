#pragma once

// Pure rules of the offline auction-house seller (TBF #304): which houses it fills, how it
// shares a house with the organic bot market, how a TB price becomes a ForeverCore listing price,
// and the guard against the core's own AuctionHouseBot. No core includes: the policy test
// tools/test_ahbot_seller_policy.cpp builds this header on its own.
//
// ForeverCore's AuctionHouseMgr maps its houses by id: 1 neutral, 2 alliance, 6 horde, 7 goblin
// (AuctionHouseMgr.cpp:388-437). The core's own AHBot fills 1, 2 and 6 the same way, so the seller
// does too; house 7 is left to nobody, as before.

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace tbhost
{
namespace ahbot
{

inline constexpr std::uint32_t kHouseNeutral = 1;
inline constexpr std::uint32_t kHouseAlliance = 2;
inline constexpr std::uint32_t kHouseHorde = 6;

// TB's EnabledHouseIds (runtime/AhBotService.cpp): AllowTwoSide.Interaction.Auction folds the
// faction houses into the neutral one, where every auctioneer then posts.
inline std::vector<std::uint32_t> EnabledHouses(bool twoSideAuction)
{
    if (twoSideAuction)
        return { kHouseNeutral };
    return { kHouseAlliance, kHouseHorde, kHouseNeutral };
}

enum class HouseFaction : std::uint8_t
{
    Neutral = 0,
    Alliance = 1,
    Horde = 2
};

inline HouseFaction FactionOfHouse(std::uint32_t houseId)
{
    if (houseId == kHouseAlliance)
        return HouseFaction::Alliance;
    if (houseId == kHouseHorde)
        return HouseFaction::Horde;
    return HouseFaction::Neutral;
}

// A seller character may own a listing in the faction house of its own faction and in the neutral
// house; the other faction's house would show a name its customers cannot trade with.
inline bool HouseTakesSeller(bool allianceSeller, std::uint32_t houseId)
{
    switch (FactionOfHouse(houseId))
    {
        case HouseFaction::Alliance: return allianceSeller;
        case HouseFaction::Horde:    return !allianceSeller;
        default:                     return true;
    }
}

// ---- sharing the house with the organic bot market ----
// The free bots keep posting their own loot (TbHostAhMarket.cpp) while the seller stocks the same
// houses. At most three seller listings of one item per house, and only one of them beside a
// player's or bot's listing of that item, so the seller fills gaps instead of flooding a page.
inline constexpr std::uint32_t kMaxSellerListingsPerItem = 3;
inline constexpr std::uint32_t kMaxSellerListingsBesideForeign = 1;

inline bool SellerMayListItem(std::uint32_t sellerListings, std::uint32_t foreignListings)
{
    if (sellerListings >= kMaxSellerListingsPerItem)
        return false;
    if (foreignListings > 0 && sellerListings >= kMaxSellerListingsBesideForeign)
        return false;
    return true;
}

// A seller unit price lives beside the bot listings, not far above them: capped at five times the
// cheapest foreign unit price of the same item, and never below the item's vendor sell price (a
// listing that pays less than a vendor is not a market offer). Zero means "ask the TB price".
inline constexpr std::uint64_t kForeignUnitPriceCeiling = 5;

inline std::uint64_t CoexistUnitPrice(std::uint64_t tbUnitPrice, std::uint64_t cheapestForeignUnitPrice,
    std::uint64_t vendorSellPrice)
{
    std::uint64_t const floor = std::max<std::uint64_t>(1, vendorSellPrice);
    std::uint64_t price = std::max(tbUnitPrice, floor);
    if (cheapestForeignUnitPrice == 0)
        return price;

    std::uint64_t const cap = cheapestForeignUnitPrice > std::numeric_limits<std::uint64_t>::max() / kForeignUnitPriceCeiling
        ? std::numeric_limits<std::uint64_t>::max()
        : cheapestForeignUnitPrice * kForeignUnitPriceCeiling;
    price = std::min(price, std::max(cap, floor));
    return std::max(price, floor);
}

// A commodity listing stores the price of one unit (AuctionPosting::IsCommodity and the core's
// PostCommodity path); TB prices the whole stack.
inline std::uint64_t UnitPriceFromTotal(std::uint64_t total, std::uint32_t count)
{
    if (count == 0)
        return std::max<std::uint64_t>(1, total);
    return std::max<std::uint64_t>(1, total / count);
}

// A sell job that cannot place one of its listings after this many random pool picks gives the
// cycle up: the pool has no candidate that passes the coexistence rule, and retrying would only
// burn the world tick.
inline constexpr std::uint32_t kPickAttemptsPerListing = 8;

inline bool PickAttemptsExhausted(std::uint32_t attempts)
{
    return attempts >= kPickAttemptsPerListing;
}

// The core's own AuctionHouseBot would compete for the same houses and item ids; the seller stays
// off while it is configured, and says so once.
inline bool CoreAhBotRuns(bool coreSellerEnabled, bool coreBuyerEnabled)
{
    return coreSellerEnabled || coreBuyerEnabled;
}

} // namespace ahbot
} // namespace tbhost
