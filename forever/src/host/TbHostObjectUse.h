// Issue #14 round 2: the chat half of the multi-user objects. A real player's whisper (or a party/raid line addressed to the bot)
// claims `use <object>`, `ritual <name>` and `soulstone [name]`, and a `follow`/`stay`/`attack` from the bot's owner (bare in
// party chat too) ends the bot's hold, the fill's included. The
// decisions are in host/TbObjectUsePure.h (tested standalone by forever/tools/test_object_use_policy.cpp); this header is the
// world half and stays core-free, so TbChatIn.cpp (both builds) can include it behind the slice guard.
//
// Claimed here means the line never joins the bot's inbox: the host answered it already (`host/chat/TbChatIn.cpp`, Resolve, before
// the push; `.tb hear` runs the same claim for a manual test). An unclaimed line is unchanged for the engine.
#pragma once

#include <string>

class Player;

namespace tbhost
{
namespace objuse
{
// World thread. `party` is a party or raid line (a whisper otherwise). True when this line belongs to the object words: it was
// answered. An order always returns false: it ends the hold here and still goes to the engine, which runs it.
bool HandleChat(Player* bot, Player* sender, bool party, std::string const& text);
}
}
