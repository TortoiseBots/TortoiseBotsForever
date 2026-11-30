// The world-thread banker pass of the guild gold refund queue (TBF #155):
// repay unspent guild gold (any row holding it, including the cancelled stub a
// reassign leaves) through the host guild seam, and only when a guild banker
// is in reach or can be walked to, exactly like the order delivery.
#include "host/TbHostGuildOrderQueues.h"

#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostGuildOrderSupplyPure.h"

#include "GameObject.h"
#include "Log.h"
#include "MotionMaster.h"
#include "ObjectGuid.h"
#include "Player.h"

#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderRefundPolicy.h"

#include <algorithm>
#include <ctime>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>

namespace tbhost
{
namespace guild_orders
{
namespace
{
using namespace TortoiseBots::GuildOrders;

constexpr float kMaxVisitDistYd = 300.0f;
// A bot owing gold scans for a banker at this cadence, not on every manager
// pass: the scan walks the grid and the bot has all the time it needs.
constexpr uint64_t kBankerScanIntervalSec = 5;

std::unordered_map<uint32_t, uint64_t>& NextBankerScan()
{
    static std::unordered_map<uint32_t, uint64_t> next;
    return next;
}

void WalkTo(Player* bot, GameObject* go)
{
    bot->GetMotionMaster()->MovePoint(0, go->GetPositionX(), go->GetPositionY(), go->GetPositionZ());
}

void ApplyHeldGoldRefund(uint32_t botGuidLow, uint32_t moved)
{
    std::optional<OrderRecord> row = FindOrder(botGuidLow);
    if (!row || !moved)
        return;
    uint32_t const left = GuildGoldRefundRemaining(row->guildGoldHeld, moved);
    guild_order_supply::ApplyGuildGoldRefund(moved, row->guildGoldWithdrawn, row->guildGoldHeld);
    row->guildGoldHeld = left;
    if (row->cancelled && left == 0)
    {
        CancelOrder(botGuidLow);
        TC_LOG_INFO("tortoisebots", "[W9] refund stub repaid bot={} copper={}", botGuidLow, moved);
        return;
    }
    GiveOrder(*row);
    TC_LOG_INFO("tortoisebots", "[W9] refunded guild gold bot={} copper={} left={}", botGuidLow, moved, left);
}

RefundRun PayHeldGold(Player* bot, uint32_t guildId, uint32_t debtOwed, bool canRefundOrder,
    uint32_t orderHeld, uint32_t reservedHeld, ObjectGuid const& bankerGuid, uint32_t& outCopper,
    std::string* outFailReason)
{
    outCopper = 0;
    uint64_t const totalOwed = uint64_t(debtOwed) + orderHeld;
    uint32_t const cashAvailable = guild_order_supply::AvailableRefundCash(bot->GetMoney(), reservedHeld);
    uint32_t const repay = GuildGoldRefundAmount(
        uint32_t(std::min<uint64_t>(totalOwed, std::numeric_limits<uint32_t>::max())),
        cashAvailable);
    if (!repay)
        return RefundRun::Nothing;
    uint64_t const before = bot->GetMoney();
    std::string failReason;
    if (!tbhost::guild::DepositMoney(bot, bankerGuid, repay, &failReason))
    {
        if (outFailReason)
            *outFailReason = failReason.empty() ? "deposit-failed" : failReason;
        return RefundRun::Failed;
    }
    uint64_t const after = bot->GetMoney();
    if (before <= after)
    {
        if (outFailReason)
            *outFailReason = "core-refused";
        return RefundRun::Failed;
    }
    uint32_t const moved = uint32_t(std::min<uint64_t>(before - after, std::numeric_limits<uint32_t>::max()));
    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    uint32_t const debtPaid = debtOwed < moved ? debtOwed : moved;
    if (debtPaid > 0)
    {
        RecordGuildGoldRefunded(botGuidLow, guildId, debtPaid);
        TC_LOG_INFO("tortoisebots", "[W9] refunded guild gold ledger bot={} guild={} copper={}",
            botGuidLow, guildId, debtPaid);
    }
    uint32_t const orderPaid = moved - debtPaid;
    if (orderPaid > 0 && canRefundOrder)
        ApplyHeldGoldRefund(botGuidLow, orderPaid);
    outCopper = moved;
    return RefundRun::Paid;
}

} // namespace

RefundRun RunGuildBankRefundAt(Player* bot, GameObject* banker, uint32_t& outCopper,
    std::string* failReason)
{
    outCopper = 0;
    if (!bot || !banker || !bot->IsInWorld() || !bot->FindMap())
        return RefundRun::Nothing;
    if (!bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK))
        return RefundRun::Nothing;

    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    uint32_t const guildId = bot->GetGuildId();
    if (!guildId)
        return RefundRun::Nothing;

    std::optional<OrderRecord> order = FindOrder(botGuidLow);
    bool const noOrderGold = !order || order->guildGoldHeld == 0 || order->guildId != bot->GetGuildId();
    bool const canRefundOrder = !noOrderGold && CanRefundOrderHeldGold(botGuidLow);
    uint32_t const debtOwed = PendingGuildGoldRefund(botGuidLow, guildId);
    if (debtOwed == 0 && !canRefundOrder)
        return RefundRun::Nothing;
    uint32_t const reservedHeld = (!noOrderGold && !canRefundOrder) ? order->guildGoldHeld : 0;
    uint32_t const orderHeld = canRefundOrder ? order->guildGoldHeld : 0;
    return PayHeldGold(bot, guildId, debtOwed, canRefundOrder, orderHeld, reservedHeld,
        banker->GetGUID(), outCopper, failReason);
}

void TickGuildOrderQueues(Player* bot)
{
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
        return;
    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    uint32_t const guildId = bot->GetGuildId();
    if (!guildId)
        return;
    uint64_t const nowSec = static_cast<uint64_t>(std::time(nullptr));

    std::optional<OrderRecord> order = FindOrder(botGuidLow);
    bool const noOrderGold = !order || order->guildGoldHeld == 0 || order->guildId != bot->GetGuildId();
    bool const canRefundOrder = !noOrderGold && CanRefundOrderHeldGold(botGuidLow);
    uint32_t const debtOwed = PendingGuildGoldRefund(botGuidLow, guildId);
    if (debtOwed == 0 && !canRefundOrder)
        return;
    if (bot->isDead() || bot->IsInCombat())
        return;
    uint64_t& nextScan = NextBankerScan()[botGuidLow];
    if (nowSec < nextScan)
        return;
    nextScan = nowSec + kBankerScanIntervalSec;
    GameObject* banker = tbhost::guild::FindGuildBanker(bot, kMaxVisitDistYd);
    if (!banker)
        return;
    if (!bot->GetGameObjectIfCanInteractWith(banker->GetGUID(), GAMEOBJECT_TYPE_GUILD_BANK))
    {
        WalkTo(bot, banker);
        return;
    }
    uint32_t const reservedHeld = (!noOrderGold && !canRefundOrder) ? order->guildGoldHeld : 0;
    uint32_t const orderHeld = canRefundOrder ? order->guildGoldHeld : 0;
    uint32_t refunded = 0;
    PayHeldGold(bot, guildId, debtOwed, canRefundOrder, orderHeld, reservedHeld, banker->GetGUID(),
        refunded, nullptr);
}

void ForgetGuildOrderQueueSession(uint32_t botGuidLow)
{
    NextBankerScan().erase(botGuidLow);
}

} // namespace guild_orders
} // namespace tbhost
