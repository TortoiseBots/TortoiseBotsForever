// ForeverCore side of the both-core helpers of the world slice W0 (the pool: registry and creation). Owned by round W0-A of
// FOREVER-W0-W4-SPEC.md: no other round edits this file. Turtle side: ai/cmangos-compat-wl0.h (same names and signatures).
//
// Two things differ between the cores here:
//  - the character-name check takes a locale on ForeverCore and none on Turtle (`CheckPlayerNameCompat`, called by
//    runtime/BotNameService.cpp, the name service of a created pool character);
//  - the module's own character-database tables need the same information_schema guard as the commander store
//    (compat/TbCompat_CharStore.h): ForeverCore aborts the world on a statement naming a missing table or column
//    (MySQLConnection.cpp: ER_NO_SUCH_TABLE / ER_BAD_FIELD_ERROR), Turtle answers a null result. `PoolCharacterQueryCompat`
//    and `PoolCharacterExecuteCompat` are that guard for the two pool tables and nothing else.
//
#pragma once

#include "ObjectMgr.h"     // CheckPlayerName, CHAR_NAME_SUCCESS, LOCALE_enUS

#include "compat/TbCompat_CharStore.h"
#include "compat/TbSqlNames.h"

#include <set>
#include <string>

// Defined in forever/src/host/pool/TbPoolRegistry.cpp, a TU that sees the core's logger (the guard cannot use the core's log
// macros: under the shim `sLog` is the legacy printf proxy).
void PoolGuardLogCompat(std::string const& message);

// The name check of runtime/BotNameService.cpp, with the core's create-time rules. T `ObjectMgr::CheckPlayerName(name, true)`
// (ObjectMgr.h:1306); F adds the locale (ObjectMgr.h:1609).
inline bool CheckPlayerNameCompat(std::string const& name)
{
    return ObjectMgr::CheckPlayerName(name, LOCALE_enUS, true) == CHAR_NAME_SUCCESS;
}

// ===============================================================================================================
// THE POOL TABLES (characters database)
// ===============================================================================================================

// The only two tables this guard may ever name: forever/sql/characters/2026_11_20_01_tb_pool.sql.
inline bool PoolTableCompat(std::string const& table)
{
    return table == "tb_pool_account" || table == "tb_pool_character";
}

// `schemaMissing` is the character-database twin of WorldQueryCompat's: set when the table (or a column the query names) is not
// there, or the query is not the single-table SELECT form the guard understands. A null result then means "no rows", never a
// half-read.
inline QueryResult PoolCharacterQueryCompat(char const* sql, bool* schemaMissing = nullptr)
{
    if (schemaMissing)
        *schemaMissing = false;
    std::string const text(sql ? sql : "");
    std::string table;
    std::set<std::string> columns;
    if (!WorldQueryNamesCompat(text, table, columns) || !PoolTableCompat(table))
    {
        PoolGuardLogCompat("TortoiseBots: pool query refused (not a single-table SELECT of a pool table): " + text);
        if (schemaMissing)
            *schemaMissing = true;
        return QueryResult();
    }
    if (!CharacterSchemaHasCompat(table, columns))
    {
        if (schemaMissing)
            *schemaMissing = true;
        return QueryResult();
    }
    return CharacterQueryGuardedCompat(text);
}

// The table a write names: `INSERT INTO `table``, `UPDATE `table``, `DELETE FROM `table`` or `CREATE TABLE IF NOT EXISTS
// `table``, nothing else. False for any other form (do less).
inline bool PoolWriteTableCompat(std::string const& text, std::string& table)
{
    char const* const writes[] = { "INSERT INTO `", "UPDATE `", "DELETE FROM `", "CREATE TABLE IF NOT EXISTS `" };
    for (char const* prefix : writes)
    {
        std::string const head(prefix);
        if (text.compare(0, head.size(), head) != 0)
            continue;
        std::size_t const close = text.find('`', head.size());
        if (close == std::string::npos)
            return false;
        table = text.substr(head.size(), close - head.size());
        return !table.empty();
    }
    return false;
}

// One synchronous write: the caller has checked the table's columns just before it (TbPoolRegistry's Writable), and only a
// statement that names a pool table is let through. Anything else is refused and logged, never sent.
inline void PoolCharacterExecuteCompat(std::string const& sql)
{
    std::string table;
    if (!PoolWriteTableCompat(sql, table) || !PoolTableCompat(table))
    {
        PoolGuardLogCompat("TortoiseBots: pool statement refused (not a write to a pool table): " + sql);
        return;
    }
    CharacterExecuteGuardedCompat(sql);
}
