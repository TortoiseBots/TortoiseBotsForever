// The names a world-database query of the module names, and the guard that keeps a query naming a missing table or column
// away from the core. ForeverCore aborts the world on such a statement on any pool (MySQLConnection.cpp:
// ER_NO_SUCH_TABLE / ER_BAD_FIELD_ERROR), so a plan table an older database lacks must answer "no rows" instead.
//
// Tools/test_forever_sql_guard.cpp compiles the parser on its own, so it uses std only.
#pragma once

#include "DatabaseEnv.h"
#include "Log.h"

#include <cstddef>
#include <set>
#include <string>

namespace TbSqlNames
{
// The table and the backticked names a single-table `SELECT ... FROM `table` ...` query names, in its select list AND after
// the table (WHERE, ORDER BY): every one of them must exist or the core aborts. Quoted string literals ('...', backslash and
// doubled-quote escapes) are skipped, so a plan name containing a backtick cannot fake a column. False for any other form.
inline bool SelectNames(std::string const& text, std::string& table, std::set<std::string>& columns)
{
    std::size_t const from = text.find(" FROM `");
    if (from == std::string::npos || text.compare(0, 7, "SELECT ") != 0)
        return false;
    std::size_t const tableEnd = text.find('`', from + 7);
    if (tableEnd == std::string::npos)
        return false;
    table = text.substr(from + 7, tableEnd - (from + 7));
    columns.clear();
    for (std::size_t at = 7; at < text.size();)
    {
        if (at >= from && at < tableEnd + 1)
        {
            at = tableEnd + 1;
            continue;
        }
        char const c = text[at];
        if (c == '\'')
        {
            for (++at; at < text.size(); ++at)
            {
                if (text[at] == '\\')
                    ++at;
                else if (text[at] == '\'')
                {
                    if (at + 1 < text.size() && text[at + 1] == '\'')
                        ++at;
                    else
                        break;
                }
            }
            ++at;
        }
        else if (c == '`')
        {
            std::size_t const close = text.find('`', at + 1);
            if (close == std::string::npos)
                return false;
            columns.insert(text.substr(at + 1, close - at - 1));
            at = close + 1;
        }
        else
            ++at;
    }
    return !table.empty();
}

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
