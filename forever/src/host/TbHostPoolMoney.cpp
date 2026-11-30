// Host answers for the pool money top-up (runtime/PoolMoneyTopUpPolicy.h): the pool identity, the hired ledger, the
// in-memory per-level marker and the class-trainer price. Built only with TORTOISEBOTS_SLICE1 (CMakeLists.txt compiles
// forever/src/host/TbHost*.cpp in that build only).

#include "TbBotMgr.h"
#include "host/TbHostTravelPurposes.h"

#include "Player.h"

#include "runtime/HireLifecycle.h"

#include <map>

namespace tbs_poolmoney
{
namespace
{
// The last topped-up level is process-local: nothing here is saved, so a restart gives every bot one check at its
// current level.
std::map<uint32, uint32> s_lastTopUpLevel;
}

bool IsPoolBot(Player* bot)
{
    return bot && TortoiseBots::BotMgr::Instance().IsPoolBot(bot->GetGUID());
}

bool IsHired(Player* bot)
{
    return bot && TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID());
}

uint32 LastLevel(Player* bot)
{
    if (!bot)
        return 0;
    auto const it = s_lastTopUpLevel.find(bot->GetGUID().GetCounter());
    return it == s_lastTopUpLevel.end() ? 0 : it->second;
}

void MarkLevel(Player* bot, uint32 level)
{
    if (bot)
        s_lastTopUpLevel[bot->GetGUID().GetCounter()] = level;
}

uint32 NextClassTrainerCost(Player* bot)
{
    return bot ? tbhost::travel::NextClassTrainerCost(bot) : 0;
}
}
