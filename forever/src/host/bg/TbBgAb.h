// BG4: Arathi Basin objective play. One call a second per tracked bot inside a match, from host/bg/TbBgQueue.cpp's TickInside
// (after the death handling, before the leave decision): read the five node states from the core's world states and the map's five
// node points, ask the pure policy (ai/playerbot/policy/bg/AbObjectivePolicy.h) for the bot's step, and let the shared objective
// layer (host/bg/TbBgObjective.h) walk it there and use the node's banner.
//
// A bound bot gets no step: its human commands it. World thread only.
#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace bg
{

// One second of the AB objective round for one bot. Called only inside an Arathi Basin match; inert for any other map.
void TickAbTactics(Player* player, std::uint32_t now);

// The role, objective, step why word and node the round last gave this bot, for `.tb bg status`. False when the round has no
// lane for it yet.
bool AbBotActivity(std::uint32_t guid, char const*& role, char const*& objective, char const*& why, std::int32_t& node);

} // namespace bg
} // namespace TortoiseBots
