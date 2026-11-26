// The ready check on ForeverCore: the bot answers the core's ready check (the party UI's "Are you ready?") and
// reports its readiness, and `.bot action ready` / the addon's ready button run the same engine action.
//
// The shapes, and where they come from:
//   * incoming: the core broadcasts SMSG_READY_CHECK_STARTED to every member's session (Group::StartReadyCheck,
//     ForeverCore src/server/game/Groups/Group.cpp:1472-1494); a bot's session has no socket, so TbBotSession.cpp keeps
//     the newest one and the engine's "ready check" trigger takes it through Poll below.
//   * answer: CMSG_READY_CHECK_RESPONSE as the core's reader expects it (ReadyCheckResponseClient::Read,
//     src/server/game/Server/Packets/PartyPackets.cpp:433-439) into WorldSession::HandleReadyCheckResponseOpcode
//     (GroupHandler.cpp:607-615), the call a client's packet ends in.
//   * the readiness rule: TB's ReadyCheckAction checkers with TB's thresholds (host/TbReadyCheckPure.h).
//
// Core only: no legacy type is named here, so both builds include it. The engine-facing half of Run is behind
// TORTOISEBOTS_SLICE1 in TbReadyCheck.cpp.
#pragma once

#include <string>

#include "Group.h"
#include "Optional.h"
#include "Player.h"

#include "host/TbReadyCheckPure.h"

namespace TortoiseBots
{
namespace readycheck
{
// The group a check runs in: the session's party index names the group category (Player::GetGroup(Optional<uint8>),
// ForeverCore src/server/game/Entities/Player/Player.cpp:26387-26405); -1 is the bot's own party, which a manual
// `.bot action ready` uses.
inline Group* GroupOf(Player* bot, int8 partyIndex)
{
    if (!bot)
        return nullptr;
    return partyIndex < 0 ? bot->GetGroup() : bot->GetGroup(Optional<uint8>(uint8(partyIndex)));
}

// What one answer did.
struct Outcome
{
    bool reported = false;   // the readiness line was whispered to the requester
    bool answered = false;   // the core's ready check running in the bot's party got the bot's response
    bool ready = false;
    uint32_t failed = 0;     // CheckFlag bits of the failed checks (0 when ready)
    std::string reason;      // ReasonOf(failed): empty when ready
};

// The bot answers now: judges its readiness, whispers TB's report line to the requester (the player who started the
// check, or the master for a manual order) and sends the response into the ready check running in its party.
// `partyIndex` is the check's own group category (-1: the bot's own party); with no check running the report still
// goes out and `answered` stays false (the core drops a response to no check). World thread.
Outcome Answer(Player* bot, Player* requester, Facts const& facts, Limits const& limits, int8 partyIndex = -1);

// `.bot action ready` and the addon's button: the engine's own "ready check" action on this bot, the same action the
// incoming check fires, through PlayerbotAI::DoSpecificAction. False with a code and a detail when the bot cannot try
// (no brain, the engine not built in). World thread.
bool Run(Player* bot, Player* requester, std::string& code, std::string& detail);
} // namespace readycheck
} // namespace TortoiseBots

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "ObjectAccessor.h"
#include "WorldPacket.h"

#include "TbBotSession.h"

namespace tbhost
{
namespace readycheck
{
// The poll of the engine's "ready check" trigger (WorldPacketTrigger::Check calls PollPacketEventCompat). Takes the
// start the core sent to this bot's session, once, and raises the trigger with the packet a real client would have
// received plus the initiator as the event's owner. A check that already ended is dropped, not answered late.
//
// The packet is built in ReadyCheckStarted::Write's order (ForeverCore src/server/game/Server/Packets/PartyPackets.cpp:
// 423-431): int8 PartyIndex, PartyGUID, InitiatorGUID, Duration (WorldPackets::Duration<Milliseconds>, whose writer
// sends the int64 count, PacketUtilities.h:340-344). Only the initiator (the event owner) and the party are read back.
template <class TriggerType>
inline void Poll(Player* bot, TriggerType& trigger)
{
    // The cheap exit of every tick: a bot in no group has no check to answer, and most free bots are ungrouped.
    if (!bot || !bot->IsInWorld() || !bot->GetGroup())
        return;
    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession());
    if (!session)
        return;
    TortoiseBots::ReadyCheckStart start;
    if (!session->TakeReadyCheckStart(start))
        return;
    Group* group = TortoiseBots::readycheck::GroupOf(bot, start.partyIndex);
    if (!group || !group->IsReadyCheckStarted())
        return;
    WorldPacket event(SMSG_READY_CHECK_STARTED);
    event << int8(group->GetGroupCategory());
    event << start.party;
    event << start.initiator;
    event << start.durationMs;
    Player* initiator = start.initiator.IsEmpty() ? nullptr : ObjectAccessor::FindConnectedPlayer(start.initiator);
    trigger.ExternalEvent(event, initiator);
}
} // namespace readycheck
} // namespace tbhost
#endif
