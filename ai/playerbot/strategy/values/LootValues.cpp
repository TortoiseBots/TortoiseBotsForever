#include "playerbot/playerbot.h"
#include "host/TbGuidKey.h"
#include "host/TbItemTemplateHelpers.h"
#include "host/TbLootInspect.h"
#include "SharedValueContext.h"
#include "LootValues.h"
#include "playerbot/strategy/actions/LootAction.h"
#include "../../policy/loot/SkinningLootPolicy.h"
#include "../../policy/loot/LootViewRulePolicy.h"

using namespace ai;

// Penqle's Singleton<> requires an explicit instantiation in a .cpp file.
INSTANTIATE_SINGLETON_1(ai::SharedObjectContext);

// LootAccess methods read from the wrapped Loot* (proper accessor-based
// access; the original layout-cheat reinterpret_cast pattern was removed).

LootType LootAccess::lootType() const
{
	return loot ? loot->loot_type : LOOT_CORPSE;
}

std::vector<LootItem*> LootAccess::GetLootContentFor(Player* player) const
{
	return TortoiseBots::loot::LootContentFor(loot, player);
}

// Get loot status for a specified player.
// cmangos returned bitflags reflecting "has gold / not fully looted / contains FFA / etc."
// Derive the status from the per-player content list (shared items plus the
// core's per-player quest/FFA/conditional lists) and the group round-robin
// contract; do not route through the core's intentionally empty loot-view
// permission sentinel.
uint32 LootAccess::GetLootStatusFor(Player const* player) const
{
	return TortoiseBots::loot::LootStatusFor(loot, player, [this](Player* p) { return GetLootContentFor(p); });
}

// Is there is any loot available for provided player
bool LootAccess::IsLootedFor(Player const* player) const
{
	return (GetLootStatusFor(player) == 0);
}

bool LootAccess::IsLootedForAll() const
{
	if (!loot)
		return true;

	// Penqle's allowed-looters set is private; use the public IsAllowedLooter instead.
	// For our purposes (despawn timer), "looted for all" = no items left + no gold left.
	if (loot->gold > 0)
		return false;

	for (auto const& item : loot->items)
	{
		if (!item.is_looted)
			return false;
	}
	return true;
}

LootTemplateAccess const* DropMapValue::GetLootTemplate(ObjectGuid guid, LootType type)
{
	// ForeverCore keeps a loot template's rows private, so the template is built from the copy of the world's loot tables.
	return LootTemplateOfGuidCompat<LootTemplateAccess>(guid, type);
}

DropMap* ItemDropMapValue::Calculate()
{
	DropMap* dropMap = new DropMap;

	for (auto const& [itemId, tpl] : sObjectMgr->GetItemTemplateStore())
	{
		if (!tpl.HasFlag(ITEM_FLAG_HAS_LOOT))
			continue;

		LootTemplateAccess const* lTemplateA = DropMapValue::GetLootTemplate(TortoiseBots::guid::FromNumbers(HighGuid::Item, itemId, uint32(1)), LOOT_CORPSE);

		if (lTemplateA)
		{
			for (LootStoreItemCompat const& lItem : lTemplateA->Entries)
				dropMap->insert(std::make_pair(lItem.itemid, itemId));

			for (LootLootGroupAccess const& group : lTemplateA->Groups)
			{
				for (LootStoreItemCompat const& lItem : group.ExplicitlyChanced)
					dropMap->insert(std::make_pair(lItem.itemid, itemId));

				for (LootStoreItemCompat const& lItem : group.EqualChanced)
					dropMap->insert(std::make_pair(lItem.itemid, itemId));
			}
		}
	}

	return dropMap;
}

DropMap* DropMapValue::Calculate()
{
	DropMap* dropMap = new DropMap;

	int32 sEntry;

	for (uint32 entry = 0; entry < sCreatureStorage.GetMaxEntry(); entry++)
	{
		sEntry = entry;

		LootTemplateAccess const* lTemplateA = GetLootTemplate(TortoiseBots::guid::FromNumbers(HighGuid::Creature, entry, uint32(1)), LOOT_CORPSE);

		if (lTemplateA)
		{
			for (LootStoreItemCompat const& lItem : lTemplateA->Entries)
				dropMap->insert(std::make_pair(lItem.itemid, sEntry));

			for (LootLootGroupAccess const& group : lTemplateA->Groups)
			{
				for (LootStoreItemCompat const& lItem : group.ExplicitlyChanced)
					dropMap->insert(std::make_pair(lItem.itemid, sEntry));

				for (LootStoreItemCompat const& lItem : group.EqualChanced)
					dropMap->insert(std::make_pair(lItem.itemid, sEntry));
			}
		}
	}

	for (uint32 entry = 0; entry < sGOStorage.GetMaxEntry(); entry++)
	{
		sEntry = entry;

		LootTemplateAccess const* lTemplateA = GetLootTemplate(TortoiseBots::guid::FromNumbers(HighGuid::GameObject, entry, uint32(1)), LOOT_CORPSE);

		if (lTemplateA)
		{
			for (LootStoreItemCompat const& lItem : lTemplateA->Entries)
				dropMap->insert(std::make_pair(lItem.itemid, -sEntry));

			for (LootLootGroupAccess const& group : lTemplateA->Groups)
			{
				for (LootStoreItemCompat const& lItem : group.ExplicitlyChanced)
					dropMap->insert(std::make_pair(lItem.itemid, -sEntry));

				for (LootStoreItemCompat const& lItem : group.EqualChanced)
					dropMap->insert(std::make_pair(lItem.itemid, -sEntry));
			}
		}
	}

	// No item-sourced drops are merged: the shared "item drop map" context is not built here.
	return dropMap;
}

