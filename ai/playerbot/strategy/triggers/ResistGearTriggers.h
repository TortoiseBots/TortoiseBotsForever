// The resistance-gear swap's two triggers (issue #20). Both ask the pure rules of policy/raid/ResistArmPolicy.h; the
// facts they pass come from the host (the feature's key and range, the hold, the raid group and map, the nearest listed
// boss, the held school's boss facts and the wipe flag) and from the world tick's clock.
#pragma once

#include "playerbot/strategy/Trigger.h"
#include "playerbot/policy/raid/ResistArmPolicy.h"

namespace ai
{
    // A listed boss of the data table is alive inside the arming range, and the bot may take a set: the feature is on,
    // the bot is alive and out of combat, on a raid map in a group with a real player, and holds nothing yet. The host's
    // nearest-boss walk decides which boss (and so which school) that is.
    class ResistGearDueTrigger : public Trigger
    {
    public:
        ResistGearDueTrigger(PlayerbotAI* ai) : Trigger(ai, "resist gear due") {}
        bool IsActive() override;
    };

    // A held set has lost its reason: the feature is off, the bot left the map or instance the set went on for, it is no
    // longer in a raid group with a real player, another school's boss is the one at the arming distance, or no boss of
    // the held school has been alive inside the release range (the arming range plus a margin) for the release delay. A
    // wipe with the boss still up is not a release, and neither is the run back from the graveyard; a dead or fighting
    // bot waits. The clock, the map and the wipe flag belong to the state, so the rule is one state machine with the
    // arming one and is tested without a core.
    class ResistGearReleaseTrigger : public Trigger
    {
    public:
        ResistGearReleaseTrigger(PlayerbotAI* ai) : Trigger(ai, "resist gear release") {}
        bool IsActive() override;

    private:
        ReleaseState state;
    };
}
