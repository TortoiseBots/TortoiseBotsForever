// Standalone check of raid-size runs (forever/src/host/run/TbRunRaidPure.h and the raid half of the run facts, TbRunFactsPure.h
// RollUpRaid), and of what the shared policy makes of those facts:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_raid_check.cpp -o /tmp/t && /tmp/t
// Sections: G (the start's group-kind check), F (RollUpRaid over a 20-member party), P (the policy read through those facts), R (the fight read's visit budget).
#include "forever/src/host/run/TbRunRaidPure.h"
#include "forever/src/host/run/TbRunFactsPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace raidrun = TortoiseBots::run::raidrun;
namespace fx = TortoiseBots::run::facts;
using namespace TortoiseBots;
using namespace TortoiseBots::DungeonRun;

// G9: the run's member bound is the raid size, and the reader's member cap is the same number.
static_assert(raidrun::kMaxRunMembers == 40, "the run takes a full raid");
static_assert(raidrun::kMaxRunMembers == RaidLayout::kMaxMembers, "the run's bound is the layout's raid size");
static_assert(raidrun::kMaxRunMembers == fx::kMaxMembers, "the facts reader reads a full raid's members");

namespace
{
int checks = 0;
int failed = 0;

void Check(bool ok, char const* what)
{
    ++checks;
    if (!ok)
    {
        ++failed;
        std::printf("FAIL %d: %s\n", checks, what);
    }
}

bool Has(std::string const& text, char const* part) { return text.find(part) != std::string::npos; }

// ---- G: the start's group-kind check ----
raidrun::GroupObs Obs(bool knob, bool raid, bool bg, bool raidMap, std::uint32_t members, bool mixed)
{
    raidrun::GroupObs o;
    o.knobOn = knob;
    o.isRaid = raid;
    o.isBg = bg;
    o.mapIsRaid = raidMap;
    o.members = members;
    o.mixedFaction = mixed;
    return o;
}

void StartChecks()
{
    // G1: a party, knob off, a five-player dungeon: as before.
    raidrun::Verdict const g1 = raidrun::CheckGroupKind(Obs(false, false, false, false, 5, false), "Mtank", 389);
    Check(g1.refusal == raidrun::Refusal::None && !g1.raidRun, "G1 a party starts a party run whatever the knob says");

    // G2: a raid with the knob off is refused, and the refusal says how to allow it.
    raidrun::Verdict const g2 = raidrun::CheckGroupKind(Obs(false, true, false, true, 20, false), "Mtank", 309);
    Check(g2.refusal == raidrun::Refusal::Raid && !g2.raidRun, "G2 a raid with the knob off is refused");
    Check(Has(g2.detail, "AiPlayerbot.DungeonRunRaid = 1"), "G2 the refusal names the knob");

    // G3: a raid on a raid map with the knob on is the new case.
    raidrun::Verdict const g3 = raidrun::CheckGroupKind(Obs(true, true, false, true, 20, false), "Mtank", 309);
    Check(g3.refusal == raidrun::Refusal::None && g3.raidRun, "G3 a raid on a raid map starts a raid run");

    // G4: a battleground group is refused first, whatever else it is.
    raidrun::Verdict const g4 = raidrun::CheckGroupKind(Obs(true, true, true, true, 20, false), "Mtank", 309);
    Check(g4.refusal == raidrun::Refusal::Bg, "G4 the battleground refusal wins over the raid one");

    // G5: a raid that stands in a five-player dungeon has no raid plan to run.
    raidrun::Verdict const g5 = raidrun::CheckGroupKind(Obs(true, true, false, false, 20, false), "Mtank", 389);
    Check(g5.refusal == raidrun::Refusal::RaidMap && !g5.raidRun, "G5 a raid run needs a raid map");
    Check(Has(g5.detail, "389"), "G5 the refusal names the map");

    // G6: more than 40 comes before the map test.
    Check(raidrun::CheckGroupKind(Obs(true, true, false, true, 41, false), "Mtank", 309).refusal == raidrun::Refusal::TooLarge,
        "G6 more than 40 members is refused");
    Check(raidrun::CheckGroupKind(Obs(true, true, false, false, 41, false), "Mtank", 389).refusal == raidrun::Refusal::TooLarge,
        "G6 the member bound comes before the map test");

    // G7: one faction.
    Check(raidrun::CheckGroupKind(Obs(true, true, false, true, 20, true), "Mtank", 309).refusal == raidrun::Refusal::MixedFaction,
        "G7 a mixed-faction raid is refused");

    // G8: a party is judged by the party rules, mixed faction and all.
    raidrun::Verdict const g8 = raidrun::CheckGroupKind(Obs(false, false, false, false, 5, true), "Mtank", 389);
    Check(g8.refusal == raidrun::Refusal::None && !g8.raidRun, "G8 mixed faction is only judged for raids");
}

// ---- F: the raid roll-up over a 20-member party ----
// The lead (tank), one off-tank, four healers, fourteen dps of which eight use mana.
constexpr int kHealers = 4;
constexpr int kRows = 20;

struct Row
{
    bool present = true;
    bool alive = true;
    bool healer = false;
    bool tank = false;
    bool usesMana = false;
    std::uint32_t healthPct = 100;
    std::uint32_t manaPct = 100;
    float yd = 5.0f;
};

std::vector<fx::PartyEntry> Party(std::vector<Row> const& rows)
{
    std::vector<fx::PartyEntry> party;
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        Row const& r = rows[i];
        fx::PartyEntry e;
        e.name = "m" + std::to_string(i);
        e.isLead = i == 0;
        e.present = r.present;
        e.alive = r.alive;
        e.tank = r.tank;
        e.healer = r.healer;
        e.usesMana = r.usesMana;
        e.dps = !r.tank && !r.healer;
        e.healthPct = r.healthPct;
        e.manaPct = r.manaPct;
        e.fact.name = e.name;
        e.fact.yd = i == 0 ? 0.0f : r.yd;
        e.fact.tank = r.tank;
        e.fact.healer = r.healer;
        e.fact.core = r.tank || r.healer;
        party.push_back(e);
    }
    return party;
}

