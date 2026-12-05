#pragma once

#include <cstdint>

#include "ObjectGuid.h"

class GameObject;

struct GameObjectSpawnGroupData
{
    uint32_t groupId = 0;
};

struct GameObjectData
{
    GameObjectSpawnGroupData* spawnGroupData = nullptr;
};

enum GOState : uint8_t
{
    GO_STATE_ACTIVE = 0,
    GO_STATE_READY = 1,
};

enum LootState : uint8_t
{
    GO_NOT_READY = 0,
    GO_READY = 1,
    GO_ACTIVATED = 2,
    GO_JUST_DEACTIVATED = 3,
};

class GameObject
{
public:
    ObjectGuid GetGUID() const { return ObjectGuid(guidLow); }
    uint32_t GetEntry() const { return entry; }

    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }

    uint8_t GetGoState() const { return goState; }
    uint8_t getLootState() const { return lootState; }

    GameObjectData* GetGameObjectData() const { return &data; }

    uint32_t guidLow = 0;
    uint32_t entry = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint8_t goState = GO_STATE_READY;
    uint8_t lootState = GO_READY;
    mutable GameObjectData data;
};
