// The Classic Group Finder hooks (host/TbHostGroupFinder.cpp): player listings start the dungeon fill's timer, a search
// tops up the faction's bot-led listings, and an Apply or an invite to a bot-led group puts the player in it.
//
// The core calls the PlayerScript hooks from GuildHandler.cpp (listing, search, apply) and GroupHandler.cpp (an invite to
// a member who is already in a group). A bot-led listing is a silent listing around a crew of four free pool bots, posted
// through GroupFinderListings::PostBotListing; the core never shows it in its log or Discord feed.
#pragma once

namespace TortoiseBots
{
namespace groupfinder
{
// The WorldScript that keeps the bot-led listings current and the PlayerScript that answers the three hooks. Called from
// lfg::RegisterScripts (host/TbHostLfgFill.cpp); the engine-less build registers nothing (host/TbH3Off.cpp).
void RegisterScripts();
} // namespace groupfinder
} // namespace TortoiseBots
