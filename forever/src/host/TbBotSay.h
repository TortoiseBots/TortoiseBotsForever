#pragma once

// The bot /say lines (TBF #335): the switch, the text and the qualifier-to-line lookup. The engine action
// (ai/playerbot/strategy/actions/SayAction.cpp) asks this and sends the text through PlayerbotAI::Say.
//
// Off by default (TortoiseBots.Chat.Say = 0): with the key off no say strategy is added and the action refuses, so the
// bots stay as quiet as the chatter removal left them. The rules are core-free (host/TbBotSayPure.h); this file owns the
// config read and the catalog lookup. The key is read by LoadConfig at config load (and `.reload config`), never on a
// check.
//
// Threading: world thread only (the engine tick and the config load); the cached switch is atomic so the tick can read it.

#include <cstdint>
#include <string>
#include <string_view>

namespace tbhost
{
namespace botsay
{

void LoadConfig();
bool Enabled();
std::string Line(std::string_view qualifier, std::uint32_t pick);

}
}
