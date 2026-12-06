// Standalone test of the run start's role plan (forever/src/host/run/TbRunRolesPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_roles_check.cpp -o /tmp/test_run_roles_check && /tmp/test_run_roles_check
// The plan is what `.tb run start` commits: the named tank gets the tank role when its class can lead a run, every other party member
// whose role is automatic (nothing stored) and whom the AI counts as a tank is demoted to dps for the run. The restore is the same list
// read backwards, and only where the stored role is still the one the start set.
#include "forever/src/host/run/TbRunRolesPure.h"

#include <cstdio>
#include <vector>

namespace rr = TortoiseBots::run::roles;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static rr::Member Named(uint8_t stored, bool canLeadRun = true)
{
    rr::Member m;
    m.named = true;
    m.stored = stored;
    m.canLeadRun = canLeadRun;
    return m;
}

static rr::Member Other(uint8_t stored, bool countsAsTank)
{
    rr::Member m;
    m.stored = stored;
    m.countsAsTank = countsAsTank;
    return m;
}

static std::vector<rr::Change> Plan(std::vector<rr::Member> const& members)
{
    return rr::PlanStartRoles(members);
}

static bool Same(std::vector<rr::Change> const& got, std::vector<rr::Change> const& want)
{
    if (got.size() != want.size())
        return false;
    for (size_t i = 0; i < got.size(); ++i)
        if (got[i].index != want[i].index || got[i].previous != want[i].previous || got[i].set != want[i].set)
            return false;
    return true;
}

static void TestOtherAutoTankDemoted()
{
    std::vector<rr::Member> const members{ Named(rr::kNone), Other(rr::kNone, true) };
    CHECK(Same(Plan(members), { rr::Change{ 0, rr::kNone, rr::kTank }, rr::Change{ 1, rr::kNone, rr::kDps } }));
}

static void TestExplicitRoleLeftAlone()
{
    // A second warrior with a stored tank role (`.tb role`), or any other stored role, is somebody's decision: the start does not demote it.
    std::vector<rr::Member> const explicitTank{ Named(rr::kNone), Other(rr::kTank, true) };
    CHECK(Same(Plan(explicitTank), { rr::Change{ 0, rr::kNone, rr::kTank } }));
    std::vector<rr::Member> const storedHealer{ Named(rr::kNone), Other(2, false) };
    CHECK(Same(Plan(storedHealer), { rr::Change{ 0, rr::kNone, rr::kTank } }));
    std::vector<rr::Member> const healerOnly{ Other(2, false) };
    CHECK(Plan(healerOnly).empty());
}

static void TestNamedAlreadyTank()
{
    // The named tank already is a tank: no change for it, and the second automatic tank is still demoted.
    std::vector<rr::Member> const members{ Named(rr::kTank), Other(rr::kNone, true) };
    CHECK(Same(Plan(members), { rr::Change{ 1, rr::kNone, rr::kDps } }));
}

static void TestNamedCannotLead()
{
    std::vector<rr::Member> const members{ Named(rr::kNone, false), Other(rr::kNone, true) };
    CHECK(Same(Plan(members), { rr::Change{ 1, rr::kNone, rr::kDps } }));
}

static void TestRestoreSkipsChangedRole()
{
    rr::Change const demoted{ 1, rr::kNone, rr::kDps };
    CHECK(!rr::ShouldRestore(demoted, rr::kTank));      // somebody set the tank role during the run: the restore leaves it
    CHECK(rr::ShouldRestore(demoted, rr::kDps));        // the run's own dps is still there: put the old role back
    rr::Change const promoted{ 0, rr::kNone, rr::kTank };
    CHECK(rr::ShouldRestore(promoted, rr::kTank));
    CHECK(!rr::ShouldRestore(promoted, rr::kNone));
}

// #825: a temporary role's end puts the bot's own (lasting) role back, so the role it plays is the one its talents follow.
static void TestTemporaryEndKeepsOwnRole()
{
    CHECK(rr::RoleAfterTemporary(rr::kNone, rr::kTank) == rr::kTank);   // a finder/fill/bot-LFG release of an owner's tank
    CHECK(rr::RoleAfterTemporary(rr::kNone, rr::kNone) == rr::kNone);   // a pool bot with no own role goes back to automatic
    CHECK(rr::RoleAfterTemporary(rr::kDps, rr::kTank) == rr::kDps);     // a named role is written as named
    uint8_t out = 99;
    rr::Change const named{ 0, rr::kNone, rr::kTank };
    // The owner gives `.bot role <bot> tank` during the run (the role the run set): the end writes the own role, tank.
    CHECK(rr::RunEndRole(named, rr::kTank, rr::kTank, out) && out == rr::kTank);
    // Nobody changed the stored role: the bot goes back to its own role, automatic for a bot with none.
    CHECK(rr::RunEndRole(named, rr::kTank, rr::kNone, out) && out == rr::kNone);
    // A group fill held the bot as dps when the run named it tank (previous = the fill's dps), and let go during the run: the end
    // writes the own role (tank), never the fill's dps back after the fill is gone.
    rr::Change const overFill{ 0, rr::kDps, rr::kTank };
    CHECK(rr::RunEndRole(overFill, rr::kTank, rr::kTank, out) && out == rr::kTank);
    // #331's demoted extra tank goes back to its own role.
    CHECK(rr::RunEndRole(rr::Change{ 1, rr::kNone, rr::kDps }, rr::kDps, rr::kTank, out) && out == rr::kTank);
    // Somebody changed the stored role during the run (an order, a fill taking the bot): left as it is.
    CHECK(!rr::RunEndRole(named, rr::kDps, rr::kDps, out));
    CHECK(!rr::RunEndRole(named, rr::kDps, rr::kNone, out));
}

int main()
{
    TestTemporaryEndKeepsOwnRole();
    TestOtherAutoTankDemoted();
    TestExplicitRoleLeftAlone();
    TestNamedAlreadyTank();
    TestNamedCannotLead();
    TestRestoreSkipsChangedRole();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
