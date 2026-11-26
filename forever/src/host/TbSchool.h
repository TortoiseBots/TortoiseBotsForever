// #48 round 1: the runtime of the spell-school switch. The decision itself is pure (ai/playerbot/policy/combat/
// SpellSchoolChoicePolicy.h, forever/tools/test_spell_school_choice.cpp); this file turns a target and a bot into its inputs and
// the data files into an index.
//
// What the target contributes (per school): the creature template's immunity mask, the core's own immunity read and the
// damage-taken multiplier (the Death Talon vulnerability), each through the compat header; the data row of
// creature-schools.csv adds an immunity bit and, where the core shows nothing (plain 100), 50 points of damage taken.
//
// What the bot contributes: the schools its class and spec can cast, from school-nukes.csv (class + the kit spec name of its
// talent tab). A spec with no rows (every healer and melee spec) has no main school, so it never switches.
//
// TortoiseBots.SpellSchool.Enable (default 0) gates everything: off means no index of resolved spells, no pick, and no change
// to any bot. TortoiseBots.SpellSchool.VulnerableMinPct (default 10) is the gain the switch needs. Both are read by
// LoadConfig from the world's OnConfigLoad list.
//
// Threading: OnConfigLoad and OnWorldInitialized are world-thread, and so is the `.tb school` console/GM command; PickSpellName
// and IsMainNuke are read by the bot rotation on a map thread. The index is an immutable shared_ptr replaced with an atomic
// store, so a map-thread reader sees a whole index or none and takes no lock; the target it reads is on that thread's own map.
#pragma once

#include "ai/playerbot/policy/combat/SpellSchoolChoicePolicy.h"   // the repository root is on the include path in both builds

#include <cstdint>
#include <string>

class Player;
class Unit;

namespace TortoiseBots
{
namespace school
{
// The two keys. Safe from any thread (atomics; both are read from the config load's thread-set at startup and a reload).
void LoadConfig();
bool Enabled();
int MinGainPct();

// World thread, once the spell store is loaded (the module's OnWorldInitialized, after tbcompat::InitSpellTable). Off: only the
// spec skeleton from the CSV (no spell is looked up, so `.tb school` still names a bot's main school). On: every spell name is
// resolved in the mirror and its school compared against the row; a name the store lacks or a school that differs is logged
// and that row is skipped. Also called on a config reload that turns the switch on.
void BuildIndex();

// The schools one bot can cast, from school-nukes.csv: its spec's name, the main school (order 0) and a bit per known school.
struct SpecSchools
{
    std::string spec;
    int mainSchool = -1;
    std::uint8_t knownMask = 0;
};

// `specTab` is the bot's own talent tab (AiFactory::GetPlayerSpecTab at the call site: the engine header that answers it needs
// the legacy pre-included core set, which this file deliberately does not).
SpecSchools SchoolsOf(Player const* bot, int specTab);

// One target's immunity and damage taken per school, and where the statement came from.
struct Reading
{
    ai::SchoolState state{};
    bool coreReading = false;   // the template mask, the core's immunity read or a damage-taken aura said something
    bool dataRow = false;       // creature-schools.csv has a row for the target's entry
};

Reading Read(Unit const* target);
ai::SchoolState StateOf(Unit const* target);

// The school to cast instead of the spec's main one against this target, or ai::kSchoolStay. kSchoolStay too while the switch
// is off, with no target, or for a spec without rows.
int PickFor(SpecSchools const& spec, Unit const* target);

// The spell name the switch would cast instead of the spec's main-school nuke against `target`, or "" (the switch is off, the
// bot's spec has no rows, no row of the picked school survived BuildIndex, the rule says stay, or `target` is null).
//
// `talentSpec` is the bot's cached talent spec value (the engine's `talent spec`: PlayerbotAI::GetTalentSpec), not a fresh
// talent scan: the bot's rotation calls this every tick, and only the value UpdateTalentSpec maintains belongs there. The name
// is the row's own (`school-nukes.csv`), which the engine resolves to the bot's best rank of it; nothing is guessed from the
// name here. Map-thread readers are expected: the index is immutable behind a shared_ptr and the answer reads only `target`
// on its own map.
std::string PickSpellName(Player const* bot, Unit const* target, int talentSpec);

// True when the switch reads the target as immune to the bot's spec main school (the template row, an aura immunity or the data
// row): the main-school nuke could not land, so its slot must not spend the cast when nothing can replace it. False while the
// switch is off, for a spec with no rows and on a target that takes the main school. Reads the target like PickSpellName and
// shares its memo.
bool MainSchoolImmune(Player const* bot, Unit const* target, int talentSpec);

// True when `spellName` is the spec's main-school nuke: the `school-nukes.csv` row with order 0 (the spell whose own action the
// switch borrows). Case-insensitive, because the table spells a row `Fireball` and the rotation's action `fireball`. No aura is
// read here, so the rotation may ask it of every cast action; a spec with no rows is refused by one atomic read before the
// index is touched.
bool IsMainNuke(Player const* bot, char const* spellName, int talentSpec);
}
}
