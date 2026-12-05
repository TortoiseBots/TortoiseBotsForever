#pragma once

// The shared objective layer's movement gate (host/bg/TbBgObjective.cpp), core-free so the rule is testable on its own.
//
// A step normally walks only out of combat: the combat engine's chase owns the bot while it fights. A step that must move
// during a fight says so, and the layer then starts and keeps its walk through the fight; the engine's chase is held by
// `BgObjectiveWalkHolds` (host/bg/TbBgObjective.h) for as long as that walk is the bot's movement.

#include <cstdint>

#include "BgLimits.h"

namespace TortoiseBots
{
namespace bg
{

// Whether a step starts or keeps its walk this tick. `movesInCombat` is the step's promise that its walk outranks the
// combat engine's chase (a flag carrier running the enemy flag home, a defender returning a stolen flag).
inline constexpr bool BgStepWantsMove(bool atTarget, bool inCombat, bool movesInCombat, bool approachBanner, float distanceYd)
{
    return !atTarget && (!inCombat || movesInCombat) && (approachBanner || distanceYd > kAvObjectiveMoveYd);
}

// Whether the step's point is a new objective the layer must walk to: a point that moved no further than the walk's own
// reach is the same objective, and re-pathing to it every tick would throw away the route the bot is already on. A hold
// point is recomputed from the bot's own position each tick and a banner ask moves to the live banner, so both drift a few
// yards without the objective changing.
inline constexpr bool BgObjectiveMoved(float movedYd)
{
    return movedYd > kAvObjectiveMoveYd;
}

// Whether the layer ends the walk it launched to another point because this step takes no walk of its own. A step that keeps
// walking is never ended: its walk to the same point simply continues.
inline constexpr bool BgStepEndsOtherWalk(bool acted, bool routeRefused, bool walkActive, float walkToStepYd)
{
    return !acted && !routeRefused && walkActive && walkToStepYd > kAvObjectiveMoveYd;
}

} // namespace bg
} // namespace TortoiseBots
