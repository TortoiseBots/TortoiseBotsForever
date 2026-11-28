#pragma once
#include "GameObject.h"
#include "MotionMaster.h"
#include "ObjectGuid.h"
#include <cstdint>

class Player
{
public:
    ObjectGuid guid;
    uint64_t money = 0;
    bool canInteractBanker = true;
    MotionMaster motion;

    ObjectGuid GetGUID() const { return guid; }
    uint64_t GetMoney() const { return money; }
    MotionMaster* GetMotionMaster() { return &motion; }
    GameObject* GetGameObjectIfCanInteractWith(ObjectGuid const&, uint32_t) const
    {
        return canInteractBanker ? reinterpret_cast<GameObject*>(1) : nullptr;
    }
};
