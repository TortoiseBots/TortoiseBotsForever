// The free-bot rpg layer's ForeverCore answers: gossip menu and emotes, the NPC interaction check, the duel area flag,
// the minecart block, and the trade window's two steps (typed packets the core's handlers take).
//
// Threading: world thread only (the engine tick and the command handlers).
#pragma once

#include "Creature.h"
#include "playerbot/GuidPosition.h"
#include "GossipDef.h"
#include "Player.h"
#include "TradeData.h"
#include "TradePackets.h"
#include "NPCPackets.h"
#include "WorldSession.h"

namespace tbhost
{
namespace rpg
{

// Talk to an NPC: the menu the handler leaves in PlayerTalkClass is what the rpg gossip trigger reads next, so the menus
// are cleared first, as the handler does.
inline void GossipHello(Player* bot, ObjectGuid const& guid)
{
    WorldSession* session = bot->GetSession();
    if (!session)
        return;
    if (bot->PlayerTalkClass)
        bot->PlayerTalkClass->ClearMenus();
    WorldPackets::NPC::Hello hello{ WorldPacket(CMSG_TALK_TO_GOSSIP) };
    hello.Unit = guid;
    session->HandleGossipHelloOpcode(hello);
}

// The greeting emote: ForeverCore has no random text-emote table here, so the one a friendly bot always had.
inline uint32 RandomEmote(Unit* /*unit*/)
{
    return TEXT_EMOTE_HELLO;
}

inline void HandleEmote(Player* bot, uint32 emote)
{
    bot->HandleEmoteCommand(static_cast<Emote>(emote));
}

// ForeverCore has no spline flag (the spline is its own movement generator), so the forward bit is the one that can still
// be up on a unit that was walked.
inline void ClearSpline(Unit* unit)
{
    unit->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_FORWARD);
}

inline Creature* NpcIfCanInteract(Player* bot, ObjectGuid const& guid, uint32 npcFlag)
{
    return bot->GetNPCIfCanInteractWith(guid, static_cast<NPCFlags>(npcFlag), UNIT_NPC_FLAG_2_NONE);
}

// Dueling is allowed where the area table says so (AREA_FLAG_DUEL is AreaFlags::AllowDueling).
inline bool AreaAllowsDuel(AreaTableEntry const* area)
{
    return area && area->GetFlags().HasFlag(AreaFlags::AllowDueling);
}

// Entry 190767 is the Turtle mine cart of the "Inconspicuous Mine Car" quest; miner 28841 may be carrying another bot, in
// which case boarding would send the cart to that bot.
inline bool MinecartBlocked(Player* bot, ai::GuidPosition const& guidP)
{
    Creature* miner = bot->FindNearestCreature(28841, 500.0f);
    return miner && guidP.distance(miner) <= 300.0f;
}

inline void InitiateTrade(Player* initiator, Player* target)
{
    if (!initiator || !initiator->GetSession() || !target)
        return;
    WorldPackets::Trade::InitiateTrade packet{ WorldPacket(CMSG_INITIATE_TRADE) };
    packet.Guid = target->GetGUID();
    initiator->GetSession()->HandleInitiateTradeOpcode(packet);
}

// Accepting a trade needs the trader's state index: the handler refuses a stale answer with TRADE_STATUS_STATE_CHANGED, and
// this call is the answer to the window the bot was just offered.
inline void AcceptTrade(Player* bot)
{
    if (!bot || !bot->GetSession())
        return;
    TradeData* myTrade = bot->GetTradeData();
    Player* trader = myTrade ? myTrade->GetTrader() : nullptr;
    TradeData* hisTrade = trader ? trader->GetTradeData() : nullptr;
    if (!myTrade || !hisTrade)
        return;
    WorldPackets::Trade::AcceptTrade packet{ WorldPacket(CMSG_ACCEPT_TRADE) };
    packet.StateIndex = hisTrade->GetServerStateIndex();
    bot->GetSession()->HandleAcceptTradeOpcode(packet);
}

}
}
