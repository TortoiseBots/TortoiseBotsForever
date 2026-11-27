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
#include "Player.h"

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
        bot->GetGameObjectListWithEntryInGrid(reachable, entry, kAvClickYd);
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
    if (!bot || !bot->IsInWorld() || !bot->IsAlive())
        return false;

    WriteObjective(bot, step.point);

    bool acted = false;
    if (step.clickNode >= 0 && Distance2d(bot, step.point) <= kAvClickYd)
    {
        if (GameObject* banner = NearestNodeBanner(bot, step.clickNode))
            acted = tbhost::UseGameObject(bot, banner);
    }

    // One path at a time: a bot already walking to the objective keeps the path it has, and the engine's fight movement stands.
    if (!bot->IsInCombat() && Distance3d(bot, step.point) > kAvObjectiveMoveYd &&
        bot->GetMotionMaster()->GetCurrentMovementGeneratorType() != POINT_MOTION_TYPE)
    {
        bot->GetMotionMaster()->MovePoint(0, step.point.x, step.point.y, step.point.z, true);
        acted = true;
    }
    return acted;
}

} // namespace bg
} // namespace TortoiseBots
