#pragma once

#include <cstdint>
#include <vector>

#include "MoveSpline.h"

class Player;

namespace Movement
{
class MoveSplineInit
{
public:
    explicit MoveSplineInit(Player* unit) : _unit(unit) {}
    void MovebyPath(std::vector<G3D::Vector3> const& path) { _path = path; }
    void SetWalk(bool) {}
    int32_t Launch();

private:
    Player* _unit;
    std::vector<G3D::Vector3> _path;
};
}
