// A real player's text emote aimed at a bot. The core calls PlayerScript::OnTextEmote with the actor, the
// text emote id, its sound index and the target guid (ChatHandler.cpp, the end of WorldSession::HandleTextEmoteOpcode);
// the bot's own session never gets to see the packet (its SendPacket drops everything), so this hook is the way in.
//
// Only a targeted emote is delivered, and only while the target is within the text-emote listen range: that is the set
// of players a client would show the emote to, so a bot replies exactly when it could have heard the player. The packet
// is built in the core's own SMSG_TEXT_EMOTE order and raised on the `receive text emote` trigger; the engine's
// `emote` action answers with the matching emote.
//
// A bot's own emote is ignored: its reply goes through the same core handler, so answering it would ping-pong between
// bots. There is no plain-emote producer on ForeverCore (SMSG_EMOTE is never sent), so `receive emote` is registered
// but stays inert.
#pragma once

#include "ObjectGuid.h"

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace emotein
{
// World thread (PlayerScript::OnTextEmote). Touches no engine state directly: the bot is resolved and the packet raised
// through engine::RaiseTrigger, which answers false in a build without the engine.
void OnTextEmote(Player* actor, uint32_t textEmote, uint32_t soundIndex, ObjectGuid const& target);
}
}
