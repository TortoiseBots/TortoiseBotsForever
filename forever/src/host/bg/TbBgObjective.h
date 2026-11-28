// R2 (SPEC-tbf-303-av-and-random-bg.md): the shared battleground objective layer. BG3 reuses it; Alterac Valley is its first
// caller (host/bg/TbBgAv.cpp). One step, once a second: the bot's leash key is the objective point, the bot walks to the point
// when it is farther than kAvObjectiveMoveYd, and it uses the banner of a node it has come within kAvClickYd of.
//
// World thread only. The click is `tbhost::UseGameObject` (the core's own game object use handler, which runs the banner's
// gossip hook), never a spell or a hand-built click. Movement is a path this layer computes with the core's path search and
// launches itself, only when that search found a complete route on the terrain: a point move would fall back to a direct line
// through whatever stands between the bot and an unreachable target. The walk never starts in combat (the engine's own fight
// movement is not overridden), a bot already following its objective walk is not re-pathed every second, and it takes up its
// next point when that walk ends or another layer's point walk takes over.
#pragma once

#include <cstdint>

#include "ai/playerbot/policy/bg/BgLimits.h"
#include "host/bg/TbBgMapData.h"

class GameObject;
class Player;

namespace TortoiseBots
{
namespace bg
{

struct BgObjectiveResult
{
    bool acted = false;
    bool atNode = false;              // bot is within click reach of the objective point or live banner
    bool clickSent = false;           // tbhost::UseGameObject succeeded (core accepted interaction)
    bool routeRefused = false;        // no walkable route to the point for now: the step has none to take
};

struct BgObjectiveStep
{
    BgPoint point;
    std::int32_t clickNode = -1;      // the node whose banner is used; -1 for a plain point
    BgObjectiveResult* result = nullptr;
};

// Whether a step that cannot walk to its own point (no route, or backing off the last failed search) keeps the walk this layer
// started to another point. A walk to another objective is still the bot's way to an objective it can reach: cancelling it would
// leave the bot standing until the selector asks for that objective again.
inline constexpr bool BgStepKeepsObjectiveWalk(bool walkActive, BgPoint const& walkTarget, BgPoint const& stepTarget)
{
    if (!walkActive)
        return false;
    float const dx = walkTarget.x - stepTarget.x;
    float const dy = walkTarget.y - stepTarget.y;
    return dx * dx + dy * dy > kAvObjectiveMoveYd * kAvObjectiveMoveYd;
}

// Writes the objective, walks and clicks as the step asks. True when it moved the bot or used a banner.
bool ApplyBgObjective(Player* bot, BgObjectiveStep const& step);

// The nearest spawned banner of `node` within kAvBannerSearchYd of the bot, or nullptr: the node comes from the banner's own
// spawn group, decoded the core's way (AvNodeOfSpawnGroup), so a banner of another node in reach is never used.
GameObject* NearestNodeBanner(Player* bot, std::int32_t node);

// Forgets the leash position and cancels any active AV-owned objective MovePoint, leaving unrelated movement untouched.
void ClearBgObjective(Player* bot);

} // namespace bg
} // namespace TortoiseBots
