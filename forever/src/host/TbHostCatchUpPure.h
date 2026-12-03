// The host's convenience catch-up: a bot bound to a master is teleported next to it when it is far away and out
// of sight (BotMgr::Think). Core-free, so forever/tools/test_host_catch_up.cpp compiles it with a bare g++.
//
// An open guild order is the player's own command (farm, deliver, buy) and owns the bot's walk until the row
// ends. Pulling the bot back to the master mid-trip undoes the trip: a grouped companion given a farm order was
// teleported home every 30 s, so its travel target never got closer and it never left the player. Only the
// same-map catch-up stands down; reuniting a bot with a master on another map still needs the host teleport.
#pragma once

namespace tbhost
{
namespace catchup
{

inline bool CatchUpMayPullBot(bool sameMap, bool hasOpenOrder)
{
    return !sameMap || !hasOpenOrder;
}

} // namespace catchup
} // namespace tbhost
