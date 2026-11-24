// ForeverCore side of the both-core helpers for the raid consumables (issue #22): the mode of one bot, the item of one
// category already in its bags, and the free-mode application of a row, as the engine-side files ask them. Turtle side:
// ai/cmangos-compat-raidcons.h (every answer inert).
//
// The host module is the one owner of the config, the checked table and the casts (host/TbRaidConsumables.h); these inline
// functions are only the names the engine's side uses, so a Turtle build reads the same call sites as no-ops instead of
// needing a second implementation.
#pragma once

#include <cstdint>
#include <string_view>

#include "host/TbRaidConsumables.h"

// One row of the table as both cores pass it (the generated table's cells; the Turtle twin declares the same type).
struct RaidConsRowCompat
{
    char const* role;
    char const* category;
    std::uint32_t item;
    std::uint32_t spell;
    std::uint32_t aura;
    std::uint32_t minLevel;
    char const* note;
};

// The mode of this bot: 0 off, 1 items, 2 free (ai/playerbot/policy/raid/RaidConsumablePolicy.h).
inline int RaidConsModeForCompat(Player* bot)
{
    return static_cast<int>(TortoiseBots::raidcons::ModeFor(bot));
}

// Mode 1: the item of that category already in the bot's bags, 0 for none. Never creates an item.
inline uint32 RaidConsBagItemForCompat(Player* bot, int category)
{
    if (category < 0 || category >= static_cast<int>(ai::raidcons::Category::Count))
        return 0;
    return TortoiseBots::raidcons::BagItemFor(bot, static_cast<ai::raidcons::Category>(category));
}

// Mode 2: a triggered cast of the row's spell on the bot (a weapon row: on the main-hand item). False when the bot's mode is
// not Free, the map or the bot's state refuses, the level is under the row's, or the core refused the cast.
inline bool RaidConsApplyFreeCompat(Player* bot, RaidConsRowCompat const& row)
{
    tbdata::raidcons::ConsumableRow source = { row.role, row.category, row.item, row.spell, row.aura,
        static_cast<std::uint8_t>(row.minLevel), row.note };
    return TortoiseBots::raidcons::ApplyFree(bot, source);
}
