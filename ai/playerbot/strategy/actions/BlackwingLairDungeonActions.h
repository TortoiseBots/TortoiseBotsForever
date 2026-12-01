#pragma once

#include "MovementActions.h"
#include "UseItemAction.h"
#include "playerbot/policy/raid/BlackwingLairPolicy.h"

namespace ai
{
    // The suppression room: a rogue with Stealth and Disarm Trap walks to the
    // nearest ready suppression device (game object 179784), stays stealthed,
    // and casts Disarm Trap on it. The triggers are gated on the sapper, so a
    // party without one runs no suppression row.
    class MoveToSuppressionDeviceAction : public MovementAction
    {
    public:
        MoveToSuppressionDeviceAction(PlayerbotAI* ai) : MovementAction(ai, "move to suppression device") {}
        bool Execute(Event& event) override;
        bool isPossible() override;
        bool isUseful() override;
    };

    class DisarmSuppressionDeviceAction : public Action
    {
    public:
        DisarmSuppressionDeviceAction(PlayerbotAI* ai) : Action(ai, "disarm suppression device") {}
        bool Execute(Event& event) override;
        bool isPossible() override;
        bool isUseful() override;
    };

    // Chromaggus' Brood Affliction: Bronze: use Hourglass Sand (item 19183).
    // The item is what casts the cleanse (23645); the qualifier pins the item,
    // so no other "sand" can be picked.
    class UseHourglassSandAction : public UseItemIdAction
    {
    public:
        UseHourglassSandAction(PlayerbotAI* ai) : UseItemIdAction(ai, "use hourglass sand")
        {
            qualifier = "{19183}";
        }
    };

    // Razorgore's War Stomp (24375) is a 15 yd self blast, so a ranged bot
    // outside the cone but inside 15 yd backs off.
    class RazorgoreBackOffAction : public MovementAction
    {
    public:
        RazorgoreBackOffAction(PlayerbotAI* ai) : MovementAction(ai, "back off razorgore") {}
        bool Execute(Event& event) override;
        bool isPossible() override;
        // A reaction: the engine would cut the cast and the spline on the pick, before Execute knows a retreat point
        // exists (#666 review). MoveTo interrupts the cast itself once a path is committed.
        bool ShouldReactionInterruptCast() const override { return false; }
        bool ShouldReactionInterruptMovement() const override { return false; }
    };

    // Broodlord's Blast Wave (23331) is a 20 yd self blast held at 18 yd.
    class BroodlordMoveAwayAction : public MovementAction
    {
    public:
        BroodlordMoveAwayAction(PlayerbotAI* ai) : MovementAction(ai, "move away from broodlord") {}
        bool Execute(Event& event) override;
        bool isPossible() override;
    };
}
