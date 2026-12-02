// Fixture shaped like DungeonTacticsData_bfd.cpp, for test_karrz_tactics_convert.py.
#include "DungeonTactics.h"

namespace Playerbot::Tactics {

namespace {

constexpr SpellTactic kSpells_bfd_500[] = {
    // spell, name, school, cast_ms, tags, dispel, target, when, first_min, first_max, repeat_min, repeat_max, hp_max, hp_min, ally_hp_max, range_min, range_max, amount, tick, counters, severity, holds_schools, flags
    { 501, "Dispel Me", 32, 0, Tag::Debuff, Disp::Magic, Tgt::Random, When::Combat, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0, Ctr::Dispel, 2, 0, SF::None },
};

constexpr uint32_t kSummons_bfd_4829[] = { 6729 };

constexpr MobTactic kMobs_bfd[] = {
    // entry, name, level_min, level_max, rank, type, unit_class, spawns, flags, flee_hp, cc, priority, mechanic_immune, school_immune, spells, spell_count, summons, summon_count, note
    { 500, "Dispeller", 24, 24, 1, 7, 2, 1, Mob::Boss, 0, Cc::None, 1, 0x0u, 0x0u, kSpells_bfd_500, 1, nullptr, 0, "" },
    { 4829, "Aku'mai", 28, 28, 1, 10, 1, 1, Mob::Boss | Mob::Summoner, 0, Cc::None, 1, 0x0u, 0x0u, nullptr, 0, kSummons_bfd_4829, 1, "" },
};

} // namespace

extern MapTactics const kTactics_bfd;
MapTactics const kTactics_bfd = { 48, "Blackfathom Deeps", kMobs_bfd, sizeof(kMobs_bfd) / sizeof(kMobs_bfd[0]) };

} // namespace Playerbot::Tactics
