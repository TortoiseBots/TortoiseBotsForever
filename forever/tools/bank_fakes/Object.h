#pragma once
#include "ObjectGuid.h"

#include <cmath>
#include <cstdint>

// The part of WorldObject a host word uses: identity, position, phase and distances. The core's
// IsWithinDist/GetDistance are the plain 2D/3D point distances for the two kinds of object the bank test places.
class WorldObject
{
public:
    ObjectGuid guid;
    float posX = 0.0f;
    float posY = 0.0f;
    float posZ = 0.0f;
    uint32_t phase = 0;

    ObjectGuid GetGUID() const { return guid; }
    float GetPositionX() const { return posX; }
    float GetPositionY() const { return posY; }
    float GetPositionZ() const { return posZ; }

    bool InSamePhase(WorldObject const* other) const { return other && phase == other->phase; }

    float GetDistance(WorldObject const* other) const
    {
        if (!other)
            return 0.0f;
        float const dx = posX - other->posX;
        float const dy = posY - other->posY;
        float const dz = posZ - other->posZ;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    bool IsWithinDist(WorldObject const* other, float dist, bool is3D = false) const
    {
        if (!other)
            return false;
        if (is3D)
            return GetDistance(other) < dist;
        float const dx = posX - other->posX;
        float const dy = posY - other->posY;
        return std::sqrt(dx * dx + dy * dy) < dist;
    }
};