std::vector<Row> BaseRows()
{
    std::vector<Row> rows(kRows);
    rows[0].tank = true;                    // the leader, the main tank
    rows[1].tank = true;                    // the off-tank (`.tb role <bot> tank`)
    for (int i = 2; i < 2 + kHealers; ++i)
    {
        rows[i].healer = true;
        rows[i].usesMana = true;
    }
    for (int i = 2 + kHealers; i < kRows; ++i)
        rows[i].usesMana = i < 2 + kHealers + 8;
    return rows;
}

void FactsChecks()
{
    fx::Config cfg;

    // F1: the raid facts of a healthy 20.
    {
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(BaseRows());
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, cfg);
        Check(f.raid.on, "F1 raid.on is set");
        Check(f.raid.tanksTotal == 2, "F1 two tanks");
        Check(f.raid.healersTotal == 4, "F1 four healers");
        Check(f.raid.tanksDead == 0 && f.raid.healersDead == 0, "F1 nobody dead");
    }

    // F2: a dead healer counts, a dead one does not shrink the total.
    {
        std::vector<Row> rows = BaseRows();
        rows[2].alive = false;
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(rows);
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, cfg);
        Check(f.raid.healersDead == 1 && f.raid.healersTotal == 4, "F2 a dead healer is counted, the total stays");
        Check(f.raid.tanksDead == 0 && f.raid.tanksTotal == 2, "F2 no tank died");
    }

    // F3: an absent member is in no role total, and still in the party total.
    {
        std::vector<Row> rows = BaseRows();
        rows[10].present = false;
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(rows);
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, cfg);
        Check(f.raid.tanksTotal == 2 && f.raid.healersTotal == 4, "F3 an absent member is in no role total");
        Check(f.total == 20, "F3 an absent member is still a member");
    }

    // F4: the rest floor ignores the lowest tenth (20 readings: the lowest two).
    {
        std::vector<Row> rows = BaseRows();
        rows[12].healthPct = 10;
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(rows);
        fx::RollUpParty(f, party);
        Check(f.minHealthPct == 10, "F4 before: the party roll-up keeps the lowest reading");
        fx::RollUpRaid(f, party, cfg);
        Check(f.minHealthPct == 100, "F4 a raid run ignores the lowest tenth of the readings");
    }

    // F5: the mana floor is over the non-healers; the healer floor stays a plain minimum.
    {
        std::vector<Row> rows = BaseRows();
        rows[2].manaPct = 5;
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(rows);
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, cfg);
        Check(f.minManaPct == 100, "F5 a healer's mana is not in the raid's mana floor");
        Check(f.minHealerManaPct == 5, "F5 the healer floor is the plain minimum");
    }

    // F6: every raid sub-rule but the facts is forced off, whatever the facts came in with.
    {
        Facts f;
        fx::ApplyConfig(f, cfg);
        f.raid.bossRules = f.raid.healerGuard = f.raid.guardLeavesAssigned = true;
        f.raid.auraTactics = f.raid.tankPost = f.raid.guardClockHittable = true;
        f.raid.tanks = { RaidTankFact{} };
        f.raid.offTanksAlive = { "m1" };
        f.raid.bossOffTanksAlive = { "m1" };
        f.raid.walkAttackers = { UnitFact{} };
        std::vector<fx::PartyEntry> const party = Party(BaseRows());
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, cfg);
        Check(!f.raid.bossRules && !f.raid.healerGuard && !f.raid.guardLeavesAssigned, "F6 the raid guard rules are off");
        Check(!f.raid.auraTactics && !f.raid.tankPost && !f.raid.guardClockHittable, "F6 the assignment rules are off");
        Check(f.raid.tanks.empty() && f.raid.offTanksAlive.empty() && f.raid.bossOffTanksAlive.empty() && f.raid.walkAttackers.empty(),
            "F6 no off-tank list is read");
    }

    // F7: the near-wipe stop is a raid's (the party key is off).
    {
        fx::Config near;
        near.nearWipeStop = 3;
        near.nearWipeStopParty = false;
        Facts partyOnly;
        fx::ApplyConfig(partyOnly, near);
        Check(partyOnly.nearWipeStopCount == 0, "F7 before: a party has no near-wipe stop by default");
        Facts f;
        fx::ApplyConfig(f, near);
        std::vector<fx::PartyEntry> const party = Party(BaseRows());
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, near);
        Check(f.nearWipeStopCount == 3, "F7 a raid run gets the near-wipe stop");
    }

    // F8: the party path stays as it was.
    {
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(BaseRows());
        fx::RollUpParty(f, party);
        Check(!f.raid.on && f.raid.tanksTotal == 0 && f.raid.healersTotal == 0 && f.raid.tanksDead == 0 && f.raid.healersDead == 0 &&
            f.raid.tanks.empty() && f.raid.offTanksAlive.empty(), "F8 a party run reads no raid fact");
    }

    // F9: an absent member keeps its role in the raid's totals and counts dead there (out of the world is not "alive and able").
    {
        std::vector<Row> rows = BaseRows();
        rows[2].present = false;                 // the slot is still in the roster, the member is out of the world
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(rows);
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, cfg);
        Check(f.raid.healersTotal == 4 && f.raid.healersDead == 1, "F9 an absent healer stays in the total and counts dead");
        Check(f.raid.tanksTotal == 2 && f.raid.tanksDead == 0, "F9 an absent healer is no tank");
        Check(f.dead == 1 && f.absentNames.size() == 1, "F9 the party roll-up still counts the absent member dead and far");
    }

    // F10: a raid that loses its only healer reads the core down, not zero healers: the wipe check sees the loss of all healing.
    {
        std::vector<Row> rows(kRows);
        rows[0].tank = true;
        rows[1].healer = true;
        rows[1].usesMana = true;
        rows[1].present = false;                 // the only healer disconnects with the slot still in the roster
        Facts f;
        fx::ApplyConfig(f, cfg);
        std::vector<fx::PartyEntry> const party = Party(rows);
        fx::RollUpParty(f, party);
        fx::RollUpRaid(f, party, cfg);
        Check(f.raid.healersTotal == 1 && f.raid.healersDead == 1, "F10 the only healer's absence is a dead healer");
        Check(f.dead == 1 && f.dead < WipeDead(f), "F10 one dead is below the members' wipe level");
        Check(WipeLevel(f, f.dead), "F10 losing the raid's only healer is the core down");
    }
}

