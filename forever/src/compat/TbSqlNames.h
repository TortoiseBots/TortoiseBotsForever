// The names bridge kept for TbCompat_S5.h while the plan loader still reads the world through it: the parser and the guard
// live in host/TbSqlNames.h.
#pragma once

#include "host/TbSqlNames.h"

#include <string>
#include <set>

inline bool WorldQueryNamesCompat(std::string const& text, std::string& table, std::set<std::string>& columns)
{
    return TbSqlNames::SelectNames(text, table, columns);
}
