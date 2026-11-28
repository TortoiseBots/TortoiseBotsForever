#pragma once
#include "GameObject.h"
#include "ObjectGuid.h"
#include "Player.h"
#include <cstdint>
#include <string>
#include <vector>

namespace tbhost
{
namespace guild
{

struct FakeBankState
{
    GameObject* banker = nullptr;
    std::vector<uint64_t> deposits;
    bool refuseDeposit = false;
};

inline FakeBankState& BankState()
{
    static FakeBankState state;
    return state;
}

inline GameObject* FindGuildBanker(Player*, float)
{
    return BankState().banker;
}

inline bool DepositMoney(Player* bot, ObjectGuid const&, uint64_t copper, std::string* failReason = nullptr)
{
    if (BankState().refuseDeposit || !bot || bot->money < copper || copper == 0)
    {
        if (failReason)
            *failReason = "refused";
        return false;
    }
    bot->money -= copper;
    BankState().deposits.push_back(copper);
    return true;
}

} // namespace guild
} // namespace tbhost
