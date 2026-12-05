// R2, see host/bg/TbBgObjective.h. World thread only.
#include "host/bg/TbBgObjective.h"

#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

#include "host/TbGameObjectUse.h"

#include "ai/playerbot/policy/bg/BgIds.h"
#include "ai/playerbot/policy/bg/BgLimits.h"
#include "ai/playerbot/policy/bg/BgObjectiveMove.h"

#include "GameObject.h"
#include "GameObjectData.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "PathGenerator.h"
#include "Player.h"
#include "Timer.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "PlayerbotAIStorage.h"
#include "playerbot/strategy/values/PositionValue.h"
#endif

namespace TortoiseBots
{
namespace bg
{
namespace
{

// A walk record outlives the walk by a minute: one is written when this layer launches a walk, and a bot that leaves the match
// mid-walk leaves one record behind that the next tick of any bot reaps.
constexpr std::uint32_t kObjectiveStateStaleMs = 60000;

// The leash key BG2's target order reads (ai/playerbot/strategy/values/EnemyPlayerValue.cpp, PickInBattleground).
constexpr char const* kObjectiveKey = "bg objective";

// What starting a walk came to: the bot walks the route, it already stands at the point (a zero-length route is not launched,
// the core would stop whatever movement it has), or there is no route to the point for now.
enum class WalkStart : std::uint8_t
{
    Started = 0,
    Arrived,
    Refused,
};

// The walk this layer launched, per bot. The spline id (the core gives every launch a new one) proves the bot's movement is
// still ours, and the target lets a tick keep the walk instead of computing its path again every second. A failed route is
// remembered so the next ticks back off instead of running the same path search once a second.
struct ObjectiveState
{
    std::uint32_t lastMs = 0;
    std::uint32_t splineId = 0;
    BgPoint target{};
    BgPoint failedTarget{};
    std::uint32_t failedAtMs = 0;
    bool routeFailed = false;
    bool movesInCombat = false;       // this walk belongs to a step that outranks the combat engine's chase
};

std::map<std::uint32_t, ObjectiveState>& ObjectiveStates()
{
    static std::map<std::uint32_t, ObjectiveState> states;
    return states;
}

std::uint32_t g_lastStatePruneMs = 0;

void PruneObjectiveStates(std::uint32_t now)
{
    if (now == g_lastStatePruneMs)
        return;
    g_lastStatePruneMs = now;
    std::map<std::uint32_t, ObjectiveState>& states = ObjectiveStates();
    for (auto itr = states.begin(); itr != states.end();)
        itr = getMSTimeDiff(itr->second.lastMs, now) > kObjectiveStateStaleMs ? states.erase(itr) : std::next(itr);
}

// The engine stores the objective as the bot's own position entry; without the engine there is no context to write it to, and no
// leash to read it (the option-OFF build has no bot brain).
void WriteObjective(Player* bot, BgPoint const& point)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai || !ai->GetAiObjectContext())
        return;
    ai::Value<ai::PositionMap&>* positionsValue = ai->GetAiObjectContext()->GetValue<ai::PositionMap&>("position");
    if (!positionsValue)
        return;
    ai::PositionMap& positions = positionsValue->Get();
    positions[kObjectiveKey].Set(point.x, point.y, point.z, bot->GetMapId());
#else
    (void)bot;
    (void)point;
#endif
}

float Distance2d(Player* bot, BgPoint const& point)
{
    float const dx = bot->GetPositionX() - point.x;
    float const dy = bot->GetPositionY() - point.y;
    return std::sqrt(dx * dx + dy * dy);
}

float Distance2d(BgPoint const& from, BgPoint const& to)
{
    float const dx = from.x - to.x;
    float const dy = from.y - to.y;
    return std::sqrt(dx * dx + dy * dy);
}

float Distance3d(Player* bot, BgPoint const& point)
{
    float const dx = bot->GetPositionX() - point.x;
    float const dy = bot->GetPositionY() - point.y;
    float const dz = bot->GetPositionZ() - point.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool IsObjectiveWalkActive(Player* bot, ObjectiveState const& state)
{
    return state.splineId != 0 && bot->movespline && bot->movespline->GetId() == state.splineId &&
        !bot->movespline->Finalized();
}

ObjectiveState* FindObjectiveState(Player* bot)
{
    std::map<std::uint32_t, ObjectiveState>& states = ObjectiveStates();
    auto found = states.find(bot->GetGUID().GetCounter());
    return found == states.end() ? nullptr : &found->second;
}

// Stops the walk while the record still names the spline this layer launched, so another layer's movement is never stopped.
void StopObjectiveWalk(Player* bot, ObjectiveState& state)
{
    if (IsObjectiveWalkActive(bot, state))
        bot->StopMoving();
    state.splineId = 0;
}

void ClearObjectiveMove(Player* bot)
{
    if (!bot)
        return;
    std::map<std::uint32_t, ObjectiveState>& states = ObjectiveStates();
    auto found = states.find(bot->GetGUID().GetCounter());
    if (found == states.end())
        return;
    StopObjectiveWalk(bot, found->second);
    states.erase(found);
}

// Drops the "bg objective" position BG2's target order reads (ai/playerbot/strategy/values/EnemyPlayerValue.cpp,
// PickInBattleground).
void ClearLeash(Player* bot)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    if (!bot)
        return;
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai || !ai->GetAiObjectContext())
        return;
    ai::Value<ai::PositionMap&>* positionsValue = ai->GetAiObjectContext()->GetValue<ai::PositionMap&>("position");
    if (!positionsValue)
        return;
    ai::PositionMap& positions = positionsValue->Get();
    auto found = positions.find(kObjectiveKey);
    if (found != positions.end())
        found->second.Reset();
#else
    (void)bot;
#endif
}

