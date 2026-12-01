// Standalone check for Blackwing Lair's rules as the shipped rows and the pure policy drive them:
//   g++ -std=c++17 -Wall -Wextra tools/test_blackwing_lair_policy.cpp -o /tmp/test_blackwing_lair_policy
//   /tmp/test_blackwing_lair_policy
//
// The rows themselves are guarded against the Forever data by
// forever/tools/test_boss_tactics_blackwing_lair.py. This test feeds the same rows through the pure
// table, the raid map switch and the BlackwingLairPolicy decisions the slice triggers run.
#include "../ai/playerbot/BossTacticsFiveManPolicy.h"
#include "../ai/playerbot/BossTacticsPolicy.h"
#include "../ai/playerbot/RaidStrategyPolicy.h"
#include "../ai/playerbot/policy/raid/BlackwingLairPolicy.h"
#include "../ai/playerbot/BombRunoutPolicy.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

static BossTacticRow Tactic(std::uint32_t boss, BossTacticKind kind, std::uint32_t target = 0,
                            std::uint32_t spell = 0, std::uint8_t priority = 0, float param = 0.0f,
                            TacticMode mode = TacticMode::Default)
{
    BossTacticRow row;
    row.map = kBwlMapId;
    row.bossEntry = boss;
    row.kind = kind;
    row.targetEntry = target;
    row.spellId = spell;
    row.priority = priority;
    row.param = param;
    row.mode = mode;
    return row;
}

static void AddShippedRows(BossTacticTable& table)
{
    // The tactic rows of 2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql.
    CHECK(table.Add(Tactic(kRazorgoreEntry, BossTacticKind::Behind, 0, 0, 0, 15.0f)));
    CHECK(table.Add(Tactic(kRazorgoreEntry, BossTacticKind::Spread, 0, 24375, 0, 15.0f)));
    CHECK(table.Add(Tactic(kVaelastraszEntry, BossTacticKind::FleeOnAura, 0, kBurningAdrenalineSpellId, 0, 30.0f,
        TacticMode::Away)));
    CHECK(table.Add(Tactic(kBroodlordEntry, BossTacticKind::Behind, 0, 0, 0, 18.0f)));
    CHECK(table.Add(Tactic(kNefarianEntry, BossTacticKind::KillFirst, kNefarianClassCallTotems[0], 0, 1)));
    CHECK(table.Add(Tactic(kNefarianEntry, BossTacticKind::KillFirst, kNefarianClassCallTotems[1], 0, 1)));
    CHECK(table.Add(Tactic(kNefarianEntry, BossTacticKind::KillFirst, kNefarianClassCallTotems[2], 0, 1)));
    CHECK(table.Add(Tactic(kNefarianEntry, BossTacticKind::KillFirst, kNefarianCorruptedInfernal, 0, 2)));
    table.Seal();
}

static void TableAcceptsTheShippedRows()
{
    BossTacticTable table;
    AddShippedRows(table);
    CHECK(table.Size() == 8);
    CHECK(table.HasMap(kBwlMapId));
    CHECK(table.HasAuraTacticMap(kBwlMapId));    // Vael's flee_on_aura row
    CHECK(table.HasSpreadMap(kBwlMapId));        // Razorgore's War Stomp spacing
    for (std::uint32_t boss : {kRazorgoreEntry, kVaelastraszEntry, kBroodlordEntry, kNefarianEntry})
        CHECK(table.Rows(kBwlMapId, boss) != nullptr);
    // Chromaggus carries no row: his bronze answer and the suppression room are the strategy's.
    CHECK(table.Rows(kBwlMapId, kChromaggusEntry) == nullptr);

    // Every row is a raid kind, so the raid gate runs it.
    CHECK(TacticKindRuns(kBwlMapId, BossTacticKind::Behind));
    CHECK(TacticKindRuns(kBwlMapId, BossTacticKind::Spread));
    CHECK(TacticKindRuns(kBwlMapId, BossTacticKind::FleeOnAura));
    CHECK(TacticKindRuns(kBwlMapId, BossTacticKind::KillFirst));

    std::vector<BossTacticRow> const* nefarian = table.Rows(kBwlMapId, kNefarianEntry);
    CHECK(nefarian && nefarian->size() == 4);
    int totems = 0, infernals = 0;
    for (BossTacticRow const& row : *nefarian)
    {
        if (row.kind != BossTacticKind::KillFirst)
            continue;
        if (NefarianClassCallRank(row.targetEntry) == 2)
            ++totems;
        else if (NefarianClassCallRank(row.targetEntry) == 1)
            ++infernals;
    }
    CHECK(totems == 3);
    CHECK(infernals == 1);
}

