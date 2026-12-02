// Fixture shaped like DungeonTacticsData_stockade.cpp, for test_karrz_tactics_convert.py.
#include "DungeonTactics.h"

namespace Playerbot::Tactics {

namespace {

constexpr SpellTactic kSpells_stockade_100[] = {
    // spell, name, school, cast_ms, tags, dispel, target, when, first_min, first_max, repeat_min, repeat_max, hp_max, hp_min, ally_hp_max, range_min, range_max, amount, tick, counters, severity, holds_schools, flags
    { 111, "Kick Me", 0, 1500, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
    { 112, "Instant Kick", 0, 0, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
    { 113, "Recalled Nuke", 0, 2000, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::Unverified },
    { 114, "No Client", 0, 2000, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
    { 115, "Client Absent", 0, 2000, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
    { 116, "Step Nova", 16, 2000, Tag::Aoe, Disp::None, Tgt::Self, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 20, 0, Ctr::StepOut, 2, 0, SF::None },
    { 117, "Enemy Shield", 64, 0, Tag::Buff | Tag::Shield, Disp::Magic, Tgt::Self, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0, Ctr::Purge, 2, 0, SF::None },
    { 118, "Sleep Tight", 8, 1500, Tag::Sleep, Disp::Magic, Tgt::RandomNotTop, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0, Ctr::Interrupt | Ctr::Dispel, 3, 0, SF::None },
    { 119, "Minor Curse", 32, 0, Tag::Debuff | Tag::Curse, Disp::Curse, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0, Ctr::Dispel, 1, 0, SF::None },
    { 120, "Plain Nuke", 32, 2000, Tag::Nuke | Tag::Dmg, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 50, 0, Ctr::None, 2, 0, SF::None },
    { 121, "Immune Wall", 2, 0, Tag::Buff | Tag::Immune, Disp::None, Tgt::Self, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0, Ctr::StopDamage, 2, 1, SF::None },
    { 122, "Unknown Instant", 0, kCastUnknown, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
    { 123, "Unknown Kick", 0, kCastUnknown, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
    { 124, "Unknown Step", 16, kCastUnknown, Tag::Aoe, Disp::None, Tgt::Self, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 20, 0, Ctr::StepOut, 2, 0, SF::None },
    { 125, "Unknown Listed Kick", 0, kCastUnknown, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
    { 126, "Unknown Nokick", 0, kCastUnknown, Tag::Nuke, Disp::None, Tgt::Victim, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 10, 0, Ctr::Interrupt, 2, 0, SF::None },
};

constexpr MobTactic kMobs_stockade[] = {
    // entry, name, level_min, level_max, rank, type, unit_class, spawns, flags, flee_hp, cc, priority, mechanic_immune, school_immune, spells, spell_count, summons, summon_count, note
    { 100, "Test Boss", 20, 20, 1, 7, 1, 1, Mob::Boss, 0, Cc::Polymorph | Cc::Sap, 1, 0x0u, 0x0u, kSpells_stockade_100, 16, nullptr, 0, "" },
    { 200, "Trash Caster", 20, 20, 1, 7, 2, 4, Mob::CcPriority, 0, Cc::Polymorph | Cc::Sap, 5, 0x0u, 0x0u, nullptr, 0, nullptr, 0, "" },
};

} // namespace

extern MapTactics const kTactics_stockade;
MapTactics const kTactics_stockade = { 34, "The Stockade", kMobs_stockade, sizeof(kMobs_stockade) / sizeof(kMobs_stockade[0]) };

} // namespace Playerbot::Tactics
