#pragma once

#include <cstdint>

// Whether the bot's party can take a fight that needs the group to stay
// together: every member able to fight an equal-level mob ("can fight equal"),
// the party following ("following party"), and nobody leaving for a vendor.
// `can fight elite` asks for any group, `can fight boss` for four or more
// members (MaintenanceValues.h); the quest accept gate reads the boss answer to
// keep a group or dungeon quest for a free bot whose party can actually run it
// (AcceptQuestAction.cpp). Kept pure (no core includes) so the truth table has
// a standalone test.

namespace ai
{
    inline bool GroupCanFight(std::uint32_t members, std::uint32_t minMembers,
        bool canFightEqual, bool followingParty, bool memberLeavingForVendor)
    {
        return members >= minMembers && canFightEqual && followingParty && !memberLeavingForVendor;
    }
}
