// `.bot armory [botName]`: the gear readiness snapshot of the bots the caller
// may order (claimed guild bots, the caller's autonomous alts in the guild,
// and the caller's party bots), as TBM:ARMORY rows plus one equipment strip
// per online bot. An offline claimed bot keeps its cached row and gets no
// strip. The addon's `armory` verb reaches the same handler through the player
// entry (host/TbAddonVerbs.cpp), so chat and addon answers never drift.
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
