// The backpack this player really has.
//
// ForeverCore grants Player::GetInventorySlotCount() slots from
// INVENTORY_SLOT_ITEM_START: 16 by default, 20 on an account secured with an
// authenticator, more with the saddlebags aura. INVENTORY_SLOT_ITEM_END (63) is
// only the widest a backpack can ever get, so a scan to it reads the rows the
// player was never granted as empty and calls a full backpack one with room.
#pragma once

#include "Player.h"

namespace TortoiseBots
{

inline uint8 BackpackSlotEnd(Player const* player)
{
    return uint8(INVENTORY_SLOT_ITEM_START + player->GetInventorySlotCount());
}

} // namespace TortoiseBots