bool RouteBackedOff(ObjectiveState const& state, BgPoint const& target, std::uint32_t now)
{
    return state.routeFailed && Distance2d(state.failedTarget, target) <= kAvObjectiveMoveYd &&
        getMSTimeDiff(state.failedAtMs, now) < kAvObjectiveRouteRetryMs;
}

// Crowd control owns the body's movement: the core does not check a raw spline against a stun, a root, a fear or a confusion,
// so a walk launched now would slide the bot through the control, and a charmed or possessed bot is not the bot's to walk.
bool CrowdControlled(Player* bot)
{
    return bot->HasUnitState(UNIT_STATE_CONTROLLED | UNIT_STATE_ROOT) || bot->IsCharmed() || bot->isPossessed();
}

bool ShouldStartObjectiveMove(Player* bot, BgPoint const& target, bool crowdControlled, std::uint32_t now)
{
    MotionMaster* mm = bot->GetMotionMaster();
    if (!mm || crowdControlled)
        return false;
    // A point walk from another layer (the bot's own AI) is the bot's current business; the AV walk is not started over it.
    if (mm->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
        return false;
    ObjectiveState* state = FindObjectiveState(bot);
    if (!state)
        return true;
    state->lastMs = now;
    if (RouteBackedOff(*state, target, now))
        return false;
    if (!IsObjectiveWalkActive(bot, *state))
        return true;
    return BgObjectiveMoved(Distance2d(state->target, target));
}

// There is no walk to this objective for now: remember the failure so the next ticks back off instead of running the same path
// search once a second. A walk this layer started to another point is still the bot's way to an objective it can reach, so it
// keeps that walk and its leash. A walk to this point belonged to the objective this step replaces: it is stopped while the
// record still names the spline, and the leash goes.
void RefuseObjectiveMove(Player* bot, ObjectiveState& state, BgPoint const& target, std::uint32_t now)
{
    if (BgStepKeepsObjectiveWalk(IsObjectiveWalkActive(bot, state), state.target, target))
        WriteObjective(bot, state.target);
    else
    {
        StopObjectiveWalk(bot, state);
        ClearLeash(bot);
    }
    state.routeFailed = true;
    state.failedTarget = target;
    state.failedAtMs = now;
}

// Launches the walk only on a route the core's path search completed on the terrain. A point move's own path fallback is a
// direct line (PointMovementGenerator::Initialize), so an unreachable banner or a missing navmesh tile would send the bot
// through a tower wall; this walk leaves the bot standing instead.
WalkStart StartObjectiveMove(Player* bot, BgPoint const& target, bool movesInCombat, std::uint32_t now)
{
    ObjectiveState& state = ObjectiveStates()[bot->GetGUID().GetCounter()];
    state.lastMs = now;

    PathGenerator path(bot);
    bool const routed = path.CalculatePath(target.x, target.y, target.z, false) &&
        path.GetPathType() == PATHFIND_NORMAL;
    if (!routed)
    {
        RefuseObjectiveMove(bot, state, target, now);
        return WalkStart::Refused;
    }

    // A route that ends where it starts is not a walk: launching it would make the core end the spline the bot is on, which may
    // be another layer's movement (the search rounds the destination to the nearest point on its polygon).
    Movement::PointsArray const& route = path.GetPath();
    if (route.size() < 2 || (route.back() - route.front()).squaredLength() <= kMoveSampleYd * kMoveSampleYd)
        return WalkStart::Arrived;

    // A combat walk starts over the engine's normal movement: a chase generator left active would re-launch its spline and cancel
    // this route on its next update. Only the normal priority goes: fear, confusion and the other highest-priority generators
    // keep their hold on the body, and the walk never starts under them anyway.
    if (movesInCombat && bot->IsInCombat())
        if (MotionMaster* mm = bot->GetMotionMaster())
            mm->Clear(MOTION_PRIORITY_NORMAL);

    Movement::MoveSplineInit init(bot);
    init.MovebyPath(route);
    if (!init.Launch())
    {
        // The core refused the route it just searched (an empty or invalid path): like no route at all, and never recorded as
        // this layer's walk, or a later cancel would stop whatever movement the bot has by then.
        RefuseObjectiveMove(bot, state, target, now);
        return WalkStart::Refused;
    }
    state.routeFailed = false;
    state.target = target;
    state.movesInCombat = movesInCombat;
    state.splineId = bot->movespline ? bot->movespline->GetId() : 0;
    return state.splineId != 0 ? WalkStart::Started : WalkStart::Refused;
}

} // namespace

