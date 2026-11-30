#pragma once

#include <cstddef>
#include <cstdint>

namespace ai
{
    // The classic raid maps and the strategy each one arms. The module's dungeon strategy reads this table: entering a
    // listed map adds the raid's strategy, leaving it drops the strategy again. Per-raid encounters hang their own rows
    // off these strategies later.
    struct RaidStrategyEntry
    {
        std::uint32_t map;
        const char* strategy;
    };

    inline constexpr RaidStrategyEntry kRaidStrategies[] =
    {
        {249, "onyxia's lair"},
        {309, "zul'gurub"},
        {409, "molten core"},
        {469, "blackwing lair"},
        {509, "ruins of ahn'qiraj"},
        {531, "ahn'qiraj temple"},
        {533, "naxxramas"},
    };
    inline constexpr std::size_t kRaidStrategyCount = sizeof(kRaidStrategies) / sizeof(kRaidStrategies[0]);

    // One raid strategy name per map, or null for a map outside the family.
    inline const RaidStrategyEntry* RaidStrategyForMap(std::uint32_t map)
    {
        for (std::size_t i = 0; i < kRaidStrategyCount; ++i)
            if (kRaidStrategies[i].map == map)
                return &kRaidStrategies[i];
        return nullptr;
    }

    // The map switch: a bot in a strategy's map without the strategy arms it; a bot holding it anywhere else drops it.
    // A teleport in flight decides nothing, so an instance transfer never arms the destination early or drops the
    // source late.
    inline bool RaidStrategyEnterDue(bool inWorld, bool teleporting, bool armed, std::uint32_t map,
        std::uint32_t strategyMap)
    {
        return inWorld && !teleporting && !armed && map == strategyMap;
    }

    inline bool RaidStrategyLeaveDue(bool inWorld, bool teleporting, bool armed, std::uint32_t map,
        std::uint32_t strategyMap)
    {
        return inWorld && !teleporting && armed && map != strategyMap;
    }

    // The per-encounter fight strategy follows the shared boss-tactics layer: it starts while an engaged boss carries
    // live rule rows and stops when no such boss is engaged (the kill, a wipe, or a walk out).
    inline bool RaidBossFightEnterDue(bool inWorld, bool teleporting, bool armed, bool bossEngaged)
    {
        return inWorld && !teleporting && !armed && bossEngaged;
    }

    inline bool RaidBossFightLeaveDue(bool inWorld, bool teleporting, bool armed, bool bossEngaged)
    {
        return inWorld && !teleporting && armed && !bossEngaged;
    }

    // Whether a raid boss still counts as the encounter while the bot's own combat references may have lapsed: a
    // hovering boss (Onyxia's phase 2 clears its target and stops chasing) keeps the fight strategy armed for every
    // bot still in the fight within reach, as long as both sides are in combat and the boss is not evading.
    inline bool RaidBossEncounterAlive(bool directEngaged, bool bossInCombat, bool botInCombat, bool sameMap,
        bool attackable, float distanceYd, bool evading)
    {
        if (evading)
            return false;
        if (directEngaged)
            return true;
        return bossInCombat && botInCombat && sameMap && attackable && distanceYd <= 80.0f;
    }
}
