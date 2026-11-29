#pragma once

// Pure decision for the follow step when the master and the bot are not on the
// same moving platform (boat, zeppelin, tram, city lift). No core types, so
// tools/test_transport_follow_policy.cpp builds it standalone.
//
// ForeverCore carries a passenger through TransportBase: the bot is moved onto
// the platform and added with its local offset, and the core re-places it each
// transport tick. Boarding in the follow step is the only time a bot gets on a
// platform on its own; a travel leg boards through the host ride seam instead
// (host/TbHostTransport.cpp).
//
// The gates are the donor's: only a master on a different transport starts
// anything, only within sight, and only a platform within reach in three
// dimensions is boarded - a lift or zeppelin far above or below the bot is
// waited for, never snapped onto.

#include <cstdint>

namespace ai::TransportFollowPolicy
{
    enum class TransportFollowStep : std::uint8_t
    {
        None = 0,       // both on the same platform, or both on solid ground: ordinary following
        Board = 1,      // the master is aboard a platform the bot is not on, and it is in reach
        Leave = 2,      // the bot is aboard and the master is on solid ground: step off with the master
        Wait = 3,       // the master's platform is out of reach in 3D: keep walking, do not board yet
        DetachStale = 4 // transport state with no transport behind it: clear it, never teleport
    };

    struct TransportFollowInput
    {
        bool sameMap = true;
        bool botAboard = false;         // the bot stands on a moving platform
        bool masterAboard = false;      // the master stands on a moving platform
        bool sameTransport = true;      // both on the same platform, or both on none
        bool botStaleTransport = false; // transport movement state left behind with no transport pointer
        float distance2d = 0.0f;
        float sightDistance = 60.0f;
        float distance3d = 0.0f;        // the platform gap: the bot's feet to the master's
        float boardDistance = 15.0f;
    };

    inline TransportFollowStep DecideTransportFollow(TransportFollowInput const& in)
    {
        if (!in.sameMap)
            return TransportFollowStep::None;
        if (in.botStaleTransport)
            return TransportFollowStep::DetachStale;
        if (in.sameTransport)
            return TransportFollowStep::None;

        // A master out of sight is the host catch-up's job, or nobody's: never
        // start a boarding or a step-off across that distance.
        if (in.distance2d > in.sightDistance)
            return TransportFollowStep::None;

        if (!in.masterAboard)
            return in.botAboard ? TransportFollowStep::Leave : TransportFollowStep::None;

        return in.distance3d <= in.boardDistance ? TransportFollowStep::Board : TransportFollowStep::Wait;
    }
}