namespace
{

// The nearest ready game object among `entries` around the bot that `accept` takes. A banner mid-use is not used again: its spawn
// event is between states and the core would refuse the click anyway.
template <typename Accept>
GameObject* NearestReadyGameObject(Player* bot, std::uint32_t const* entries, std::size_t count, float searchYd, Accept accept)
{
    GameObject* nearest = nullptr;
    float nearestYd = 0;
    std::vector<GameObject*> reachable;
    for (std::size_t i = 0; i < count; ++i)
    {
        reachable.clear();
        bot->GetGameObjectListWithEntryInGrid(reachable, entries[i], searchYd);
        for (GameObject* object : reachable)
        {
            if (!object || !accept(object))
                continue;
            if (object->GetGoState() != GO_STATE_READY || object->getLootState() != GO_READY)
                continue;
            float const yd = bot->GetExactDist(object->GetPositionX(), object->GetPositionY(), object->GetPositionZ());
            if (!nearest || yd < nearestYd)
            {
                nearest = object;
                nearestYd = yd;
            }
        }
    }
    return nearest;
}

} // namespace

GameObject* NearestNodeBanner(Player* bot, std::int32_t node)
{
    if (!bot || !bot->IsInWorld() || node < 0 || node >= std::int32_t(kAvNodeCount))
        return nullptr;

    return NearestReadyGameObject(bot, kAvBanners, std::size(kAvBanners), kAvBannerSearchYd,
        [node](GameObject* banner)
        {
            if (!banner->GetGameObjectData() || !banner->GetGameObjectData()->spawnGroupData)
                return false;
            return AvNodeOfSpawnGroup(banner->GetGameObjectData()->spawnGroupData->groupId) == node;
        });
}

GameObject* NearestAbNodeBanner(Player* bot, std::int32_t node)
{
    if (!bot || !bot->IsInWorld() || node < 0 || node >= std::int32_t(kAbNodeBannerCount))
        return nullptr;
    BgMapInfo const* map = BgMapByMapId(kAbMapId);
    if (!map || map->kind != BgMapKind::Ab)
        return nullptr;

    BgPoint const& centre = map->nodes[std::size_t(node)];
    std::uint32_t entries[kAbNodeBannerCount + 4];
    for (std::size_t i = 0; i < std::size(kAbNodeBanners); ++i)
        entries[i] = kAbNodeBanners[i];
    for (std::size_t i = 0; i < std::size(kAbOtherBanners); ++i)
        entries[std::size(kAbNodeBanners) + i] = kAbOtherBanners[i];

    // The neutral banner names its own node by entry; the faction and contested banners are shared entries and are the node's
    // by standing where the core's GetNodeForBanner looks (within kAbBannerMatchYd of the neutral point).
    return NearestReadyGameObject(bot, entries, std::size(entries), kBgClickSearchYd,
        [node, &centre](GameObject* banner)
        {
            if (banner->GetEntry() == kAbNodeBanners[std::size_t(node)])
                return true;
            BgPoint at;
            at.x = banner->GetPositionX();
            at.y = banner->GetPositionY();
            at.z = banner->GetPositionZ();
            return Distance2d(at, centre) <= kAbBannerMatchYd;
        });
}

GameObject* NearestGameObjectEntry(Player* bot, std::uint32_t entry, float searchYd)
{
    if (!bot || !bot->IsInWorld() || entry == 0 || searchYd <= 0)
        return nullptr;
    std::uint32_t const one = entry;
    return NearestReadyGameObject(bot, &one, 1, searchYd, [](GameObject*) { return true; });
}

bool BgObjectiveWalkHolds(Player* bot)
{
    if (!bot)
        return false;
    ObjectiveState* state = FindObjectiveState(bot);
    return state && state->movesInCombat && IsObjectiveWalkActive(bot, *state);
}

