// Pool lineages on ForeverCore: one row per level 1 alt a level 60 pool character rolled (`tortoise_bots_lineage`, the
// table the Turtle build writes and the dashboard's character profile reads). A character without a row is the founder
// of its own line; `founder_guid` names the first character of the line, `parent_guid` the character that rolled the alt.
// Name, race and class are the ones at creation, so the history survives if the character is removed later.
//
// The table is loaded once at world start and kept in memory: the lineage pass reads it once a minute, and the rows are
// a few per hour. The module runs the CREATE TABLE IF NOT EXISTS itself once (forever/sql/characters/2026_11_26_00_tb_pool_lineage.sql
// is the same shape); a server whose characters user may not create tables works without lineages and one warning, never
// the core's abort on a statement naming a missing table (compat/TbCompat_CharStore.h).
//
// World thread only, like the rest of the pool.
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
namespace store
{

constexpr char const* kTableName = "tortoise_bots_lineage";

struct Alt
{
    std::uint32_t guid = 0;
    std::uint32_t parentGuid = 0;
    std::uint32_t founderGuid = 0;
    std::string name;
    std::uint8_t race = 0;
    std::uint8_t klass = 0;
    std::int64_t createdAt = 0;
    std::int64_t reached60At = 0;
};

struct Totals
{
    std::uint32_t alts = 0;
    std::uint32_t last24h = 0;
    std::uint32_t alliance = 0;
    std::uint32_t horde = 0;
};

// Reads the table (and creates it when it is missing and the characters user may). Idempotent; called at world start and
// by a pool reset's rebuild.
void Load();

// A pool reset is a new world: every row goes and the memory is cleared. No-op when the table is missing.
void Reset();

bool Ready();

bool IsAlt(std::uint32_t guid);
// The first character of the guid's line (itself for a founder).
std::uint32_t FounderOf(std::uint32_t guid);
// Founder plus every alt of the line.
std::uint32_t LineageSize(std::uint32_t founderGuid);
// Classes of the line's alts (bit `1 << (class - 1)`); the founder's own class is the caller's to add.
std::uint32_t AltClassMask(std::uint32_t founderGuid);
int64_t LastCreatedAt();

// Stored and indexed; false when the table is unavailable or the row is not there after the write. An existing row is
// never written twice.
bool Record(Alt const& alt);
// Stamps the first time an alt is seen at the cap (level 60 on the shipped data).
void NoteLevel(std::uint32_t guid, std::uint32_t level, std::uint32_t maxLevel, int64_t now);

Totals Count(int64_t now);

// The alts recorded since the last call, for the guild join (the parent's guild, when AiPlayerbot.LineageJoinParentGuild).
// In process only: a row loaded from the table is not joined again after a restart.
std::vector<Alt> TakePendingGuildJoins();

} // namespace store
} // namespace lineage
} // namespace pool
} // namespace TortoiseBots
