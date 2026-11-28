#pragma once
#include "GameObject.h"
#include "ObjectGuid.h"
#include "Player.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace tbhost
{
namespace guild
{

// The guild-bank seam the banker leg uses: the banker it finds and the money
// the next withdrawal may move.
struct FakeBankState
{
    GameObject* banker = nullptr;
    uint32_t withdrawable = 0;
    bool refuseWithdraw = false;
    std::vector<uint32_t> withdrawals;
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

inline uint32_t WithdrawMoney(Player* bot, ObjectGuid const&, uint64_t copper,
    std::string* failReason = nullptr)
{
    FakeBankState& bank = BankState();
    if (!bot || bank.refuseWithdraw || !copper || copper > bank.withdrawable)
    {
        if (failReason)
            *failReason = "core-refused";
        return 0;
    }
    uint32_t const moved = uint32_t(std::min<uint64_t>(copper, bank.withdrawable));
    bot->money += moved;
    bank.withdrawable -= moved;
    bank.withdrawals.push_back(moved);
    return moved;
}

} // namespace guild
} // namespace tbhost
