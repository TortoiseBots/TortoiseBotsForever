#pragma once
#include "ObjectGuid.h"
#include <cstdint>

class Player
{
public:
    ObjectGuid guid;
    uint32_t guildId = 0;

    ObjectGuid GetGUID() const { return guid; }
    uint32_t GetGuildId() const { return guildId; }
    bool IsInWorld() const { return true; }
    void* FindMap() const { return reinterpret_cast<void*>(1); }
};
