#pragma once

// The idle suggestion and role-play lines (TBF #335): the switches, the text and the row-name lookup. The engine actions
// (actions/SuggestAction.cpp, RpgSubActions.cpp) ask this and send the text through PlayerbotAI::Say.
//
// Off by default (TortoiseBots.Chat.Suggest = 0, TortoiseBots.Chat.Rpg = 0): with a key off its rows refuse, so the bots
// stay as quiet as the chatter removal left them. The rules are core-free (host/TbBotChatPure.h); this file caches the
// switches at load and owns the catalog lookup. Both keys are read by LoadConfig at config load (and `.reload config`),
// never on a check.
//
// Threading: world thread only (the engine tick and the config load); the cached switches are atomic so a tick can read them.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tbhost
{
namespace botchat
{

void LoadConfig();
bool SuggestEnabled();
std::string SuggestLine(std::string_view qualifier, std::uint32_t pick,
                        std::vector<std::string> const& args = {});

bool RpgEnabled();
std::string RpgLine(std::uint32_t pick);

}
}
