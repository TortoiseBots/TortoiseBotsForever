#pragma once

// The free bot's group release when its own master leaves the party (TBF #606). TortoiseBots ran this from the
// `party command` row; the Forever slice's bot session does not carry that packet to a trigger, so the host watches the
// membership it can see. The rule is pure in ai/playerbot/policy/world/FreeSocialPolicy.h (LeavesWithMaster).
//
// Threading: world thread only, from BotMgr::Update (the per-bot tick) and the logout forget hooks. The state is RAM only
// and holds no Player pointer across ticks.

#include "ObjectGuid.h"

class Player;

namespace tbhost
{
namespace social
{
// One pass for one free pool bot. Remembers the party and the master it had there; when that master is no longer a
// member, the bot leaves with him, unless it is a hire, a commanded bot or a dungeon crew.
void Tick(Player* bot);

// The bot left the world: its remembered party goes with it.
void ForgetBot(ObjectGuid guid);

} // namespace social
} // namespace tbhost
