// `.bot armory [botName]`: the gear readiness snapshot of the caller's armory,
// as TBM:ARMORY rows plus one equipment strip per bot in the world: the
// claimed-roster snapshot (claimed guild bots and the caller's own alts) and
// the online bots the caller may order. An offline claimed bot keeps its row
// with the cached name and level and carries no equipment strip. The addon's
// `armory` verb reaches the same handler through the player entry
// (host/TbAddonVerbs.cpp), so chat and addon answers never drift.
#pragma once

#include <string_view>

class Player;

namespace TortoiseBots
{
namespace armory
{
bool HandleArmory(Player* player, std::string_view tail);
} // namespace armory
} // namespace TortoiseBots
