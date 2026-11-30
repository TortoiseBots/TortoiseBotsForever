// The addon roster verbs (TBF #130 piece f-roster): `roster`/`list` (one full
// TB-shaped reply) and `alts` (the away-alt summary). Read data only through
// the existing helpers (BotMgr, party state, the character cache); the chat
// `.bot` entry in host/player/TbPlayerCmd.cpp is untouched.
//
// Threading: the handlers run on the world thread inside the addon drain.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

class Player;
class PlayerbotAI;

namespace TortoiseBots
{
namespace roster
{

// One claimed-roster row's identity: a guild bot the caller controls, or one
// of the caller's own alts playing on its own in the caller's guild (`alt`).
struct ClaimedBotRef
{
    std::uint32_t guidLow = 0;
    bool alt = false;
};

// The claimed-roster snapshot the Guild tab lists, in that order: the guild
// bots the caller controls, then the caller's autonomous alts in their guild.
// The same set `.bot armory` reports on (host/TbArmory.cpp), so the Guild tab
// and the Armory tab never describe two different rosters.
std::vector<ClaimedBotRef> ClaimedRosterRows(Player* requester);

// Called from TbScripts.cpp right after addon::AddScripts(). Registers the
// three verbs; each registration also advertises its bare token for TBM:VERBS.
void RegisterAddonVerbsRoster();

// The `move=` word of one bot's TBM:BOTSTATE line: TB's MovementName over the
// live movement strategies (roster::BotMoveWord), with the last order as the
// fallback for a bot whose engine is not running.
std::string MovementWord(Player* bot, PlayerbotAI* ai);
} // namespace roster
} // namespace TortoiseBots
