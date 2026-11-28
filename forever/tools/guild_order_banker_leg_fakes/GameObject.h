#pragma once
#include "ObjectGuid.h"
#include <cstdint>

inline constexpr uint32_t GAMEOBJECT_TYPE_GUILD_BANK = 34;

class GameObject
{
public:
    ObjectGuid guid;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    ObjectGuid GetGUID() const { return guid; }
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }
};
