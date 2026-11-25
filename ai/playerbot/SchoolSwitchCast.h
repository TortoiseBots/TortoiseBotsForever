#pragma once

// Issue #48: the engine's one question to the spell-school switch (forever/src/host/TbSchool.cpp). The switch decides with the
// target's immunity and damage-taken reads and the spec's `school-nukes.csv` rows; the rotation only asks what to cast and
// which row must step aside.
//
// Both builds compile the callers. On the Turtle core the host is not built in, so both answers are "no switch" and every
// caster's rotation is exactly as it was.

#include <string>

class PlayerbotAI;
class Unit;

namespace ai
{
    // The spell the switch picks instead of the bot's spec main-school nuke for `target`, or "" (switch off, no target, a spec
    // without rows, the rule says stay, or the bot has not trained the fallback). The host memoises one reading per bot per
    // short interval, so the trigger, the step-aside check and the cast all ask freely.
    std::string SchoolSwitchPick(PlayerbotAI* ai, Unit* target);

    // True when `spellName` is the bot's spec main-school nuke and the switch reads `target` as immune to that school: the cast
    // could not land, so the action must step aside (the picked fallback is the only damage). A gain-only pick does not step
    // aside: the fallback row outranks the kit's filler, and the main row stays as the answer when the fallback is on cooldown.
    bool SchoolSwitchReplaces(PlayerbotAI* ai, Unit* target, std::string const& spellName);
}
