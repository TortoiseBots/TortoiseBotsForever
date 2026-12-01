// `.bot maintenance <bot>` (ticket #137, piece E): TB's HandleMaintenance (commands/Inventory.cpp:247) on the `.bot`
// surface. The field-kit steps are the shared host body (host/TbFieldKit.cpp) the hire provisioner and the hourly hire
// sweep use, so an owned bot and a hired companion get the same reagents, potions, named combat items, rations,
// bandages and thrown weapon; the class-consumable step is maintenance-only (TB's AddConsumables: weapon oils by class
// and spec, stones, rogue poisons). Repair and save are the core's own calls; the repair takes the Trinity third
// argument (no guild-bank repair) TB's two-argument call has no room for.
#include "host/player/TbUpkeep.h"

#include "host/TbFieldKit.h"

#include "Player.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PlayerbotFactory.h"
#endif

#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace upkeep
{

bool Run(Player* bot, Summary& summary)
{
    summary = Summary{};
    if (!bot || !bot->IsInWorld())
        return false;
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    summary.grantedItems += fieldkit::StockReagents(bot);
    summary.grantedItems += fieldkit::StockPotions(bot);
    summary.grantedItems += fieldkit::StockCombatItems(bot);
    summary.grantedItems += fieldkit::StockRations(bot);
    summary.grantedItems += fieldkit::StockConsumables(bot);
    summary.grantedItems += fieldkit::StockBandages(bot);
    PlayerbotFactory factory(bot, bot->GetLevel());
    factory.InitAmmo();
    summary.grantedItems += fieldkit::StockThrown(bot);
    bot->DurabilityRepairAll(false, 0.0f, false);
    summary.repaired = true;
    bot->SaveToDB();
    return true;
#else
    return false;
#endif
}

std::string Describe(Summary const& summary)
{
    std::string out = std::to_string(summary.grantedItems) + " item(s) granted";
    out += summary.repaired ? ", repaired, saved" : ", repair skipped";
    return out;
}

bool IsEnabled()
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    return sPlayerbotAIConfig.ownedBotMaintenanceEnabled;
#else
    return false;
#endif
}

} // namespace upkeep
} // namespace TortoiseBots
