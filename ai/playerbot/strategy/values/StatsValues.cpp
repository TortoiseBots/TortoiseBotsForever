
#include "playerbot/playerbot.h"
#include "host/TbBackpackSlots.h"
#include <memory>
#include "StatsValues.h"
#include "../../../runtime/HunterPetPolicy.h"

#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/actions/CheckMountStateAction.h"

using namespace ai;

namespace
{
// An item's durability and its maximum.
uint32 ItemDurability(Item const* item) { return *item->m_itemData->Durability; }
uint32 ItemMaxDurability(Item const* item) { return *item->m_itemData->MaxDurability; }
}

uint8 HealthValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return 100;
    return (static_cast<float> (target->GetHealth()) / target->GetMaxHealth()) * 100;
}

bool IsDeadValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return false;
    return sServerFacade.getDeathState(target) != ALIVE;
}

bool PetIsDeadValue::Calculate()
{
    // Hunters have no pet system before level 10 (Revive Pet auto-learns at
    // 10+, AutoLearnSpellAction.cpp:62): without this, a pet-less lowbie with
    // a stale character_pet row reads "pet dead" and loops a failing revive.
    if ((bot->GetLevel() < TortoiseBots::HUNTER_PET_MIN_LEVEL && bot->GetClass() == CLASS_HUNTER) || bot->IsMounted())
        return false;

    // A pet that is out reads by its own state; a hunter pet whose body is gone is read from its stable
    // row, where a pet with no health waits for Revive Pet.
    if (Pet* pet = bot->GetPet())
        return !pet->IsAlive();
    if (PetStable const* stable = bot->GetPetStable())
        for (Optional<PetStable::PetInfo> const& info : stable->ActivePets)
            if (info && info->Health == 0)
                return true;

    return false;
}

bool PetIsHappyValue::Calculate()
{
    if (!bot->GetPet())
        return true;

    return bot->GetPet()->GetHappinessState() == Pet::HAPPY;
}


uint8 RageValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return 0;
    return (target->GetPower(POWER_RAGE) / 10.0f);
}

uint8 EnergyValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return 0;
    return (static_cast<float> (target->GetPower(POWER_ENERGY)));
}

uint8 ManaValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return 100;
    if (!target->GetMaxPower(POWER_MANA))
        return 0;
    return (static_cast<float> (target->GetPower(POWER_MANA)) / target->GetMaxPower(POWER_MANA)) * 100;
}

bool HasManaValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return false;
    return target->GetPower(POWER_MANA);
}


uint8 ComboPointsValue::Calculate()
{
    Unit *target = GetTarget();
	if (!target || target->GetGUID() != bot->GetClassicComboTarget())
		return 0;

    return uint8(bot->GetPower(POWER_COMBO_POINTS));
}

bool IsMountedValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    if (target->IsMounted())
        return true;

    if (AI_VALUE2(uint32, "current mount speed", getQualifier()))
        return true;

    return false;
}


bool IsInCombatValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    if (sServerFacade.IsInCombat(target)) return true;

    if (target == bot)
    {
        Group* group = bot->GetGroup();
        if (group)
        {
            Group::MemberSlotList const& groupSlot = group->GetMemberSlots();
            for (Group::member_citerator itr = groupSlot.begin(); itr != groupSlot.end(); itr++)
            {
                Player *member = ObjectAccessor::FindPlayer(itr->guid);
                if (!member || member == bot) continue;

                if (sServerFacade.IsInCombat(member) &&
                    sServerFacade.IsDistanceLessOrEqualThan(sServerFacade.GetDistance2d(member, bot), sPlayerbotAIConfig.reactDistance)) return true;
            }
        }
    }

    return false;
}

uint8 BagSpaceValue::Calculate()
{
    uint32 totalused = 0, total = bot->GetInventorySlotCount();
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); slot++)
    {
        if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            totalused++;
    }

    uint32 totalfree = total - totalused;
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        const Bag* const pBag = (Bag*) bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
        if (pBag)
        {
            ItemTemplate const* pBagProto = pBag->GetTemplate();
            if (pBagProto->GetClass() == ITEM_CLASS_CONTAINER && pBagProto->GetSubClass() == ITEM_SUBCLASS_CONTAINER)
            {
                total += pBag->GetBagSize();
                totalfree += pBag->GetFreeSlots();
                totalused += pBag->GetBagSize() - pBag->GetFreeSlots();
            }
        }

    }

    return (static_cast<float> (totalused) / total) * 100;
}

uint8 DurabilityValue::Calculate()
{
    uint32 totalMax = 0, total = 0;

    for (int i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        uint16 pos = ((INVENTORY_SLOT_BAG_0 << 8) | i);
        Item* item = bot->GetItemByPos(pos);

        if (!item)
            continue;

        uint32 maxDurability = ItemMaxDurability(item);
        if (!maxDurability)
            continue;

        totalMax += maxDurability;

        uint32 curDurability = ItemDurability(item);

        total += curDurability;
    }

    if (total == 0)
        return 0;

    return (static_cast<float> (total) / totalMax) * 100;
}

uint8 DurabilityInventoryValue::Calculate()
{
    uint32 totalMax = 0, total = 0;

    for (uint8 i = EQUIPMENT_SLOT_START; i < TortoiseBots::BackpackSlotEnd(bot); ++i)
    {
        uint16 pos = ((INVENTORY_SLOT_BAG_0 << 8) | i);
        Item* item = bot->GetItemByPos(pos);

        if (!item)
            continue;

        uint32 maxDurability = ItemMaxDurability(item);
        if (!maxDurability)
            continue;

        totalMax += maxDurability;

        uint32 curDurability = ItemDurability(item);

        total += curDurability;
    }

    if (total == 0)
        return 0;

    return (static_cast<float> (total) / totalMax) * 100;
}

uint8 LowestDurabilityValue::Calculate()
{
    uint32 durabilityPercent, minDurabilityPercent = 100;

    for (uint8 i = EQUIPMENT_SLOT_START; i < TortoiseBots::BackpackSlotEnd(bot); ++i)
    {
        uint16 pos = ((INVENTORY_SLOT_BAG_0 << 8) | i);
        Item* item = bot->GetItemByPos(pos);

        if (!item)
            continue;

        uint32 maxDurability = ItemMaxDurability(item);
        if (!maxDurability)
            continue;

        uint32 curDurability = ItemDurability(item);

        durabilityPercent = (static_cast<float> (curDurability) / maxDurability) * 100;

        if (durabilityPercent < minDurabilityPercent)
            minDurabilityPercent = durabilityPercent;
    }

    return minDurabilityPercent;
}

uint8 SpeedValue::Calculate()
{
    Unit* target = GetTarget();
    if (!target)
        return 100;

    return (uint8) (100.0f * target->GetSpeedRate(MOVE_RUN));
}
