// Fixture shaped like DungeonTacticsData_sfk.cpp, for test_karrz_tactics_convert.py.
#include "DungeonTactics.h"

namespace Playerbot::Tactics {

namespace {

constexpr uint32_t kSummons_sfk_4274[] = { 4275, 4627, 7777 };

constexpr MobTactic kMobs_sfk[] = {
    // entry, name, level_min, level_max, rank, type, unit_class, spawns, flags, flee_hp, cc, priority, mechanic_immune, school_immune, spells, spell_count, summons, summon_count, note
    { 4274, "Fenrus the Devourer", 25, 25, 1, 1, 1, 1, Mob::Boss | Mob::Summoner, 0, Cc::None, 1, 0x0u, 0x0u, nullptr, 0, kSummons_sfk_4274, 3, "" },
};

} // namespace

extern MapTactics const kTactics_sfk;
MapTactics const kTactics_sfk = { 33, "Shadowfang Keep", kMobs_sfk, sizeof(kMobs_sfk) / sizeof(kMobs_sfk[0]) };

} // namespace Playerbot::Tactics