//What items does this entry have in its loot list?
std::list<int32> ItemDropListValue::Calculate()
{
	// The shared "drop map" context is not built here: no entry's loot list is known.
	return {};
}

//What items does this entry have in its loot list?
std::list<uint32> EntryLootListValue::Calculate()
{
	int32 entry = stoi(getQualifier());

	std::list<uint32> items;

	DropMap* dropMap = GAI_VALUE_COMPAT(DropMap*, "drop map");
	if (!dropMap)
		return {};
	for (auto it = dropMap->begin(); it != dropMap->end(); ++it)
	{
		if (it->second == entry)
		{
			items.push_back(it->first);
		}
	}

	return items;
}

//What is the item's loot chance?
float LootChanceValue::Calculate()
{
	int32 entry = getMultiQualifierInt(getQualifier(), 0, " ");
	uint32 itemId = getMultiQualifierInt(getQualifier(), 1, " ");

	LootTemplateAccess const* lTemplateA;

	if (entry > 0)
		lTemplateA = DropMapValue::GetLootTemplate(TortoiseBots::guid::FromNumbers(HighGuid::Creature, entry, uint32(1)), LOOT_CORPSE);
	else
		lTemplateA = DropMapValue::GetLootTemplate(TortoiseBots::guid::FromNumbers(HighGuid::GameObject, entry, uint32(1)), LOOT_CORPSE);

	if (lTemplateA)
	{
		for (auto& item : lTemplateA->Entries)
			if (item.itemid == itemId)
				return item.chance;

		for (LootLootGroupAccess const& group : lTemplateA->Groups)
		{
			for (LootStoreItemCompat const& item : group.ExplicitlyChanced)
				if (item.itemid == itemId)
					return item.chance;

			float equalChance = 100.0f / (float)group.EqualChanced.size();

			for (LootStoreItemCompat const& item : group.EqualChanced)
				if (item.itemid == itemId)
					return item.chance ? item.chance : equalChance;
		}
	}

	return 0.0f;
}

itemUsageMap EntryLootUsageValue::Calculate()
{
	// The shared "entry loot list" context is not built here.
	return itemUsageMap();
}

bool HasUpgradeValue::Calculate()
{
	// No entry's loot list is known here (the shared context is not built), so no upgrade is chased.
	return false;
}

//How many (stack) items can be looted while still having free space.
uint32 StackSpaceForItem::Calculate()
{
	uint32 maxValue = 999;

	uint32 itemId = stoi(getQualifier());

	ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);

	if (!proto)
		return maxValue;

	if (proto->GetMaxCount() > 0)
		return proto->GetMaxCount() - AI_VALUE2(uint32, "item count", proto->GetDefaultLocaleName());

	if (ai->HasActivePlayerMaster())
		return maxValue;

	if (AI_VALUE(uint8, "bag space") <= 80)
		return maxValue;

	uint32 maxStack = tbhost::GetItemStackable(proto);
	if (maxStack == 1)
		return 0;

	std::list<Item*> found = AI_VALUE2(std::list < Item*>, "inventory items", chat->formatItem(proto));

	maxValue = 0;

	for (auto stack : found)
		if (maxStack - stack->GetCount() > maxValue)
			maxValue = maxStack - stack->GetCount();

	return maxValue;
}

