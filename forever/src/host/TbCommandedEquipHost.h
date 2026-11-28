// The commanded-bot auto-equip gate and the two item-equip calls the gear actions make: the typed auto-equip packet, the
// explicit `.tb gear upgrade` order that always runs, and the resist-set hold that keeps a bot in the set it was given.
#pragma once

#include "Define.h"
#include "ItemPackets.h"
#include "Player.h"

#include "host/TbCommandedEquipPure.h"
#include "host/TbResistGear.h"
#include "runtime/CommandedGroupQuery.h"

namespace tbs_w6
{
// Set while an explicit gear order runs (its writes are not "upgrades" the gate could refuse).
inline bool& ExplicitEquipOrderFlag()
{
    static bool active = false;
    return active;
}

struct ScopedExplicitEquipOrder
{
    bool prev;
    ScopedExplicitEquipOrder() : prev(ExplicitEquipOrderFlag()) { ExplicitEquipOrderFlag() = true; }
    ~ScopedExplicitEquipOrder() { ExplicitEquipOrderFlag() = prev; }
    ScopedExplicitEquipOrder(ScopedExplicitEquipOrder const&) = delete;
    ScopedExplicitEquipOrder& operator=(ScopedExplicitEquipOrder const&) = delete;
};

// TB parity: commanded bots self-equip iff AiPlayerbot.ClaimedBotSelfEquip (default 1); the switch is read in
// host/TbCommandedEquip.cpp.
bool CommandedBotSelfEquipEnabled();
}

namespace tbhost
{
namespace equip
{

// Auto-equip an item from a bag slot through the core's typed CMSG_AUTOEQUIP_ITEM handler.
inline void AutoEquip(Player* bot, uint8 bagIndex, uint8 slot)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
        return;
    WorldPackets::Item::AutoEquipItem packet{ WorldPacket(CMSG_AUTO_EQUIP_ITEM) };
    packet.PackSlot = bagIndex;
    packet.Slot = slot;
    packet.Inv.Items.push_back({ bagIndex, slot });
    bot->GetSession()->HandleAutoEquipItemOpcode(packet);
}

// A bot wearing a resist set the resist-gear host put on must not be "upgraded" back out of it mid-hold: the swap is not a
// gear choice the bot made, and the set comes off through Restore, which owns the hold.
inline bool MayAutoEquipUpgrades(Player* bot)
{
    if (!bot)
        return false;
    return TortoiseBots::commandedequip::MayCommandedBotAutoEquip(
        TortoiseBots::BotCommands::IsInCommandedGroup(bot),
        tbs_w6::CommandedBotSelfEquipEnabled(),
        tbs_w6::ExplicitEquipOrderFlag()) && !TortoiseBots::resistgear::Holding(bot);
}

}
}
