#pragma once

// The offline auction-house seller on ForeverCore (TBF #304): a dedicated seller account stocks the neutral,
// alliance and horde houses from TB's item pool and price rules (runtime/policy/ah/AhBot*Policy.h) instead of
// lending a bot's inventory. Listings are real auctions in the core's own house objects, so they appear in the
// client's browse page, the bots' market scans and the players' buyouts exactly like a posted item; unsold ones
// are removed just before they expire (TB's early sweep), so the seller mailbox only ever holds sale notices,
// which are purged.
//
// The organic bot market (TbHostAhMarket.cpp) keeps running: the seller caps how many copies of one item it
// adds and prices beside the cheapest listing already in the house (TbHostAhBotPure.h). The core's own
// AuctionHouseBot is refused: while `AuctionHouseBot.Seller.Enabled` or `.Buyer.Enabled` is on, the seller
// logs once and does nothing.
//
// The buyer (TBF #358, `AiPlayerbot.AhBot.Buyer.Enabled`, off by default) buys players' listings out at TB's
// fair price with the same seller characters, and (TBF #622) bids on them when `Buyer.BidAgainstPlayers` or
// `Buyer.AlwaysBidMaxCalculatedPrice` is on; pool bots' listings are skipped unless `Buyer.IncludeBotListings = 1`.
// A listing is taken only while its poster and any bidder are offline, because the core hands their mail to a live
// mailbox before a settlement commits; the buyout's transaction and the bid's single auction-row statement are both
// confirmed by reading the database back (see TbHostAhBot.cpp).
//
// World thread only (WorldScript::OnBeforeMapsUpdate in TbScripts.cpp).

#include "ChatCommand.h"
#include "Define.h"

#include <cstdint>
#include <string>

class ChatHandler;

namespace tbhost
{
namespace ahbot
{

// On the ForeverCore build the seller is on by default (`AiPlayerbot.AhBot.Enabled`, shipped as 1); off is 0.
bool Enabled();

// True while the core's own AuctionHouseBot is configured to run.
bool CoreAhBotConfigured();

// One world tick. Cheap and inert while disabled or while the core AHBot is configured.
void Update(std::uint32_t diff);

// `.tb ahbot reload`: reads the `AiPlayerbot.AhBot.*` keys again, rebuilds the item pool and prices.
// Empty when it worked, else why not.
std::string Reload();

// `.tb ahbot empty`: remove every seller listing (a bidder is mailed his money back).
std::uint32_t Empty();

// `.tb ahbot update`: run the expiry sweep and one sell and buy cycle now.
void ForceUpdate();

// One line: enabled state, account, pool, per-house counts and targets, counters (including the buyer's).
std::string Status();

// `.tb ahbot status|reload|empty|update|help`.
bool HandleCommand(ChatHandler* handler, Trinity::ChatCommands::Tail args);

} // namespace ahbot
} // namespace tbhost