void ClearBgObjective(Player* bot)
{
    ClearObjectiveMove(bot);
    ClearLeash(bot);
}

bool ApplyBgObjective(Player* bot, BgObjectiveStep const& step)
{
    if (step.result)
        *step.result = BgObjectiveResult{};
    if (!bot || !bot->IsInWorld() || !bot->IsAlive())
        return false;

    std::uint32_t const now = getMSTime();
    PruneObjectiveStates(now);

    bool acted = false;
    BgPoint moveTarget = step.point;
    bool approachBanner = false;

    // A bot under crowd control can only fight where it stands: no walk starts under it, and one this layer already had is
    // dropped so it never holds the engine's chase off the bot.
    bool const crowdControlled = CrowdControlled(bot);
    if (crowdControlled)
        if (ObjectiveState* held = FindObjectiveState(bot))
            StopObjectiveWalk(bot, *held);

    if (step.click.kind != BgClickKind::None)
    {
        GameObject* target = nullptr;
        switch (step.click.kind)
        {
            case BgClickKind::AvNode: target = NearestNodeBanner(bot, step.click.node); break;
            case BgClickKind::AbNode: target = NearestAbNodeBanner(bot, step.click.node); break;
            case BgClickKind::Entry: target = NearestGameObjectEntry(bot, step.click.entry, step.click.searchYd); break;
            default: break;
        }

        bool const nearPoint = Distance2d(bot, step.point) <= kAvClickYd;
        if (target)
        {
            if (tbhost::UseGameObject(bot, target))
            {
                ClearObjectiveMove(bot);
                WriteObjective(bot, step.point);
                if (step.result)
                {
                    step.result->acted = true;
                    step.result->atNode = true;
                    step.result->clickSent = true;
                }
                return true;
            }
            // The core checks interaction against the live object, which can sit slightly offset from the static node point.
            moveTarget = { target->GetPositionX(), target->GetPositionY(), target->GetPositionZ() };
            approachBanner = true;
            if (step.result)
            {
                step.result->atNode = nearPoint ||
                    bot->GetExactDist(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ()) <= kAvClickYd;
            }
        }
        else if (step.result)
        {
            step.result->atNode = nearPoint;
        }
    }

    // Nothing to walk when the bot already stands at the point: a route of zero length would only make the core stop whatever
    // movement the bot has.
    bool const atTarget = Distance3d(bot, moveTarget) <= kMoveSampleYd;
    bool const wantsMove = BgStepWantsMove(atTarget, bot->IsInCombat(), step.movesInCombat, approachBanner,
        Distance3d(bot, moveTarget));
    ObjectiveState const* state = FindObjectiveState(bot);
    bool const refused = wantsMove && state && RouteBackedOff(*state, moveTarget, now);

    // The leash is the step's point only while the layer has a walk to it or the bot already stands there: a target with no
    // walkable route keeps none, and a walk to another point keeps its own leash.
    if (refused)
    {
        // A backed-off target does not take a walk to another point away either: that walk is the way to an objective the bot can
        // reach, and the selector takes that objective again on the next tick.
        if (state && BgStepKeepsObjectiveWalk(IsObjectiveWalkActive(bot, *state), state->target, moveTarget))
            WriteObjective(bot, state->target);
        else
        {
            if (ObjectiveState* refusedState = FindObjectiveState(bot))
                StopObjectiveWalk(bot, *refusedState);
            ClearLeash(bot);
        }
    }
    else
        WriteObjective(bot, step.point);

    bool routeRefused = refused;
    // One walk at a time: a bot already walking to the same objective keeps its path, unrelated movement stays, and a rejected
    // banner interaction approaches the live banner until the core accepts it.
    if (wantsMove && !refused && ShouldStartObjectiveMove(bot, moveTarget, crowdControlled, now))
    {
        WalkStart const started = StartObjectiveMove(bot, moveTarget, step.movesInCombat, now);
        acted = started == WalkStart::Started;
        routeRefused = started == WalkStart::Refused;
    }

    // No new walk was launched, but the bot may still be on one this layer started for the objective it had before: a step that
    // needs no walk (a hold point the bot already stands by) ends that walk instead of letting it carry on.
    if (ObjectiveState* walk = FindObjectiveState(bot))
        if (BgStepEndsOtherWalk(acted, routeRefused, IsObjectiveWalkActive(bot, *walk), Distance2d(walk->target, moveTarget)))
            StopObjectiveWalk(bot, *walk);

    if (step.result)
    {
        step.result->acted = acted;
        step.result->routeRefused = routeRefused;
    }
    return acted;
}

} // namespace bg
} // namespace TortoiseBots
