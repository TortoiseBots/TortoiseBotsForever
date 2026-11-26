#pragma once

// Pure choice of the spell school a caster bot should cast with (issue #48, round 1): the main school of its spec unless the
// target is immune to it or takes so much more from another school that the switch pays.
//
// No core includes: the host translates a target into these plain numbers (forever/src/host/TbSchool.cpp), so the rule stays
// testable in forever/tools/test_spell_school_choice.cpp without the server.
//
// School indexes are the core's SpellEntry::School, the same seven `school-nukes.csv` and the creature masks use (normal 0,
// holy 1, fire 2, nature 3, frost 4, shadow 5, arcane 6). `takenPct` is the damage the target takes from that school as a
// percent: 100 is plain damage, 150 is half again (the Death Talon aura). `immuneMask` has bit `1 << school` set for every
// school the target is immune to (the template's row, the core's own immunity read, and the data row).
//
// The rule, decided once:
//   * the main school immune -> the known, non-immune school that takes the most (ties: the lower school index, which is the
//     order `school-nukes.csv` lists a spec's fallbacks in; `test_gen_data_tables.py` pins that order);
//   * otherwise a known school that takes at least `minGainPct` more than the main one (>=, and the main school's own
//     damage-taken auras raise the bar with it);
//   * no such school -> stay (-1). A school outside `knownMask` is never picked, and the main school is never "picked" for
//     itself.
// Healers need no case here: their specs have no `school-nukes.csv` rows, so their main school is unknown.
//
// Round 2 turns the choice into a cast without adding a rotation row: the spec's main-nuke action borrows its own slot, so a
// fallback can never outrank an upkeep or proc row. `CastChoice` is that one step (cast the fallback, keep the main spell, or,
// while the main school is immune and nothing can replace the cast, stand down instead of wasting it), and `MemoFresh` is the
// lifetime of the host's one reading per bot.

#include <cstdint>
#include <string>
#include <string_view>

namespace ai
{
    constexpr int kSchoolCount = 7;
    constexpr int kSchoolStay = -1;

    struct SchoolState
    {
        std::uint8_t immuneMask = 0;
        std::int16_t takenPct[kSchoolCount] = {};
    };

    // The kit spec name of a class's talent tab, the same words the ForeverCore factory adds as the class strategy
    // (forever/src/slice/SliceAiFactory.cpp, AddDefaultCombatStrategies). The five caster kits have rows in
    // `school-nukes.csv`; a healer or melee spec has none, so its name never meets a row.
    constexpr int kClassPriest = 5, kClassShaman = 7, kClassMage = 8, kClassWarlock = 9, kClassDruid = 11;

    inline char const* SpecNameOf(int classId, int specTab)
    {
        switch (classId)
        {
            case kClassMage: return specTab == 0 ? "arcane" : (specTab == 2 ? "frost" : "fire");
            case kClassWarlock: return specTab == 1 ? "demonology" : (specTab == 2 ? "destruction" : "affliction");
            case kClassPriest: return specTab == 2 ? "shadow" : (specTab == 1 ? "holy" : "discipline");
            case kClassDruid: return specTab == 1 ? "feral" : (specTab == 2 ? "restoration" : "balance");
            case kClassShaman: return specTab == 1 ? "enhancement" : (specTab == 2 ? "restoration" : "elemental");
            default: return "";
        }
    }

    // The kit spec name of the engine's cached talent spec value (PlayerTalentSpec): UpdateTalentSpec builds that value as
    // (class * 3 - 2) + tab, so the tab is the difference. "" when the value is not a tab of this class (invalid, or a slot
    // past the third) and for a class with no rows.
    inline char const* SpecNameOfTalentSpec(int classId, int talentSpec)
    {
        int const tab = talentSpec - (classId * 3 - 2);
        if (tab < 0 || tab >= 3)
            return "";
        return SpecNameOf(classId, tab);
    }

    // Case-insensitive equality of two spell names: the table spells a row `Fireball`, the rotation's action `fireball`. An
    // empty or null side never matches, so a spec without that row never claims a spell.
    inline bool SameSpellName(char const* a, char const* b)
    {
        if (!a || !b || !*a || !*b)
            return false;
        for (; *a && *b; ++a, ++b)
        {
            char const left = (*a >= 'A' && *a <= 'Z') ? char(*a - 'A' + 'a') : *a;
            char const right = (*b >= 'A' && *b <= 'Z') ? char(*b - 'A' + 'a') : *b;
            if (left != right)
                return false;
        }
        return *a == *b;
    }

    // The switch lives in one row of each kit: its filler, the lowest-priority "cast the main nuke when nothing else applies"
    // default row. That row is queued under the action's own name plus this suffix ("shadow bolt filler"), registered only for
    // the five caster kits; every other row naming the same spell (a proc, a debuff upkeep, a cooldown) keeps the plain action
    // and so casts exactly what it always cast.
    constexpr char const* kSchoolFillerSuffix = " filler";

