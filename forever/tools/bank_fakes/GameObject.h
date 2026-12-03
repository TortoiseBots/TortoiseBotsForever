#pragma once
#include "Object.h"

#include <cstdint>

// The guild bank is a gameobject in ForeverCore; the bank word asks the guild seam for the nearest one to name its
// distance in the guild word's refusal.
inline constexpr uint32_t GAMEOBJECT_TYPE_GUILD_BANK = 34;

class GameObject : public WorldObject
{
public:
    bool spawned = true;
    uint32_t goType = GAMEOBJECT_TYPE_GUILD_BANK;

    bool isSpawned() const { return spawned; }
    uint32_t GetGoType() const { return goType; }
};
