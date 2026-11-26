// The run start's role plan, with no game type (a pure function: forever/tools/test_run_roles_check.cpp). TbRun.cpp commits it at a start and
// reads the same list backwards at the run's end: one tank per run party, everyone else automatic and tank-capable demoted for the run only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace roles
{
constexpr uint8_t kNone = 0, kTank = 1, kDps = 4;

// What the start read of one party member: `named` is the tank the command names, `stored` is its forced role (PlayerbotAIStorage), `canLeadRun`
// is whether its class may take the tank role at all, and `countsAsTank` is the AI's tank read of a member that is not the named one.
struct Member
{
    bool named = false;
    bool canLeadRun = false;
    uint8_t stored = kNone;
    bool countsAsTank = false;
};

// One role the start sets: the member's index in the input, the role it had and the role it is given.
struct Change
{
    size_t index = 0;
    uint8_t previous = kNone;
    uint8_t set = kNone;
};

// The start's role steps, in member order: the named tank first if it needs the tank role, then each other automatic tank -> dps.
inline std::vector<Change> PlanStartRoles(std::vector<Member> const& members)
{
    std::vector<Change> out;
    for (size_t i = 0; i < members.size(); ++i)
        if (members[i].named && members[i].stored != kTank && members[i].canLeadRun)
            out.push_back(Change{ i, members[i].stored, kTank });
    // A member with a stored role (tank or any other) chose it with `.tb role`: the start leaves it alone.
    for (size_t i = 0; i < members.size(); ++i)
        if (!members[i].named && members[i].stored == kNone && members[i].countsAsTank)
            out.push_back(Change{ i, kNone, kDps });
    return out;
}

// The restore of one change: true = put `previous` back; false = the stored role is no longer what the run set (someone changed it).
inline bool ShouldRestore(Change const& c, uint8_t storedNow) { return storedNow == c.set; }
}
}
}
