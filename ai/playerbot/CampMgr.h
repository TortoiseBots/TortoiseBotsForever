#pragma once

#include "Common.h"
#include "playerbot/policy/rpg/CampSpotLoaderPolicy.h"
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace TortoiseBots
{

struct CampSpot
{
    uint32 id = 0;
    uint32 map = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float orientation = 0.0f;
    uint32 zoneId = 0;
    std::string name;
    std::string note;
    uint8 source = 0;
};

struct ActiveCampInfo
{
    uint32 botGuid = 0;
    uint32 mapId = 0;
    uint32 zoneId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float orientation = 0.0f;
    std::string spotName;
};

// The command's answer to a candidate spot: the floor at the spot, outdoors, dry, the ground around it within the
// camp's slope limit, and no loaded spot within 50 yd. The loader does the shape, zone and spacing checks only: it can
// run on any thread and must not touch a map's grids. `mapUnavailable` means the map was not loaded.
struct CampSpotCheck
{
    bool ok = false;
    bool mapUnavailable = false;
    char const* reason = "";
    uint32 zoneId = 0;
    float floorZ = 0.0f;
};

class CampMgr
{
public:
    static CampMgr& Instance();

    void Load();

    std::optional<CampSpot> FindNearestSpot(uint32 mapId, float x, float y, float z, float maxRangeYd) const;
    std::optional<std::pair<CampSpot, float>> FindNearestSpotWithDist(uint32 mapId, float x, float y, float z, float maxRangeYd) const;
    std::optional<ActiveCampInfo> FindNearestActiveCamp(uint32 mapId, float x, float y, float z, float maxRangeYd,
        uint32 excludeBotGuid) const;
    void AddSpot(CampSpot const& spot);
    bool RemoveSpotById(uint32 id);
    std::vector<CampSpot> GetSpots() const;

    // One camp spot checked the way the loader checks it; the command that adds a spot calls this before writing a row.
    CampSpotCheck CheckSpot(uint32 mapId, float x, float y, float z, uint32 zoneId,
        std::vector<CampSpot> const* existing = nullptr) const;

    void SetActiveCamp(ActiveCampInfo const& info);
    void ClearActiveCamp(uint32 botGuid);
    std::vector<ActiveCampInfo> GetActiveCamps() const;
    size_t GetSpotCount() const;

private:
    CampMgr() = default;

    mutable std::mutex m_spotsMutex;
    std::vector<CampSpot> m_spots;

    mutable std::mutex m_activeMutex;
    std::unordered_map<uint32, ActiveCampInfo> m_activeCamps;
};

}  // namespace TortoiseBots

#define sCampMgr (::TortoiseBots::CampMgr::Instance())
