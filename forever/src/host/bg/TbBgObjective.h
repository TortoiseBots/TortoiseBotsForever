// The shared battleground objective layer. Alterac Valley, Warsong Gulch and Arathi Basin all take their step through it. One
// step, once a second: the bot's leash key is the objective point, the bot walks to the point when it is farther than
// kAvObjectiveMoveYd, and it uses the banner or flag the step names when it has come within kAvClickYd of it.
//
// World thread only. The click is `tbhost::UseGameObject` (the core's own game object use handler, which runs the banner's
// gossip hook), never a spell or a hand-built click. Movement is a path this layer computes with the core's path search and
// launches itself, only when that search found a complete route on the terrain: a point move would fall back to a direct line
// through whatever stands between the bot and an unreachable target. A walk normally does not start in combat (the engine's own
// fight movement keeps the bot), unless the step says it moves in combat: a flag carrier running the flag home keeps its walk
// through the fight, and `BgObjectiveWalkHolds` keeps the engine's chase off it until the walk ends. A bot already following its
// objective walk is not re-pathed every second, and it takes up its next point when that walk ends or another layer's point walk
// takes over.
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

// What a step wants used when it reaches its point: an Alterac Valley banner (by its spawn-group node), an Arathi Basin banner
// (by its node's neutral banner point), or a Warsong Gulch flag object (by entry). The layer resolves the live object each tick,
// because a node's banner is respawned by the core as the node changes state.
enum class BgClickKind : std::uint8_t
{
    None = 0,
    AvNode,
    AbNode,
    Entry,
};

struct BgClickSpec
{
    BgClickKind kind = BgClickKind::None;
    std::int32_t node = -1;           // AvNode / AbNode
    std::uint32_t entry = 0;          // Entry
    float searchYd = 0;               // Entry only: how far around the bot the object is looked for
};

struct BgObjectiveStep
{
    BgPoint point;
    BgClickSpec click;
    BgObjectiveResult* result = nullptr;
    // The step's walk outranks the combat engine's chase: it starts and keeps its walk while the bot is in combat (a flag
    // carrier running the flag home, a defender returning a stolen flag). The engine's chase is held for that walk.
    bool movesInCombat = false;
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

// Writes the objective, walks and clicks as the step asks. True when it moved the bot or used a banner or flag.
bool ApplyBgObjective(Player* bot, BgObjectiveStep const& step);

// The nearest spawned banner of `node` within kAvBannerSearchYd of the bot, or nullptr: the node comes from the banner's own
// spawn group, decoded the core's way (AvNodeOfSpawnGroup), so a banner of another node in reach is never used.
GameObject* NearestNodeBanner(Player* bot, std::int32_t node);

// The nearest ready banner of an Arathi Basin node within kBgClickSearchYd of the bot, or nullptr. A neutral banner is matched by
// its entry; the four faction and contested banner entries are matched by standing within kAbBannerMatchYd of the node's point,
// the core's own GetNodeForBanner rule.
GameObject* NearestAbNodeBanner(Player* bot, std::int32_t node);

// The nearest ready game object of `entry` within `searchYd` of the bot, or nullptr. Warsong Gulch's flag stands and dropped
// flags are used through the core's object handler, not clicked directly.
GameObject* NearestGameObjectEntry(Player* bot, std::uint32_t entry, float searchYd);

// True while this layer's walk is a step that moves in combat (BgObjectiveStep::movesInCombat). The legacy engine asks this
// before its own chase or point walk would cancel the carrier's route home.
bool BgObjectiveWalkHolds(Player* bot);

// Forgets the leash position and cancels any active AV-owned objective MovePoint, leaving unrelated movement untouched.
void ClearBgObjective(Player* bot);

} // namespace bg
} // namespace TortoiseBots
