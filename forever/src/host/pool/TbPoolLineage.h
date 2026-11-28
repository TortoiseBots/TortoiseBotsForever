// Pool lineages on ForeverCore: a level 60 pool character rolls a level 1 successor on an account of its own faction
// (TBF #299; the Turtle build's runtime/LineageStore.* + RandomBotService::UpdateLineage, rules in runtime/LineagePolicy.h).
//
// Once a minute, on the world tick: count every pool character per level-ladder band, stamp the alts first seen at the cap,
// join the alts their parent's bot guild, and roll one alt when the bands below the cap hold fewer characters than
// AiPlayerbot.LineageLowBandReserve times their online target. The alt is a normal pool creation (host/pool/TbPoolCreate.cpp,
// StartLineage) on a new pool account: one character per account, so it can be logged in when the ladder's turn comes.
// Nothing is ever deleted: the pool simply grows until AiPlayerbot.LineagePoolCeiling times the online target, and a pool
// reset is the only thing that clears the lineage rows.
//
// The roll skips a level 60 that took a master (a hired or claimed bot: it left the pool's count) and spaces alts out by
// AiPlayerbot.LineagePerHour. An alt takes a class the line does not have yet, in the parent's faction. With
// AiPlayerbot.LineageJoinParentGuild it joins the parent's guild, and only when every member of that guild is a pool
// character: a real player's guild is never joined unasked.
//
// The health snapshot is also what the dashboard's Server panel shows (POOL · LINEAGES, SERVER_INFO's `pool` object) and
// what `.tb pool status` prints.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace pool
{
namespace lineage
{

struct Band
{
    std::string name;
    std::uint32_t pool = 0;
    std::uint32_t online = 0;
    std::uint32_t target = 0;
};

struct Health
{
    bool valid = false;          // the pool is on and a pass has run
    bool on = false;             // AiPlayerbot.RandomBotLineage
    std::uint32_t total = 0;     // every pool character
    std::uint32_t sixty = 0;     // at the level cap
    std::uint32_t lowPool = 0;   // below the cap (what the lineages keep in stock)
    std::uint64_t lowWanted = 0; // LineageLowBandReserve times the low bands' online target
    std::uint64_t ceiling = 0;   // LineagePoolCeiling times the online target, or the pool's hard cap
    bool ceilingReached = false;
    std::uint32_t perHour = 0;
    std::uint32_t alts = 0;
    std::uint32_t alts24h = 0;
    std::uint32_t altsAlliance = 0;
    std::uint32_t altsHorde = 0;
    std::int64_t oldestSixtyUnseenSec = 0;   // the level 60 offline longest
    std::int64_t sixtyCycleSec = 0;          // the expected turn of a level 60 through the ladder
    std::uint64_t characterDbBytes = 0;      // the characters database's size, read every 10 passes (0 = no answer yet)
    std::vector<Band> bands;
};

// Reads the lineage table once at world start (TbScripts.cpp, OnWorldInitialized).
void Load();

// One world tick: a pass when a minute has passed (the first one right away), see the file header.
void Update(std::uint32_t diff);

// The last pass; `valid` is false before the first one and while the pool is off.
Health Snapshot();

// `.tb pool status`: one line with the counters, or why lineages are off.
std::string StatusLine();

} // namespace lineage
} // namespace pool
} // namespace TortoiseBots
