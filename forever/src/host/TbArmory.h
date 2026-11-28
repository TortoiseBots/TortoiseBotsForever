// `.bot armory [botName]`: the gear readiness snapshot of the bots the caller
// may order (the set `.bot who` lists), as TBM:ARMORY rows plus one equipment
// strip per bot. TB's command (TortoiseBots/commands/Armory.cpp) reads the
// claimed-guild snapshot and the party bots; ForeverCore has no claimed store
// (ClaimLifecycle is a stub), so the caller's visible bots are the set. The
// addon's `armory` verb reaches the same handler through the player entry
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
