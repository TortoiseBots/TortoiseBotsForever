// R2 (SPEC-tbf-303-av-and-random-bg.md): Alterac Valley tactics. One call a second per tracked bot inside a match, from
// host/bg/TbBgQueue.cpp's TickInside (after the death handling, before the leave decision): read the fifteen node states of the
// instance and the map's points (R1, host/bg/TbBgMapData.h), ask the pure policy (ai/playerbot/policy/bg/AvObjectivePolicy.h)
// for the bot's step, and let the shared objective layer (host/bg/TbBgObjective.h) walk it there and use a node banner.
//
// At TortoiseBots.Bg.Av.Tactics = 0 nothing here runs and the R1 behaviour stands (bots fill the map, fight and leave). A bound bot
// gets no step: its human commands it. World thread only.
#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace bg
{

// One second of the objective layer for one bot. Called only inside an Alterac Valley match; inert for any other map.
void TickAvTactics(Player* player, std::uint32_t now);

} // namespace bg
} // namespace TortoiseBots
