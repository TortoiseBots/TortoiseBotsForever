#pragma once

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "GameObject.h"
#include "MoveSpline.h"
#include "MotionMaster.h"
#include "ObjectGuid.h"

class GameObject;

enum UnitState : uint32_t
{
    UNIT_STATE_STUNNED = 0x00000008,
    UNIT_STATE_FLEEING = 0x00000080,
    UNIT_STATE_ROOT = 0x00000400,
    UNIT_STATE_CONFUSED = 0x00000800,
    UNIT_STATE_POSSESSED = 0x00010000,
    UNIT_STATE_CONTROLLED = UNIT_STATE_CONFUSED | UNIT_STATE_STUNNED | UNIT_STATE_FLEEING,
};

class Player
{
public:
    Player() : movespline(std::make_unique<Movement::MoveSpline>()) {}

    ObjectGuid GetGUID() const { return ObjectGuid(guidLow); }

    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }
    uint32_t GetMapId() const { return mapId; }

    bool IsInWorld() const { return inWorld; }
    bool IsAlive() const { return alive; }
    bool IsInCombat() const { return inCombat; }
    bool HasUnitState(uint32_t states) const { return (state & states) != 0; }
    bool IsCharmed() const { return charmed; }
    bool isPossessed() const { return possessed; }

    MotionMaster* GetMotionMaster() { return &motionMaster; }

    void StopMoving()
    {
        ++stopCalls;
        if (movespline->HasStarted())
            movespline->started = false;
        movespline->finalized = true;
    }

    float GetExactDist(float toX, float toY, float toZ) const
    {
        float const dx = x - toX;
        float const dy = y - toY;
        float const dz = z - toZ;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    void GetGameObjectListWithEntryInGrid(std::vector<GameObject*>& found, uint32_t entry, float) const
    {
        found.clear();
        for (GameObject* object : nearbyGameObjects)
            if (object && object->GetEntry() == entry)
                found.push_back(object);
    }

    uint32_t guidLow = 1;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint32_t mapId = 0;
    bool inWorld = true;
    bool alive = true;
    bool inCombat = false;
    bool charmed = false;
    bool possessed = false;
    uint32_t state = 0;
    int stopCalls = 0;
    std::unique_ptr<Movement::MoveSpline> movespline;
    MotionMaster motionMaster;
    Movement::PointsArray lastLaunchedPath;
    std::vector<GameObject*> nearbyGameObjects;   // what the grid search around this bot returns
};
