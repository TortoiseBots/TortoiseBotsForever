// The resistance-gear swap's two triggers (issue #20 round 2). Both ask the pure rules of
// policy/raid/ResistArmPolicy.h; the facts they pass come from the host (the feature's key and range, the hold, the raid
// group and map, the alive listed bosses of the map and the wipe flag), from "possible targets" (a listed boss inside the
// arming range; a boss is hostile, so "nearest npcs" cannot see it) and from this build's own clock.
#pragma once

#include "playerbot/strategy/Trigger.h"
#include "playerbot/policy/raid/ResistArmPolicy.h"

#include <ctime>

namespace ai
{
    // A listed boss of the data table is alive inside the arming range, and the bot may take a set: the feature is on,
    // the bot is alive and out of combat, on a raid map in a group with a real player, and holds nothing yet.
    class ResistGearDueTrigger : public Trigger
    {
    public:
        ResistGearDueTrigger(PlayerbotAI* ai) : Trigger(ai, "resist gear due") {}
        bool IsActive() override;
    };

    // A held set has lost its reason: the feature is off, the bot left the map the set went on for, it is no longer in a
    // raid group with a real player, or no listed boss has been alive inside the release range (the arming range plus a
    // margin) for the release delay. A wipe with the boss still up is not a release, and neither is the run back from
    // the graveyard; a dead or fighting bot waits. The clock and the map belong to the state, so the rule is one state
    // machine with the arming one and is tested without a core.
    class ResistGearReleaseTrigger : public Trigger
    {
    public:
        ResistGearReleaseTrigger(PlayerbotAI* ai) : Trigger(ai, "resist gear release") {}
        bool IsActive() override;

    private:
        ReleaseState state;
    };
}
