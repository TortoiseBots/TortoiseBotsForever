// The characters-database side of the module's schema guard: the commander binding store
// (host/cmd/TbCmdBindingStore.cpp), the pool tables (host/pool/), the guild-order and hire stores, and the VALUES-only
// ai_playerbot_db_store persistence (slice/SliceDbStore.cpp). TbSqlNames.h is the world-database side; ForeverCore aborts the
// world on a statement naming a missing table or column on ANY pool (MySQLConnection.cpp: ER_NO_SUCH_TABLE /
// ER_BAD_FIELD_ERROR), so these stores check their statements here.
//
// The probe answers two ways: the yes/no of a store whose columns are all there, or how many of a set are (a store created by
// an older migration must be told apart from one never created).
#pragma once

#include "DatabaseEnv.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace TbCharStore
{
inline uint64 ColumnCount(std::string const& table, std::set<std::string> const& columns, bool* answered = nullptr)
{
    if (answered)
        *answered = false;
    std::string sql = "SELECT COUNT(*) FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '" + table + "'";
    if (!columns.empty())
    {
        sql += " AND COLUMN_NAME IN (";
        bool first = true;
        for (std::string const& column : columns)
        {
            sql += (first ? "'" : ", '") + column + "'";
            first = false;
        }
        sql += ")";
    }
    QueryResult count = CharacterDatabase.Query(sql.c_str());
    if (!count)
        return 0;
    if (answered)
        *answered = true;
    return count->Fetch()[0].GetUInt64();
}

// How many of the columns the table really has (0: no such table here). A store that must tell "never created" from
// "created by an older migration, one column short" asks this instead of the yes/no below: the second shape is a store
// every statement would abort on, and the operator has to know the migration has not run.
// `answered` tells a "no columns" the database reported apart from a probe that never got an answer: a write that cannot
// ask information_schema must not be read as "the table is gone".
inline bool HasColumns(std::string const& table, std::set<std::string> const& columns, bool* answered = nullptr)
{
    uint64 const found = ColumnCount(table, columns, answered);
    return columns.empty() ? found > 0 : found == columns.size();
}

// The store has already parsed the SQL (single table, this store's own literal) and checked the columns: this is the statement itself.
inline QueryResult Query(std::string const& sql)
{
    return CharacterDatabase.Query(sql.c_str());
}

// One synchronous statement: a queued one could land after another, and the store reads its effect back at once.
inline void Execute(std::string const& sql)
{
    CharacterDatabase.DirectExecute(sql.c_str());
}

inline void ExecuteAsync(std::string const& sql)
{
    CharacterDatabase.Execute(sql.c_str());
}

// The core's auction row by id, as a buyout settlement reads it back: true while the characters database still has
// it (the commit did not land), false when it is gone (the sale is durable), and nothing when the read did not
// answer. `auctionhouse` is a core table the server cannot run without, so no column probe is owed; COUNT always
// returns one row, which tells an empty answer from a failed one.
inline std::optional<bool> AuctionListed(std::uint32_t auctionId)
{
    QueryResult result = CharacterDatabase.Query(
        ("SELECT COUNT(*) FROM `auctionhouse` WHERE `id` = " + std::to_string(auctionId)).c_str());
    if (!result)
        return std::nullopt;
    return result->Fetch()[0].GetUInt64() != 0;
}

// The characters database's size in bytes (data plus indexes), for the pool health panel: one information_schema read over
// every table, no module table named. False = the database did not answer; the caller keeps its last value.
inline bool DatabaseBytes(uint64& bytes)
{
    QueryResult result = CharacterDatabase.Query(
        "SELECT COALESCE(SUM(`data_length` + `index_length`), 0) FROM `information_schema`.`TABLES` WHERE `table_schema` = DATABASE()");
    if (!result)
        return false;
    bytes = result->Fetch()[0].GetUInt64();
    return true;
}

// One synchronous transaction of statements (the ai_playerbot_db_store save: DELETE then INSERTs, which must land together).
// The caller probed the schema first with HasColumns and built every statement from its own literals plus escaped values;
// like the statement above, none is queued, so a read right after sees the write.
inline void Transaction(std::vector<std::string> const& statements)
{
    if (statements.empty())
        return;
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    for (std::string const& sql : statements)
        trans->Append(sql.c_str());
    CharacterDatabase.DirectCommitTransaction(trans);
}
} // namespace TbCharStore
