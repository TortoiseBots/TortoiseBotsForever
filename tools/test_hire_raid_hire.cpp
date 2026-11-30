// The `.bot hire raid` decisions without the core (forever/src/host/hire/TbHireRaidPure.h): the command
// grammar with presets and compositions, the seat plan, the upfront quote, the party-to-raid conversion and
// the batch's pause/stop rules. Build and run from the repo root:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_hire_raid_hire.cpp -o /tmp/test_hire_raid_hire
//   /tmp/test_hire_raid_hire

#include "../forever/src/host/hire/TbHireRaidPure.h"

#include <cstdio>
#include <string>

using namespace TortoiseBots;
using namespace TortoiseBots::hire;

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failed; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{

uint32_t Total(HireRaidRequest const& request)
{
    uint32_t total = 0;
    for (HireRaidEntry const& entry : request.entries)
        total += entry.count;
    return total;
}

void TestPresets()
{
    HireRaidParse const mc = ParseHireRaidCommand("mc", std::string());
    CHECK(mc.ok);
    CHECK(mc.request.entries.size() == 3);
    CHECK(mc.request.entries[0].count == 3 && mc.request.entries[0].role == kHireRoleTank);
    CHECK(mc.request.entries[1].count == 10 && mc.request.entries[1].role == kHireRoleHealer);
    CHECK(mc.request.entries[2].count == 26 && mc.request.entries[2].role == kHireRoleDps);
    CHECK(mc.request.tier == 3);
    CHECK(Total(mc.request) == 39);

    HireRaidParse const zg = ParseHireRaidCommand("ZG", std::string());
    CHECK(zg.ok && zg.request.tier == 2 && Total(zg.request) == 19);

    // Every shipped preset parses and stays within a raid.
    std::vector<HireRaidPreset> presets;
    CHECK(ParseHireRaidPresets(kHireRaidPresetsDefault, presets));
    CHECK(!presets.empty());
    for (HireRaidPreset const& preset : presets)
    {
        HireRaidParse const parsed = ParseHireRaidCommand(preset.name, std::string());
        CHECK(parsed.ok);
        CHECK(Total(parsed.request) > 0 && Total(parsed.request) <= kHireRaidMaxCompanions);
    }

    // A token after the preset follows it, and its tier word wins.
    HireRaidParse const override = ParseHireRaidCommand("mc t5", std::string());
    CHECK(override.ok && override.request.tier == 5);
    CHECK(Total(override.request) == 39);
}

void TestCompositions()
{
    HireRaidParse const roleCounts = ParseHireRaidCommand("3t 12h 24d t6 level=42", std::string());
    CHECK(roleCounts.ok);
    CHECK(roleCounts.request.entries.size() == 3);
    CHECK(roleCounts.request.entries[0].count == 3 && roleCounts.request.entries[0].classId == 0);
    CHECK(roleCounts.request.entries[1].count == 12);
    CHECK(roleCounts.request.entries[2].count == 24);
    CHECK(roleCounts.request.tier == 6);
    CHECK(roleCounts.request.level == 42);

    HireRaidParse const words = ParseHireRaidCommand("3 tanks 12 healers 24 dps", std::string());
    CHECK(words.ok && Total(words.request) == 39);

    HireRaidParse const classes = ParseHireRaidCommand("3 warrior:tank 12 priest:healer 24 mage", std::string());
    CHECK(classes.ok);
    CHECK(classes.request.entries.size() == 3);
    CHECK(classes.request.entries[0].classId == kHireClassWarrior && classes.request.entries[0].role == kHireRoleTank);
    CHECK(classes.request.entries[1].classId == kHireClassPriest && classes.request.entries[1].role == kHireRoleHealer);
    CHECK(classes.request.entries[2].classId == kHireClassMage && classes.request.entries[2].role == 0);

    HireRaidParse const splitLevel = ParseHireRaidCommand("2t 4h 13d level 30", std::string());
    CHECK(splitLevel.ok && splitLevel.request.level == 30);
}

void TestRefusals()
{
    HireRaidParse const empty = ParseHireRaidCommand("  ", std::string());
    CHECK(!empty.ok && empty.errorCode == "usage");
    CHECK(empty.message.find("Presets:") != std::string::npos);
    CHECK(empty.message.find("mc") != std::string::npos);

    HireRaidParse const tooMany = ParseHireRaidCommand("20t 20h 20d", std::string());
    CHECK(tooMany.ok && Total(tooMany.request) == 60);   // the 39-companion limit is the roster's, not the grammar's

    HireRaidParse const zero = ParseHireRaidCommand("0t 12h 24d", std::string());
    CHECK(!zero.ok && zero.errorCode == "bad-composition");

    HireRaidParse const noClass = ParseHireRaidCommand("3 deathknight", std::string());
    CHECK(!noClass.ok);
    CHECK(noClass.message.find("not a class") != std::string::npos);

    HireRaidParse const badRole = ParseHireRaidCommand("3 warrior:carry", std::string());
    CHECK(!badRole.ok);
    CHECK(badRole.message.find("not a role") != std::string::npos);

    HireRaidParse const badLevel = ParseHireRaidCommand("3t 12h 24d level=0", std::string());
    CHECK(!badLevel.ok && badLevel.errorCode == "bad-composition");

    HireRaidParse const unknown = ParseHireRaidCommand("3t 12h 24d nonsense", std::string());
    CHECK(!unknown.ok && unknown.errorCode == "bad-composition");
    CHECK(unknown.message.find("Usage:") != std::string::npos);

    // A malformed preset list falls back to the shipped defaults instead of refusing every preset.
    HireRaidParse const fallback = ParseHireRaidCommand("naxx", "broken");
    CHECK(fallback.ok && fallback.request.tier == 6);
}

void TestSeats()
{
    RaidSeatFacts room;
    room.configMax = 39;
    room.owned = 0;
    room.groupMembers = 1;
    CHECK(DecideRaidSeats(room).ok && DecideRaidSeats(room).room == 39);

    RaidSeatFacts withParty = room;
    withParty.groupMembers = 10;
    withParty.mustering = 2;
    CHECK(DecideRaidSeats(withParty).ok && DecideRaidSeats(withParty).room == 28);

    RaidSeatFacts nearCap = room;
    nearCap.owned = 36;
    CHECK(DecideRaidSeats(nearCap).ok && DecideRaidSeats(nearCap).room == 3);

    RaidSeatFacts capped = room;
    capped.owned = 39;
    RaidSeatPlan const cap = DecideRaidSeats(capped);
    CHECK(!cap.ok && cap.code == "cap");

    RaidSeatFacts full = room;
    full.groupMembers = 39;
    full.mustering = 1;
    RaidSeatPlan const fullPlan = DecideRaidSeats(full);
    CHECK(!fullPlan.ok && fullPlan.code == "raid-full");

    RaidSeatFacts operatorCap = room;
    operatorCap.configMax = 4;
    CHECK(DecideRaidSeats(operatorCap).room == 4);
}

void TestQuote()
{
    auto feeAt = [](uint32_t slot) { return (slot + 1) * 100u; };
    RaidHireQuote const affordable = QuoteRaidHire(3, 500, feeAt);
    CHECK(affordable.total == 600 && affordable.affordable == 2);

    RaidHireQuote const exact = QuoteRaidHire(3, 600, feeAt);
    CHECK(exact.total == 600 && exact.affordable == 3);

    RaidHireQuote const poor = QuoteRaidHire(3, 50, feeAt);
    CHECK(poor.total == 600 && poor.affordable == 0);

    RaidHireQuote const nothing = QuoteRaidHire(0, 100, feeAt);
    CHECK(nothing.total == 0 && nothing.affordable == 0);
}

void TestConversion()
{
    RaidConvertFacts fits;
    fits.raidSized = false;
    fits.hasGroup = true;
    CHECK(DecideRaidConversion(fits).step == RaidConvertStep::None);

    RaidConvertFacts already;
    already.raidSized = true;
    already.hasGroup = true;
    already.isRaid = true;
    CHECK(DecideRaidConversion(already).step == RaidConvertStep::None);

    RaidConvertFacts solo;
    solo.raidSized = true;
    solo.hasGroup = false;
    solo.raidsEnabled = true;
    CHECK(DecideRaidConversion(solo).step == RaidConvertStep::None);

    RaidConvertFacts soloOff = solo;
    soloOff.raidsEnabled = false;
    RaidConvertDecision const soloOffPlan = DecideRaidConversion(soloOff);
    CHECK(soloOffPlan.step == RaidConvertStep::Refused && soloOffPlan.code == "raids-off");

    RaidConvertFacts soloInstance = solo;
    soloInstance.partyInInstance = true;
    RaidConvertDecision const soloInstancePlan = DecideRaidConversion(soloInstance);
    CHECK(soloInstancePlan.step == RaidConvertStep::Refused && soloInstancePlan.code == "party-in-instance");

    RaidConvertFacts convert;
    convert.raidSized = true;
    convert.hasGroup = true;
    convert.raidsEnabled = true;
    CHECK(DecideRaidConversion(convert).step == RaidConvertStep::Convert);

    RaidConvertFacts off = convert;
    off.raidsEnabled = false;
    RaidConvertDecision const offPlan = DecideRaidConversion(off);
    CHECK(offPlan.step == RaidConvertStep::Refused && offPlan.code == "raids-off");

    RaidConvertFacts notLeader = convert;
    notLeader.isLeader = false;
    RaidConvertDecision const leaderPlan = DecideRaidConversion(notLeader);
    CHECK(leaderPlan.step == RaidConvertStep::Refused && leaderPlan.code == "not-leader");

    RaidConvertFacts instance = convert;
    instance.partyInInstance = true;
    RaidConvertDecision const instancePlan = DecideRaidConversion(instance);
    CHECK(instancePlan.step == RaidConvertStep::Refused && instancePlan.code == "party-in-instance");

    RaidConvertFacts blocked = convert;
    blocked.convertBlocked = true;
    RaidConvertDecision const blockedPlan = DecideRaidConversion(blocked);
    CHECK(blockedPlan.step == RaidConvertStep::Refused && blockedPlan.code == "busy-group");
}

void TestJobSteps()
{
    CHECK(DecideRaidJobStep(false, false, false, false, false, false).step == RaidJobStep::Stop);
    CHECK(DecideRaidJobStep(true, false, true, false, true, true).step == RaidJobStep::Stop);
    CHECK(DecideRaidJobStep(true, true, false, false, true, true).step == RaidJobStep::Wait);
    CHECK(DecideRaidJobStep(true, true, true, true, true, true).step == RaidJobStep::Wait);
    CHECK(DecideRaidJobStep(true, true, true, false, true, false).step == RaidJobStep::Stop);
    CHECK(DecideRaidJobStep(true, true, true, false, true, false).message.find("group") != std::string::npos);
    CHECK(DecideRaidJobStep(true, true, true, false, false, false).step == RaidJobStep::Hire);
    CHECK(DecideRaidJobStep(true, true, true, false, true, true).step == RaidJobStep::Hire);
}

void TestSlots()
{
    CHECK(RaidSlotSpecIndex(kHireClassDruid, kHireRoleTank) == 0);
    CHECK(RaidSlotSpecIndex(kHireClassDruid, kHireRoleHealer) == 1);
    CHECK(RaidSlotSpecIndex(kHireClassDruid, kHireRoleDps) == 3);
    CHECK(RaidSlotSpecIndex(kHireClassShaman, kHireRoleTank) == 3);
    CHECK(RaidSlotSpecIndex(kHireClassWarrior, kHireRoleTank) == -1);
    CHECK(RaidSlotSpecIndex(kHireClassMage, kHireRoleDps) == -1);

    std::vector<HireRaidSlot> noShaman = { { kHireClassWarrior, kHireRoleTank }, { kHireClassMage, kHireRoleDps } };
    CHECK(RaidShamanTankRefusal(noShaman, 1, false).empty());

    std::vector<HireRaidSlot> shamanTank = { { kHireClassShaman, kHireRoleTank } };
    CHECK(RaidShamanTankRefusal(shamanTank, 60, false).find("turned off") != std::string::npos);
    CHECK(RaidShamanTankRefusal(shamanTank, 5, true).find("level 10") != std::string::npos);
    CHECK(RaidShamanTankRefusal(shamanTank, 10, true).empty());

    RaidRoleCounts const counts = CountRaidRoles(noShaman);
    CHECK(counts.tanks == 1 && counts.healers == 0 && counts.dps == 1);
}

} // namespace

int main()
{
    TestPresets();
    TestCompositions();
    TestRefusals();
    TestSeats();
    TestQuote();
    TestConversion();
    TestJobSteps();
    TestSlots();

    if (g_failed)
    {
        std::printf("%d of %d check(s) failed\n", g_failed, g_checks);
        return 1;
    }
    std::printf("PASS: hire raid decisions (%d checks)\n", g_checks);
    return 0;
}
