#pragma once

#include <cstdint>

#include "MoveSpline.h"

class Player;

enum PathType : uint8_t
{
    PATHFIND_NORMAL = 0,
    PATHFIND_NOPATH = 1,
};

namespace bgtest
{
inline bool pathOk = true;
inline Movement::PointsArray path;
}

class PathGenerator
{
public:
    explicit PathGenerator(Player*) {}

    bool CalculatePath(float, float, float, bool) const { return bgtest::pathOk; }
    PathType GetPathType() const { return PATHFIND_NORMAL; }
    Movement::PointsArray const& GetPath() const { return bgtest::path; }
};