static void FightStrategyArms()
{
    RaidStrategyEntry const* raid = RaidStrategyForMap(kBwlMapId);
    CHECK(raid != nullptr);
    CHECK(std::string(raid->strategy) == "blackwing lair");
    CHECK(RaidStrategyEnterDue(true, false, false, kBwlMapId, kBwlMapId));
    CHECK(RaidBossFightEnterDue(true, false, false, true));
    CHECK(RaidBossFightLeaveDue(true, false, true, false));
}

static void RazorgoreDecisions()
{
    // A ranged non-victim outside the cone inside 15 yd backs off; the victim, melee and the
    // controlled phase hold.
    CHECK(ShouldBackOffRazorgore(true, false, false, false, 10.0f));
    CHECK(!ShouldBackOffRazorgore(true, true, false, false, 10.0f));
    CHECK(!ShouldBackOffRazorgore(false, false, false, false, 10.0f));
    CHECK(!ShouldBackOffRazorgore(true, false, true, false, 10.0f));
    CHECK(!ShouldBackOffRazorgore(true, false, false, true, 10.0f));    // cone escape owns it
    CHECK(!ShouldBackOffRazorgore(true, false, false, false, 15.0f));
    CHECK(ShouldEscapeRazorgoreCone(false, true));
    CHECK(!ShouldEscapeRazorgoreCone(true, true));
    CHECK(!ShouldEscapeRazorgoreCone(false, false));
}

static void BroodlordDecisions()
{
    CHECK(ShouldBackOffBroodlord(true, false, 10.0f));
    CHECK(!ShouldBackOffBroodlord(true, true, 10.0f));
    CHECK(!ShouldBackOffBroodlord(false, false, 10.0f));
    CHECK(!ShouldBackOffBroodlord(true, false, 18.0f));
    CHECK(!ShouldBackOffBroodlord(true, false, 25.0f));
}

static void DistanceConventions()
{
    // The shared cone uses center distance; a bot just beyond 15 yd center is outside it.
    CHECK(RazorgoreConeCovers(true, 15.0f, 15.0f));
    CHECK(!RazorgoreConeCovers(true, 15.1f, 15.0f));
    CHECK(!RazorgoreConeCovers(false, 10.0f, 15.0f));
    // Vael's runout clears on center distance; 1.5 yd reaches do not change the 30 yd arrival.
    CHECK(IsBombRunoutClear(30.0f, 30.0f));
    CHECK(IsBombRunoutClear(31.0f, 30.0f));
    CHECK(!IsBombRunoutClear(29.9f, 30.0f));
}

static void StepAwayPoints()
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    // Bot at (10, 0, 3), boss at the origin: 17 yd out along +x, same height.
    CHECK(StepAwayPoint(10.0f, 0.0f, 3.0f, 0.0f, 0.0f, 0.0f, 15.0f, x, y, z));
    CHECK(std::fabs(x - 17.0f) < 0.01f && std::fabs(y) < 0.01f && std::fabs(z - 3.0f) < 0.01f);
    // Standing on the boss: use the opposite of the boss's facing, never divide by zero.
    CHECK(StepAwayPoint(0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 10.0f, x, y, z));
    CHECK(std::fabs(x + 12.0f) < 0.01f && std::fabs(y) < 0.01f && std::fabs(z - 2.0f) < 0.01f);
}

