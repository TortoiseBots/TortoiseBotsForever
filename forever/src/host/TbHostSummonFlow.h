// The packet-driven half of the summon feature (host/TbHostSummonFlow.cpp):
//   * a summon request aimed at a bot (a warlock's Ritual of Summoning, a meeting stone's portal, any SMSG_SUMMON_REQUEST) is answered
//     through the core's own Player::SummonIfPossible, the call the client's CMSG_SUMMON_RESPONSE reaches;
//   * a party invite from a real player's client is answered through the core's own PartyInviteResponse handler, and a bot of an owned
//     or hired character is summoned to the inviter when AiPlayerbot.OwnedBotSummonWhenGroup is on (the donor condition dials apply);
//   * a real player's use of a summoning ritual / meeting stone lets the player's own bots answer it: the bot comes to the player, or
//     (a meeting stone or innkeeper beside the bot) the player is brought to the bot - the donor UseMeetingStoneAction's routes.
//
// Why the host drives it rather than the engine's packet triggers: a bot session's packets have no handler table here
// (PlayerbotAIPackets.cpp RegisterPacketHandlers is empty), so the engine actions would never be scheduled. Bots are alive and answer
// from the world thread, the same place the other host-driven packet answers live (host/TbHostRitualFill.h).
//
// Threading: OnPacket runs from ServerScript::OnPacketReceive, which the core may call off the world thread (CMSG_GAME_OBJ_USE is
// PROCESS_INPLACE): it only copies two guids under a mutex. Tick and TickBot are world thread only.
#pragma once

#include <cstdint>

class Player;
class WorldPacket;
class WorldSession;

namespace tbhost
{
namespace summon
{
// ServerScript::OnPacketReceive: records a real player's use of a game object for the next tick. A bot's own use is ignored; the
// object is re-read (and type-checked) on the world thread.
void OnPacket(WorldSession* session, WorldPacket& packet);

// BotMgr::Update (world thread), once: the summons' arrivals (PlayerConvenience) and the recorded clicks.
void Tick(std::uint32_t diffMs);

// BotMgr::Update (world thread), per bot before its engine tick: answers a party invite and a summon request aimed at this bot.
void TickBot(Player* bot);
}
}
