// The resistance-gear swap around the raid pull (issue #20, SPEC-TortoiseBotsForever-20.md). Host side: it owns the
// boss entry -> school index (from forever/data/raid/boss-resist.csv through the generated TbResistData.gen.h), the
// swap itself (core Player::SwapItem, in place: nothing is bought, created, sold or destroyed) and the map of what each
// bot is holding (guid -> the pieces to put back).
//
// Compiled with and without TORTOISEBOTS_SLICE1: the hold is plain host state, and `Holding` is what the auto-equip gate
// (compat/TbCompat_W6.h through compat/TbCompat_Resist.h) asks, so a slice-OFF build must answer it too (there it is
// always no: nothing arms a swap without the engine). The tank question needs the engine's role rules, so it is asked
// only in the engine build; format is "the head, shoulders, chest, legs, feet and hands are the non-tank's only".
//
// Threading: world thread only (commands, the engine tick and the PlayerScript hooks all run there).
#pragma once

#include "Define.h"

class Player;

namespace TortoiseBots
{
namespace resistgear
{
// TortoiseBots.RaidResistGear.Enable (default 0), .Range (60), .ReleaseSeconds (15): OnConfigLoad (TbScripts.cpp).
void LoadConfig();
bool Enabled();
uint32 Range();            // yd: how near a listed boss the swap is armed (SPEC-20 round 2 uses it)
uint32 ReleaseSeconds();   // s: how long after the last listed boss left the range the set comes off (round 2)

// Builds entry -> school from the generated table and checks every row: the evidence spell's school (the spell mirror
// TbSpellEntry) must be the row's school, else the row is logged and dropped (a data typo must not swap the wrong set).
// Called at OnWorldInitialized, after tbcompat::InitSpellTable (the store is ready by then). Safe to call again.
void BuildIndex();

// The school a boss entry asks for as the client's SpellSchools id (2 fire, 3 nature, 4 frost, 5 shadow, 1 holy,
// 6 arcane); 0 when the boss is not on the list. Builds the index on first use.
int SchoolFor(uint32 entry);

// The school's word as the data file writes it ("fire", "shadow", ...); "" for 0.
char const* SchoolWord(int school);

// Puts the school's resistance pieces on (one per allowed slot, see ai::PlanSwaps). Refuses (false) when the feature is
// off, the bot is not a grouped host bot on a raid map, is dead or in combat, is already holding, or the school is
// unknown. Returns true when at least one piece went on.
bool Apply(Player* bot, int school);

// Puts the bot's own pieces back and forgets the hold (always forgets it: a logout cannot leave a stale entry). A
// piece that is gone from the bags, or a slot that no longer holds the resist piece, is skipped and logged; `why` says
// who asked ("logout", the release action, ...) and goes in the log line.
bool Restore(Player* bot, char const* why);

// Whether the bot is wearing a resist set this module put on it. The auto-equip gate reads this: an upgrade pass must
// not "improve" the resist piece back into the bags mid-hold.
bool Holding(Player* bot);

// The read-out halves: the school of the held set (0 when not holding) and how many pieces it put on.
int HeldSchool(Player* bot);
uint32 HeldCount(Player* bot);
}
}
