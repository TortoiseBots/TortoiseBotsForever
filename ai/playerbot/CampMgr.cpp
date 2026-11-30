#include "playerbot/playerbot.h"
#include "playerbot/CampMgr.h"
#include "playerbot/policy/rpg/CampPolicy.h"
#include "playerbot/policy/rpg/CampSpotLoaderPolicy.h"

#include <algorithm>
#include <cmath>

namespace TortoiseBots
{
namespace
{
uint32 TopLevelZone(uint32 zoneId)
{
    AreaTableEntry const* area = sAreaTableStore.LookupEntry(zoneId);
    uint32 guard = 0;
    while (area && area->ParentAreaID && ++guard < 16)
    {
        area = sAreaTableStore.LookupEntry(area->ParentAreaID);
        if (area)
            zoneId = area->ID;
    }
    return zoneId;
}

bool HasLoadedSpotNear(std::vector<CampSpot> const& spots, uint32 mapId, float x, float y, float z)
{
    for (CampSpot const& other : spots)
    {
        if (other.map != mapId)
            continue;
        float const dx = other.x - x;
        float const dy = other.y - y;
        float const dz = other.z - z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) < CAMP_SPOT_MIN_SPACING_YD)
            return true;
    }
    return false;
}

}  // namespace

CampMgr& CampMgr::Instance()
{
    static CampMgr instance;
    return instance;
}

void CampMgr::Load()
{
    std::vector<CampSpot> loaded;

    bool schemaMissing = false;
    QueryResult result = WorldQueryCompat(
        "SELECT `id`, `map`, `x`, `y`, `z`, `orientation`, `zone_id`, `name`, `note`, `source` "
        "FROM `ai_playerbot_camp_spot` ORDER BY `id`", &schemaMissing);
    if (schemaMissing)
    {
        sLog.outString("Bot camp spots table is not installed; bots will not camp.");
    }
    else if (result)
    {
        do
        {
            Field* fields = result->Fetch();
            CampSpot spot;
            spot.id = fields[0].GetUInt32();
            spot.map = fields[1].GetUInt32();
            spot.x = fields[2].GetFloat();
            spot.y = fields[3].GetFloat();
            spot.z = fields[4].GetFloat();
            spot.orientation = fields[5].GetFloat();
            spot.zoneId = fields[6].GetUInt32();
            spot.name = fields[7].GetString();
            spot.note = fields[8].GetString();
            spot.source = fields[9].GetUInt8();

            CampSpotRowProblem const problem = ValidateCampSpotRow(
                spot.map, spot.x, spot.y, spot.z, spot.zoneId, spot.name, spot.note);
            if (problem != CampSpotRowProblem::None)
            {
                sLog.outError("Camp spot %u skipped: %s.", spot.id, CampSpotRowProblemText(problem));
                continue;
            }
            if (!std::isfinite(spot.orientation))
            {
                sLog.outError("Camp spot %u skipped: the orientation is not finite.", spot.id);
                continue;
            }

            // The map's ground is checked by the bot's own route test when it is near the spot (and by the command
            // that adds one): the loader runs on whichever thread first asks for the engine, so it must not touch a
            // map's grids. The zone comes from the DB2 table, which is read-only here.
            uint32 const zone = TopLevelZone(spot.zoneId);
            if (!sAreaTableStore.LookupEntry(zone))
            {
                sLog.outError("Camp spot %u '%s' skipped: zone %u is not in the client's area table.",
                    spot.id, spot.name.c_str(), spot.zoneId);
                continue;
            }
            if (HasLoadedSpotNear(loaded, spot.map, spot.x, spot.y, spot.z))
            {
                sLog.outError("Camp spot %u '%s' skipped: another camp spot is within 50 yd.",
                    spot.id, spot.name.c_str());
                continue;
            }

            spot.zoneId = zone;
            loaded.push_back(spot);
        } while (result->NextRow());
    }

    size_t const count = loaded.size();
    {
        std::lock_guard<std::mutex> lock(m_spotsMutex);
        m_spots.swap(loaded);
    }
    sLog.outString("Loaded %u bot camp spots.", static_cast<uint32>(count));
}

std::optional<CampSpot> CampMgr::FindNearestSpot(uint32 mapId, float x, float y, float z, float maxRangeYd) const
{
    std::optional<std::pair<CampSpot, float>> found = FindNearestSpotWithDist(mapId, x, y, z, maxRangeYd);
    if (!found)
        return std::nullopt;
    return found->first;
}

std::optional<std::pair<CampSpot, float>> CampMgr::FindNearestSpotWithDist(uint32 mapId, float x, float y, float z,
    float maxRangeYd) const
{
    std::lock_guard<std::mutex> lock(m_spotsMutex);
    float bestDistSq = maxRangeYd * maxRangeYd;
    CampSpot const* best = nullptr;
    for (CampSpot const& spot : m_spots)
    {
        if (spot.map != mapId)
            continue;
        float const dx = spot.x - x;
        float const dy = spot.y - y;
        float const dz = spot.z - z;
        float const distSq = dx * dx + dy * dy + dz * dz;
        if (distSq <= bestDistSq)
        {
            bestDistSq = distSq;
            best = &spot;
        }
    }
    if (!best)
        return std::nullopt;
    return std::make_pair(*best, std::sqrt(bestDistSq));
}

