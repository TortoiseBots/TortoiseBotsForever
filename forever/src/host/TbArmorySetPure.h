// The `.bot armory` row set without the core (forever/src/host/TbArmory.cpp):
// the claimed-roster snapshot plus the caller's online orderable bots, one row
// per bot, plus which rows carry live data. A row's identity comes from the
// live body when it is in the world and from the character cache when it is
// not, so an offline claimed guild bot keeps its name and level. No core
// header and no legacy type; tested standalone by tools/test_armory_set.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace TortoiseBots
{
namespace armory
{

// One armory row's identity: live facts for a bot in the world, the character
// cache for an offline claimed bot (`online` false, `classId`/`level` from the
// cache).
struct ArmoryEntry
{
    std::uint32_t guidLow = 0;
    std::string name;
    std::uint32_t classId = 0;
    std::uint32_t level = 0;
    bool online = false;
    bool inGroup = false;
};

// Only a bot in the world has live stats and an equipment strip. An offline
// row keeps its name, class, level and group flag and nothing else, which is
// the shape the addon reads for a row it cannot ask the live objects about.
inline bool RowHasLiveData(ArmoryEntry const& entry)
{
    return entry.online;
}

inline std::string LowerName(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

// The claimed snapshot first, then the online bots it did not list, one row
// per guid: a claimed bot that is in the world keeps the live row whichever
// pass saw it (an online entry replaces an offline one), and an offline
// claimed bot is still a row. Sorted by name like `.bot who`.
inline std::vector<ArmoryEntry> BuildArmorySet(std::vector<ArmoryEntry> const& claimed,
    std::vector<ArmoryEntry> const& live)
{
    std::vector<ArmoryEntry> rows;
    std::unordered_map<std::uint32_t, std::size_t> index;
    auto add = [&](ArmoryEntry const& entry)
    {
        if (!entry.guidLow)
            return;
        auto const it = index.find(entry.guidLow);
        if (it == index.end())
        {
            index.emplace(entry.guidLow, rows.size());
            rows.push_back(entry);
        }
        else if (!rows[it->second].online && entry.online)
        {
            rows[it->second] = entry;
        }
    };
    for (ArmoryEntry const& entry : claimed)
        add(entry);
    for (ArmoryEntry const& entry : live)
        add(entry);
    std::sort(rows.begin(), rows.end(), [](ArmoryEntry const& left, ArmoryEntry const& right)
    {
        if (left.name != right.name)
            return left.name < right.name;
        return left.guidLow < right.guidLow;
    });
    return rows;
}

// The rows named `wanted` (case-insensitive, offline names included), or every
// row when the name is empty. Empty when no row carries the name.
inline std::vector<ArmoryEntry> SelectArmorySet(std::vector<ArmoryEntry> const& rows, std::string_view wanted)
{
    if (wanted.empty())
        return rows;
    std::string const lowerWanted = LowerName(wanted);
    std::vector<ArmoryEntry> match;
    for (ArmoryEntry const& entry : rows)
        if (LowerName(entry.name) == lowerWanted)
        {
            match.push_back(entry);
            break;
        }
    return match;
}

} // namespace armory
} // namespace TortoiseBots
