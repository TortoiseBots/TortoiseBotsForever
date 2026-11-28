#include "playerbot/playerbot.h"
#include "PoolGearTopUpAction.h"
#include "playerbot/ServerFacade.h"
#include "host/TbPoolGearHost.h"
#include "../../../../runtime/ClaimLifecycle.h"
#include "../../../../runtime/PoolGearTopUpPolicy.h"

using namespace ai;

bool PoolGearTopUpAction::isUseful()
{
    if (!TortoiseBots::PoolGearTopUpEligible(sPlayerbotAIConfig.poolGearTopUpOnLevel,
            tbs_poolgear::IsPoolBot(bot),
            tbs_poolgear::IsHired(bot),
            TortoiseBots::ClaimLifecycle::Instance().IsClaimed(bot->GetGUID().GetCounter()),
            ai->HasRealPlayerMaster()))
        return false;

    return TortoiseBots::PoolGearTopUpDue(bot->GetLevel(), tbs_poolgear::LastLevel(bot));
}

bool PoolGearTopUpAction::Execute(Event& event)
{
    // Worn gear is never changed in combat (#336, see EquipUpgradesAction):
    // a ding on the killing blow leaves the level open and the next
    // out-of-combat "equipment audit" picks it up.
    if (!sServerFacade.IsAlive(bot) || sServerFacade.IsInCombat(bot))
        return false;

    uint32 const level = bot->GetLevel();
    // Mark first: one attempt per level, also when no slot found a candidate,
    // so a slot the item cache cannot fill is not re-searched every audit.
    tbs_poolgear::MarkLevel(bot, level);

    uint32 const changed = tbs_poolgear::TopUp(bot, level);
    if (changed)
        sPlayerbotAIConfig.logEvent(ai, "PoolGearTopUp", std::to_string(level), std::to_string(changed));

    return changed > 0;
}
