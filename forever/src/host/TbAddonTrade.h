// The `trade` addon verb and headless trade-window driver (TBF #134 piece P134-C):
// `trade [<bot>]` over the TBM addon channel (`TbAddonChannel.h`), plus helpers
// for `item <bot> trade` and `item <bot> give` during an open trade.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

class Item;
class Player;

namespace TortoiseBots
{
namespace trade
{
void RegisterAddonVerbsTrade();
bool HandleItemTrade(Player* requester, std::string_view botName);
bool PlaceItemInOpenTrade(Player* requester, Player* bot, Item* item, std::uint8_t bag, std::uint8_t slot);
// Opens the trade window with `bot`, or with the requester's selection when `bot` is null (TB's `.bot trade` and
// `action trade`). False with the refusal code and message; `openedWith` is the bot's name on success.
bool Request(Player* requester, Player* bot, std::string& code, std::string& detail, std::string& openedWith);
// Opens the window without an ownership check, for a caller that has already judged who may order the bot.
bool OpenWindow(Player* requester, Player* bot, std::string& code, std::string& detail);
// Puts `copper` on the bot's side of its open window with `requester`, through the core's trade-gold path.
// False with the refusal code and message when the window is gone or the bot does not carry the coins.
bool PlaceGold(Player* bot, Player* requester, std::uint64_t copper, std::string& code, std::string& detail);
} // namespace trade
} // namespace TortoiseBots
