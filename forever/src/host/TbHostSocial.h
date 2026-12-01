#pragma once

// A bot's group release when its own master leaves the party. The slice's bot session does not carry the party packet to
// a trigger, so the host watches the membership it can see. The rule is pure in
// ai/playerbot/policy/world/FreeSocialPolicy.h (LeavesWithMaster).
//
// Threading: world thread only, from BotMgr::Update (the per-bot tick) and the logout forget hooks. The state is RAM only
// and holds no Player pointer across ticks.

#include "ObjectGuid.h"

class Player;

namespace tbhost
{
namespace social
{
// One pass for one bot with a master. Remembers the party and the master it had there; when that master is no longer a
// member, the bot leaves with him, unless it is a hire, a commanded bot or a dungeon crew.
void Tick(Player* bot);

// The bot left the world: its remembered party goes with it.
void ForgetBot(ObjectGuid guid);

} // namespace social
} // namespace tbhost
