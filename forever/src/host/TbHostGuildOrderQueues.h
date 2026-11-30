#pragma once

// The guild gold refund queue (TBF #155): unspent guild gold an order still
// holds, including the stub a reassign leaves behind, is repaid to the guild
// bank at the next reachable banker. The deposit-only money seam keeps the
// guild from losing gold the order never spent; the rules themselves are the
// pure policy in runtime/GuildOrderRefundPolicy.h.
#include <cstdint>
#include <string>

class GameObject;
class Player;

namespace tbhost
{
namespace guild_orders
{

// World thread, from the bot manager's idle pass beside TickBotOrder: repay
// unspent guild gold at a guild banker in reach (walking to one within the
// order visit distance). A bot with nothing owed costs one store lookup.
void TickGuildOrderQueues(Player* bot);

enum class RefundRun : uint8_t
{
    Nothing, // nothing is owed for this bot and guild
    Paid,    // held guild gold moved into the bank; outCopper says how much
    Failed,  // something was owed and the deposit did not move it
};

// The same refund without the scan and the walk, for a bot already beside
// `banker` (the `gbank` word): pays every held-gold debt due now and returns
// what moved. `failReason` is set on Failed.
RefundRun RunGuildBankRefundAt(Player* bot, GameObject* banker, uint32_t& outCopper,
    std::string* failReason = nullptr);

// A bot left the world: its banker scan is forgotten, so a previous session
// never delays the next one.
void ForgetGuildOrderQueueSession(uint32_t botGuidLow);

} // namespace guild_orders
} // namespace tbhost
