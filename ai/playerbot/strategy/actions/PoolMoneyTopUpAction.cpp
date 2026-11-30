#include "playerbot/playerbot.h"
#include "PoolMoneyTopUpAction.h"
#include "playerbot/strategy/values/BudgetValues.h"
#include "host/TbPoolMoneyHost.h"
#include "../../../../runtime/ClaimLifecycle.h"
#include "../../../../runtime/PoolMoneyTopUpPolicy.h"

using namespace ai;

bool PoolMoneyTopUpAction::isUseful()
{
    if (!TortoiseBots::PoolMoneyTopUpDue(bot->GetLevel(), tbs_poolmoney::LastLevel(bot)))
        return false;

    return TortoiseBots::PoolMoneyTopUpEligible(sPlayerbotAIConfig.poolMoneyTopUp,
        tbs_poolmoney::IsPoolBot(bot),
        tbs_poolmoney::IsHired(bot),
        TortoiseBots::ClaimLifecycle::Instance().IsClaimed(bot->GetGUID().GetCounter()),
        ai->HasRealPlayerMaster(),
        ai->HasCheat(BotCheatMask::gold));
}

bool PoolMoneyTopUpAction::Execute(Event& event)
{
    uint32 const level = bot->GetLevel();
    // One look per level, also when the purse already covers the need.
    tbs_poolmoney::MarkLevel(bot, level);

    // The budget values cache for 60 s; the ding just changed the trainable ranks (and the level-scaled reserves), so
    // read them fresh. Once per level, so the recalculation is not a per-tick cost.
    for (NeedMoneyFor need : { NeedMoneyFor::repair, NeedMoneyFor::ammo, NeedMoneyFor::ah, NeedMoneyFor::guild })
        RESET_AI_VALUE2(uint32, "money needed for", (uint32)need);

    // Next trainer visit with the reserves the trip gate keeps aside first (repair - zero under the repair cheat -,
    // ammo, AH deposit, guild), then every trainable class rank. This is the same sum "total money needed for::spells"
    // makes from the budget values.
    uint32 visitNeed = tbs_poolmoney::NextClassTrainerCost(bot);
    for (NeedMoneyFor need : { NeedMoneyFor::repair, NeedMoneyFor::ammo, NeedMoneyFor::ah, NeedMoneyFor::guild })
        visitNeed += AI_VALUE2(uint32, "money needed for", (uint32)need);

    uint32 const topUpFloor = TortoiseBots::PoolMoneyTopUpFloor(visitNeed, level);
    uint64 const money = bot->GetMoney();
    uint32 const amount = TortoiseBots::PoolMoneyTopUpAmount(money, topUpFloor);
    if (!amount)
        return false;

    bot->SetMoney(money + amount);
    sPlayerbotAIConfig.logEvent(ai, "PoolMoneyTopUp", std::to_string(amount), std::to_string(topUpFloor));
    return true;
}
