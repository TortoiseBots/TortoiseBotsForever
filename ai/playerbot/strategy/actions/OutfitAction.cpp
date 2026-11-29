#include "playerbot/playerbot.h"
#include "OutfitAction.h"
#include "playerbot/strategy/ItemVisitors.h"
#include "playerbot/strategy/values/OutfitListValue.h"
#include "UnequipAction.h"
#include "host/cmd/TbOutfitCommandPure.h"

using namespace ai;
using TortoiseBots::outfit::Command;
using TortoiseBots::outfit::Verb;

bool OutfitAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    Command const command = TortoiseBots::outfit::Parse(event.GetParam());

    switch (command.verb)
    {
        case Verb::Usage:
            ai->TellPlayer(requester, "outfit <name> <item links> to save items");
            ai->TellPlayer(requester, "outfit <name> to wear the set");
            ai->TellPlayer(requester, "outfit <name> -<item links> to remove items");
            ai->TellPlayer(requester, "outfit list, outfit <name> reset to forget one");
            return true;

        case Verb::List:
            List(requester);
            return true;

        case Verb::Save:
        {
            // The stored `name=id,id` form, as the list prints it: saved back verbatim.
            ItemIds const items = ai->InventoryParseOutfitItems(command.items);
            Save(command.name, items);
            std::ostringstream out;
            out << "Setting outfit " << command.name;
            ai->TellPlayer(requester, out);
            return true;
        }

        case Verb::Equip:
        {
            ItemIds const outfit = ai->InventoryFindOutfitItems(command.name);
            if (outfit.empty())
            {
                ai->TellPlayer(requester, "I have no outfit named " + command.name);
                return true;
            }

            std::ostringstream out;
            out << "Equipping outfit " << command.name;
            ai->TellPlayer(requester, out);
            EquipItems(requester, outfit);
            return true;
        }

        case Verb::Replace:
        {
            ItemIds const outfit = ai->InventoryFindOutfitItems(command.name);
            if (outfit.empty())
            {
                ai->TellPlayer(requester, "I have no outfit named " + command.name);
                return true;
            }

            std::ostringstream out;
            out << "Replacing current equip with outfit " << command.name;
            ai->TellPlayer(requester, out);
            for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            {
                if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                    UnequipAction::UnequipItem(ai, requester, item, true);
            }
            EquipItems(requester, outfit);
            return true;
        }

        case Verb::Reset:
        {
            // The "forget this set" verb: an empty set is what Save() erases.
            std::ostringstream out;
            out << "Resetting outfit " << command.name;
            ai->TellPlayer(requester, out);
            Save(command.name, ItemIds());
            return true;
        }

        case Verb::Update:
        {
            std::ostringstream out;
            out << "Updating outfit " << command.name << " with the worn items";
            ai->TellPlayer(requester, out);
            Update(command.name);
            return true;
        }

        case Verb::Add:
        case Verb::Remove:
        {
            ItemIds const items = chat->parseItems(command.items);
            if (items.empty())
            {
                ai->TellPlayer(requester, "No item links in that line");
                return true;
            }

            ItemIds outfit = ai->InventoryFindOutfitItems(command.name);
            for (ItemIds::const_iterator i = items.begin(); i != items.end(); ++i)
            {
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(*i);
                std::ostringstream out;
                if (proto)
                    out << ChatHelper::formatItem(proto);
                else
                    out << *i;
                if (command.verb == Verb::Remove)
                {
                    outfit.erase(*i);
                    out << " removed from ";
                }
                else
                {
                    outfit.insert(*i);
                    out << " added to ";
                }
                out << command.name;
                ai->TellPlayer(requester, out);
            }
            Save(command.name, outfit);
            return true;
        }
    }

    return true;
}

void OutfitAction::Save(std::string const& name, ItemIds const& items)
{
    Outfit& outfits = AI_VALUE(Outfit&, "outfit list");
    for (Outfit::iterator i = outfits.begin(); i != outfits.end(); ++i)
    {
        if (name == ai->InventoryParseOutfitName(*i))
        {
            outfits.erase(i);
            break;
        }
    }

    if (items.empty())
    {
        if (!sPlayerbotAIConfig.bExplicitDbStoreSave)
            sPlayerbotDbStore.Save(ai);
        return;
    }

    std::ostringstream out;
    out << name << "=";
    bool first = true;
    for (ItemIds::const_iterator i = items.begin(); i != items.end(); ++i)
    {
        if (first) first = false; else out << ",";
        out << *i;
    }
    outfits.push_back(out.str());

    if (!sPlayerbotAIConfig.bExplicitDbStoreSave)
        sPlayerbotDbStore.Save(ai);
}

void OutfitAction::List(Player* requester)
{
    Outfit& outfits = AI_VALUE(Outfit&, "outfit list");
    if (outfits.empty())
    {
        ai->TellPlayer(requester, "No outfits saved");
        return;
    }

    for (Outfit::iterator i = outfits.begin(); i != outfits.end(); ++i)
    {
        std::string const name = ai->InventoryParseOutfitName(*i);
        ItemIds const items = ai->InventoryParseOutfitItems(*i);

        std::ostringstream out;
        out << name << ": ";
        for (ItemIds::const_iterator j = items.begin(); j != items.end(); ++j)
        {
            if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(*j))
                out << ChatHelper::formatItem(proto) << " ";
        }
        ai->TellPlayer(requester, out);
    }
}

void OutfitAction::Update(std::string const& name)
{
    ListItemsVisitor visitor;
    ai->InventoryIterateItems(&visitor, IterateItemsMask::ITERATE_ITEMS_IN_EQUIP);

    ItemIds items;
    for (std::map<uint32, int>::iterator i = visitor.items.begin(); i != visitor.items.end(); ++i)
        items.insert(i->first);

    Save(name, items);
}
