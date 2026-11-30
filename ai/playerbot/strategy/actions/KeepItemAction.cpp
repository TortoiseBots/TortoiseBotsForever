#include "playerbot/playerbot.h"
#include "KeepItemAction.h"

#include "ForceItemUsageStore.h"
#include "KeepItemPolicy.h"
#include "playerbot/strategy/IterateItemsMask.h"
#include "playerbot/strategy/values/ItemUsageValue.h"

using namespace ai;

// The policy words and the stored pin share one numbering; a drift between them fails the build instead of pinning the wrong policy.
static_assert(static_cast<uint8>(keepitem::Pin::None) == static_cast<uint8>(ForceItemUsage::FORCE_USAGE_NONE), "keep pin None");
static_assert(static_cast<uint8>(keepitem::Pin::Keep) == static_cast<uint8>(ForceItemUsage::FORCE_USAGE_KEEP), "keep pin Keep");
static_assert(static_cast<uint8>(keepitem::Pin::Equip) == static_cast<uint8>(ForceItemUsage::FORCE_USAGE_EQUIP), "keep pin Equip");
static_assert(static_cast<uint8>(keepitem::Pin::Greed) == static_cast<uint8>(ForceItemUsage::FORCE_USAGE_GREED), "keep pin Greed");
static_assert(static_cast<uint8>(keepitem::Pin::Need) == static_cast<uint8>(ForceItemUsage::FORCE_USAGE_NEED), "keep pin Need");
static_assert(static_cast<uint8>(keepitem::Pin::Bag) == static_cast<uint8>(ForceItemUsage::FORCE_USAGE_BAG), "keep pin Bag");

namespace
{
ForceItemUsage ToForceUsage(keepitem::Pin pin)
{
    switch (pin)
    {
        case keepitem::Pin::Keep: return ForceItemUsage::FORCE_USAGE_KEEP;
        case keepitem::Pin::Equip: return ForceItemUsage::FORCE_USAGE_EQUIP;
        case keepitem::Pin::Greed: return ForceItemUsage::FORCE_USAGE_GREED;
        case keepitem::Pin::Need: return ForceItemUsage::FORCE_USAGE_NEED;
        case keepitem::Pin::Bag: return ForceItemUsage::FORCE_USAGE_BAG;
        case keepitem::Pin::None: break;
    }
    return ForceItemUsage::FORCE_USAGE_NONE;
}
}

bool KeepItemAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    keepitem::Command const command = keepitem::Parse(event.GetParam());
    if (!command.ok)
    {
        ai->TellPlayer(requester, "Usage: keep [none|keep|equip|bag|greed|need|?] [item link or name]");
        return false;
    }

    // An item link or item id first; otherwise a name or a word search across worn items, bags and bank.
    ItemIds ids = chat->parseItems(command.query);
    if (ids.empty() && !command.query.empty())
    {
        IterateItemsMask const mask = IterateItemsMask((uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP |
            (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS | (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BANK);
        for (Item* item : ai->InventoryParseItems(command.query, mask))
            ids.insert(item->GetEntry());
    }

    // `keep ?` with no item: every pin saved for this bot (each one is a qualified `force item usage` value).
    if (ids.empty() && command.list && command.query.empty())
    {
        for (std::string const& storedName : context->GetValues())
        {
            if (uint32 const itemId = keepitem::PinnedItemId(storedName))
                ids.insert(itemId);
        }
    }

    if (ids.empty())
    {
        ai->TellPlayer(requester, command.list && command.query.empty() ? "No items pinned." : "No items found.");
        return true;
    }

    if (command.list)
    {
        for (uint32 itemId : ids)
        {
            ForceItemUsage const usage = AI_VALUE2_EXISTS(ForceItemUsage, "force item usage", itemId, ForceItemUsage::FORCE_USAGE_NONE);
            ItemQualifier qualifier(itemId);
            std::ostringstream out;
            out << chat->formatItem(qualifier);
            out << ": " << keepitem::Label(keepitem::PinOfValue(static_cast<uint8>(usage))) << " the item.";
            ai->TellPlayer(requester, out.str());
        }
        return true;
    }

    ForceItemUsage const usage = ToForceUsage(command.pin);
    uint32 changed = 0;
    for (uint32 itemId : ids)
    {
        if (SetForceItemUsageIfChanged(ai, itemId, usage, false))
            changed++;
    }

    std::ostringstream out;
    out << changed;
    out << " items changed to: " << keepitem::Label(command.pin) << " the item.";
    ai->TellPlayer(requester, out.str());

    if (changed && !sPlayerbotAIConfig.bExplicitDbStoreSave)
        sPlayerbotDbStore.Save(ai);

    return true;
}
