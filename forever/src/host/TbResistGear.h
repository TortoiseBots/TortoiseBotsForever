// The resistance-gear swap around the raid pull (issue #20, SPEC-TortoiseBotsForever-20.md). Host side: it owns the
// boss entry -> school index (from forever/data/raid/boss-resist.csv through the generated TbResistData.gen.h), the
// swap itself (core Player::SwapItem, in place: nothing is bought, created, sold or destroyed), the map of what each
// bot is holding (guid -> the pieces still to put back) and that map's characters-database copy
// (tortoise_bots_resist_hold), so a crash, a restart or a logout that could not finish does not leave a resist set on
// with nothing recording it.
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
// Turning Enable off while a set is held puts the set back for every bot that can take it (alive, out of combat) and
// keeps a hold it could not resolve: only the pass that brings the last piece back clears a hold.
void LoadConfig();
bool Enabled();
uint32 Range();            // yd: how near a listed boss the swap is armed (SPEC-20 round 2 uses it)
uint32 ReleaseSeconds();   // s: how long after its reason was first seen gone the set comes off

// The characters store (tortoise_bots_resist_hold, read and written through the schema guard): what a bot is holding
// survives a crash or a restart. Each row carries the hold's state (HELD, or RELEASING when a restore was in flight) and
// the boss entry the set went on for, so a restart knows both what is meant to be on and which boss it belongs to.
// LoadAtStartup asks once whether the table exists; with the feature off that is all it does (no CREATE, no read, no
// warning) unless the table is there, in which case its rows are read once into a snapshot. A login takes its hold from
// that snapshot (never a query) and restores it. Both are harmless when the store is absent: the hold is then memory-only
// and one warning says so.
void LoadAtStartup();
void RecoverLogin(Player* bot);

// The world tick (OnBeforeMapsUpdate): recovers a stored hold once its bot is online, puts a held set back once its bot
// no longer meets the conditions it was armed under (not a host bot in a group with a real player on a raid map any
// more: removed from the group, left with a bot-only group, off the raid map), remembers that a bot died with its set
// on (Wiped: the hold stays until the fight is over, not merely because the corpse lies far from the boss), and retries
// a RELEASING hold (a restore that was asked for and did not finish) while the bot lives out of combat:
// ai::kRetrySeconds between the first passes, then ai::kBackoffRetrySeconds apart, for as long as the hold has pieces (a
// full bag delays the set, never abandons it). A hold that is merely HELD and still wanted (the set is on for the pull,
// the boss still up) is never touched here.
void Update(uint32 diff);

// Builds entry -> school from the generated table and checks every row: the evidence spell's school (the spell mirror
// TbSpellEntry) must be the row's school, else the row is logged and dropped (a data typo must not swap the wrong set).
// Called at OnWorldInitialized, after tbcompat::InitSpellTable (the store is ready by then). Safe to call again.
void BuildIndex();

// The school a boss entry asks for as the client's SpellSchools id (2 fire, 3 nature, 4 frost, 5 shadow, 1 holy,
// 6 arcane); 0 when the boss is not on the list. Builds the index on first use.
int SchoolFor(uint32 entry);

// The school's word as the data file writes it ("fire", "shadow", ...); "" for 0.
char const* SchoolWord(int school);

// Whether the bot may wear a resist set at all: a host bot, on a raid map, in a group with a real player. The brain's
// arming trigger asks this before it looks for a boss (so the engine does not knock every tick for a bot that will not
// be armed), `Apply` refuses without it, and the world tick asks it to know when a held set has lost its reason (the bot
// left the group, or the group has no real player left, or the bot is no longer on a raid map: issue #314).
bool Eligible(Player* bot);

// The release's boss half: the arming row asks which listed boss is the nearest one inside the arming range (its school
// and creature entry, which the hold records), and the release asks about the held set's own boss and school.
//
// `NearestListedBossWithin` walks the map's loaded creatures (the same one-second cache the release facts read), so it
// answers "the nearest listed boss inside Range" instead of "the first one the bot's sight lists": two bosses of
// different schools in reach give the nearer one, and the release's hysteresis margin is what keeps the choice from
// flapping while the raid walks between them. The arming action passes the boss's entry to `Apply`, and the hold keeps
// it: "the boss is alive" and "the boss is in range" then mean that boss and the bosses of its school, not any listed
// boss of the map.
struct BossInRange
{
    int school = 0;
    uint32 entry = 0;
    float distance = 0.0f;
};
BossInRange NearestListedBossWithin(Player* bot, uint32 range);

