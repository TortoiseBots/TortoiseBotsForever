// A boss step whose encounter is a group of creatures (issue #873): the plan's boss row names the boss in `entry` and the encounter's first units in
// `entries` ("Entries first, then boss entry", docs/play/dungeon-run-leader.md). The run must not end the step on the boss's corpse while one of those
// first units is still up: the unit rows are read against the map's own spawns (host/TbRunBossUnits.cpp), not against what the fight happens to see.
//
// ForeverCore's instance scripts may not report the group's deaths at all (the Uldaman tracker never heard the Lost Dwarves die, so its encounter
// stayed NOT_STARTED after all three were down). The step is therefore decided by the units: the evidence of the boss's death is held back while a
// first unit is confirmed alive, and the step ends when the boss and every first unit are confirmed dead, with the note that the encounter state did
// not move. Never by the encounter state alone.
//
// Plain data in, plain data out: forever/tools/test_run_boss_units.cpp runs it standalone.
#pragma once

#include <cstdint>

namespace TortoiseBots
{
namespace run
{
namespace bossunits
{
// One boss step's required units, as the map reads their spawn rows. A row whose spawn cannot be read now is neither alive nor dead (`unknown`): the
// run does not hold the step for it (it is not confirmed alive) and does not end the step by the units either (it is not confirmed dead), so the
// policy's own patience still applies.
struct Facts
{
    bool bossRow = false;       // the step's role "boss" unit row was matched to a spawn of this map
    bool bossDead = false;      // ... and its spawn is a corpse or its body is gone
    bool hasFirsts = false;     // the step has role "first" unit rows matched to spawns of this map
    int firstsAlive = 0;        // ... with a living creature on the map
    int firstsDead = 0;         // ... whose creature is a corpse, or whose body is gone (a respawn time is pending)
    int firstsUnknown = 0;      // ... not readable now (not loaded, no respawn time)
};

// The group rule applies only when both sides were read: a boss step with no role "first" rows (or no boss row) keeps the policy's own evidence.
inline bool GroupRule(Facts const& f) { return f.bossRow && f.hasFirsts; }

// The step's death evidence must be held back for a group boss: the boss's corpse is not the group's kill, alive first units or not. The step ends by
// the units (AllDead) instead, so the run's note says what the encounter state did not.
inline bool HoldsEvidence(Facts const& f) { return GroupRule(f); }

// The group's own kill: the boss and every first unit are confirmed dead. `firstsDead > 0` keeps an empty list from reading as a kill.
inline bool AllDead(Facts const& f)
{
    return GroupRule(f) && f.bossDead && f.firstsDead > 0 && f.firstsAlive == 0 && f.firstsUnknown == 0;
}

// The note of the step the units ended (the plan's encounter state did not move; the units are the proof the run can read).
inline char const* DoneNote() { return "boss down: encounter state not set; units dead"; }
}
}
}
