#include "playerbot/playerbot.h"
#include "InventoryChangeFailureAction.h"

using namespace ai;

namespace
{
// The message lines, keyed by ForeverCore's InventoryResult (src/server/game/Entities/Item/ItemDefines.h). nullptr:
// there is no line for it, or it is not an equip/bag problem the owner can act on (the operation succeeded, a generic
// error).
char const* MessageFor(InventoryResult result)
{
    switch (result)
    {
    case EQUIP_ERR_CANT_EQUIP_LEVEL_I:
    case EQUIP_ERR_PURCHASE_LEVEL_TOO_LOW:
    case EQUIP_ERR_SCALING_STAT_ITEM_LEVEL_TOO_LOW:
        return "My level is too low";
    case EQUIP_ERR_CANT_EQUIP_SKILL:
        return "My skill level is too low";
    case EQUIP_ERR_WRONG_SLOT:
        return "Invalid slot";
    case EQUIP_ERR_BAG_FULL:
    case EQUIP_ERR_BAG_FULL_2:
    case EQUIP_ERR_BAG_FULL_3:
    case EQUIP_ERR_BAG_FULL_4:
    case EQUIP_ERR_BAG_FULL_5:
    case EQUIP_ERR_BAG_FULL_6:
    case EQUIP_ERR_BAG_FULL_7:
    case EQUIP_ERR_BAG_FULL_8:
    case EQUIP_ERR_BAG_FULL_9:
        return "My bags are full";
    case EQUIP_ERR_BAG_IN_BAG:
        return "This bag is not empty";
    case EQUIP_ERR_TRADE_EQUIPPED_BAG:
        return "Cannot trade equipped bags";
    case EQUIP_ERR_AMMO_ONLY:
        return "Invalid slot (only ammo is required)";
    case EQUIP_ERR_PROFICIENCY_NEEDED:
        return "I don't have necessary skill";
    case EQUIP_ERR_NO_SLOT_AVAILABLE:
    case EQUIP_ERR_NO_SLOT_AVAILABLE_2:
    case EQUIP_ERR_NO_SLOT_AVAILABLE_3:
        return "No equipment slot available";
    case EQUIP_ERR_CANT_EQUIP_EVER:
    case EQUIP_ERR_CANT_EQUIP_EVER_2:
        return "I will never be able to use this";
    case EQUIP_ERR_2HANDED_EQUIPPED:
        return "Cannot equip with two-handed weapon equipped";
    case EQUIP_ERR_2HSKILLNOTFOUND:
        return "I cannot dual-wield";
    case EQUIP_ERR_WRONG_BAG_TYPE:
    case EQUIP_ERR_WRONG_BAG_TYPE_2:
    case EQUIP_ERR_WRONG_BAG_TYPE_3:
        return "This item cannot go in this bag";
    case EQUIP_ERR_ITEM_MAX_COUNT:
        return "I can't carry anymore of those";
    case EQUIP_ERR_CANT_STACK:
    case EQUIP_ERR_CANT_STACK_2:
        return "Item cannot stack";
    case EQUIP_ERR_NOT_EQUIPPABLE:
        return "Item cannot be equipped";
    case EQUIP_ERR_CANT_SWAP:
        return "Cannot swap these items";
    case EQUIP_ERR_SLOT_EMPTY:
        return "Nothing to equip";
    case EQUIP_ERR_ITEM_NOT_FOUND:
    case EQUIP_ERR_ITEM_NOT_FOUND_2:
        return "Cannot find the item";
    case EQUIP_ERR_DROP_BOUND_ITEM:
        return "Cannot drop soulbound items";
    case EQUIP_ERR_OUT_OF_RANGE:
        return "I am out of range";
    case EQUIP_ERR_TOO_FEW_TO_SPLIT:
        return "Invalid split number";
    case EQUIP_ERR_SPLIT_FAILED:
        return "Cannot split this";
    case EQUIP_ERR_SPELL_FAILED_REAGENTS_GENERIC:
        return "Missing reagents";
    case EQUIP_ERR_NOT_ENOUGH_MONEY:
        return "Not enough money";
    case EQUIP_ERR_NOT_A_BAG:
        return "This is not a bag";
    case EQUIP_ERR_DESTROY_NONEMPTY_BAG:
        return "The bag is not empty";
    case EQUIP_ERR_NOT_OWNER:
        return "This is not my item";
    case EQUIP_ERR_ONLY_ONE_QUIVER:
        return "Only quiver can be equipped";
    case EQUIP_ERR_NO_BANK_SLOT:
        return "I must purchase the slot before";
    case EQUIP_ERR_NO_BANK_HERE:
        return "I am too far away from bank";
    case EQUIP_ERR_ITEM_LOCKED:
        return "This item is locked";
    case EQUIP_ERR_GENERIC_STUNNED:
        return "I am stunned";
    case EQUIP_ERR_PLAYER_DEAD:
        return "I am dead";
    case EQUIP_ERR_CLIENT_LOCKED_OUT:
    case EQUIP_ERR_CANT_DO_THAT_RIGHT_NOW:
    case EQUIP_ERR_CANT_DO_THAT_RIGHT_NOW_2:
        return "I can't do this right now";
    case EQUIP_ERR_INTERNAL_BAG_ERROR:
    case EQUIP_ERR_INTERNAL_BAG_ERROR_2:
        return "Internal error";
    case EQUIP_ERR_ONLY_ONE_BOLT:
        return "Only bolts are allowed";
    case EQUIP_ERR_ONLY_ONE_AMMO:
        return "Ammo pouch is allowed";
    case EQUIP_ERR_CANT_WRAP_STACKABLE:
    case EQUIP_ERR_CANT_WRAP_EQUIPPED:
    case EQUIP_ERR_CANT_WRAP_WRAPPED:
    case EQUIP_ERR_CANT_WRAP_BOUND:
    case EQUIP_ERR_CANT_WRAP_UNIQUE:
    case EQUIP_ERR_CANT_WRAP_BAGS:
        return "Item can't be wrapped";
    case EQUIP_ERR_LOOT_GONE:
        return "Already looted";
    case EQUIP_ERR_INV_FULL:
        return "My inventory is full";
    case EQUIP_ERR_BANK_FULL:
        return "My bank is full";
    case EQUIP_ERR_VENDOR_SOLD_OUT:
    case EQUIP_ERR_VENDOR_SOLD_OUT_2:
        return "That item is sold out";
    case EQUIP_ERR_OBJECT_IS_BUSY:
        return "This object is busy";
    case EQUIP_ERR_NOT_IN_COMBAT:
        return "I am not in combat";
    case EQUIP_ERR_NOT_WHILE_DISARMED:
        return "Cannot do while disarmed";
    case EQUIP_ERR_CANT_EQUIP_RANK:
        return "Not enough rank";
    case EQUIP_ERR_CANT_EQUIP_REPUTATION:
        return "Not enough reputation";
    case EQUIP_ERR_TOO_MANY_SPECIAL_BAGS:
        return "Too many special bags";
    case EQUIP_ERR_LOOT_CANT_LOOT_THAT_NOW:
        return "Cannot loot this right now";
    case EQUIP_ERR_ITEM_UNIQUE_EQUIPPABLE:
    case EQUIP_ERR_ITEM_UNIQUE_EQUIPPABLE_SOCKETED:
        return "I cannot equip more than one of those";
    case EQUIP_ERR_VENDOR_MISSING_TURNINS:
        return "I don't have the required items for that purchase";
    default:
        return nullptr;
    }
}
}

bool InventoryChangeFailureAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester)
        return false;

    // The host builds the packet with the core's int32 BagResult first (host/TbFeedback.h), as
    // InventoryChangeFailure::Write does.
    WorldPacket p(event.GetPacket());
    if (p.empty())
        return false;
    p.rpos(0);
    int32 result = 0;
    p >> result;

    char const* message = MessageFor(static_cast<InventoryResult>(result));
    if (!message)
        return false;

    ai->TellError(requester, message);
    return true;
}
