#pragma once

#include <cstdint>

// When a travel leg built on a magical shortcut may be planned, and what the A* charges for it (TravelNode.cpp:
// TravelNodePath::getCost, TravelMgr::getRoute). The facts come from the core (an area-trigger record, its DBC
// entry and its non-grouped conditions, the bot's spell book and bind point); the decisions below are pure so the
// planner refuses a leg before the bot walks to it instead of dropping the trip on arrival.
namespace ai
{
    namespace travel_link
    {
        // The class teleports the planner may add as an edge. The ids are ForeverCore's own (spell_target_position);
        // the mage rows are the teleport halves of ai/playerbot/MagePortalPolicy.h, 18960 is the druid's Moonglade.
        constexpr std::uint32_t kTeleportSpells[] = { 3561, 3562, 3563, 3565, 3566, 3567, 18960 };

        // The hearthstone's cast spell. It is an item use, not a learned spell: its landing point is the bot's bind point,
        // so it has no fixed spell_target_position and no spell-book/reagent checks.
        constexpr std::uint32_t kHearthstoneSpell = 8690;

        // Seconds the A* charges for a teleport-spell leg: one minute, "if we can walk there in a minute, walk instead".
        constexpr std::uint32_t kTeleportSpellSeconds = 60;

        // Seconds the A* charges for the hearthstone leg: (10 - deaths) minutes, never below the baseline's 2-second
        // floor. A bot that has died repeatedly is more willing to walk and save the hearthstone for later.
        inline std::uint32_t HearthstoneSeconds(std::uint32_t deathCount)
        {
            if (deathCount >= 10)
                return 2;
            return (10 - deathCount) * kTeleportSpellSeconds;
        }

        // A teleport spell carries the bot only when the cast can start now and lands somewhere the graph knows: alive,
        // out of combat, knows the spell, no cooldown, reagents in the bags, and a target position in the core's data.
        struct TeleportFacts
        {
            bool alive = false;
            bool inCombat = false;
            bool knowsSpell = false;
            bool spellReady = false;
            bool hasReagents = true;
            bool hasDestination = false;
        };

        inline bool TeleportUsable(TeleportFacts const& facts)
        {
            return facts.alive && !facts.inCombat && facts.knowsSpell && facts.spellReady && facts.hasReagents &&
                facts.hasDestination;
        }

        // An area-trigger leg is usable only when the trigger has a teleport record, the link leaves from the trigger's own
        // map, the core's own area-trigger conditions pass for the bot, and the Deeprun Tram rule holds. A refusal the
        // server already gave (AreaTriggerAction stores it under "area trigger refused::<id>") closes it too.
        struct AreaTriggerFacts
        {
            bool refusedEarlier = false;
            bool recordKnown = false;
            bool onRouteMap = false;
            bool conditionPasses = true;
            bool destinationIsTram = false;
            bool hasRealPlayerMaster = false;
        };

        enum class AreaTriggerVerdict
        {
            Usable = 0,
            RefusedEarlier,
            NoRecord,
            WrongMap,
            ConditionFailed,
            TramWithoutMaster
        };

        inline AreaTriggerVerdict DecideAreaTrigger(AreaTriggerFacts const& facts)
        {
            if (facts.refusedEarlier)
                return AreaTriggerVerdict::RefusedEarlier;
            if (!facts.recordKnown)
                return AreaTriggerVerdict::NoRecord;
            if (!facts.onRouteMap)
                return AreaTriggerVerdict::WrongMap;
            if (!facts.conditionPasses)
                return AreaTriggerVerdict::ConditionFailed;
            if (facts.destinationIsTram && !facts.hasRealPlayerMaster)
                return AreaTriggerVerdict::TramWithoutMaster;
            return AreaTriggerVerdict::Usable;
        }

        inline bool AreaTriggerUsable(AreaTriggerFacts const& facts)
        {
            return DecideAreaTrigger(facts) == AreaTriggerVerdict::Usable;
        }
    }
}
