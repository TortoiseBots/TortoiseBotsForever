#pragma once
#include <cstdint>

class MotionMaster
{
public:
    uint32_t moveCount = 0;
    float lastX = 0.0f;
    float lastY = 0.0f;
    float lastZ = 0.0f;

    void MovePoint(uint32_t, float x, float y, float z)
    {
        ++moveCount;
        lastX = x;
        lastY = y;
        lastZ = z;
    }
};