std::optional<ActiveCampInfo> CampMgr::FindNearestActiveCamp(uint32 mapId, float x, float y, float z,
    float maxRangeYd, uint32 excludeBotGuid) const
{
    std::lock_guard<std::mutex> lock(m_activeMutex);
    float bestDistSq = maxRangeYd * maxRangeYd;
    ActiveCampInfo const* best = nullptr;
    for (auto const& entry : m_activeCamps)
    {
        ActiveCampInfo const& camp = entry.second;
        if (camp.botGuid == excludeBotGuid || camp.mapId != mapId)
            continue;
        float const dx = camp.x - x;
        float const dy = camp.y - y;
        float const dz = camp.z - z;
        float const distSq = dx * dx + dy * dy + dz * dz;
        if (distSq <= bestDistSq)
        {
            bestDistSq = distSq;
            best = &camp;
        }
    }
    if (!best)
        return std::nullopt;
    return *best;
}

void CampMgr::AddSpot(CampSpot const& spot)
{
    std::lock_guard<std::mutex> lock(m_spotsMutex);
    m_spots.push_back(spot);
}

bool CampMgr::RemoveSpotById(uint32 id)
{
    std::lock_guard<std::mutex> lock(m_spotsMutex);
    auto it = std::find_if(m_spots.begin(), m_spots.end(), [id](CampSpot const& spot) { return spot.id == id; });
    if (it == m_spots.end())
        return false;
    m_spots.erase(it);
    return true;
}

std::vector<CampSpot> CampMgr::GetSpots() const
{
    std::lock_guard<std::mutex> lock(m_spotsMutex);
    return m_spots;
}

CampSpotCheck CampMgr::CheckSpot(uint32 mapId, float x, float y, float z, uint32 zoneId,
    std::vector<CampSpot> const* existing) const
{
    CampSpotCheck check;

    if (!IsCampSpotMapAllowed(mapId))
    {
        check.reason = "map is not an open-world map";
        return check;
    }
    if (!IsCampSpotCoordinateValid(x, y, z))
    {
        check.reason = "a coordinate is not finite or outside the world";
        return check;
    }

    Map* map = sMapMgr->FindMap(mapId, 0);
    if (!map)
    {
        check.mapUnavailable = true;
        check.reason = "map is not loaded";
        check.zoneId = zoneId;
        return check;
    }

    PhaseShift const& phase = PhasingHandler::GetEmptyPhaseShift();
    PositionFullTerrainStatus status;
    map->GetFullTerrainStatusForPosition(phase, x, y, z, status);
    if (!IsCampSpotFloorOnSpot(z, status.floorZ))
    {
        check.reason = "no floor at the spot";
        return check;
    }
    if (!status.outdoors)
    {
        check.reason = "the spot is indoors";
        return check;
    }
    if (status.liquidStatus != LIQUID_MAP_NO_WATER)
    {
        check.reason = "the spot is in water";
        return check;
    }

    for (uint32 i = 0; i < 8; ++i)
    {
        float const angle = float(i) * 0.7853981633974483f;
        float const sx = x + CAMP_SPOT_APPROACH_RADIUS_YD * std::cos(angle);
        float const sy = y + CAMP_SPOT_APPROACH_RADIUS_YD * std::sin(angle);
        PositionFullTerrainStatus around;
        map->GetFullTerrainStatusForPosition(phase, sx, sy, status.floorZ + 1.0f, around);
        if (!IsCampSpotApproachStepOk(status.floorZ, around.floorZ, CAMP_MAX_SLOPE_Z_DIFF_YD))
        {
            check.reason = "the approach is too steep or has no floor";
            return check;
        }
        if (!around.outdoors || around.liquidStatus != LIQUID_MAP_NO_WATER)
        {
            check.reason = "the approach is indoors or in water";
            return check;
        }
    }

    uint32 const derivedZone = TopLevelZone(map->GetZoneId(phase, x, y, z));
    if (derivedZone == 0)
    {
        check.reason = "the spot is outside every zone";
        return check;
    }

    std::lock_guard<std::mutex> lock(m_spotsMutex);
    std::vector<CampSpot> const& spots = existing ? *existing : m_spots;
    for (CampSpot const& other : spots)
    {
        if (other.map != mapId)
            continue;
        float const dx = other.x - x;
        float const dy = other.y - y;
        float const dz = other.z - z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) < CAMP_SPOT_MIN_SPACING_YD)
        {
            check.reason = "another camp spot is within 50 yd";
            return check;
        }
    }

    check.ok = true;
    check.zoneId = derivedZone;
    check.floorZ = status.floorZ;
    return check;
}

void CampMgr::SetActiveCamp(ActiveCampInfo const& info)
{
    std::lock_guard<std::mutex> lock(m_activeMutex);
    m_activeCamps[info.botGuid] = info;
}

void CampMgr::ClearActiveCamp(uint32 botGuid)
{
    std::lock_guard<std::mutex> lock(m_activeMutex);
    m_activeCamps.erase(botGuid);
}

std::vector<ActiveCampInfo> CampMgr::GetActiveCamps() const
{
    std::lock_guard<std::mutex> lock(m_activeMutex);
    std::vector<ActiveCampInfo> out;
    out.reserve(m_activeCamps.size());
    for (auto const& kv : m_activeCamps)
        out.push_back(kv.second);
    return out;
}

size_t CampMgr::GetSpotCount() const
{
    std::lock_guard<std::mutex> lock(m_spotsMutex);
    return m_spots.size();
}

}  // namespace TortoiseBots
