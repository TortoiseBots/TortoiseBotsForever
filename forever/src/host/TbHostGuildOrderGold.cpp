// The bank-gold side of a guild order's auction purchase, kept apart from the
// auction provider so the record-failure path can be exercised with fakes: a
// withdrawal the core already committed must never be lost when the order row
// cannot record it.

#include "host/TbHostGuildOrders.h"
#include "host/TbHostGuild.h"

#include "Log.h"
#include "ObjectGuid.h"
#include "Player.h"

#include <cstdint>
#include <optional>
#include <string>

namespace tbhost
{
namespace guild_orders
{

namespace
{
using namespace TortoiseBots::GuildOrders;
}

bool NoteGuildGoldWithdrawn(uint32_t botGuidLow, Player* bot, ObjectGuid const& bankerGuid, uint32_t copper)
{
    if (!botGuidLow || !copper)
        return false;

    uint32_t guildId = bot ? bot->GetGuildId() : 0;
    bool recorded = false;
    if (std::optional<OrderRecord> row = FindOrder(botGuidLow))
    {
        guildId = row->guildId;
        row->guildGoldWithdrawn = (copper > UINT32_MAX - row->guildGoldWithdrawn)
            ? UINT32_MAX : row->guildGoldWithdrawn + copper;
        row->guildGoldHeld = (copper > UINT32_MAX - row->guildGoldHeld)
            ? UINT32_MAX : row->guildGoldHeld + copper;
        recorded = GiveOrder(*row);
        if (recorded)
        {
            ReserveGuildGoldForPurchase(botGuidLow);
            TC_LOG_INFO("tortoisebots", "[W9] order guild gold bot={} copper={} drawn={} held={}",
                botGuidLow, copper, row->guildGoldWithdrawn, row->guildGoldHeld);
            return true;
        }
    }

    // The transfer committed, the record did not. Put the guild's copper back
    // at the same banker; only if that also fails does it stay in the bot's
    // purse, and then the refund ledger carries it so the next banker visit
    // repays it. A row-less order (cancelled during the walk) takes the same
    // path.
    std::string reason;
    if (bot && tbhost::guild::DepositMoney(bot, bankerGuid, copper, &reason))
    {
        TC_LOG_WARN("tortoisebots", "[W9] unrecorded guild gold returned bot={} copper={}: {}",
            botGuidLow, copper, reason.empty() ? "order row write failed" : reason);
        return false;
    }
    if (guildId && ParkGuildGoldRefund(botGuidLow, guildId, copper))
    {
        TC_LOG_WARN("tortoisebots", "[W9] unrecorded guild gold parked bot={} guild={} copper={}",
            botGuidLow, guildId, copper);
        return false;
    }
    TC_LOG_ERROR("tortoisebots", "[W9] guild gold bot={} copper={} is unrecorded and could not be returned",
        botGuidLow, copper);
    return false;
}

} // namespace guild_orders
} // namespace tbhost