static void SuppressionDecisions()
{
    CHECK(IsSuppressionSapper(true, true, true));
    CHECK(!IsSuppressionSapper(false, true, true));
    CHECK(!IsSuppressionSapper(true, false, true));
    CHECK(!IsSuppressionSapper(true, true, false));
    CHECK(SuppressionDeviceArmed(true, true, false));
    CHECK(!SuppressionDeviceArmed(true, false, false));
    CHECK(!SuppressionDeviceArmed(true, true, true));
    CHECK(!SuppressionDeviceArmed(false, true, false));
    CHECK(kSuppressionDeviceEntry == 179784);
    CHECK(kDisarmTrapSpellId == 1842);
}

static void ChromaggusAndNefarianDecisions()
{
    CHECK(ShouldUseHourglassSand(true, true));
    CHECK(!ShouldUseHourglassSand(true, false));
    CHECK(!ShouldUseHourglassSand(false, true));
    CHECK(kBronzeAfflictionSpellId == 23170);
    CHECK(kHourglassSandItemId == 19183);

    CHECK(ShouldIceBlockWildMagic(true, true));
    CHECK(!ShouldIceBlockWildMagic(true, false));
    CHECK(!ShouldIceBlockWildMagic(false, true));
    CHECK(kWildMagicSpellId == 23410);

    CHECK(NefarianClassCallRank(14663) == 2);
    CHECK(NefarianClassCallRank(14664) == 2);
    CHECK(NefarianClassCallRank(14666) == 2);
    CHECK(NefarianClassCallRank(14668) == 1);
    CHECK(NefarianClassCallRank(14662) == 0);   // despawns on its first update
    CHECK(NefarianClassCallRank(11583) == 0);

    CHECK(ShouldNefarianKillClassCallAdd(false, false, false));
    CHECK(!ShouldNefarianKillClassCallAdd(true, false, false));
    CHECK(!ShouldNefarianKillClassCallAdd(false, true, false));
    CHECK(!ShouldNefarianKillClassCallAdd(false, false, true));
    CHECK(ShouldSwitchToClassCallAdd(2, 1));
    CHECK(!ShouldSwitchToClassCallAdd(2, 2));
    CHECK(!ShouldSwitchToClassCallAdd(0, 0));
}

// #666 review (high): Vaelastrasz puts Burning Adrenaline on the tank he is fighting. That carrier holds until another
// tank has him; a caster carrier, or a tank he has left, runs out. Other bombs keep the plain runout.
struct FakeUnit
{
    bool alive = true;
    FakeUnit const* victim = nullptr;
    bool IsAlive() const { return alive; }
    FakeUnit const* GetVictim() const { return victim; }
};

static void VaelCarrierHolds()
{
    FakeUnit tank, offTank, caster, vael, whelp;
    std::vector<FakeUnit const*> tankAttackers = { &vael };
    std::vector<FakeUnit const*> casterAttackers;
    vael.victim = &tank;

    CHECK(IsVictimHoldBombSpell(23620));
    CHECK(IsVictimHoldBombSpell(18173));
    CHECK(!IsVictimHoldBombSpell(20475));   // Living Bomb: plain runout
    CHECK(!IsVictimHoldBombSpell(28169));   // Mutating Injection: plain runout

    // The current tank carrier holds.
    CHECK(CarrierIsCurrentVictim(tankAttackers, &tank));
    CHECK(BombCarrierHolds(CarrierIsCurrentVictim(tankAttackers, &tank), IsVictimHoldBombSpell(23620)));
    // A caster carrier nobody attacks runs.
    CHECK(!BombCarrierHolds(CarrierIsCurrentVictim(casterAttackers, &caster), IsVictimHoldBombSpell(23620)));
    // The off-tank takes Vael: the old tank, still in his attacker list, is no longer his victim and runs.
    vael.victim = &offTank;
    CHECK(!CarrierIsCurrentVictim(tankAttackers, &tank));
    CHECK(!BombCarrierHolds(CarrierIsCurrentVictim(tankAttackers, &tank), true));
    // A dead attacker does not pin the carrier.
    vael.victim = &tank;
    vael.alive = false;
    CHECK(!CarrierIsCurrentVictim(tankAttackers, &tank));
    vael.alive = true;
    // Any living attacker on the carrier counts (an add on the off-tank), null entries are skipped.
    whelp.victim = &offTank;
    std::vector<FakeUnit const*> offTankAttackers = { nullptr, &whelp };
    CHECK(CarrierIsCurrentVictim(offTankAttackers, &offTank));
    // A tank carrying a bomb that is not a victim-hold spell still runs on the generic path.
    CHECK(!BombCarrierHolds(CarrierIsCurrentVictim(tankAttackers, &tank), IsVictimHoldBombSpell(20475)));
}

