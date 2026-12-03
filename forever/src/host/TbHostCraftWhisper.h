// The `craft` and `wts` whisper words: a bot plans one trade-skill craft for its owner and completes it through the
// trade window, and a free pool bot occasionally offers to buy a linked item. The decisions are in host/TbCraftWhisperPure.h
// (tested standalone); this header is the world half.
//
// Claimed here means the line never joins the bot's inbox: host/chat/TbChatIn.cpp answers it before the engine, the same way the
// multi-user object words are. `craft` is Owner tier; `wts` answers a stranger, but only on a free pool bot.
#pragma once

#include <string>

class Player;

namespace tbhost
{
namespace craftwhisper
{
// World thread. True when this line is one of the two words and was answered (offer or refusal); false leaves it to the engine.
bool HandleChat(Player* bot, Player* sender, std::string const& text);

// True while a craft plan waits on a trade window with this player: the generic addon trade driver must leave that window alone.
bool HandlesTrade(Player* bot, Player* trader);

// The per-bot session tick (the reagent window, the cast and the fee window) and its script registration.
void RegisterScripts();
}
}