    // The queue entry a row name belongs to. With the switch off a kit's filler row is the plain row of the same spell, so one
    // queue holds one entry for the two ("shadow bolt filler" and "shadow bolt"), as the name merge did before the filler row
    // existed. With it on the filler is a different cast: it may cast another school's nuke, so it keeps its own entry, and a
    // plain row that cannot land (an immune main school) cannot consume the filler's turn by owning the shared entry.
    inline std::string_view QueueEntry(std::string_view name, bool switchOn)
    {
        if (switchOn)
            return name;
        std::string_view const suffix = kSchoolFillerSuffix;
        if (name.size() > suffix.size() && name.substr(name.size() - suffix.size()) == suffix)
            return name.substr(0, name.size() - suffix.size());
        return name;
    }

    // The plain action name behind a filler row name, "" when `name` is not one. The engine builds the filler row's node from
    // that plain node (its alternatives, its prerequisites) whether or not the switch is on.
    inline std::string SchoolFillerBase(std::string const& name)
    {
        std::string_view const base = QueueEntry(name, false);
        return (base.size() == name.size()) ? std::string() : std::string(base);
    }

    inline char const* SchoolWord(int school)
    {
        switch (school)
        {
            case 0: return "normal";
            case 1: return "holy";
            case 2: return "fire";
            case 3: return "nature";
            case 4: return "frost";
            case 5: return "shadow";
            case 6: return "arcane";
            default: return "-";
        }
    }

    // The school to cast instead of `mainSchool`, or kSchoolStay.
    inline int PickSchool(SchoolState const& state, std::uint8_t knownMask, int mainSchool, int minGainPct)
    {
        if (mainSchool < 0 || mainSchool >= kSchoolCount)
            return kSchoolStay;

        std::uint32_t const immuneMask = state.immuneMask;
        bool const mainImmune = (immuneMask & (1u << mainSchool)) != 0;
        int const mainTaken = state.takenPct[mainSchool];

        int best = kSchoolStay;
        int bestTaken = 0;
        for (int school = 0; school < kSchoolCount; ++school)
        {
            if (school == mainSchool || (knownMask & (1u << school)) == 0)
                continue;
            if (immuneMask & (1u << school))
                continue;
            int const taken = state.takenPct[school];
            // The main school's immunity makes the switch a necessity: no gain needed beyond "works at all".
            if (!mainImmune && taken < mainTaken + minGainPct)
                continue;
            // Strictly more, so an equal percent keeps the earlier school: the row order of school-nukes.csv (which lists a
            // spec's fallback schools by increasing index).
            if (best == kSchoolStay || taken > bestTaken)
            {
                best = school;
                bestTaken = taken;
            }
        }
        return best;
    }

    // What the spec's main-nuke slot casts this tick. The switch owns no row of the rotation: the main nuke's own action asks
    // this, so the upkeep rows (DoTs, curses, debuffs) and the proc rows above it keep their slots and their priorities.
    enum SchoolCast
    {
        kSchoolCastMain = 0,    // the kit's own main-school spell, exactly as before the switch
        kSchoolCastFallback,    // the picked fallback, castable now: it takes the main nuke's turn
        kSchoolStepAside       // the main school is immune and no fallback can take the tick
    };

    inline SchoolCast CastChoice(bool mainImmune, bool fallbackCastable)
    {
        // A fallback that can be cast now always wins the slot: on an immune main school it is the only damage, on a
        // vulnerable one it is the better damage. With no fallback the main spell stays as it is, unless its own school does
        // nothing to the target: then the slot stays empty (the kit's other rows, a wand, decide) rather than burning a cast.
        if (fallbackCastable)
            return kSchoolCastFallback;
        return mainImmune ? kSchoolStepAside : kSchoolCastMain;
    }

    // How long one bot's memoised switch answer stands. The rotation asks several times in one tick (the main nuke's cast,
    // its reach prerequisite, the log) and one answer walks the target's auras for all seven schools; a quarter second bounds
    // that to one reading while a changing aura ("gone -> back to normal") is seen within it.
    constexpr std::uint32_t kSchoolMemoMs = 250;

    // A memo made for `entryTarget` and `entryTalentSpec` at `entryAtMs` still answers this target and spec. Both ids are the
    // unit's whole guid value: the low 32 bits alone repeat across a player, a creature and each guid generator. The subtraction
    // is unsigned, so it stays right across the engine's millisecond counter wrap (the fresh interval is short).
    inline bool MemoFresh(std::uint64_t entryTarget, int entryTalentSpec, std::uint32_t entryAtMs,
        std::uint64_t target, int talentSpec, std::uint32_t nowMs)
    {
        return entryTarget == target && entryTalentSpec == talentSpec && nowMs - entryAtMs < kSchoolMemoMs;
    }
} // namespace ai
