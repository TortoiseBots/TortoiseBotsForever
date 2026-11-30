// Standalone check for ai/playerbot/RaidStrategyPolicy.h: the map -> raid strategy table, the dungeon enter/leave
// decision and the per-encounter fight switch.
//   g++ -std=c++17 -Wall -Wextra tools/test_raid_strategy_policy.cpp -o /tmp/test_raid_strategy_policy && /tmp/test_raid_strategy_policy
#include "../ai/playerbot/RaidStrategyPolicy.h"

#include <cassert>
#include <cstring>
#include <iostream>

using namespace ai;

static bool Named(const char* name)
{
    return name && name[0];
}

int main()
{
    assert(kRaidStrategyCount == 7);

    // Every classic raid map has exactly one strategy, and the names and maps are distinct.
    struct Expected { std::uint32_t map; const char* strategy; };
    Expected const expected[] =
    {
        {249, "onyxia's lair"},
        {309, "zul'gurub"},
        {409, "molten core"},
        {469, "blackwing lair"},
        {509, "ruins of ahn'qiraj"},
        {531, "ahn'qiraj temple"},
        {533, "naxxramas"},
    };
    for (Expected const& e : expected)
    {
        RaidStrategyEntry const* entry = RaidStrategyForMap(e.map);
        assert(entry);
        assert(entry->map == e.map);
        assert(Named(entry->strategy));
        assert(std::strcmp(entry->strategy, e.strategy) == 0);
    }
    for (std::size_t i = 0; i < kRaidStrategyCount; ++i)
        for (std::size_t j = i + 1; j < kRaidStrategyCount; ++j)
        {
            assert(kRaidStrategies[i].map != kRaidStrategies[j].map);
            assert(std::strcmp(kRaidStrategies[i].strategy, kRaidStrategies[j].strategy) != 0);
        }

    // Everything outside the family answers no strategy: the open world, the five-man maps and the custom raids.
    for (std::uint32_t map : {0u, 1u, 33u, 34u, 43u, 389u, 429u, 532u, 807u})
        assert(!RaidStrategyForMap(map));

    // The map switch: only a ready bot on the strategy's own map arms it, and only a ready bot elsewhere drops it.
    for (Expected const& e : expected)
    {
        assert(RaidStrategyEnterDue(true, false, false, e.map, e.map));
        assert(!RaidStrategyEnterDue(true, false, true, e.map, e.map));       // already armed
        assert(!RaidStrategyEnterDue(false, false, false, e.map, e.map));     // not in world
        assert(!RaidStrategyEnterDue(true, true, false, e.map, e.map));       // teleport in flight
        assert(!RaidStrategyEnterDue(true, false, false, 0u, e.map));         // other map

        assert(RaidStrategyLeaveDue(true, false, true, 0u, e.map));
        assert(RaidStrategyLeaveDue(true, false, true, 1u, e.map));
        assert(!RaidStrategyLeaveDue(true, false, true, e.map, e.map));       // still on the map
        assert(!RaidStrategyLeaveDue(true, false, false, 0u, e.map));         // holds nothing
        assert(!RaidStrategyLeaveDue(false, false, true, 0u, e.map));         // not in world
        assert(!RaidStrategyLeaveDue(true, true, true, 0u, e.map));           // teleport in flight
    }
    // A move between two raid maps drops the source and arms the destination on the next tick.
    assert(RaidStrategyLeaveDue(true, false, true, 469u, 409u));
    assert(RaidStrategyEnterDue(true, false, false, 469u, 469u));

    // The fight strategy follows the encounter: armed while a boss with live rows is engaged, dropped otherwise.
    assert(RaidBossFightEnterDue(true, false, false, true));
    assert(!RaidBossFightEnterDue(true, false, true, true));       // already armed, a second boss adds no second copy
    assert(!RaidBossFightEnterDue(true, false, false, false));     // trash or no rows
    assert(!RaidBossFightEnterDue(false, false, false, true));
    assert(!RaidBossFightEnterDue(true, true, false, true));
    assert(RaidBossFightLeaveDue(true, false, true, false));       // kill, wipe or walk out
    assert(!RaidBossFightLeaveDue(true, false, true, true));       // fight still running
    assert(!RaidBossFightLeaveDue(true, false, false, false));     // holds nothing
    assert(!RaidBossFightLeaveDue(false, false, true, false));
    assert(!RaidBossFightLeaveDue(true, true, true, false));

    // A hovering boss clears its target and stops chasing (Onyxia's phase 2). A bot whose own combat reference to it
    // lapsed is still in the encounter while both sides are in the fight within reach, and the fight strategy stays.
    assert(RaidBossEncounterAlive(true, true, true, true, true, 80.0f, false));    // direct engagement
    assert(RaidBossEncounterAlive(false, true, true, true, true, 80.0f, false));   // air phase, no direct ref
    assert(!RaidBossEncounterAlive(false, false, true, true, true, 10.0f, false)); // boss out of combat
    assert(!RaidBossEncounterAlive(false, true, false, true, true, 10.0f, false)); // bot out of combat
    assert(!RaidBossEncounterAlive(false, true, true, false, true, 10.0f, false)); // another map
    assert(!RaidBossEncounterAlive(false, true, true, true, false, 10.0f, false)); // not attackable
    assert(!RaidBossEncounterAlive(false, true, true, true, true, 80.1f, false));  // out of reach
    assert(!RaidBossEncounterAlive(false, true, true, true, true, 10.0f, true));   // evading: the fight is over
    assert(!RaidBossEncounterAlive(true, true, true, true, true, 10.0f, true));    // evading outranks direct combat

    std::cout << "PASS: raid strategies enter and leave with their map, the fight strategy follows the encounter\n";
    return 0;
}
