// The resistance-gear swap's two triggers (issue #20 round 2). Both ask the pure rules of
// policy/raid/ResistArmPolicy.h; the facts they pass come from the host (the feature's key and range, the hold, the raid
// group and map), from "possible targets" (a listed boss inside the range; a boss is hostile, so "nearest npcs" cannot
// see it) and from this build's own clock.
#pragma once

#include "playerbot/strategy/Trigger.h"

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

    // A held set has lost its reason: the bot stands on another map than the one the set went on for, or no listed boss
    // has been alive inside the range for the release delay. A wipe with the boss still up is not a release.
    class ResistGearReleaseTrigger : public Trigger
    {
    public:
        ResistGearReleaseTrigger(PlayerbotAI* ai) : Trigger(ai, "resist gear release") {}
        bool IsActive() override;

    private:
        bool tracking = false;        // a hold was seen: the map and the clock below belong to it
        uint32 armedMapId = 0;        // the map the set went on for
        time_t lastListedBoss = 0;    // when a listed boss was last alive inside the range
    };
}
