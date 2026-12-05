// BG3: Warsong Gulch objective play. One call a second per tracked bot inside a match, from host/bg/TbBgQueue.cpp's TickInside
// (after the death handling, before the leave decision): read the two flag world states and the carrier positions from the match,
// ask the pure policy (ai/playerbot/policy/bg/WsgObjectivePolicy.h) for the bot's step, and let the shared objective layer
// (host/bg/TbBgObjective.h) walk it there and use a flag object when the step says so.
//
// A bound bot gets no step: its human commands it. World thread only.
#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace bg
{

// One second of the WSG objective round for one bot. Called only inside a Warsong Gulch match; inert for any other map.
void TickWsgTactics(Player* player, std::uint32_t now);

// The role, objective and step why word the round last gave this bot, for `.tb bg status`; WSG steps have no node. False when
// the round has no lane for it yet.
bool WsgBotActivity(std::uint32_t guid, char const*& role, char const*& objective, char const*& why, std::int32_t& node);

} // namespace bg
} // namespace TortoiseBots
