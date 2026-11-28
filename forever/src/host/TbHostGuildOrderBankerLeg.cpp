#include "host/TbHostGuildOrderBankerLeg.h"

#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrderSupplyPure.h"

#include "GameObject.h"
#include "MotionMaster.h"
#include "Player.h"

#include <mutex>
#include <string>
#include <unordered_map>

namespace tbhost
{
namespace guild_orders
{

namespace
{

struct BankerLeg
{
    uint32_t auctionId = 0;
    uint32_t plannedCost = 0;
    uint32_t failedTrips = 0;
    uint64_t walkStartedMs = 0;
};

std::mutex& LegMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<uint32_t, BankerLeg>& Legs()
{
    static std::unordered_map<uint32_t, BankerLeg> legs;
    return legs;
}

uint32_t WithdrawPlan(BankerLeg const& leg, uint32_t heldGuildGold, uint32_t capRemaining)
{
    return guild_order_supply::GuildGoldWithdrawPlan(leg.plannedCost, heldGuildGold, capRemaining);
}

void WalkTo(Player* bot, GameObject* banker)
{
    bot->GetMotionMaster()->MovePoint(0, banker->GetPositionX(), banker->GetPositionY(),
        banker->GetPositionZ());
}

// Count a trip that ended without gold and say whether the next one is still
// worth walking.
bool TripFailed(BankerLeg& leg, uint64_t nowMs)
{
    if (leg.failedTrips < UINT32_MAX)
        ++leg.failedTrips;
    leg.walkStartedMs = nowMs;
    return guild_order_supply::BankerTopUpGivesUp(leg.failedTrips);
}

// One tick of `leg`. Called with the leg mutex held, which also owns the map:
// the leg is stored back while walking and erased when it ends.
BankerLegTick Step(uint32_t botGuidLow, Player* bot, BankerLeg leg, uint32_t heldGuildGold,
    uint32_t capRemaining, uint64_t nowMs)
{
    BankerLegTick tick;
    tick.auctionId = leg.auctionId;

    uint32_t const wanted = WithdrawPlan(leg, heldGuildGold, capRemaining);
    if (!wanted)
    {
        // The row changed under the leg (funded elsewhere, cap closed): let
        // the buy go ahead instead of walking for copper it no longer needs.
        Legs().erase(botGuidLow);
        return tick;
    }

    GameObject* banker = tbhost::guild::FindGuildBanker(bot, kBankerLegSearchYd);
    bool const inReach = banker &&
        bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK);
    if (!inReach)
    {
        // A walk that outran its budget did not arrive: the banker is behind
        // geometry the bot cannot path to.
        if (!banker || guild_order_supply::BankerWalkOutOfTime(nowMs, leg.walkStartedMs))
        {
            if (TripFailed(leg, nowMs))
            {
                tick.result = BankerLegResult::GaveUp;
                tick.failedTrips = leg.failedTrips;
                Legs().erase(botGuidLow);
                return tick;
            }
        }
        if (banker)
            WalkTo(bot, banker);
        tick.failedTrips = leg.failedTrips;
        tick.result = BankerLegResult::Walking;
        Legs()[botGuidLow] = leg;
        return tick;
    }

    std::string failReason;
    uint32_t const moved = tbhost::guild::WithdrawMoney(bot, banker->GetGUID(), wanted, &failReason);
    if (moved)
    {
        tick.result = BankerLegResult::Withdrawn;
        tick.copper = moved;
        tick.bankerGuid = banker->GetGUID();
        Legs().erase(botGuidLow);
        return tick;
    }
    if (TripFailed(leg, nowMs))
    {
        tick.result = BankerLegResult::GaveUp;
        tick.failedTrips = leg.failedTrips;
        Legs().erase(botGuidLow);
        return tick;
    }
    tick.failedTrips = leg.failedTrips;
    tick.result = BankerLegResult::Walking;
    Legs()[botGuidLow] = leg;
    return tick;
}

} // namespace

bool HasBankerLeg(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return false;
    std::lock_guard<std::mutex> lock(LegMutex());
    return Legs().find(botGuidLow) != Legs().end();
}

uint32_t BankerLegAuctionId(uint32_t botGuidLow)
{
    std::lock_guard<std::mutex> lock(LegMutex());
    auto const it = Legs().find(botGuidLow);
    return it != Legs().end() ? it->second.auctionId : 0;
}

void ForgetBankerLeg(uint32_t botGuidLow)
{
    std::lock_guard<std::mutex> lock(LegMutex());
    Legs().erase(botGuidLow);
}

BankerLegTick StartBankerLeg(uint32_t botGuidLow, Player* bot, uint32_t auctionId,
    uint32_t plannedCost, uint32_t heldGuildGold, uint32_t capRemaining, uint64_t nowMs)
{
    if (!botGuidLow || !bot || !auctionId)
        return BankerLegTick{};

    std::lock_guard<std::mutex> lock(LegMutex());
    auto const it = Legs().find(botGuidLow);
    BankerLeg leg = (it != Legs().end() && it->second.auctionId == auctionId)
        ? it->second
        : BankerLeg{ auctionId, plannedCost, 0, nowMs };
    return Step(botGuidLow, bot, leg, heldGuildGold, capRemaining, nowMs);
}

BankerLegTick ResumeBankerLeg(uint32_t botGuidLow, Player* bot, uint32_t heldGuildGold,
    uint32_t capRemaining, uint64_t nowMs)
{
    if (!botGuidLow || !bot)
        return BankerLegTick{};

    std::lock_guard<std::mutex> lock(LegMutex());
    auto const it = Legs().find(botGuidLow);
    if (it == Legs().end())
        return BankerLegTick{};
    return Step(botGuidLow, bot, it->second, heldGuildGold, capRemaining, nowMs);
}

} // namespace guild_orders
} // namespace tbhost
