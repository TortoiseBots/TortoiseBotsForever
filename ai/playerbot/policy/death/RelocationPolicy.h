#pragma once

// Post-revive rescue for masterless pool bots. Two rules:
//
//  * a bot that keeps dying where its level cannot survive is moved once to level-fitting ground: the area it
//    stands in is rated more than five levels above it, or it is a guarded hostile town, or a custom starting zone
//    with no walk out. The death count alone is not enough evidence, so two deaths are needed - one for a sub-10 bot
//    in a 20+ area (it has no way to fight back) or an isolated zone, and the town death loop counts its own deaths
//    (an XP tick between two guard deaths resets the engine's count, not the loop);
//  * a sub-10 bot woken outside its level band goes home instead of walking back (LowbieGraveyardPolicy.h).
//
// Pure and core-free: forever/tools/test_relocation_policy.cpp includes it directly. The host owns the reads
// (config, the bot record, area levels, the death counts) and the teleport; this file owns the decision.

#include <cstdint>

#include "../../LowbieGraveyardPolicy.h"

namespace ai
{
    // Deaths a misplaced bot needs before it is moved (a town loop overrides this).
    inline constexpr std::uint32_t RELOCATE_BASE_DEATHS = 2;
    // A sub-10 bot in an area this high is over its head after a single death.
    inline constexpr std::int32_t RELOCATE_LOWBIE_DEATHS_AREA = 20;

    enum class RelocateRefusal : std::uint8_t
    {
        None,
        Disabled,
        NoSession,
        NotInWorld,
        Teleporting,
        Battleground,
        GroupedWithPlayer,
        NotAutonomous,
        HasMaster,
        Pinned,
        DungeonCrew,
        Instance,
        NoAreaLevel,
        Fits,
        NotEnoughDeaths
    };

    inline char const* RelocateRefusalText(RelocateRefusal why)
    {
        switch (why)
        {
            case RelocateRefusal::None: return "ok";
            case RelocateRefusal::Disabled: return "relocation disabled";
            case RelocateRefusal::NoSession: return "no headless session";
            case RelocateRefusal::NotInWorld: return "not in world";
            case RelocateRefusal::Teleporting: return "being teleported";
            case RelocateRefusal::Battleground: return "in a battleground";
            case RelocateRefusal::GroupedWithPlayer: return "in a group with a player";
            case RelocateRefusal::NotAutonomous: return "not a pool bot or autonomous alt";
            case RelocateRefusal::HasMaster: return "has a master";
            case RelocateRefusal::Pinned: return "pinned bot";
            case RelocateRefusal::DungeonCrew: return "on a dungeon crew";
            case RelocateRefusal::Instance: return "in an instance";
            case RelocateRefusal::NoAreaLevel: return "the area has no validated level";
            case RelocateRefusal::Fits: return "the area fits the bot's level";
            case RelocateRefusal::NotEnoughDeaths: return "below the death count";
        }
        return "no";
    }

    // What both rescues ask before anything else: the switch, a bot-only headless pool bot (or an alt playing on
    // its own) with no master, not mid-teleport, not in a battleground, not grouped with a real player, not pinned,
    // not held for a dungeon group.
    struct RescueScope
    {
        bool switchOn = false;
        bool headlessSession = false;
        bool inWorld = false;
        bool beingTeleported = false;
        bool battleground = false;
        bool groupedWithPlayer = false;
        bool autonomous = false;
        bool hasMaster = false;
        bool pinned = false;
        bool dungeonCrew = false;       // the activity lease holds the bot for a dungeon group
    };

