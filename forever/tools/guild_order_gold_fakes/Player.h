#pragma once
#include "ObjectGuid.h"
#include <cstdint>

class Player
{
public:
    ObjectGuid guid;
    uint32_t guildId = 0;
    uint64_t money = 0;

    ObjectGuid GetGUID() const { return guid; }
    uint32_t GetGuildId() const { return guildId; }
    uint64_t GetMoney() const { return money; }
};