// ---- P: the shared policy through the raid facts ----
Facts RaidFactsOf(std::vector<Row> const& rows, fx::Config const& cfg = fx::Config())
{
    Facts f;
    fx::ApplyConfig(f, cfg);
    std::vector<fx::PartyEntry> const party = Party(rows);
    fx::RollUpParty(f, party);
    fx::RollUpRaid(f, party, cfg);
    return f;
}

void PolicyChecks()
{
    // P1: the raid wipe level is 40 % of the total, or the core down.
    {
        Facts const f = RaidFactsOf(BaseRows());
        Check(!WipeLevel(f, 3), "P1 three dead do not stop a 20-member raid");
        Check(WipeLevel(f, 8), "P1 40 % of a 20-member raid is a wipe");
        std::vector<Row> rows = BaseRows();
        rows[0].alive = false;
        rows[1].alive = false;
        Facts const down = RaidFactsOf(rows);
        Check(WipeLevel(down, 2), "P1 both tanks dead is the core down");
        Facts party;
        fx::ApplyConfig(party, fx::Config());
        std::vector<Row> three = BaseRows();
        for (int i = 2; i < 5; ++i)
            three[i].alive = false;
        std::vector<fx::PartyEntry> const rows3 = Party(three);
        fx::RollUpParty(party, rows3);
        Check(WipeLevel(party, 3), "P1 before: three dead stop a party");
    }

    // P2: the raid regroup is 90 % within 30 yd, and every tank and healer within it.
    {
        std::vector<Row> rows = BaseRows();
        rows[12].yd = 45.0f;
        rows[13].yd = 45.0f;
        Check(PartyGathered(RaidFactsOf(rows)), "P2 18 of 20 within 30 yd is gathered");
        rows[2].yd = 45.0f;
        Check(!PartyGathered(RaidFactsOf(rows)), "P2 a healer out of the 30 yd a raid is not gathered");
    }

    // P3: a raid's healer pull gate is off.
    {
        Facts f = RaidFactsOf(BaseRows());
        f.healerPullGate = true;
        std::string who;
        Check(!HealerOutOfReach(f, who), "P3 a raid run reads no healer pull gate");
    }

    // P4: the module carries no summon, so a refused one must not pause the run.
    {
        ai::DungeonPlan plan;
        plan.name = "raid_summon_check";
        plan.map = 309;
        plan.legs = { { 0, "walk" } };
        for (float x : { 10.0f, 30.0f })
        {
            ai::PlanStep step;
            step.leg = 0;
            step.seq = std::uint16_t(plan.steps.size());
            step.kind = ai::PlanStepKind::Move;
            step.x = x;
            step.y = 0.0f;
            step.radius = 5.0f;
            step.timeoutS = 60;
            plan.steps.push_back(step);
        }
        std::vector<Row> rows = BaseRows();
        rows[5].yd = 120.0f;                 // one dps left behind, nobody in combat
        Facts f = RaidFactsOf(rows);
        f.leadPathGood = true;               // a walkable path toward the first point
        f.approachRead = f.approachKnown = true;
        f.approachX = 10.0f;
        Run r = Start(&plan);
        std::string summon;
        for (int tick = 0; tick < 10 && summon.empty(); ++tick)
        {
            std::string const order = Tick(r, f, kTickMs);
            if (order.compare(0, 7, "summon ") == 0)
                summon = order;
        }
        if (summon.empty())
            std::printf("note: no raid summon on these facts (P4 passes)\n");
        else
        {
            OrderRefused(r, summon, "unsupported: summon is not carried out on this core");
            for (int tick = 0; tick < 5; ++tick)
                Tick(r, f, kTickMs);
        }
        Check(r.state == State::Running, "P4 a refused raid summon does not pause the run");
    }
}