    // None = a rescue may act. The order is the order the host reads the facts.
    inline RelocateRefusal CheckRescueScope(RescueScope const& scope)
    {
        if (!scope.switchOn)
            return RelocateRefusal::Disabled;
        if (!scope.headlessSession)
            return RelocateRefusal::NoSession;
        if (!scope.inWorld)
            return RelocateRefusal::NotInWorld;
        if (scope.beingTeleported)
            return RelocateRefusal::Teleporting;
        if (scope.battleground)
            return RelocateRefusal::Battleground;
        if (scope.groupedWithPlayer)
            return RelocateRefusal::GroupedWithPlayer;
        if (!scope.autonomous)
            return RelocateRefusal::NotAutonomous;
        if (scope.hasMaster)
            return RelocateRefusal::HasMaster;
        if (scope.pinned)
            return RelocateRefusal::Pinned;
        if (scope.dungeonCrew)
            return RelocateRefusal::DungeonCrew;
        return RelocateRefusal::None;
    }

    struct HopelessFacts
    {
        bool inInstance = false;
        bool allowIsolatedZones = false;
        bool isolatedZone = false;
        bool avoidTowns = false;        // AiPlayerbot.AvoidHostileTowns
        bool hostileTown = false;
        bool townLoop = false;          // deaths near hostile town guards inside the loop window
        std::uint32_t botLevel = 0;
        std::int32_t areaLevel = 0;     // validated level of the area the bot stands in; <= 0 unknown
        std::uint32_t deathCount = 0;   // the engine's "death count" value
    };

    struct RelocateDecision
    {
        RelocateRefusal refusal = RelocateRefusal::None;
        bool townLoop = false;          // the caller drops the travel target that walked the bot through the guards
    };

    inline bool RelocateEligible(RelocateDecision const& decision)
    {
        return decision.refusal == RelocateRefusal::None;
    }

    // Deaths needed before a misplaced bot is moved (a town loop overrides this). An isolated custom start has no
    // walk out at any level, so one death there is enough; a guarded town reports no area level of its own (the
    // guards, not the zone, are the evidence), so only a sub-10 bot takes the one-death shortcut there.
    inline std::uint32_t RelocateDeathMinimum(std::uint32_t botLevel, std::int32_t areaLevel, bool isolatedZone,
        bool hostileTown)
    {
        if (isolatedZone)
            return 1;
        if (botLevel < LOWBIE_GRAVEYARD_MAX_LEVEL && (areaLevel >= RELOCATE_LOWBIE_DEATHS_AREA || hostileTown))
            return 1;
        return RELOCATE_BASE_DEATHS;
    }

    // Is the bot dying where its level cannot survive, and has it died there often enough? A town loop is its own
    // evidence and skips the death count.
    inline RelocateDecision CheckHopeless(RescueScope const& scope, HopelessFacts const& facts)
    {
        RelocateDecision decision;
        decision.refusal = CheckRescueScope(scope);
        if (decision.refusal != RelocateRefusal::None)
            return decision;
        if (facts.inInstance)
        {
            decision.refusal = RelocateRefusal::Instance;
            return decision;
        }

        bool const isolated = !facts.allowIsolatedZones && facts.isolatedZone;
        bool const town = facts.avoidTowns && facts.hostileTown;
        // A town death loop is evidence of its own: the bot revives at the spirit healer just OUTSIDE the town
        // (Redridge's graveyard beside Lakeshire), where the area rates nothing, and its travel target walks it back.
        bool const townLoop = facts.avoidTowns && facts.townLoop;
        bool const misplaced = isolated || town || townLoop ||
            (facts.areaLevel > 0 && facts.areaLevel > std::int32_t(facts.botLevel) + 5);
        if (!misplaced)
        {
            decision.refusal = facts.areaLevel <= 0 ? RelocateRefusal::NoAreaLevel : RelocateRefusal::Fits;
            return decision;
        }

        if (!townLoop && facts.deathCount < RelocateDeathMinimum(facts.botLevel, facts.areaLevel, isolated, town))
        {
            decision.refusal = RelocateRefusal::NotEnoughDeaths;
            return decision;
        }

        decision.townLoop = townLoop;
        return decision;
    }
}