// Merge review (#535 + #534): the runout's walk outlives its capped reaction. A caster carrier runs out; after the
// reaction has ended, its tank dies and Vael turns to the still-walking carrier: that walk (the noted spline) stops.
// A walk that already ended or was replaced (a tank's own chase) is left alone, and no hold means no stop.
static void CarrierRunoutWalkStopsOnlyItsOwnWalk()
{
    FakeUnit tank, caster, vael;
    std::vector<FakeUnit const*> casterAttackers = { &vael };
    vael.victim = &tank;
    uint32_t const runoutSpline = 41;
    uint32_t spline = runoutSpline;
    bool running = true;
    auto stops = [&]() {
        bool const holds = BombCarrierHolds(CarrierIsCurrentVictim(casterAttackers, &caster), IsVictimHoldBombSpell(23620));
        return CarrierRunoutWalkStops(holds, running, running && spline == runoutSpline);
    };
    CHECK(!stops());                 // Vael on the tank: the carrier keeps running out
    vael.victim = &caster;           // the tank died: Vael turns to the walking carrier
    CHECK(stops());
    spline = 42;                     // a different walk (its own reposition): not the runout's
    CHECK(!stops());
    spline = runoutSpline;
    running = false;                 // the runout already arrived: nothing to stop
    CHECK(!stops());
    running = true;
    CHECK(!CarrierRunoutWalkStops(BombCarrierHolds(true, IsVictimHoldBombSpell(20475)), true, true));  // Living Bomb runs
}

// Review of ad77eb43a (medium): with `focus rti targets` the attackers value holds only the marked add, so the step-outs
// lost Razorgore and Broodlord. The boss is found in the second list (every possible target), still only when engaged.
struct BossProbe
{
    std::uint32_t entry = 0;
    bool engaged = true;
};

static void StepOutFindsTheBossBesideAMarkedAdd()
{
    BossProbe markedAdd{ 12422 }, boss{ kBroodlordEntry }, idleCopy{ kBroodlordEntry, false };
    auto entryOf = [](BossProbe const* unit) { return unit->entry; };
    auto engaged = [](BossProbe const* unit) { return unit->engaged; };
    std::vector<std::vector<BossProbe const*>> lists = { { &markedAdd }, { &markedAdd, nullptr, &boss } };
    // The attackers list alone (the old search) misses him.
    CHECK(FindEngagedBossIn(std::vector<std::vector<BossProbe const*>>{ lists[0] }, kBroodlordEntry, entryOf, engaged) ==
          nullptr);
    CHECK(FindEngagedBossIn(lists, kBroodlordEntry, entryOf, engaged) == &boss);
    // A boss not fighting the group is not engaged, in either list.
    std::vector<std::vector<BossProbe const*>> idle = { { &idleCopy }, { &idleCopy } };
    CHECK(FindEngagedBossIn(idle, kBroodlordEntry, entryOf, engaged) == nullptr);
    // The attackers list still comes first.
    BossProbe attacker{ kRazorgoreEntry }, other{ kRazorgoreEntry };
    std::vector<std::vector<BossProbe const*>> both = { { &attacker }, { &other } };
    CHECK(FindEngagedBossIn(both, kRazorgoreEntry, entryOf, engaged) == &attacker);
}

int main()
{
    StepOutFindsTheBossBesideAMarkedAdd();
    VaelCarrierHolds();
    CarrierRunoutWalkStopsOnlyItsOwnWalk();
    TableAcceptsTheShippedRows();
    FightStrategyArms();
    RazorgoreDecisions();
    BroodlordDecisions();
    DistanceConventions();
    StepAwayPoints();
    SuppressionDecisions();
    ChromaggusAndNefarianDecisions();
    std::cout << "PASS: Blackwing Lair rows load, the fight follows the boss, the BWL decisions answer\n";
    return 0;
}
