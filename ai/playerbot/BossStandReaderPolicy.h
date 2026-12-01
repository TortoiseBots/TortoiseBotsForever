#pragma once

// One read of a boss's stand set for one bot: the window's open points (StandPointsNow,
// which arms, keeps and clears the caller's hold), the role's members that share the
// seats (SelectStandBots), the lane (StandLaneOf) and the window's plan (PlanStandSeats).
// The result is the bot's own seat, or invalid when no row applies, the bot does not
// count, or its side has no free seat. `blastRadius` (0: none) is a blast around the
// boss's current position whose slots are no seats (StandSpotClear).
//
// The caller translates game state into the plain inputs (position, cast, aura, member
// list), so the rules stay testable in tools/test_boss_stand_reader.cpp.

#include "BossStandPolicy.h"

#include <cstdint>
#include <vector>

namespace ai
{
    struct StandReadSeat
    {
        bool valid = false;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        std::uint32_t anchor = 0;
        std::uint32_t windowSpell = 0;
    };

    // `hasAura` answers whether the boss wears an aura id; `members` are the group's bots of
    // the row's role (StandCandidate), this bot included; `hold` is the bot's own hold.
    template <typename HasAura>
    StandReadSeat ReadStandSeat(const std::vector<BossStandRow>& rows, StandRole role, float bossX, float bossY,
                                std::uint32_t castingSpell, HasAura hasAura, bool stoppedNoTarget, StandHold& hold,
                                std::uint32_t nowMs, const std::vector<StandCandidate>& members, std::uint64_t selfId,
                                float blastRadius = 0.0f)
    {
        StandReadSeat out;
        const std::vector<const BossStandRow*> points =
            StandPointsNow(rows, role, bossX, bossY, castingSpell, hasAura, hold, nowMs, stoppedNoTarget);
        if (points.empty())
            return out;
        out.anchor = points[0]->anchor;
        out.windowSpell = points[0]->windowSpell;
        const std::vector<StandBot> bots = SelectStandBots(members, points[0]->anchorX, points[0]->anchorY);
        StandBlast blast;
        blast.x = bossX;
        blast.y = bossY;
        blast.radius = blastRadius;
        const std::vector<StandSeat> plan = PlanStandSeats(points, bots, StandLaneOf(rows, *points[0]), blast);
        for (const StandSeat& seat : plan)
        {
            if (seat.id != selfId || !seat.valid)
                continue;
            out.valid = true;
            out.x = seat.x;
            out.y = seat.y;
            out.z = seat.z;
            break;
        }
        return out;
    }
}
