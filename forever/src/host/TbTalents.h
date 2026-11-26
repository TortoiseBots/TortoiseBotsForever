// Automatic level-up and login talent spending for ForeverCore bots via TraitConfig.
// Pure build table and spec selection live in host/TbTalentsPure.h.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ChatCommand.h"

class ChatHandler;
class Player;

namespace TortoiseBots
{
namespace talents
{

// TortoiseBots.AutoTalentsOnLevel (default 1), read by OnConfigLoad.
void LoadConfig();
bool Enabled();

// TortoiseBots.Pool.CensusSpec (default 1): a pool bot's spec tab is rolled with the live server's spec shares
// (TbTalentsPure.h); 0 is the pool's own balanced roll. The dashboard's spec census uses the same answer.
bool PoolCensusSpecEnabled();

// Logs per-class build-step -> TraitNode mapping counts at world startup.
void LogStartupSelfCheck();

// Spends any free talent points on the bot's active combat TraitConfig following the picked spec build.
// Never resets existing spent points. Returns the number of points newly spent.
uint32_t Sync(Player* bot, char const* why);

// One spent talent, as a read-out shows it: the Talent.db2 id (or the trait node id for a talent that table has no row
// for), the rank-1 spell id, the rank spent, the node's maximum, the class tab (0-2, -1 when the node is in none) and the
// rank-1 spell's name (empty when the core does not load it).
struct SpentTalent
{
    uint32_t id = 0;
    uint32_t spellId = 0;
    uint32_t rank = 0;
    uint32_t maxRank = 0;
    int32_t tab = -1;
    uint32_t node = 0;
    // `id` is a Talent.db2 id when true, else the trait node id: two id spaces, so a read-out must say which it printed.
    bool fromTalentTable = false;
    std::string name;
};

// The spent talents of the bot's active combat TraitConfig, in tab then trait-node order. Read-only: it never spends a
// point, resets a config or touches the bot.
std::vector<SpentTalent> ReadSpentTalents(Player* bot);

// `.tb talents <bot>`: prints spent/free/spec and applies any free points now.
bool HandleTalentsCommand(ChatHandler* handler, Trinity::ChatCommands::Tail args);

} // namespace talents
} // namespace TortoiseBots
