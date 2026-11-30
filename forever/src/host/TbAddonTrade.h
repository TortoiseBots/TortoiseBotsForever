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
// `action trade`). A non-zero `copper` also goes on the bot's side of the window. False with the refusal code and
// message; `openedWith` is the bot's name on success.
bool Request(Player* requester, Player* bot, std::string& code, std::string& detail, std::string& openedWith,
    std::uint64_t copper = 0);
} // namespace trade
} // namespace TortoiseBots