bool ShouldLootObject::Calculate()
{
	GuidPosition guid(TortoiseBots::loot::GuidFromQualifier(getQualifier()), WorldPosition(bot));

	if (!guid)
		return false;

	WorldObject* object = guid.GetWorldObject(bot->GetInstanceId());

	if (!object)
		return false;

	// Loot is stored directly on Creature/GameObject on T; F keeps it per looting player (a creature's loot for this bot, nullptr when it
	// has none; a game object's loot is not read).
	Loot* objLoot = TortoiseBots::loot::LootOfObject(object, bot);
	if (!objLoot)
    {
		// F: a creature with no loot for this bot, or a game object (not ported): nothing to take. T: never.
		if (TortoiseBots::loot::AbsentLootMeansNothingToTake(object))
			return false;

		if (!object->IsGameObject())
			return true;

		GameObject* go = static_cast<GameObject*>(object);

		if (go->GetGoType() != GAMEOBJECT_TYPE_GOOBER)
			return true;

		uint32 spellId = go->GetSpellId();

		if (!spellId)
            return true;

		SpellInfo const* lootSpell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);

		if (!lootSpell || lootSpell->GetEffects().empty() || lootSpell->GetEffects()[0].Effect != SPELL_EFFECT_CREATE_ITEM)
            return true;

		uint32 itemId = lootSpell->GetEffects()[0].ItemType;

		if (!AI_VALUE2(uint32, "stack space for item", itemId))
            return false;

        ItemQualifier ltemQualifier(itemId);

        if (!StoreLootAction::IsLootAllowed(ltemQualifier, ai))
            return false;

		return true;
    }

	Loot* objLoot2 = objLoot;
	if (objLoot2 && objLoot2->gold > 0)
		return true;

	// LootAccess wraps a Loot* now.
	if (!objLoot2)
		return false;

	LootAccess lootAccess(objLoot2);
	uint32 const gatherSkill = DecideGatherSkillForLoot((uint32)lootAccess.lootType(), object->IsGameObject(),
		object->IsGameObject() ? GetNodeGatherSkill(static_cast<GameObject*>(object)) : (uint32)SKILL_NONE);

	for (auto& lItem : lootAccess.GetLootContentFor(bot))
	{
		if (!lItem->itemid)
			continue;

		// A roll this bot won: the core keeps the slot for the winner alone, and the win already
		// decided the item is wanted (a greed win need not pass the loot filter). Only ask whether
		// it fits now; before the room-making pass it does not, and the corpse is not queued yet.
		if (!lItem->is_looted && !lItem->is_blocked && !lItem->rollWinnerGUID.IsEmpty() &&
			lItem->rollWinnerGUID == bot->GetGUID())
		{
			ItemPosCountVec dest;
			if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, lItem->itemid, lItem->count) == EQUIP_ERR_OK)
				return true;
			continue;
		}

		uint32 canLootAmount = AI_VALUE2(uint32, "stack space for item", lItem->itemid);

		if (canLootAmount < lItem->count)
			continue;

		ItemQualifier ltemQualifier(lItem);
        if (!ShouldSkipLootFilter((uint32)lootAccess.lootType(), object->IsGameObject(), gatherSkill) &&
            !StoreLootAction::IsLootAllowed(ltemQualifier, ai))
            continue;

        return true;
	}

	return false;
}

void ActiveRolls::CleanUp(Player* bot, LootRollMap& rollMap, ObjectGuid guid, uint32 slot)
{
	for (auto roll = rollMap.begin(); roll != rollMap.end();)
	{
		if (!guid.IsEmpty() && roll->first != guid)
		{
			++roll;
			continue;
		}

		if (slot && roll->second != slot)
		{
			++roll;
			continue;
		}

		Loot* loot = TortoiseBots::loot::LootOfGuid(bot, roll->first);
		if (!loot || roll->second >= loot->items.size() || loot->items[roll->second].is_looted)
		{
			roll = rollMap.erase(roll);
			continue;
		}

		if(!guid.IsEmpty())
		{
			roll = rollMap.erase(roll);
			continue;
		}

		++roll;
	}
}

std::string ActiveRolls::Format()
{
	std::ostringstream out;

	for (auto& roll : value)
	{
		WorldObject* wo = ai->GetWorldObject(roll.first);

		if (wo)
			out << wo->GetName();
		else
			out << roll.first.ToString();

		std::string itemLink;

		Loot* loot = TortoiseBots::loot::LootOfGuid(bot, roll.first);
		if (loot)
		{
			LootItem* item = roll.second < loot->items.size() ? &loot->items[roll.second] : nullptr;

			if (item)
			{
				ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item->itemid);

				if (proto)
				{
					itemLink = ChatHelper::formatItem(proto);
				}
			}
		}

		if (itemLink.empty())
			out << roll.second;
		else
			out << itemLink;

		out << ",";
	}

	return out.str();
}

std::string SeenNeedRolls::Format()
{
    std::ostringstream out;

    for (auto& roll : value)
        out << TortoiseBots::guid::Key(std::get<0>(roll.first)) << ":" << std::get<1>(roll.first) << ":" <<
            TortoiseBots::guid::Key(std::get<2>(roll.first)) << "=" << (uint32)roll.second << ",";

    return out.str();
}

std::string PendingWonLoot::Format()
{
    std::ostringstream out;

    for (auto const& entry : value)
        out << TortoiseBots::guid::Key(entry.lootGuid) << ":" << entry.slot << ":" << entry.itemId << "x" << entry.itemCount << ",";

    return out.str();
}
