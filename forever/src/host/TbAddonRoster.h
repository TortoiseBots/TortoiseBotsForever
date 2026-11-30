// The addon roster verbs (TBF #130 piece f-roster): `roster`/`list` (one full
// TB-shaped reply) and `alts` (the away-alt summary). Read data only through
// the existing helpers (BotMgr, party state, the character cache); the chat
// `.bot` entry in host/player/TbPlayerCmd.cpp is untouched.
//
// Threading: the handlers run on the world thread inside the addon drain.
#pragma once

#include <string>

class Player;
class PlayerbotAI;

namespace TortoiseBots
{
namespace roster
{
// Called from TbScripts.cpp right after addon::AddScripts(). Registers the
// three verbs; each registration also advertises its bare token for TBM:VERBS.
void RegisterAddonVerbsRoster();

// The `move=` word of one bot's TBM:BOTSTATE line: TB's MovementName over the
// live movement strategies (roster::BotMoveWord), with the last order as the
// fallback for a bot whose engine is not running.
std::string MovementWord(Player* bot, PlayerbotAI* ai);
} // namespace roster
} // namespace TortoiseBots
