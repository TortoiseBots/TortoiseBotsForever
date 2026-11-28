// A text emote said at a target, through the core's own handler (the call a client's CMSG_SEND_TEXT_EMOTE ends in). No
// sound is played (-1), as a client sending the emote without the emote-sound table does.
#pragma once

#include "ChatPackets.h"
#include "Player.h"

namespace tbhost
{
namespace chat
{

inline void SendTextEmote(Player* bot, uint32 emote, ObjectGuid const& target)
{
    WorldPackets::Chat::CTextEmote packet{ WorldPacket(CMSG_SEND_TEXT_EMOTE) };
    packet.Target = target;
    packet.EmoteID = int32(emote);
    packet.SoundIndex = -1;
    bot->GetSession()->HandleTextEmoteOpcode(packet);
}

}
}
