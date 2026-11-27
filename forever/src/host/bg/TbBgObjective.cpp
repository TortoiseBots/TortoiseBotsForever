// R2, see host/bg/TbBgObjective.h. World thread only.
#include "host/bg/TbBgObjective.h"

#include <cmath>
#include <vector>

#include "host/TbGameObjectUse.h"

#include "ai/playerbot/policy/bg/BgIds.h"
#include "ai/playerbot/policy/bg/BgLimits.h"

#include "GameObject.h"
#include "GameObjectData.h"
#include "MotionMaster.h"
#include "MovementGenerator.h"
#include "Player.h"
#include "PointMovementGenerator.h"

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

// The engine stores the objective as the bot's own position entry; without the engine there is no context to write it to, and no
// leash to read it (the option-OFF build has no bot brain).
void WriteObjective(Player* bot, BgPoint const& point)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    // The leash key BG2's target order reads (ai/playerbot/strategy/values/EnemyPlayerValue.cpp, PickInBattleground).
    char const* const kObjectiveKey = "bg objective";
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

float Distance3d(Player* bot, BgPoint const& point)
{
    float const dx = bot->GetPositionX() - point.x;
    float const dy = bot->GetPositionY() - point.y;
    float const dz = bot->GetPositionZ() - point.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool IsAvObjectivePointMove(MovementGenerator const* mg)
{
    if (!mg || mg->GetMovementGeneratorType() != POINT_MOTION_TYPE)
        return false;
    auto const* point = dynamic_cast<PointMovementGenerator const*>(mg);
    return point && point->GetId() == kBgObjectiveMovePointId;
}

void ClearObjectiveMove(Player* bot)
{
    MotionMaster* mm = bot ? bot->GetMotionMaster() : nullptr;
    if (!mm)
        return;
    MovementGenerator* active = mm->GetMovementGenerator([](MovementGenerator const* mg)
    {
        return IsAvObjectivePointMove(mg);
    });
    if (!active)
        return;
    bool const wasTop = mm->GetCurrentMovementGenerator() == active;
    mm->Remove(active, MOTION_SLOT_ACTIVE);
    if (wasTop)
        bot->StopMoving();
}

bool ShouldStartObjectiveMove(Player* bot, BgPoint const& target, bool approachBanner)
{
    MotionMaster* mm = bot->GetMotionMaster();
    if (!mm)
        return false;
    if (mm->GetCurrentMovementGeneratorType() != POINT_MOTION_TYPE)
        return true;
    if (!mm->HasMovementGenerator([](MovementGenerator const* mg) { return IsAvObjectivePointMove(mg); }))
        return false;
    float dx = 0;
    float dy = 0;
    float dz = 0;
    if (!mm->GetDestination(dx, dy, dz))
        return true;
    float const ddx = dx - target.x;
    float const ddy = dy - target.y;
    float const ddz = dz - target.z;
    float const tol = approachBanner ? kMoveSampleYd : kAvObjectiveMoveYd;
    return ddx * ddx + ddy * ddy + ddz * ddz > tol * tol;
}

} // namespace

GameObject* NearestNodeBanner(Player* bot, std::int32_t node)
{
    if (!bot || !bot->IsInWorld() || node < 0 || node >= std::int32_t(kAvNodeCount))
        return nullptr;

    GameObject* nearest = nullptr;
    float nearestYd = 0;
    std::vector<GameObject*> reachable;
    for (std::uint32_t entry : kAvBanners)
    {
        reachable.clear();
        bot->GetGameObjectListWithEntryInGrid(reachable, entry, kAvBannerSearchYd);
        for (GameObject* banner : reachable)
        {
            if (!banner || !banner->GetGameObjectData() || !banner->GetGameObjectData()->spawnGroupData)
                continue;
            if (AvNodeOfSpawnGroup(banner->GetGameObjectData()->spawnGroupData->groupId) != node)
                continue;
            // The one banner the node's spawn event has out is usable; a banner mid-use is not used again.
            if (banner->GetGoState() != GO_STATE_READY || banner->getLootState() != GO_READY)
                continue;
            float const yd = bot->GetExactDist(banner->GetPositionX(), banner->GetPositionY(), banner->GetPositionZ());
            if (!nearest || yd < nearestYd)
            {
                nearest = banner;
                nearestYd = yd;
            }
        }
    }
    return nearest;
}

void ClearBgObjective(Player* bot)
{
    ClearObjectiveMove(bot);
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
    auto found = positions.find("bg objective");
    if (found != positions.end())
        found->second.Reset();
#else
    (void)bot;
#endif
}

bool ApplyBgObjective(Player* bot, BgObjectiveStep const& step)
{
    if (step.result)
        *step.result = BgObjectiveResult{};
    if (!bot || !bot->IsInWorld() || !bot->IsAlive())
        return false;

    WriteObjective(bot, step.point);

    bool acted = false;
    BgPoint moveTarget = step.point;
    bool approachBanner = false;

    if (step.clickNode >= 0)
    {
        bool const nearPoint = Distance2d(bot, step.point) <= kAvClickYd;
        if (GameObject* banner = NearestNodeBanner(bot, step.clickNode))
        {
            if (tbhost::UseGameObject(bot, banner))
            {
                ClearObjectiveMove(bot);
                if (step.result)
                {
                    step.result->acted = true;
                    step.result->atNode = true;
                    step.result->clickSent = true;
                }
                return true;
            }
            // The core checks interaction against the live object, which can sit slightly offset from the static node point.
            moveTarget = { banner->GetPositionX(), banner->GetPositionY(), banner->GetPositionZ() };
            approachBanner = true;
            if (step.result)
            {
                step.result->atNode = nearPoint ||
                    bot->GetExactDist(banner->GetPositionX(), banner->GetPositionY(), banner->GetPositionZ()) <= kAvClickYd;
            }
        }
        else if (step.result)
        {
            step.result->atNode = nearPoint;
        }
    }

    // One path at a time: a bot already walking to the same objective keeps its path, unrelated POINT_MOTION_TYPE stays, and
    // a rejected banner interaction approaches the live banner until the core accepts it.
    if (!bot->IsInCombat() && (approachBanner || Distance3d(bot, moveTarget) > kAvObjectiveMoveYd) &&
        ShouldStartObjectiveMove(bot, moveTarget, approachBanner))
    {
        bot->GetMotionMaster()->MovePoint(kBgObjectiveMovePointId, moveTarget.x, moveTarget.y, moveTarget.z, true);
        acted = true;
    }
    if (step.result)
        step.result->acted = acted;
    return acted;
}

} // namespace bg
} // namespace TortoiseBots