// `HeldBossFactsFor` answers the release's boss facts for the bot's hold (all false when it holds nothing):
//   alive              - a listed boss of the held school is alive, loaded or not: an armed boss whose grid the core
//                        dropped (no player near it for minutes) counts as alive unless its spawn has a respawn time
//                        (it died in this instance), because unknown is not dead;
//   withinReleaseRange - one is loaded, alive and inside `releaseRange` of the bot;
//   unloaded           - it is the armed boss that is not loaded and has not died: the set stays for it;
//   otherSchoolNearest- the nearest listed boss inside `armRange` asks for another school (the held set is for the
//                        wrong fight);
//   mapChanged         - the bot stands on another map or another instance than the one the hold was armed on (the hold
//                        keeps both, so a brain rebuilt mid-hold still knows where the set belongs).
struct HeldBossFacts
{
    bool alive = false;
    bool withinReleaseRange = false;
    bool unloaded = false;
    bool otherSchoolNearest = false;
    bool mapChanged = false;
};
HeldBossFacts HeldBossFactsFor(Player* bot, uint32 armRange, uint32 releaseRange);

// The bot died with this set on (a wipe, or the run back from the graveyard). While a listed boss of the held school is
// alive the hold stays HELD however far the bot is, so neither the ghost nor the graveyard run takes the pieces off. The
// world tick sets it; the brain clears it once the bot is back inside the release range (the fight is on again). Not
// stored: a restart during a wipe restores the set on login and the brain takes the distance release from there.
bool Wiped(Player* bot);
void ClearWiped(Player* bot);

// Puts the school's resistance pieces on (one per allowed slot, see ai::PlanSwaps) and records the hold as HELD with the
// boss entry it went on for: the world tick has nothing to retry until a release asks. Refuses (false) when the feature
// is off, the bot is not a grouped host bot on a raid map, is dead, in combat or mid-cast (a swap must not interrupt a
// spell), is already holding, the school or the boss entry is unknown, and also when the recovery record cannot be
// written first (the store is missing or the write did not land): nothing is swapped then, so no piece is ever on
// without a row that puts it back. Returns true when at least one piece went on.
bool Apply(Player* bot, int school, uint32 bossEntry);

// Puts back every piece that can move now and keeps the rest in the hold (a dead bot keeps all of it; a piece whose
// own counterpart is gone, is not in the bags (the bank is not a swap source), whose slot no longer holds the resist
// piece, or that the core refuses is skipped or dropped from the hold and logged). Asking for a restore makes the hold
// RELEASING, so the world tick retries the pieces left behind. `why` says who asked ("logout", the release action,
// "login", "retry", "disable") and goes in the log line. A logout ends the in-memory hold after the try: the remaining
// pieces stay in the characters store (and in the startup snapshot), so the next login restores them.
bool Restore(Player* bot, char const* why);

// Whether the bot is wearing a resist set this module put on it. The auto-equip gate reads this: an upgrade pass must
// not "improve" the resist piece back into the bags mid-hold.
bool Holding(Player* bot);

// Whether a restore was asked for this hold and still has pieces left: the world tick owns the retries then (spaced,
// never dropped), so the brain asks for a release once and does not queue one every tick.
bool Releasing(Player* bot);

// The world tick's clock in seconds (the monotonic one the update counts): the release's delay is measured on it, so a
// fight the non-combat trigger never saw cannot make the delay look already spent.
uint32 NowSeconds();

// The read-out halves: the school of the held set (0 when not holding) and how many pieces it put on.
int HeldSchool(Player* bot);
uint32 HeldCount(Player* bot);

#if defined(TB_RESIST_GEAR_TEST)
// The host check's between-scenario reset (forever/tools/resist_gear_host_check.cpp): forget every hold, the startup
// snapshot and what was learned about the store. Never called by the module.
void ResetForTest();
#endif
}
}
