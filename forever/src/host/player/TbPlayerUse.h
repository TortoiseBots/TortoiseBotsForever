// TB's `.bot use [bot]` and the addon's `action use [bot]` (commands/Commander.cpp ExecuteUseOrder): the nearest
// usable game object to the requester is used by the best bot it may order, through the object task engine
// (host/run/TbRunTasks.cpp) that `.tb cmd use` already drives. The selection is TB's UseObjectPolicy
// (runtime/PlayerUseObjectPolicy.h), one object per candidate bot and the closest bot wins; a lock the bot cannot
// open is the task engine's refusal, so the next candidate is tried. World thread only.
#pragma once

#include <string>
#include <string_view>

class Player;

namespace TortoiseBots
{
namespace useorder
{
// False with the refusal code and message (no-bot, not-allowed, unavailable, no-object, unreachable, locked, ...);
// on success `usedBy` is the bot and `objectName` the object it started to use.
bool Start(Player* requester, std::string_view botArg, std::string& code, std::string& detail, std::string& usedBy,
    std::string& objectName);
} // namespace useorder
} // namespace TortoiseBots
