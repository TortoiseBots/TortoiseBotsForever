#include "playerbot/playerbot.h"
#include "TradeAction.h"
#include "playerbot/strategy/ItemVisitors.h"
#include "host/TbAddonTrade.h"
#include "ObjectAccessor.h"
#include "TradeData.h"
#include "TradePackets.h"

using namespace ai;

bool TradeAction::Execute(Event& event)
{
    std::string text = event.GetParam();
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();

    // A money-only line goes through the host request: it refuses an amount the bot cannot fill and applies the pool
    // bot's trade-window rules, so this word and `.bot trade` observe the same limits.
    if (uint32 const copper = chat->parseMoney(text))
    {
        IterateItemsMask const moneyMask = IterateItemsMask((uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
        if (ai->InventoryParseItems(text, moneyMask).empty())
        {
            std::string code, detail, openedWith;
            if (!TortoiseBots::trade::Request(requester, bot, code, detail, openedWith, copper))
            {
                ai->TellPlayer(requester, detail.empty() ? "I cannot open that trade." : detail);
                return false;
            }
            ai->TellPlayer(requester, ChatHelper::formatMoney(copper) + " is on my side of the trade window.");
            return true;
        }
    }

    if (!bot->GetTrader())
    {
        std::list<ObjectGuid> guids = chat->parseGameobjects(text);
        Player* player = nullptr;

        for (auto& guid : guids)
        {
            if (guid.IsPlayer())
            {
                player = ObjectAccessor::FindPlayer(guid);
            }
        }

        if (!player)
        {
            player = requester;
        }

        if (!player || player == bot)
        {
            ai->TellPlayer(requester, "Whom should I trade with?", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return false;
        }

        if (!player->GetTrader())
        {
            WorldPackets::Trade::InitiateTrade packet{ WorldPacket(CMSG_INITIATE_TRADE) };
            packet.Guid = player->GetGUID();
            bot->GetSession()->HandleInitiateTradeOpcode(packet);
            return true;
        }
        else if (player->GetTrader() != bot)
        {
            ai->TellPlayer(requester, "You are already trading with someone else", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return false;
        }
    }

    uint32 copper = chat->parseMoney(text);
    if (copper > 0)
    {
        WorldPackets::Trade::SetTradeGold packet{ WorldPacket(CMSG_SET_TRADE_GOLD) };
        packet.Coinage = copper;
        bot->GetSession()->HandleSetTradeGoldOpcode(packet);
    }

    size_t pos = text.rfind(" ");
    int count = pos != std::string::npos ? atoi(text.substr(pos + 1).c_str()) : 1;

    IterateItemsMask mask = IterateItemsMask((uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP | (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
    std::list<Item*> found = ai->InventoryParseItems(text, mask);
    if (found.empty())
    {
        if (copper > 0)
        {
            ai->TellPlayer(requester, "Trade window is ready", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return true;
        }

        ai->TellPlayer(requester, "I have no such item to trade", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    int traded = 0;
    for (std::list<Item*>::iterator i = found.begin(); i != found.end(); i++)
    {
        Item* item = *i;

        // Never trade away order stock.
        if (bot->GetGuildId() && GuildOrderConsumesItem(bot, item->GetEntry()))
            continue;

        if (!bot->GetTrader() || item->IsInTrade())
            continue;

        int8 slot = item->CanBeTraded() ? -1 : TRADE_SLOT_NONTRADED;
        if (TradeItem(*item, slot) && slot != TRADE_SLOT_NONTRADED && ++traded >= count)
            break;
    }

    ai->TellPlayer(requester, "Trade window is ready", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    return true;
}

bool TradeAction::TradeItem(const Item& item, int8 slot)
{
    int8 tradeSlot = -1;
    Item* itemPtr = const_cast<Item*>(&item);

    TradeData* pTrade = bot->GetTradeData();
    if (!pTrade)
        return false;

    if ((slot >= 0 && slot < TRADE_SLOT_COUNT) && pTrade->GetItem(TradeSlots(slot)) == NULL)
        tradeSlot = slot;

    if (slot == TRADE_SLOT_NONTRADED)
        pTrade->SetItem(TradeSlots(TRADE_SLOT_NONTRADED), itemPtr);
    else
    {
        for (uint8 i = 0; i < TRADE_SLOT_TRADED_COUNT && tradeSlot == -1; i++)
        {
            if (pTrade->GetItem(TradeSlots(i)) == itemPtr)
            {
                tradeSlot = i;

                WorldPackets::Trade::ClearTradeItem packet{ WorldPacket(CMSG_CLEAR_TRADE_ITEM) };
                packet.TradeSlot = static_cast<uint8>(tradeSlot);
                bot->GetSession()->HandleClearTradeItemOpcode(packet);
                pTrade->SetItem(TradeSlots(i), NULL);
                return true;
            }
        }

        for (uint8 i = 0; i < TRADE_SLOT_TRADED_COUNT && tradeSlot == -1; i++)
        {
            if (pTrade->GetItem(TradeSlots(i)) == NULL)
            {
                tradeSlot = i;
            }
        }
    }

    if (tradeSlot == -1) return false;

    if (slot == TRADE_SLOT_NONTRADED)
        return true;

    WorldPackets::Trade::SetTradeItem packet{ WorldPacket(CMSG_SET_TRADE_ITEM) };
    packet.TradeSlot = static_cast<uint8>(tradeSlot);
    packet.PackSlot = item.GetBagSlot();
    packet.ItemSlotInPack = item.GetSlot();
    bot->GetSession()->HandleSetTradeItemOpcode(packet);
    return true;
}
