#include "playerbot/playerbot.h"
#include "ItemCountValue.h"
#include "host/TbItemTemplateHelpers.h"
#include "Objects/Item.h"
#include "Objects/Player.h"
#include <unordered_map>
#include <ctime>

using namespace ai;

static std::list<Item*> Find(PlayerbotAI* ai, std::string qualifier)
{
    std::list<Item*> result;
    Player* bot = ai->GetBot();
	IterateItemsMask mask = IterateItemsMask((uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP | (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
    result = ai->InventoryParseItems(qualifier, mask);
    return result;
}

uint32 ItemCountValue::Calculate()
{
    uint32 count = 0;
    std::list<Item*> items = Find(ai, qualifier);
    for (Item* item : items)
        count += item->GetCount();

    return count;
}

std::list<Item*> InventoryItemValue::Calculate()
{
    return Find(ai, qualifier);
}

std::list<Item*> EquipedUsableTrinketValue::Calculate()
{
	std::list<Item*> trinkets;
	std::list<Item*> result;

	Player* bot = ai->GetBot();

	if (Item* trinket1 = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TRINKET1))
		trinkets.push_back(trinket1);

	if (Item* trinket2 = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TRINKET2))
		trinkets.push_back(trinket2);

	if (trinkets.empty())
		return result;

	for (Item * item : trinkets)
	{
		ItemTemplate const* proto = item->GetTemplate();

		for (ItemEffectEntry const* effect : proto->Effects)
		{
			uint32 const spellId = tbhost::GetItemEffectSpellId(effect);
			if (effect && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE &&
				spellId > 0 &&
                sServerFacade.IsSpellReady(bot, spellId))
			{
				result.push_back(item);
			}
		}
	}

	return result;
}
