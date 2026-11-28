// Commander port, package P2: see TbCmdBindingStore.h. The characters-database side of the opt-in binding persistence (decision D3).
//
// The DDL is the one in forever/sql/characters/2026_11_20_00_tb_commander_binding.sql, kept here as text and run once when the key is on, so an enabled
// server works without the migration. ForeverCore aborts the world on a statement naming a missing table or column (MySQLConnection.cpp), so EVERY
// statement the store makes - the read, the schema check and both writes - goes through the guard in host/TbCharStore.h, which asks
// information_schema first and runs nothing when the five columns are not all there.
// The column check is repeated before every write: a table dropped or altered after the first check must disable persistence, not reach the core.
#include "host/cmd/TbCmdBindingStore.h"

#include "host/TbSqlNames.h"
#include "host/TbCharStore.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "StringFormat.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace cmd
{
namespace store
{
namespace
{
// The five fields of one row; nothing else is ever selected or written, so the guard's column check is also the D2 check (no group id, no group
// counter).
char const* const kTable = "tb_commander_binding";
char const* const kColumns = "`commander_guid`, `lead_guid`, `members`, `flags`, `bound_at`";
char const* const kSelect = "SELECT `commander_guid`, `lead_guid`, `members`, `flags`, `bound_at` FROM `tb_commander_binding`";

struct State
{
    bool configured = false;
    bool enabled = false;
    bool tableWarned = false;          // an answered "the table or a column is not there" was logged
    bool probeWarned = false;          // an information_schema probe that got no answer was logged
    bool tableTried = false;            // the module's own CREATE ran once for this config
    bool loadTried = false;
    int64_t commanderGraceMs = 300000;
    int64_t leadDeadGraceMs = 180000;
    std::vector<life::Stored> rows;
    std::set<uint64_t> pendingErase;    // a DELETE that did not land: retried, and never offered to a restore
};

State& Get()
{
    static State state;
    return state;
}

char const* const kCreate =
    "CREATE TABLE IF NOT EXISTS `tb_commander_binding` ("
    "`commander_guid` bigint unsigned NOT NULL,"
    "`lead_guid` bigint unsigned NOT NULL,"
    "`members` text NOT NULL,"
    "`flags` tinyint unsigned NOT NULL DEFAULT '0',"
    "`bound_at` bigint NOT NULL DEFAULT '0',"
    "PRIMARY KEY (`commander_guid`)"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

// What the schema probe said. `Missing` is an answer (the table or a column is not there: persistence is off and nothing was sent), `Unknown` is
// no answer at all (a database error): a delete must never be read as landed on a probe that never replied.
enum class Schema
{
    Ready,
    Missing,
    Unknown,
};

// The information_schema check of the five columns. Runs on a synchronous connection: a queued statement could race it. Called before the load and
// again before EVERY write (a cached `true` is never trusted, review fix).
Schema CheckSchema(State& s, bool create)
{
    if (!s.enabled)
        return Schema::Missing;
    if (create && !s.tableTried)
    {
        s.tableTried = true;
        TbCharStore::Execute(kCreate);        // on a database whose user may not create tables the row is simply not stored
    }
    std::set<std::string> const columns = { "commander_guid", "lead_guid", "members", "flags", "bound_at" };
    bool answered = false;
    bool const ready = TbCharStore::HasColumns(kTable, columns, &answered);
    if (!ready && !answered && !s.probeWarned)
    {
        s.probeWarned = true;
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: the characters database did not answer the information_schema check for `{}`: commander bindings are not written or deleted until it does.", kTable);
    }
    else if (!ready && answered && !s.tableWarned)
    {
        s.tableWarned = true;
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: TortoiseBots.Commander.KeepBindings is on but `{}` is missing or lacks a column: commander bindings are not persisted. Apply forever/sql/characters/2026_11_20_00_tb_commander_binding.sql.", kTable);
    }
    return ready ? Schema::Ready : (answered ? Schema::Missing : Schema::Unknown);
}

// The schema guard of TbCompat_S5.h, for the characters database: the core aborts on a query naming a missing table or column (MySQLConnection.cpp
// ER_NO_SUCH_TABLE / ER_BAD_FIELD_ERROR), so ask information_schema first and answer a null result (do less), never the abort. Only this store's one
// table may ever be named: the SQL is this file's own literal, so a table or column name can never come from anywhere else.
QueryResult CharacterQueryCompat(char const* sql, bool* schemaMissing = nullptr)
{
    if (schemaMissing)
        *schemaMissing = false;
    std::string const text(sql ? sql : "");
    std::string table;
    std::set<std::string> columns;
    if (!TbSqlNames::SelectNames(text, table, columns) || table != kTable)
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: characters query refused (not this store's single-table SELECT): {}", text);
        if (schemaMissing)
            *schemaMissing = true;
        return QueryResult();
    }
    if (!TbCharStore::HasColumns(table, columns))
    {
        if (schemaMissing)
            *schemaMissing = true;
        return QueryResult();
    }
    return TbCharStore::Query(text);
}

// Every stored row, read through the guard. Never touches `loadTried`: it is the one reader Rows() and the write confirmations share.
std::vector<life::Stored> ReadRows()
{
    std::vector<life::Stored> rows;
    QueryResult result = CharacterQueryCompat(kSelect);
    if (!result)
        return rows;
    // The core's Query hands the result over standing on its first row (BasicStatementTask::Query calls NextRow, and an empty answer is a null
    // result), so that row is read before the loop advances; a `while (NextRow())` first would silently drop it.
    do
    {
        Field* fields = result->Fetch();
        life::Stored row;
        row.commander = fields[0].GetUInt64();
        row.lead = fields[1].GetUInt64();
        row.members = life::DecodeMembers(fields[2].GetString());
        row.flags = fields[3].GetUInt32();
        row.boundAt = int64_t(fields[4].GetUInt64());
        if (life::Valid(row))
        {
            rows.push_back(std::move(row));
            continue;
        }
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: stored commander binding of #{}: refused (lead #{}, {} members)", row.commander, row.lead, row.members.size());
    } while (result->NextRow());
    return rows;
}

// The row as the database has it now (nullptr when it is not there), for a write's confirmation.
life::Stored const* Find(std::vector<life::Stored> const& rows, uint64_t commander)
{
    for (life::Stored const& row : rows)
        if (row.commander == commander)
            return &row;
    return nullptr;
}

bool SameRow(life::Stored const& a, life::Stored const& b)
{
    return a.commander == b.commander && a.lead == b.lead && a.members == b.members && a.flags == b.flags && a.boundAt == b.boundAt;
}

// The rows a restore may see: a row whose delete has not landed is not a binding any more, whatever the database still says.
std::vector<life::Stored> VisibleRows(State& s)
{
    std::vector<life::Stored> rows;
    rows.reserve(s.rows.size());
    for (life::Stored const& row : s.rows)
        if (!s.pendingErase.count(row.commander))
            rows.push_back(row);
    return rows;
}

void Remember(State& s, life::Stored const& stored)
{
    auto const found = std::find_if(s.rows.begin(), s.rows.end(), [&](life::Stored const& row) { return row.commander == stored.commander; });
    if (found != s.rows.end())
        *found = stored;
    else
        s.rows.push_back(stored);
}

// Whether the row is still there, for a DELETE's confirmation. A `SELECT COUNT(*)` always returns its one row, so a null result here is a query the
// database did not answer - never "the row is gone" (the five-column read returns null for an empty result too, which is why the delete cannot use
// it). `known` false = unconfirmed.
bool StillStored(uint64_t commander, bool& known)
{
    known = false;
    std::string const sql = Trinity::StringFormat("SELECT COUNT(*) FROM `tb_commander_binding` WHERE `commander_guid` = {}", commander);
    QueryResult result = CharacterQueryCompat(sql.c_str());
    if (!result)
        return false;
    known = true;
    return result->Fetch()[0].GetUInt64() != 0;
}

// The write guard: the key on, the five columns there now, and a synchronous connection for the statement (one statement, no transaction, so no
// statement can land in front of another). Not Ready = nothing was sent.
Schema Writable(State& s)
{
    if (!s.configured)
        LoadConfig();
    return CheckSchema(s, true);
}
} // namespace

void LoadConfig()
{
    State& s = Get();
    bool const reload = s.configured;
    s.configured = true;
    s.enabled = sConfigMgr->GetBoolDefault("TortoiseBots.Commander.KeepBindings", false);
    int32 const commanderGrace = sConfigMgr->GetIntDefault("TortoiseBots.Slice.MasterGraceSeconds", 300);
    s.commanderGraceMs = int64_t(std::clamp<int32>(commanderGrace, 0, 3600)) * 1000;
    int32 const deadGrace = sConfigMgr->GetIntDefault("TortoiseBots.Slice.DeadBackstopSeconds", 180);
    s.leadDeadGraceMs = int64_t(std::clamp<int32>(deadGrace, 10, 3600)) * 1000;
    if (!reload)
        return;
    // A config reload re-reads everything: the key, the table and the rows. A server that was started with `KeepBindings = 0` and turned it on with
    // `.reload config` must read the rows then (they were never loaded), and a table that appeared meanwhile must be used.
    s.rows.clear();
    s.loadTried = false;
    s.tableWarned = false;
    s.probeWarned = false;
    s.tableTried = false;
    // pendingErase is NOT cleared: a delete that did not land is still owed, and a reload must not turn its row back into a restorable binding.
}

std::vector<life::Stored> Rows()
{
    State& s = Get();
    if (!s.configured)
        LoadConfig();
    if (!s.enabled || s.loadTried)
        return VisibleRows(s);
    s.loadTried = true;
    if (CheckSchema(s, true) != Schema::Ready)
        return VisibleRows(s);
    s.rows = ReadRows();
    return VisibleRows(s);
}

bool Enabled()
{
    State& s = Get();
    if (!s.configured)
        LoadConfig();
    return s.enabled;
}

bool Save(life::Stored const& stored)
{
    if (!life::Valid(stored))
        return false;
    State& s = Get();
    if (!s.enabled)
        return false;
    if (Writable(s) != Schema::Ready)
        return false;
    // One statement: the row is replaced in place, so a crash, a disconnect or a refused INSERT can never leave the binding deleted and unwritten
    // (review fix: a DELETE followed by an INSERT had both failure modes).
    std::string const sql = Trinity::StringFormat(
        "INSERT INTO `tb_commander_binding` ({}) VALUES ({}, {}, '{}', {}, {}) ON DUPLICATE KEY UPDATE "
        "`lead_guid` = VALUES(`lead_guid`), `members` = VALUES(`members`), `flags` = VALUES(`flags`), `bound_at` = VALUES(`bound_at`)",
        kColumns, stored.commander, stored.lead, life::EncodeMembers(stored.members), stored.flags, stored.boundAt);
    TbCharStore::Execute(sql);
    // A one-way statement cannot answer, so the row is read back: the in-memory view changes only after the database really holds it.
    std::vector<life::Stored> const rows = ReadRows();
    life::Stored const* now = Find(rows, stored.commander);
    if (!now || !SameRow(*now, stored))
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: the commander binding of #{} was not stored (the row is not there after the write); it stands in memory only",
            stored.commander);
        return false;
    }
    Remember(s, stored);
    s.pendingErase.erase(stored.commander);     // an explicit write is newer than the delete it replaces
    return true;
}

