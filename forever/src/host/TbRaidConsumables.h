// Raid consumables for bots (issue #22 round 1, SPEC-TortoiseBotsForever-22.md). Host side: it owns the table
// (forever/data/raid/consumables.csv through the generated TbConsumableData.gen.h), the checked index of the rows that
// resolve on this server, the mode of one bot and the two ways to pay for a buff:
//   mode 1 (items)  the item already in the bot's bags (BagItemFor hands its id to round 2's UseItemIdAction);
//   mode 2 (free)   a triggered cast of the row's spell (ApplyFree; a weapon row casts on the main-hand item).
// Nothing here buys, mails, crafts or creates an item, and forever/ code queries no database: the rows come from the
// compiled table, the facts from the core's stores and the bot manager.
//
// The rules are the pure ones in ai/playerbot/policy/raid/RaidConsumablePolicy.h (the map gate, the mode, the categories
// due); this file only answers them with the core's facts. Off by default (TortoiseBots.RaidConsumables = 0).
//
// Compiled with and without TORTOISEBOTS_SLICE1: the config, the index and the read-outs answer in both builds, while the
// bot's role needs the engine's class/spec tables, so without the engine no bot has a role and every answer is empty
// (a built-in feature test only runs with the engine).
//
// Threading: world thread only (the config load, the engine tick and the command handlers all run there).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ai/playerbot/policy/raid/RaidConsumablePolicy.h"
#include "host/data/TbConsumableData.gen.h"

class Player;

namespace TortoiseBots
{
namespace raidcons
{
// TortoiseBots.RaidConsumables (0 off, 1 items, 2 free), .Dungeons and .FreeForOwned: OnConfigLoad (TbScripts.cpp).
void LoadConfig();
bool Enabled();

// Builds the index of the rows that resolve on this server: the item exists in the item mirror (< 25000, a classic id, or
// one of the listed custom ids), the item lists that spell, and the spell leaves that aura (a weapon row instead carries
// the temporary-enchant effect). A row that fails is logged and dropped, never guessed at. Safe to call again; answers
// nothing until the spell mirror is ready (a lazy build then).
void BuildIndex();

// The mode this bot gets now: Off when the key is 0 (or the character is not a bot), else the pure policy's EffectiveMode
// with the bot's kind — a pool bot pays nothing, a player's bot (an owned alt, a hire, anything with a master) gets free
// mode only with FreeForOwned on.
ai::raidcons::Mode ModeFor(Player* bot);

// raid map, or a dungeon with the key, never a battleground; plus mode not Off.
bool MapAllows(Player* bot);

// The bot's role, mapped from its class and spec the way the brain's UseConsumableAction::GetBotRole does it. False
// without the engine (no role to answer).
bool RoleOf(Player* bot, ai::raidcons::Role& role);

// Mode 1: the item of that category already in the bot's bags, by the table's order (0 = none). Never creates an item.
std::uint32_t BagItemFor(Player* bot, ai::raidcons::Category category);

// Mode 2: a triggered cast of the row's spell on the bot; a weapon row casts on the main-hand item and refuses when the
// weapon already carries a temporary enchantment. False when the mode is not Free for this bot, the map or the bot's
// state refuses (dead, in combat), the level is under the row's, or the core refused the cast.
bool ApplyFree(Player* bot, tbdata::raidcons::ConsumableRow const& row);

// Whether the category is held now: one of its rows' auras is on the bot (`auraId` names it), or, for `weapon`, the main
// hand carries a temporary enchantment (`auraId` 0).
bool Held(Player* bot, ai::raidcons::Category category, std::uint32_t& auraId);

// The categories due on this bot, as the table's words (flask, battle, guardian, food, weapon, scroll), in that order:
// what `.tb state` prints as `consmiss=`. Empty while the feature is off, the map refuses, the bot is dead or in combat,
// or it has no role.
std::vector<std::string> MissingCategories(Player* bot);

// One line for the boot log and the docs: "raid consumables: 15 rows, 15 kept (mode 0, dungeons no, free for owned no)".
std::string BootLine();
}
}
