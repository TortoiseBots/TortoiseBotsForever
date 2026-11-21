// S1-R2 (chat commands in): the way a chat line reaches a bot. PlayerScript::OnChat (a whisper, or a party/party-leader line) is judged
// once per receiving bot (host/chat/TbChatInPure.h) and, when accepted, put in that bot's inbox; the engine drains the inbox at the start
// of its next tick (engine::DeliverChat, host/TbEngineBrain.cpp) into PlayerbotAI::HandleCommand, which keeps its own security level and
// command separator/prefix rules. Nothing here writes the chat text, records heard messages, sees a `.tb` line (the core parses those
// first) or validates a link (the core does that; the engine's parsers read the link text with the S1-R1 rules).
//
// The hook exists in both builds; without the engine no bot has a brain, so every line is refused with `no-engine` and the hook is inert.
// World thread: the core's chat handlers run there (Handlers/ChatHandler.cpp), and Player::Whisper may also be called by a script; the inbox
// is the one mutex-guarded piece (a line pushed off the world thread is drained on it).
#pragma once

#include "host/chat/TbChatInPure.h"
#include "ObjectGuid.h"

#include <cstdint>
#include <string>

class Player;

namespace TortoiseBots
{
namespace h3 { class Rec; }
namespace chatin
{
// One line of `AddSC_tortoisebots`: registers the PlayerScript whose OnChat hooks fill the inboxes.
void AddScripts();

// The inbox of the bot whose guid counter is `botKey`: the next queued line, oldest first. Called by engine::DeliverChat on the world
// thread. False when the box is empty.
bool Pop(std::uint32_t botKey, Envelope& out);

// The bot is leaving the world: its box (and its counters) goes with it, so a later bot reusing the guid starts clean.
void Forget(ObjectGuid bot);

// `.tb hear <bot> <sender> whisper|party <text>`: the line a real sender would produce, judged by the same rule with the `injected` marker
// (only the `not-real` test is skipped) and queued like one from the world. Returns the verdict, for the command's reply.
Verdict Hear(Player* bot, Player* sender, unsigned kind, std::string const& text);

// The `.tb state` block this round appends to a bot's record: `chatin=<accepted>:<refused>:<dropped>` and `chatlast=<word>` (empty
// until a line was judged). Defined with the slice only (TbChatIn.cpp).
void AppendState(h3::Rec& rec, ObjectGuid bot);
}
}
