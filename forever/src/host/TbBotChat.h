#pragma once

// The idle suggestion and role-play lines (TBF #335): the switches, the text and the row-name lookup. The engine actions
// (actions/SuggestAction.cpp, RpgSubActions.cpp) ask this and send the text through PlayerbotAI::Say.
//
// Off by default (TortoiseBots.Chat.Suggest = 0, TortoiseBots.Chat.Rpg = 0): with a key off its rows refuse, so the bots
// stay as quiet as the chatter removal left them. The rules are core-free (host/TbBotChatPure.h); this file owns the
// config reads and the catalog lookup.
//
// Threading: world thread only (the engine tick and the config load).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tbhost
{
namespace botchat
{

bool SuggestEnabled();
std::string SuggestLine(std::string_view qualifier, std::uint32_t pick,
                        std::vector<std::string> const& args = {});

bool RpgEnabled();
std::string RpgLine(std::uint32_t pick);

}
}
