#pragma once
#include "GameObject.h"
#include "MotionMaster.h"
#include "ObjectGuid.h"
#include <cstdint>

class Player
{
public:
    ObjectGuid guid;
    uint32_t guildId = 0;
    uint64_t money = 0;
    bool inWorld = true;
    bool hasMap = true;
    bool dead = false;
    bool inCombat = false;
    bool canInteractBanker = true;
    MotionMaster motion;

    ObjectGuid GetGUID() const { return guid; }
    uint32_t GetGuildId() const { return guildId; }
    uint64_t GetMoney() const { return money; }
    bool IsInWorld() const { return inWorld; }
    void* FindMap() const { return hasMap ? reinterpret_cast<void*>(1) : nullptr; }
    bool isDead() const { return dead; }
    bool IsInCombat() const { return inCombat; }
    MotionMaster* GetMotionMaster() { return &motion; }
    GameObject* GetGameObjectIfCanInteractWith(ObjectGuid const&, uint32_t) const
    {
        return canInteractBanker ? reinterpret_cast<GameObject*>(1) : nullptr;
    }
};
