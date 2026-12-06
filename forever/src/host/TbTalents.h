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

// One talent pass's result. `tab` is the spec the build spent into (-1 none), `spent` the points in the active config after
// the pass, `free` the points still unspent, `applied` the points this pass spent, and `respecced` says the spent points were
// cleared and the build was re-spent.
struct TalentsReport
{
    uint32_t applied = 0;
    int32_t spent = 0;
    int32_t free = 0;
    int32_t tab = -1;
    int32_t tabCounts[3] = { 0, 0, 0 };
    uint8_t variant = 0;   // TbTalentsPure.h build variant: kBuildVariantTank for a feral druid tank's bear build
    bool respecced = false;
};

// A role hire's starting tree (`.bot hire paladin tank`, a `.bot hire raid` slot): the talent sync spends into this tab until a point
// sits there, then forgets it (SpendForcedTab). Unlike a forced spec tab the kit never reads it, so a later role write still moves
// the kit. In memory, like the forced spec tabs. A tab outside 0-2 forgets it.
void SetRoleTree(uint64_t guidLow, int tab);
int RoleTree(uint64_t guidLow);

// Spends any free talent points on the bot's active combat TraitConfig following the picked spec build.
// Never resets existing spent points. Returns the number of points newly spent.
uint32_t Sync(Player* bot, char const* why);

// An explicit talent order (`.bot talents`, the whisper `talents`): the same spend as Sync, or with `reset` the points spent in
// the active combat config are cleared first and the whole build is re-spent (a respec). Granted ranks are kept. The module's
// automatic-spend switch is ignored; the old build is kept when a reset could not spend a single point. Refits the recorded
// gear mode like an explicit spec change.
TalentsReport Apply(Player* bot, bool reset);

// One chat line for a report: "spent 3 point(s) in holy (12/0/2), 0 free", or "reset and spent 12 ...".
std::string Describe(Player* bot, TalentsReport const& report);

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
