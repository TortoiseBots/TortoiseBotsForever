// `.tb arena <bot> <creature entry> [count 1-5] [level=<n>]`: one pool bot fights temporary creatures on GM Island and the result is
// logged as the shared `[ARENA]` line (forever/src/host/cmd/TbArena.cpp, TbArenaPure.h). The bot is put on a free fight slot and sent home
// when the fight ends, so the rest of the world does not take part.
#pragma once

#include "ChatCommand.h"
#include "Define.h"

class ChatHandler;
class Player;
class SpellInfo;

namespace TortoiseBots
{
namespace arena
{
bool HandleArena(ChatHandler* handler, Trinity::ChatCommands::Tail args);
// The fights' own clock, run from the world tick (TbScripts.cpp OnBeforeMapsUpdate).
void Update(uint32 diff);
// A non-triggered cast of a player; only a bot that is in an arena fight is counted.
void OnSpellCast(Player* player, SpellInfo const* spellInfo);
}
}
