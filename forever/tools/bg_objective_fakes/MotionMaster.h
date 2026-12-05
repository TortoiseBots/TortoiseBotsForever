#pragma once

#include <cstdint>

enum MovementGeneratorType : uint8_t
{
    IDLE_MOTION_TYPE = 0,
    CHASE_MOTION_TYPE = 5,
    POINT_MOTION_TYPE = 8,
    EFFECT_MOTION_TYPE = 16,
};

enum MovementGeneratorPriority : uint8_t
{
    MOTION_PRIORITY_NONE = 0,
    MOTION_PRIORITY_NORMAL = 64,
    MOTION_PRIORITY_HIGHEST = 128,
};

// The core's priority clear: a normal-priority generator (a chase) goes, a highest-priority one (fear, confusion) stays. The
// module must never call the argument-less Clear, which drops both.
class MotionMaster
{
public:
    MovementGeneratorType GetCurrentMovementGeneratorType() const { return currentType; }

    void Clear()
    {
        ++fullClears;
        chaseActive = false;
        controlledActive = false;
    }

    void Clear(MovementGeneratorPriority priority)
    {
        ++priorityClears;
        if (priority == MOTION_PRIORITY_NORMAL)
            chaseActive = false;
        else if (priority == MOTION_PRIORITY_HIGHEST)
            controlledActive = false;
    }

    MovementGeneratorType currentType = IDLE_MOTION_TYPE;
    bool chaseActive = false;
    bool controlledActive = false;
    int fullClears = 0;
    int priorityClears = 0;
};