// ---- R: the fight read's budget (#351) ----
void BudgetChecks()
{
    // R1: the visit budget is four a kept unit, and a spent budget counts what it did not reach.
    {
        Check(fx::kMaxCombatVisits == 4 * fx::kMaxListed, "R1 the fight read visits four candidates a kept unit");
        fx::CombatBudget budget;
        std::size_t taken = 0;
        while (budget.Take())
            ++taken;
        Check(taken == fx::kMaxCombatVisits, "R1 a read visits at most kMaxCombatVisits candidates");
        Check(budget.cut == 1 && !budget.Complete(), "R1 the candidate the budget refused is counted and the read is incomplete");
        Check(budget.Take() == false && budget.cut == 2, "R1 every later candidate is counted, none is visited");
    }

    // R2: a cut read sets neither the engaged read nor the stale flag (the release rules need every enemy read); a complete one still does.
    {
        Facts f;
        std::vector<fx::EngagedObs> const none;
        fx::ReadFightFacts(f, nullptr, none, nullptr, nullptr, false);
        Check(!f.engagedRead && !f.staleCombat, "R2 a cut fight read is not an engaged read and not a stale combat flag");
        Facts whole;
        fx::ReadFightFacts(whole, nullptr, none, nullptr, nullptr, true);
        Check(whole.engagedRead && whole.staleCombat, "R2 a complete read with nothing engaged is the stale flag");
        std::vector<fx::EngagedObs> const one(1);
        Facts some;
        fx::ReadFightFacts(some, nullptr, one, nullptr, nullptr, false);
        Check(some.engagedUnits.size() == 1 && !some.engagedRead && !some.staleCombat, "R2 a cut read keeps the units it did see and claims nothing more");
    }

    // R3: a read cut by the list cap (every candidate visited, more units than kMaxListed) is incomplete in the same way: an attackable enemy may be
    // the one past the cap, so the rules that leave a fight to every-unit checks must not see it as read.
    {
        std::vector<fx::EngagedObs> many(fx::kMaxListed + 1);
        std::size_t cut = 0;
        Facts f;
        fx::ReadFightFacts(f, nullptr, many, nullptr, &cut, true);
        Check(f.engagedUnits.size() == fx::kMaxListed && cut == 1, "R3 a read past the list cap keeps kMaxListed units and counts the one it dropped");
        Check(!f.engagedRead && !f.staleCombat, "R3 a list-capped fight read is not an engaged read and not a stale combat flag");
        Facts exact;
        std::vector<fx::EngagedObs> const fullList(fx::kMaxListed);
        fx::ReadFightFacts(exact, nullptr, fullList, nullptr, nullptr, true);
        Check(exact.engagedUnits.size() == fx::kMaxListed && exact.engagedRead, "R3 a list that fills the cap without dropping a unit is still a read");
    }
}
}

int main()
{
    StartChecks();
    FactsChecks();
    PolicyChecks();
    BudgetChecks();
    if (failed)
        std::printf("RESULT: FAIL, %d checks, %d failed\n", checks, failed);
    else
        std::printf("RESULT: PASS, %d checks, 0 failed\n", checks);
    return failed ? 1 : 0;
}
