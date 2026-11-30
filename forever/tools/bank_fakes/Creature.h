#pragma once
#include "Object.h"

#include <cstdint>
#include <string>

class Creature : public WorldObject
{
public:
    std::string name;
    uint32_t npcFlags = 0;
    float combatReach = 1.5f;
    bool alive = true;

    bool IsAlive() const { return alive; }
    bool HasNpcFlag(uint32_t flags) const { return (npcFlags & flags) != 0; }
    std::string const& GetName() const { return name; }
};
