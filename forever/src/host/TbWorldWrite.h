// A world-database write behind the same schema guard as TbSqlNames' reads. ForeverCore aborts the world on a statement
// that names a missing table or column, so a write from a migration that may not be applied yet must ask first. The
// caller names the table and every column its statement touches; false means the write was refused or failed.
//
// Kept apart from TbSqlNames.h on purpose: that header is included by tests with a read-only world fake, and this file
// is the one place a module write to the world database exists.
#pragma once

#include "host/TbSqlNames.h"

#include <set>
#include <string>

namespace TbSqlNames
{
// Escape a value for one of this header's statements: keeps the pool's own escaping beside the guarded writes, so a
// command file never names a database object directly.
inline void Escape(std::string& text)
{
    WorldDatabase.EscapeString(text);
}

inline bool ExecuteIfSchema(std::string const& table, std::set<std::string> const& columns, std::string const& sql)
{
    if (!SchemaHas(table, columns))
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: world table `{}` is missing, or lacks a column this write names: not written", table);
        return false;
    }
    WorldDatabase.Execute(sql.c_str());
    return true;
}
} // namespace TbSqlNames
