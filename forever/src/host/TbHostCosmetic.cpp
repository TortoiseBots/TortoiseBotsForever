#include "host/TbCoreGlue.h"
#include "host/TbHostCosmetic.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbHostCosmeticPure.h"

#include "TbBotMgr.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "runtime/ClaimLifecycle.h"
#include "runtime/HireLifecycle.h"

#include "Player.h"

namespace tbhost
{
namespace cosmetic
{
namespace
{
// ForeverCore's 1.60 client has no PLAYER_FLAGS_HIDE_HELM/CLOAK (those bits are
// war mode on this core): the visible item slot is what other clients draw for
// the head and back, and a zeroed slot draws nothing while the item stays
// equipped. The core rebuilds the slots from the equipped gear on every login,
// so a config change reaches an existing bot on its next login.
void ApplySlot(Player* bot, uint8 slot, bool hide)
{
    bot->SetVisibleItemSlot(slot, hide ? nullptr : bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
}
} // namespace

void ApplyOnLogin(Player* bot)
{
    if (!bot)
        return;

    ObjectGuid const guid = bot->GetGUID();
    LoginInputs in;
    in.poolBot = TortoiseBots::BotMgr::Instance().IsPoolBot(guid);
    in.hired = TortoiseBots::HireLifecycle::Instance().IsHired(guid);
    in.claimed = TortoiseBots::ClaimLifecycle::Instance().IsClaimed(uint32(guid.GetCounter()));
    in.showHelmet = sPlayerbotAIConfig.randomBotShowHelmet;
    in.showCloak = sPlayerbotAIConfig.randomBotShowCloak;

    LoginPlan const plan = PlanLogin(in);
    if (!plan.apply)
        return;

    ApplySlot(bot, EQUIPMENT_SLOT_HEAD, plan.hideHelmet);
    ApplySlot(bot, EQUIPMENT_SLOT_BACK, plan.hideCloak);
}

} // namespace cosmetic
} // namespace tbhost

#endif
