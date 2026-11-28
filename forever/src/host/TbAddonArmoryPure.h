// The `armory` addon verb's core-free half (forever/src/host/TbArmory.cpp):
// the TBM:ARMORY_* reply lines TB's `.bot armory` sends
// (TortoiseBots/commands/Armory.cpp), with one ForeverCore addition the
// transport forces: an equipment strip longer than one addon message is split
// into numbered parts, because TbAddonChannel truncates a line at 255 bytes.
// No core or legacy-engine includes; tested standalone by
// forever/tools/test_addon_armory.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace armory
{

// TB's ProtocolSafe for this stream: '|' CR LF become blanks, empty becomes
// "-" so a line never carries an empty field.
inline std::string SafeField(std::string_view field)
{
    if (field.empty())
        return "-";
    std::string out(field);
    for (char& c : out)
        if (c == '|' || c == '\r' || c == '\n')
            c = ' ';
    return out;
}

inline std::string OneDecimal(double value)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.1f", value);
    return buffer;
}

inline std::string BeginLine(std::size_t rows)
{
    return "TBM:ARMORY_BEGIN|" + std::to_string(rows);
}

inline std::string EndLine(std::size_t rows)
{
    return "TBM:ARMORY_END|" + std::to_string(rows);
}

// The stats block of one row; the addon picks the fields by role.
struct StatsView
{
    std::int32_t attackPower = 0;
    double crit = 0.0;          // melee/ranged crit, percent
    std::int32_t armor = 0;
    std::int32_t stamina = 0;
    std::int32_t spellPower = 0;
    std::int32_t healingPower = 0;
    double spellCrit = 0.0;     // percent
    std::int32_t manaRegen = 0; // MP5
    std::int32_t intellect = 0;
};

inline std::string StatsLine(StatsView const& stats)
{
    std::string line = "ap=" + std::to_string(stats.attackPower);
    line += ",crit=" + OneDecimal(stats.crit);
    line += ",armor=" + std::to_string(stats.armor);
    line += ",sta=" + std::to_string(stats.stamina);
    line += ",sp=" + std::to_string(stats.spellPower);
    line += ",heal=" + std::to_string(stats.healingPower);
    line += ",scrit=" + OneDecimal(stats.spellCrit);
    line += ",mp5=" + std::to_string(stats.manaRegen);
    line += ",int=" + std::to_string(stats.intellect);
    return line;
}

// One TBM:ARMORY row. Offline rows carry zeros and "-" for the stats block,
// the shape the addon reads for a bot it cannot ask the live objects about.
struct RowWire
{
    std::string name;
    std::uint32_t classId = 0;
    std::uint32_t level = 0;
    bool online = false;
    bool inGroup = false;
    std::string role = "-";
    std::string spec = "-";
    std::uint32_t averageIlvl = 0;
    double meleeHit = 0.0;
    double rangedHit = 0.0;
    double spellHit = 0.0;
    std::uint32_t defense = 0;
    std::int32_t fireResist = 0;
    std::int32_t natureResist = 0;
    std::int32_t frostResist = 0;
    std::int32_t shadowResist = 0;
    std::int32_t arcaneResist = 0;
    double hitCap = 0.0;
    std::uint32_t defenseCap = 0;
    std::string stats = "-";
};

inline std::string RowLine(RowWire const& row)
{
    std::string line = "TBM:ARMORY|";
    line += SafeField(row.name);
    line += "|" + std::to_string(row.classId);
    line += "|" + std::to_string(row.level);
    line += "|" + std::to_string(row.online ? 1u : 0u);
    line += "|" + std::to_string(row.inGroup ? 1u : 0u);
    line += "|" + SafeField(row.role);
    line += "|" + SafeField(row.spec);
    line += "|" + std::to_string(row.averageIlvl);
    line += "|" + OneDecimal(row.meleeHit);
    line += "|" + OneDecimal(row.rangedHit);
    line += "|" + OneDecimal(row.spellHit);
    line += "|" + std::to_string(row.defense);
    line += "|" + std::to_string(row.fireResist) + "+" + std::to_string(row.natureResist) + "+" +
        std::to_string(row.frostResist) + "+" + std::to_string(row.shadowResist) + "+" +
        std::to_string(row.arcaneResist);
    line += "|" + OneDecimal(row.hitCap);
    line += "|" + std::to_string(row.defenseCap);
    line += "|" + (row.online ? row.stats : std::string("-"));
    return line;
}

inline std::string EquipmentLine(std::string const& name, std::size_t part, std::size_t parts,
    std::string const& entries)
{
    return "TBM:ARMORY_EQ|" + SafeField(name) + "|" + std::to_string(part) + "/" + std::to_string(parts) + "|" +
        entries;
}

// One bot's equipment strip, split into as many TBM:ARMORY_EQ lines as the
// transport needs: tbf truncates an addon line at 255 bytes, and a strip of
// 17 slots with custom item ids runs past that. `part` is 1-based; the addon
// joins the parts of one bot in order and knows the strip is complete at
// part == parts. `maxLineBytes` leaves room for the TBM prefix the channel
// adds (budgeted here as part of the line).
inline std::vector<std::string> EquipmentLines(std::string const& name, std::vector<std::string> const& entries,
    std::size_t maxLineBytes = 240)
{
    std::string const prefix = "TBM:ARMORY_EQ|";
    // Reserve a header wide enough for any part number these entries can need.
    std::size_t const reserve = prefix.size() + SafeField(name).size() + 2 + 7;
    std::size_t const budget = maxLineBytes > reserve ? maxLineBytes - reserve : 1;

    std::vector<std::vector<std::string>> chunks;
    std::vector<std::string> chunk;
    std::size_t used = 0;
    for (std::string const& entry : entries)
    {
        std::size_t const cost = entry.size() + (chunk.empty() ? 0 : 1);
        if (!chunk.empty() && used + cost > budget)
        {
            chunks.push_back(std::move(chunk));
            chunk.clear();
            used = 0;
        }
        if (!chunk.empty())
            used += 1;
        chunk.push_back(entry);
        used += entry.size();
    }
    chunks.push_back(std::move(chunk));

    std::vector<std::string> lines;
    lines.reserve(chunks.size());
    for (std::size_t index = 0; index < chunks.size(); ++index)
    {
        std::string joined;
        for (std::size_t entry = 0; entry < chunks[index].size(); ++entry)
        {
            if (entry)
                joined.push_back(',');
            joined += chunks[index][entry];
        }
        lines.push_back(EquipmentLine(name, index + 1, chunks.size(), joined));
    }
    return lines;
}

} // namespace armory
} // namespace TortoiseBots
