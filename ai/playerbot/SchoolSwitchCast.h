#pragma once

// Issue #48: the engine's one question to the spell-school switch (forever/src/host/TbSchool.cpp). The switch decides with the
// target's immunity and damage-taken reads and the spec's `school-nukes.csv` rows; the rotation only asks what its main-nuke
// slot casts this tick.
//
// The switch owns no rotation row. A fallback therefore never outranks the upkeep rows (DoTs, curses, debuffs) or the procs: the
// spec's main-nuke action borrows its slot, and only that action asks here.
//
// Both builds compile the caller. On the Turtle core the host is not built in, so the answer is always "cast the action's own
// spell" and every caster's rotation is exactly as it was.

#include "playerbot/policy/combat/SpellSchoolChoicePolicy.h"

#include <string>

class PlayerbotAI;
class Unit;

namespace ai
{
    // What `spellName`'s action casts now. `spellName` is the action's own (kit) spell, never a previously substituted one:
    // the caller keeps its original name. `fallback` receives the picked spell when the answer is kSchoolCastFallback.
    //
    // The fallback is only chosen when the ordinary cast checks accept it now (trained, ready, affordable, in range, not
    // immune); otherwise the main spell stays, as the switch did not exist. While the target is immune to the main school and
    // no fallback can take the tick, the answer is kSchoolStepAside: that cast could not land, and the kit's other rows decide.
    SchoolCast SchoolSwitchCasts(PlayerbotAI* ai, Unit* target, std::string const& spellName, std::string& fallback);

    // Whether the switch is on for this build and config. With it on a kit's filler row casts a different spell from its plain
    // row, so the queue keeps the filler its own entry; with it off the two are one cast and share one entry, as dev's merge by
    // name had them. Asked by Queue::Push, which must not depend on a host header.
    bool SchoolSwitchOn();
}
