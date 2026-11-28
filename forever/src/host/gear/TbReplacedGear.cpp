// The replaced-gear seam: runtime/ReplacedGear.h. One place decides whether a
// piece taken off a bot is stowed, mailed or destroyed, so every gear path
// answers the same question. Slice OFF: not compiled.
#include "host/TbCoreGlue.h"
#include "host/TbBackpackSlots.h"
#include "runtime/ReplacedGear.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include <cstddef>
#include <set>
#include <utility>
#include <vector>

#include "Bag.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "Item.h"
#include "Mail.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "WorldSession.h"

#include "TbBotMgr.h"
#include "runtime/ClaimLifecycle.h"
#include "runtime/HireLifecycle.h"

namespace TortoiseBots
{
namespace
{

bool HasLiveRealPlayerMaster(ObjectGuid botGuid)
{
    ObjectGuid const masterGuid = BotMgr::Instance().MasterOf(botGuid);
    if (masterGuid.IsEmpty())
        return false;
    Player* master = ObjectAccessor::FindPlayer(masterGuid);
    return master && HasNetworkTransportCompat(master->GetSession());
}

bool GroupHasRealPlayer(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (member && member != bot && member->IsInWorld() && HasNetworkTransportCompat(member->GetSession()))
            return true;
    }
    return false;
}

struct ThrowawayScope
{
    uint32_t guidLow;
    bool destroyAll;
    std::set<uint32_t> ownedBeforeScope;
};

// Gear paths run on the world thread and scopes never outlive the call.
std::vector<ThrowawayScope> g_throwawayScopes;

ThrowawayScope* FindThrowawayScope(uint32_t guidLow)
{
    for (auto it = g_throwawayScopes.rbegin(); it != g_throwawayScopes.rend(); ++it)
        if (it->guidLow == guidLow)
            return &*it;
    return nullptr;
}

void CollectOwnedItemGuids(Player* bot, std::set<uint32_t>& out)
{
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            out.insert(item->GetGUID().GetCounter());
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            out.insert(item->GetGUID().GetCounter());
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        Bag* container = bot->GetBagByPos(bag);
        if (!container)
            continue;
        for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
            if (Item* item = container->GetItemByPos(static_cast<uint8>(slot)))
                out.insert(item->GetGUID().GetCounter());
    }
}

void MailToOwner(Player* bot, Item* item)
{
    bot->MoveItemFromInventory(item->GetBagSlot(), item->GetSlot(), true);
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    item->DeleteFromInventoryDB(trans);
    item->SaveToDB(trans);
    MailDraft("Replaced equipment", "An item no longer worn is attached.")
        .AddItem(item)
        .SendMailTo(trans, MailReceiver(bot), MailSender(bot, MAIL_STATIONERY_GM), MAIL_CHECK_MASK_COPIED);
    CharacterDatabase.CommitTransaction(trans);
}

} // namespace

ThrowawayGearScope::ThrowawayGearScope(Player* bot, bool destroyAll)
    : m_guidLow(bot ? bot->GetGUID().GetCounter() : 0)
{
    if (!bot)
        return;
    ThrowawayScope scope;
    scope.guidLow = m_guidLow;
    scope.destroyAll = destroyAll;
    if (!destroyAll)
        CollectOwnedItemGuids(bot, scope.ownedBeforeScope);
    g_throwawayScopes.push_back(std::move(scope));
}

ThrowawayGearScope::~ThrowawayGearScope()
{
    for (size_t i = g_throwawayScopes.size(); i-- > 0;)
        if (g_throwawayScopes[i].guidLow == m_guidLow)
        {
            g_throwawayScopes.erase(g_throwawayScopes.begin() + i);
            return;
        }
}

ReplacedGearOutcome ReleaseReplacedItem(Player* bot, Item* item)
{
    if (!bot || !item)
        return ReplacedGearOutcome::Destroyed;

    ThrowawayScope* scope = FindThrowawayScope(bot->GetGUID().GetCounter());
    if (scope && DiscardsReplacedGear(true, scope->destroyAll,
            scope->ownedBeforeScope.count(item->GetGUID().GetCounter()) != 0))
    {
        bot->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
        return ReplacedGearOutcome::Destroyed;
    }

    ObjectGuid const botGuid = bot->GetGUID();
    bool const isBot = BotMgr::Instance().IsBot(botGuid);
    if (!KeepsReplacedGear(isBot, BotMgr::Instance().IsPoolBot(botGuid), HasLiveRealPlayerMaster(botGuid),
            HireLifecycle::Instance().IsHired(botGuid),
            ClaimLifecycle::Instance().IsClaimed(bot->GetGUID().GetCounter()),
            GroupHasRealPlayer(bot)))
    {
        bot->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
        return ReplacedGearOutcome::Destroyed;
    }

    uint8 const bag = item->GetBagSlot();
    uint8 const slot = item->GetSlot();
    ItemPosCountVec dest;
    if (bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) == EQUIP_ERR_OK)
    {
        // StoreItem (not MoveItemToInventory): the piece already has a
        // character_inventory row, so the save must run an UPDATE
        // (ITEM_CHANGED), not an INSERT (ITEM_NEW).
        bot->RemoveItem(bag, slot, true);
        bot->StoreItem(dest, item, true);
        return ReplacedGearOutcome::Stored;
    }

    MailToOwner(bot, item);
    return ReplacedGearOutcome::Mailed;
}

} // namespace TortoiseBots

#endif
