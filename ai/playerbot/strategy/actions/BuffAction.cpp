
#include "playerbot/playerbot.h"
#include "BuffAction.h"

#include "host/TbItemTemplateHelpers.h"
#include "playerbot/strategy/values/ItemCountValue.h"

using namespace ai;

class FindBuffVisitor : public IterateItemsVisitor {
public:
    FindBuffVisitor(Player* bot) : IterateItemsVisitor(), bot(bot)
    {
    }

    virtual bool Visit(Item* item)
    {
        if (bot->CanUseItem(item->GetTemplate()) != EQUIP_ERR_OK)
            return true;

        ItemTemplate const* proto = item->GetTemplate();

        if (proto->GetClass() != ITEM_CLASS_CONSUMABLE)
            return true;

        if (proto->GetSubClass() != ITEM_SUBCLASS_ELIXIR &&
            proto->GetSubClass() != ITEM_SUBCLASS_FLASK &&
            proto->GetSubClass() != ITEM_SUBCLASS_SCROLL &&
            proto->GetSubClass() != ITEM_SUBCLASS_FOOD_DRINK &&
            proto->GetSubClass() != ITEM_SUBCLASS_CONSUMABLE_OTHER &&
            proto->GetSubClass() != ITEM_SUBCLASS_ITEM_ENHANCEMENT)
            return true;

        for (ItemEffectEntry const* effect : proto->Effects)
        {
            uint32 spellId = tbhost::GetItemEffectSpellId(effect);
            if (!spellId)
                continue;

            if (bot->HasAura(spellId))
                return true;

            Item* itemForSpell = *PlayerbotAIStorage::Instance().GetAI(bot)->GetAiObjectContext()->GetValue<Item*>("item for spell", spellId);
            if (itemForSpell && itemForSpell->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
                return true;

            if (items.find(proto->GetSubClass()) == items.end())
                items[proto->GetSubClass()] = std::list<Item*>();

            items[proto->GetSubClass()].push_back(item);
            break;
        }

        return true;
    }

public:
    std::map<uint32, std::list<Item*> > items;

private:
    Player* bot;
};

void BuffAction::TellHeader(uint32 subClass, Player* requester)
{
    switch (subClass)
    {
    case ITEM_SUBCLASS_ELIXIR:
        ai->TellPlayer(requester, "--- Elixir ---");
        return;
    case ITEM_SUBCLASS_FLASK:
        ai->TellPlayer(requester, "--- Flask ---");
        return;
    case ITEM_SUBCLASS_SCROLL:
        ai->TellPlayer(requester, "--- Scroll ---");
        return;
    case ITEM_SUBCLASS_FOOD_DRINK:
        ai->TellPlayer(requester, "--- Food ---");
        return;
    case ITEM_SUBCLASS_ITEM_ENHANCEMENT:
        ai->TellPlayer(requester, "--- Enchant ---");
        return;
    }
}

bool BuffAction::Execute(Event& event)
{
    std::string text = event.GetParam();
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();

    FindBuffVisitor visitor(bot);
    ai->InventoryIterateItems(&visitor, IterateItemsMask::ITERATE_ITEMS_IN_BAGS);

    if (visitor.items.empty())
    {
        ai->TellPlayer(requester, "I carry no buff items");
        return true;
    }

    uint32 oldSubClass = -1;
    for (std::map<uint32, std::list<Item*> >::iterator i = visitor.items.begin(); i != visitor.items.end(); ++i)
    {
        std::list<Item*> items = i->second;

        uint32 subClass = i->first;
        if (oldSubClass != subClass)
        {
            if (!items.empty())
            {
                TellHeader(subClass, requester);
            }

            oldSubClass = subClass;
        }
        for (std::list<Item*>::iterator j = items.begin(); j != items.end(); ++j)
        {
            Item* item = *j;
            std::ostringstream out;
            out << chat->formatItem(item, item->GetCount());
            ai->TellPlayer(requester, out);
        }
    }

    return true;
}
