#pragma once

#include <cstdint>
#include <vector>

namespace G3D
{
class Vector3
{
public:
    Vector3() = default;
    Vector3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vector3 operator-(Vector3 const& other) const { return { x - other.x, y - other.y, z - other.z }; }
    float squaredLength() const { return x * x + y * y + z * z; }

    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};
}

namespace Movement
{
using PointsArray = std::vector<G3D::Vector3>;

class MoveSpline
{
public:
    uint32_t GetId() const { return id; }
    bool Finalized() const { return finalized; }
    bool HasStarted() const { return started; }

    uint32_t id = 0;
    bool finalized = true;
    bool started = false;
};
}