EraseResult Erase(uint64_t commander)
{
    State& s = Get();
    if (!s.configured)
        LoadConfig();
    bool const owed = s.pendingErase.count(commander) != 0;
    if (!s.enabled)
        // Persistence is off: this store loaded nothing, so no row of it is a binding any more. A delete already owed stays owed.
        return owed ? EraseResult::Pending : EraseResult::NotStored;
    Schema const schema = Writable(s);
    if (schema != Schema::Ready)
    {
        // An answered "the table or a column is not there" is an absence this store can trust: no row of it exists to delete. A probe that got
        // no answer is not an absence - when this store had the row (or still owes its delete) the delete stays owed until the database answers.
        bool const expected = owed || Find(s.rows, commander) != nullptr;
        if (schema == Schema::Unknown && expected)
        {
            s.pendingErase.insert(commander);
            TC_LOG_ERROR("tortoisebots", "TortoiseBots: the characters database did not answer the schema check, so the stored commander binding of #{} cannot be deleted yet; it is kept pending for a retry and is not restored", commander);
            return EraseResult::Pending;
        }
        return owed ? EraseResult::Pending : EraseResult::NotStored;
    }
    TbCharStore::Execute(Trinity::StringFormat("DELETE FROM `tb_commander_binding` WHERE `commander_guid` = {}", commander));
    bool known = false;
    bool const still = StillStored(commander, known);
    if (!known || still)
    {
        // The row survived, or the database never confirmed it is gone: the release it belonged to is not complete. Keep it pending for the
        // upkeep pass and out of every restore; the answer to the player must not claim the binding ended.
        s.pendingErase.insert(commander);
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: the stored commander binding of #{} was not deleted ({}); it is kept pending for a retry and is not restored",
            commander, known ? "the row is still there" : "the database did not confirm the delete");
        return EraseResult::Pending;
    }
    s.pendingErase.erase(commander);
    s.rows.erase(std::remove_if(s.rows.begin(), s.rows.end(), [&](life::Stored const& row) { return row.commander == commander; }), s.rows.end());
    return EraseResult::Deleted;
}

bool PendingErase(uint64_t commander)
{
    State& s = Get();
    if (!s.configured)
        LoadConfig();
    return s.pendingErase.count(commander) != 0;
}

bool RetryErases()
{
    State& s = Get();
    if (!s.configured)
        LoadConfig();
    if (!s.enabled || s.pendingErase.empty())
        return s.pendingErase.empty();
    std::vector<uint64_t> const pending(s.pendingErase.begin(), s.pendingErase.end());
    for (uint64_t commander : pending)
        Erase(commander);
    return s.pendingErase.empty();
}

int64_t CommanderGraceMs()
{
    if (!Get().configured)
        LoadConfig();
    return Get().commanderGraceMs;
}

int64_t LeadDeadGraceMs()
{
    if (!Get().configured)
        LoadConfig();
    return Get().leadDeadGraceMs;
}
}
}
}
