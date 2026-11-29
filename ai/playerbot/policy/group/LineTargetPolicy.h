#pragma once

#include <vector>

// Where a queue-formation follower walks: the party member ahead of it in the
// master's roster (Group::GetMemberSlots order), the master for the first
// follower, and the master again for a bot that is not a live member of the
// roster. QueueFormation::GetTargetName answers "line target", which
// FollowTargetValue reads, so this walk is what makes `.bot formation queue` a
// single-file column. The dead and the master are skipped as candidates, so the
// column closes up instead of leaving a hole. Kept pure (no core includes) so
// the order has a standalone test.

namespace ai
{
    // One slot of the master's party roster, in the order the group keeps it.
    struct LineSlot
    {
        bool present = false;   // the slot's guid resolves to a player in the world
        bool alive = false;
        bool master = false;    // the slot is the master the roster was read from
    };

    enum class LineTargetKind
    {
        None,     // no master, or no party: there is nothing to follow
        Master,   // follow the master
        Member    // follow roster[slot]
    };

    struct LineTargetPick
    {
        LineTargetKind kind = LineTargetKind::None;
        int slot = -1;
    };

    // `roster` is the master's member slots in roster order; `botSlot` is the bot's
    // own index in it (-1 when the bot is not a party member). A bot that is dead
    // or absent is skipped like any other ineligible slot, so it follows the
    // master.
    inline LineTargetPick PickLineTarget(bool hasMaster, std::vector<LineSlot> const& roster, int botSlot)
    {
        if (!hasMaster || roster.empty())
            return {};

        int ahead = -1;   // the master until a live member precedes the bot
        for (int i = 0; i < static_cast<int>(roster.size()); ++i)
        {
            LineSlot const& slot = roster[i];
            if (!slot.present || !slot.alive || slot.master)
                continue;

            if (i == botSlot)
                return ahead < 0 ? LineTargetPick{ LineTargetKind::Master, -1 }
                                 : LineTargetPick{ LineTargetKind::Member, ahead };

            ahead = i;
        }

        return { LineTargetKind::Master, -1 };
    }
}
