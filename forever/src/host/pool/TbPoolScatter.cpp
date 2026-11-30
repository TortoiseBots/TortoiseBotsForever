// One-shot login scatter of a fresh pool bot: the level-fitting point pick and the teleport. Rules and marker are in
// runtime/PoolSpawnPolicy.h and host/pool/TbPoolSpawn.cpp.
#include "host/TbCoreGlue.h"
#include "host/pool/TbPoolScatter.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "TbBotMgr.h"
#include "host/pool/TbPoolLineageStore.h"
#include "host/pool/TbPoolSpawn.h"

#include "Log.h"
#include "Player.h"
#include "Random.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/RandomBotFacade.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/WorldPosition.h"
#include "playerbot/policy/rpg/ZoneMigratePolicy.h"
#include "runtime/PoolSpawnPolicy.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace poolspawn
{
namespace
{
// A destination point can be far from the bot and some zones hold many; loading terrain and navmesh for every one would
// stall the login. TB bounds the same search (runtime/BotManager.cpp:212-214).
constexpr uint32 kMaxDestinationAttempts = 32;
constexpr uint32 kMaxPointAttempts = 8;
constexpr float kHostileTownRadiusYd = 120.0f;
constexpr float kPointSlackZ = 2.0f;

// The point must stand on an overworld map with loaded terrain and navmesh, and its spawn Z must sit on the ground or
// water surface the core reports. A point that is stale, in the air or under the world is dropped rather than moving a
// bot there. loadMapAndVMap loads the navmesh tile; getTerrain then resolves the grid and the height.
bool IsUsablePoint(ai::WorldPosition const& point)
{
    if (!point.isOverworld() || !point.isValid() || !point.loadMapAndVMap(0))
        return false;

    if (!point.getTerrain())
        return false;

    // The position helpers answer the ground and the water-or-ground surface; the first is the floor the point must not
    // be under, the second the highest surface (water included) it must not be far above.
    float const groundZ = point.getGroundLevel();
    float const maxZ = point.getWaterLevel();
    return groundZ > INVALID_HEIGHT && maxZ > INVALID_HEIGHT &&
        point.getZ() >= groundZ && point.getZ() <= maxZ + kPointSlackZ;
}

// A point's zone is its parent area; a sub-zone's own id is the fallback when the client names no parent.
uint32 ZoneIdOf(AreaTableEntry const* area)
{
    return area->ParentAreaID ? area->ParentAreaID : area->ID;
}

// The travel chooser's own destination list, filtered and terrain-checked here. Every miss is fail-closed: `why` says
// what the last pass found, and the caller keeps the bot at its start position.
bool PickLevelFittingPoint(Player* bot, ai::WorldPosition& chosen, std::string& why)
{
    // OnLogin runs before BotMgr has built the bot's brain, so the snapshot carries the three facts the unfiltered
    // search reads instead of dereferencing an AI that is not there yet.
    ai::PlayerTravelInfo info(ai::WorldPosition(bot), bot->GetLevel(), bot->GetTeam());
    ai::DestinationList const destinations = sTravelMgr.GetDestinations(info,
        static_cast<uint32>(ai::TravelDestinationPurpose::GenericRpg), {}, false, 0.0f);
    if (destinations.empty())
    {
        why = "no generic role-play destination is loaded";
        return false;
    }

    std::int32_t const botLevel = static_cast<std::int32_t>(bot->GetLevel());
    uint32 const destinationAttempts = std::min<uint32>(kMaxDestinationAttempts, static_cast<uint32>(destinations.size()));
    bool terrainMiss = false;
    for (uint32 destinationAttempt = 0; destinationAttempt < destinationAttempts; ++destinationAttempt)
    {
        ai::TravelDestination* destination = destinations[urand(0, static_cast<uint32>(destinations.size() - 1))];
        if (!destination)
            continue;

        std::vector<ai::WorldPosition*> const points = destination->GetPoints();
        if (points.empty())
            continue;

        uint32 const pointAttempts = std::min<uint32>(kMaxPointAttempts, static_cast<uint32>(points.size()));
        for (uint32 pointAttempt = 0; pointAttempt < pointAttempts; ++pointAttempt)
        {
            ai::WorldPosition* point = points[urand(0, static_cast<uint32>(points.size() - 1))];
            if (!point || point->getAreaFlag() == 0)
                continue;
            AreaTableEntry const* area = point->GetArea();
            if (!area)
                continue;

            uint32 const zoneId = ZoneIdOf(area);
            if (!sPlayerbotAIConfig.allowIsolatedCustomStartingZones &&
                (PlayerbotAIConfig::IsIsolatedCustomZone(zoneId) || PlayerbotAIConfig::IsIsolatedCustomZone(area->ID)))
                continue;
            if (ai::IsNoLevellingZone(zoneId))
                continue;
            if (point->IsEnemyHomeZoneFor(info.GetTeam()))
                continue;
            // Never land a fresh bot among hostile town guards: it would wake up fighting the town.
            if (sPlayerbotAIConfig.avoidHostileTowns &&
                point->IsGuardedHostileTownFor(bot, kHostileTownRadiusYd, false))
                continue;

            std::int32_t areaLevel = 0;
            if (!sTravelMgr.TryGetValidatedAreaLevel(area->ID, areaLevel))
                continue;
            if (!ai::LevelFittingTeleportAllowsZone(areaLevel, botLevel, point->HasAreaFlag(AreaFlags::LinkedChat)))
                continue;

            if (!IsUsablePoint(*point))
            {
                terrainMiss = true;
                continue;
            }

            chosen = *point;
            return true;
        }
    }

    why = terrainMiss ? "every level-fitting destination point failed the terrain check"
                      : "no point in a level-fitting zone was valid";
    return false;
}
} // namespace

void ScatterFreshBot(Player* bot)
{
    bool const freshSpawn = bot != nullptr && TakeFreshSpawnScatter(bot);
    if (!freshSpawn)
        return;

    uint32 const key = static_cast<uint32>(bot->GetGUID().GetCounter());
    bool const pool = BotMgr::Instance().IsPoolBot(bot->GetGUID());
    bool const hasMaster = !BotMgr::Instance().MasterOf(bot->GetGUID()).IsEmpty();
    bool const lineageAlt = pool::lineage::store::IsAlt(key);
    bool const pinned = sRandomBotFacade.IsPinnedBot(key);
    bool const headless = bot->GetSession() != nullptr && bot->GetSession()->IsBot();
    if (!ScatterFreshPoolBotAllowed(freshSpawn, headless, pool, hasMaster, lineageAlt, bot->GetGroup() != nullptr,
            pinned, bot->IsAlive(), bot->IsInWorld(), bot->IsBeingTeleported(),
            sPlayerbotAIConfig.enableRandomTeleports, bot->GetLevel()))
        return;

    ai::WorldPosition chosen;
    std::string why;
    if (!PickLevelFittingPoint(bot, chosen, why))
    {
        Log::instance()->OutMessage("tortoisebots", LOG_LEVEL_INFO,
            "TortoiseBots: fresh pool bot {} (level {}) stays at its start position: {}", bot->GetName(),
            bot->GetLevel(), why);
        return;
    }

    WorldLocation const destination(chosen.getMapId(), chosen.getX(), chosen.getY(), chosen.getZ(), bot->GetOrientation());
    if (!bot->TeleportTo(destination, TELE_TO_NONE))
    {
        Log::instance()->OutMessage("tortoisebots", LOG_LEVEL_INFO,
            "TortoiseBots: fresh pool bot {} (level {}) stays at its start position: the core refused the teleport to "
            "map {} {:.1f} {:.1f} {:.1f}", bot->GetName(), bot->GetLevel(), chosen.getMapId(), chosen.getX(),
            chosen.getY(), chosen.getZ());
        return;
    }

    Log::instance()->OutMessage("tortoisebots", LOG_LEVEL_INFO,
        "TortoiseBots: fresh pool bot {} (level {}) scattered to map {} {:.1f} {:.1f} {:.1f}", bot->GetName(),
        bot->GetLevel(), chosen.getMapId(), chosen.getX(), chosen.getY(), chosen.getZ());
}
} // namespace poolspawn
} // namespace TortoiseBots

#endif
