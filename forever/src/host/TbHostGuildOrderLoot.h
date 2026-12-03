#pragma once

// The one guarded read of a loot template pair shared by the guild-order
// source indexes (skin and creature-drop). Both resolve reference rows one
// level deep with the same group-budget rule, so an item's chance is read the
// same way whichever index promises it.
#include "DatabaseEnv.h"
#include "host/TbSqlNames.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace tbhost
{
namespace guild_order_loot
{

struct LootRow
{
    std::uint32_t itemId = 0;
    float chance = 0.0f;
    std::uint8_t group = 0;
    bool reference = false;
};

using LootRows = std::unordered_map<std::uint32_t, std::vector<LootRow>>;

// Rows of one loot template, quest-required rows and item rows of any type
// other than item/reference dropped. An unavailable table leaves `out`
// untouched.
inline void LoadLootRows(char const* tableName, LootRows& out)
{
    std::string const sql = std::string("SELECT `Entry`, `ItemType`, `Item`, `Chance`, `QuestRequired`, `GroupId` FROM `") +
        tableName + "`";
    bool schemaMissing = false;
    QueryResult result = TbSqlNames::Query(sql.c_str(), &schemaMissing);
    if (schemaMissing || !result)
        return;

    do
    {
        Field* fields = result->Fetch();
        std::uint32_t const lootId = fields[0].GetUInt32();
        std::uint32_t const itemType = fields[1].GetUInt32();
        std::uint32_t const itemId = fields[2].GetUInt32();
        if (!lootId || !itemId || fields[4].GetBool() || itemType > 1)
            continue;
        LootRow row;
        row.itemId = itemId;
        row.chance = fields[3].GetFloat();
        row.group = fields[5].GetUInt8();
        row.reference = itemType == 1;
        out[lootId].push_back(row);
    } while (result->NextRow());
}

// Every item of one loot id with its chance percent, references followed one
// level deep (the world resolves a single indirection). Rows in a group share
// the group's budget; an explicit chance is its own, a zero chance is the
// even split of the group.
inline void CollectChances(LootRows const& rows, LootRows const& references, std::uint32_t lootId,
    float multiplier, int depth, std::unordered_map<std::uint32_t, float>& out)
{
    if (!lootId || depth <= 0 || multiplier <= 0.0f)
        return;
    auto const found = rows.find(lootId);
    if (found == rows.end())
        return;

    std::unordered_map<std::uint8_t, std::uint32_t> groupSizes;
    for (LootRow const& row : found->second)
        if (row.group)
            ++groupSizes[row.group];

    for (LootRow const& row : found->second)
    {
        float gate = row.chance;
        if (gate <= 0.0f && row.group)
        {
            std::uint32_t const size = groupSizes[row.group];
            gate = size ? 100.0f / float(size) : 0.0f;
        }
        if (gate <= 0.0f)
            continue;
        float const chance = (gate >= 100.0f ? 100.0f : gate) * multiplier;
        if (row.reference)
        {
            CollectChances(references, references, row.itemId, chance / 100.0f, depth - 1, out);
            continue;
        }
        auto const known = out.find(row.itemId);
        if (known == out.end() || chance > known->second)
            out[row.itemId] = chance;
    }
}

} // namespace guild_order_loot
} // namespace tbhost
