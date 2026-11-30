#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace TortoiseBots
{

// A camp spot is a campfire point on the ground of an open-world map. The loader accepts a row only when these checks
// pass; the command that adds a spot at the GameMaster's feet uses the same checks through CampMgr.
inline constexpr uint32_t CAMP_SPOT_MIN_MAP_ID = 0;
inline constexpr uint32_t CAMP_SPOT_MAX_MAP_ID = 1;
inline constexpr float CAMP_SPOT_MIN_SPACING_YD = 50.0f;
inline constexpr float CAMP_SPOT_FLOOR_TOLERANCE_YD = 2.0f;
inline constexpr float CAMP_SPOT_APPROACH_RADIUS_YD = 3.0f;
inline constexpr size_t CAMP_SPOT_NAME_MAX_LEN = 100;
inline constexpr size_t CAMP_SPOT_NOTE_MAX_LEN = 255;

enum class CampSpotRowProblem : uint8_t
{
    None = 0,
    MapNotAllowed,
    CoordinateInvalid,
    ZoneMissing,
    NameMissing,
    NameTooLong,
    NoteTooLong
};

inline bool IsCampSpotMapAllowed(uint32_t mapId)
{
    return mapId >= CAMP_SPOT_MIN_MAP_ID && mapId <= CAMP_SPOT_MAX_MAP_ID;
}

inline bool IsCampSpotCoordinateValid(float x, float y, float z)
{
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
           std::fabs(x) < 30000.0f && std::fabs(y) < 30000.0f && std::fabs(z) < 10000.0f;
}

inline bool IsCampSpotNameValid(std::string const& name)
{
    return !name.empty() && name.size() <= CAMP_SPOT_NAME_MAX_LEN;
}

inline CampSpotRowProblem ValidateCampSpotRow(uint32_t mapId,
                                               float x,
                                               float y,
                                               float z,
                                               uint32_t zoneId,
                                               std::string const& name,
                                               std::string const& note)
{
    if (!IsCampSpotMapAllowed(mapId))
        return CampSpotRowProblem::MapNotAllowed;
    if (!IsCampSpotCoordinateValid(x, y, z))
        return CampSpotRowProblem::CoordinateInvalid;
    if (zoneId == 0)
        return CampSpotRowProblem::ZoneMissing;
    if (name.empty())
        return CampSpotRowProblem::NameMissing;
    if (name.size() > CAMP_SPOT_NAME_MAX_LEN)
        return CampSpotRowProblem::NameTooLong;
    if (note.size() > CAMP_SPOT_NOTE_MAX_LEN)
        return CampSpotRowProblem::NoteTooLong;
    return CampSpotRowProblem::None;
}

inline char const* CampSpotRowProblemText(CampSpotRowProblem problem)
{
    switch (problem)
    {
        case CampSpotRowProblem::None:
            return "ok";
        case CampSpotRowProblem::MapNotAllowed:
            return "map is not an open-world map";
        case CampSpotRowProblem::CoordinateInvalid:
            return "a coordinate is not finite or outside the world";
        case CampSpotRowProblem::ZoneMissing:
            return "no zone";
        case CampSpotRowProblem::NameMissing:
            return "no name";
        case CampSpotRowProblem::NameTooLong:
            return "name is longer than 100 characters";
        case CampSpotRowProblem::NoteTooLong:
            return "note is longer than 255 characters";
    }
    return "unknown";
}

// The stored z must be on the floor: a row whose height is far above or below the ground is not a spot a bot can reach.
inline bool IsCampSpotFloorOnSpot(float rowZ, float floorZ)
{
    return floorZ > -100000.0f && std::fabs(floorZ - rowZ) <= CAMP_SPOT_FLOOR_TOLERANCE_YD;
}

// The walkable approach: the ground under the spot and under a ring of points around it must stay within the camp's
// slope limit, so the bot can step from the approach to the fire and to the seat.
inline bool IsCampSpotApproachStepOk(float spotFloorZ, float approachFloorZ, float maxDiffYd = 3.0f)
{
    return approachFloorZ > -100000.0f && std::fabs(approachFloorZ - spotFloorZ) <= maxDiffYd;
}

inline bool IsCampSpotSpacingOk(float distanceYd)
{
    return distanceYd >= CAMP_SPOT_MIN_SPACING_YD;
}

inline std::string FormatDefaultCampSpotName(std::string const& zoneName)
{
    std::string name = zoneName.empty() ? std::string("Camp") : (zoneName + " camp");
    if (name.size() > CAMP_SPOT_NAME_MAX_LEN)
        name.resize(CAMP_SPOT_NAME_MAX_LEN);
    return name;
}

}  // namespace TortoiseBots
