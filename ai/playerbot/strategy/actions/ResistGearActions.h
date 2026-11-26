// The resistance-gear swap's two actions (issue #20 round 2): they ask the host to put the set on or take it off, and
// decide nothing about the gear themselves (the host plans, swaps and records; policy/raid/ResistGearPolicy.h is what it
// plans with). Nothing is created, bought, sold or destroyed: the host swaps pieces in place.
#pragma once

#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/Action.h"

namespace ai
{
    // Puts the nearest listed boss's resistance set on. The host refuses a bot that may not wear one (feature off, dead,
    // in combat, already holding, no raid group, no recoverable record), so the answer is false there and the row stays
    // quiet until the conditions change.
    class ResistGearOnAction : public Action
    {
    public:
        ResistGearOnAction(PlayerbotAI* ai) : Action(ai, "resist gear on") {}
        bool Execute(Event& event) override;
        bool isUseful() override;
    };

    // Puts the bot's own pieces back. A release the bot cannot finish (dead, in combat, a full bag, the own piece in the
    // bank) keeps the hold and the host's world tick retries it; the action never drops a piece.
    class ResistGearOffAction : public Action
    {
    public:
        ResistGearOffAction(PlayerbotAI* ai) : Action(ai, "resist gear off") {}
        bool Execute(Event& event) override;
        bool isUseful() override;
    };
}
