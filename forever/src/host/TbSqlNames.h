// The names a world-database query of the module names, and the guard that keeps a query naming a missing table or column
// away from the core. ForeverCore aborts the world on such a statement on any pool (MySQLConnection.cpp:
// ER_NO_SUCH_TABLE / ER_BAD_FIELD_ERROR), so a plan table an older database lacks must answer "no rows" instead.
//
// The parser is std only (host/TbSqlNamesPure.h), so a standalone test can compile it without a core header.
#pragma once

#include "TbSqlNamesPure.h"

#include "DatabaseEnv.h"
#include "Log.h"

#include <cstddef>
#include <set>
#include <string>

namespace TbSqlNames
{
// Whether the world table really has every named column (0 rows: no such table here).
inline bool SchemaHas(std::string const& table, std::set<std::string> const& columns)
{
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
    QueryResult count = WorldDatabase.Query(sql.c_str());
    if (!count)
        return false;
    uint64 const found = count->Fetch()[0].GetUInt64();
    return columns.empty() ? found > 0 : found == columns.size();
}

// A world-database read behind the schema guard. `schemaMissing` (optional): set true when the guard refused the query
// because the table or a named column does not exist (or the query form is not the single-table one), false otherwise; a
// null result with `*schemaMissing == false` is an empty or failed query. Cost: one extra query per call, at boot and at
// `.tb plan reload` only.
inline QueryResult Query(char const* sql, bool* schemaMissing = nullptr)
{
    if (schemaMissing)
        *schemaMissing = false;
    std::string const text(sql ? sql : "");
    std::string table;
    std::set<std::string> columns;
    if (!SelectNames(text, table, columns))
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: world query refused (not a single-table SELECT ... FROM `table`): {}", text);
        if (schemaMissing)
            *schemaMissing = true;
        return QueryResult();
    }
    if (!SchemaHas(table, columns))
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: world table `{}` is missing, or lacks a column this query names: not read", table);
        if (schemaMissing)
            *schemaMissing = true;
        return QueryResult();
    }
    return WorldDatabase.Query(sql);
}
} // namespace TbSqlNames
