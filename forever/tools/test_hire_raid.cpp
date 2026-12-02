// Standalone regression test for `.bot hire raid` (#603): the preset aliases and composition grammar
// (runtime/HireRaidPolicy.h), the seat/cap rule, the roster cut, the one quote and every refusal that must
// happen before a character exists (forever/src/host/hire/TbHireRaidPure.h).
//
// Build and run (from the repository root):
//   g++ -std=c++17 -Wall -Wextra -I. -Iforever/src forever/tools/test_hire_raid.cpp runtime/HireCost.cpp -o /tmp/test_hire_raid
//   /tmp/test_hire_raid

#include "host/hire/TbHireRaidPure.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace TortoiseBots;
using namespace TortoiseBots::hire;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

namespace
{

bool CanRole(uint8_t classId, uint8_t role)
{
    return ClassCanRole(classId, role);
}

uint8_t DefaultRole(uint8_t classId)
{
    return DefaultRoleForClass(classId);
}

uint32_t AllClasses()
{
    uint32_t mask = 0;
    for (uint8_t classId : { kHireClassWarrior, kHireClassPaladin, kHireClassHunter, kHireClassRogue,
             kHireClassPriest, kHireClassShaman, kHireClassMage, kHireClassWarlock, kHireClassDruid })
        mask |= 1u << classId;
    return mask;
}

std::vector<std::string> Tokens(std::string const& text)
{
    return HireRaidWords(HireRaidLower(text));
}

bool Parse(std::string const& text, HireRaidRequest& out, std::string& error)
{
    return ParseHireRaidSpec(Tokens(text), out, error);
}

std::vector<HireRaidPreset> DefaultPresets()
{
    std::vector<HireRaidPreset> presets;
    CHECK(ParseHireRaidPresets(kHireRaidPresetsDefault, presets));
    return presets;
}

// The host's order: an exact configured preset wins, then the written-out alias, then the preset again.
bool Expand(std::vector<HireRaidPreset> const& presets, std::string const& text, HireRaidRequest& out,
    std::string& error)
{
    std::vector<std::string> tokens = Tokens(text);
    if (!ExpandHireRaidPreset(presets, tokens))
    {
        NormalizeRaidPresetAlias(tokens);
        ExpandHireRaidPreset(presets, tokens);
    }
    return ParseHireRaidSpec(tokens, out, error);
}

RaidPlanInput AllowedInput()
{
    RaidPlanInput in;
    CHECK(ParseHireRaidSpread(kHireRaidSpreadDefault, in.spread));
    in.availableClassMask = AllClasses();
    in.rules.canRole = &CanRole;
    in.rules.defaultRole = &DefaultRole;
    in.hireAnywhere = true;
    in.raidsEnabled = true;
    in.maxCompanions = kHireRaidMaxCompanions;
    in.groupMembers = 1;
    in.tiersEnabled = true;
    in.hireLevel = 60;
    in.highestUnlockedTier = 7;
    in.money = 100000000;
    // Every slot costs 1000 copper at a flat rate: the quote test can count slots.
    in.fee.cost.baseCopper = 1000;
    in.fee.cost.mult2 = 1.0f;
    in.fee.cost.mult3 = 1.0f;
    in.fee.cost.mult4 = 1.0f;
    in.fee.cost.raidFlatCopper = 1000;
    for (uint8_t tier = 0; tier <= kHireGearTierMax; ++tier)
        in.fee.tierMult[tier] = 1.0f;
    in.accountSecurity = 0;
    in.freeMinSecurity = 0;
    return in;
}

void TestCompositionGrammar()
{
    HireRaidRequest request;
    std::string error;
    CHECK(Parse("3t 12h 24d t6", request, error));
    CHECK(request.entries.size() == 3);
    CHECK(request.entries[0].count == 3 && request.entries[0].role == kHireRoleTank);
    CHECK(request.entries[1].count == 12 && request.entries[1].role == kHireRoleHealer);
    CHECK(request.entries[2].count == 24 && request.entries[2].role == kHireRoleDps);
    CHECK(request.tier == 6);

    CHECK(Parse("3 tanks 12 healers 24 dps", request, error));
    CHECK(request.entries.size() == 3 && request.entries[1].count == 12);

    CHECK(Parse("3 warrior:tank 12 priest:healer 24 mage", request, error));
    CHECK(request.entries.size() == 3);
    CHECK(request.entries[0].classId == kHireClassWarrior && request.entries[0].role == kHireRoleTank);
    CHECK(request.entries[1].classId == kHireClassPriest && request.entries[1].role == kHireRoleHealer);
    CHECK(request.entries[2].classId == kHireClassMage && request.entries[2].classId != 0);

    CHECK(Parse("2t 4h 13d level=42", request, error));
    CHECK(request.level == 42);

    CHECK(!Parse("", request, error));
    CHECK(!Parse("3", request, error));
    CHECK(!Parse("3 wizard:tank", request, error));
    CHECK(!Parse("3 warrior:bard", request, error));
    CHECK(!Parse("3t level=0", request, error));
}

void TestPresetsAndAliases()
{
    std::vector<HireRaidPreset> const presets = DefaultPresets();
    CHECK(presets.size() == 7);

    auto preset = [&presets](std::string const& name)
    {
        HireRaidRequest request;
        std::string error;
        CHECK(Expand(presets, name, request, error));
        return request;
    };

    // Every shipped preset parses; the Zul'Gurub preset is 2 tanks, 4 healers, 13 dps at tier 2.
    HireRaidRequest const zg = preset("zg");
    CHECK(zg.tier == 2);
    uint32_t total = 0;
    for (HireRaidEntry const& entry : zg.entries)
        total += entry.count;
    CHECK(total == 19);

    CHECK(preset("aq20").tier == 5);
    CHECK(preset("onyxia").tier == 3);
    CHECK(preset("mc").tier == 3);
    CHECK(preset("bwl").tier == 4);
    CHECK(preset("aq40").tier == 5);
    CHECK(preset("naxx").tier == 6);

    // Written-out names and short aliases reach the same composition.
    HireRaidRequest const zul = preset("zul'gurub");
    CHECK(zul.tier == zg.tier && zul.entries.size() == zg.entries.size());
    CHECK(zul.entries[2].count == 13);
    CHECK(preset("ony").tier == 3);
    CHECK(preset("molten core").tier == 3);
    CHECK(preset("blackwing lair").tier == 4);
    CHECK(preset("naxxramas").tier == 6);

    // A later tier word overrides the preset's own.
    HireRaidRequest elevated;
    std::string error;
    CHECK(Expand(presets, "mc t6", elevated, error));
    CHECK(elevated.tier == 6);

    // Alias normalization itself is idempotent on a composition and joins the two-word names.
    std::vector<std::string> tokens = { "molten", "core", "t6" };
    NormalizeRaidPresetAlias(tokens);
    CHECK(tokens.size() == 2 && tokens[0] == "mc" && tokens[1] == "t6");
    tokens = { "blackwing", "lair" };
    NormalizeRaidPresetAlias(tokens);
    CHECK(tokens.size() == 1 && tokens[0] == "bwl");
    tokens = { "3t", "12h", "24d" };
    NormalizeRaidPresetAlias(tokens);
    CHECK(tokens[0] == "3t");
}

void TestRosterAndQuote()
{
    std::vector<HireRaidPreset> const presets = DefaultPresets();
    HireRaidRequest request;
    std::string error;
    CHECK(Expand(presets, "zg", request, error));

    RaidPlanInput in = AllowedInput();
    in.request = request;
    RaidPlan const plan = PlanHireRaid(in);
    CHECK(plan.verdict == RaidVerdict::Ok);
    // No group yet: the first companions form the party and the job converts it before it fills.
    CHECK(!plan.convertParty);
    CHECK(plan.planned == 19 && plan.requested == 19);
    CHECK(plan.tanks == 2 && plan.healers == 4 && plan.dps == 13);
    CHECK(plan.tier == 2);
    CHECK(plan.roster.size() == 19);
    CHECK(plan.roster.front().role == kHireRoleTank);
    CHECK(plan.roster.back().role == kHireRoleDps);
    // Tanks come from the spread round-robin; healers too.
    CHECK(plan.roster[0].classId == kHireClassWarrior);
    CHECK(plan.roster[1].classId == kHireClassDruid);
    CHECK(plan.roster[2].classId == kHireClassPriest);
    // One quote for the whole roster, each slot at ownedBefore + i (all 1000 copper here).
    CHECK(plan.quote == 19000);

    // Explicit composition: role order, no spread.
    HireRaidRequest explicitRequest;
    CHECK(Parse("3 warrior:tank 2 priest:healer 4 mage", explicitRequest, error));
    RaidPlanInput explicitIn = AllowedInput();
    explicitIn.request = explicitRequest;
    RaidPlan const explicitPlan = PlanHireRaid(explicitIn);
    CHECK(explicitPlan.verdict == RaidVerdict::Ok);
    CHECK(explicitPlan.planned == 9);
    CHECK(explicitPlan.roster[0].classId == kHireClassWarrior);
    CHECK(explicitPlan.roster[3].classId == kHireClassPriest);
    CHECK(explicitPlan.roster[5].classId == kHireClassMage);
    CHECK(explicitPlan.quote == 9000);
}

void TestAffordabilityAndWaiver()
{
    RaidPlanInput in = AllowedInput();
    std::string error;
    CHECK(Parse("3t 2h 1d", in.request, error));   // six slots at 1000 copper each
    in.money = 5999;
    RaidPlan const poor = PlanHireRaid(in);
    CHECK(poor.verdict == RaidVerdict::Poor);
    CHECK(poor.code == "poor");
    CHECK(poor.message.find("Nothing was hired") != std::string::npos);
    CHECK(poor.message.find("enough for 5") != std::string::npos);
    CHECK(poor.roster.empty());                   // a refused plan creates nothing

    in.money = 6000;
    RaidPlan const exact = PlanHireRaid(in);
    CHECK(exact.verdict == RaidVerdict::Ok);
    CHECK(exact.quote == 6000);

    // A staff account (AiPlayerbot.HireFreeMinSecurity) pays nothing, as in the single hire.
    in.money = 0;
    in.accountSecurity = 3;
    in.freeMinSecurity = 3;
    RaidPlan const staff = PlanHireRaid(in);
    CHECK(staff.verdict == RaidVerdict::Ok);
    CHECK(staff.quote == 0);

    // A tier multiplies each slot's fee.
    in = AllowedInput();
    in.fee.tierMult[2] = 2.0f;
    CHECK(Parse("2t t2 level=60", in.request, error));
    RaidPlan const tiered = PlanHireRaid(in);
    CHECK(tiered.verdict == RaidVerdict::Ok);
    CHECK(tiered.tier == 2);
    CHECK(tiered.quote == 4000);
}

void TestSeatsAndCaps()
{
    RaidPlanInput in = AllowedInput();
    std::string error;
    CHECK(Parse("3t 4h 12d", in.request, error));    // 19 companions

    // The companion cap cuts the roster (tanks and healers first, then dps).
    in.owned = 30;
    RaidPlan const capped = PlanHireRaid(in);
    CHECK(capped.verdict == RaidVerdict::Ok);
    CHECK(capped.requested == 19 && capped.planned == 9 && capped.capped);
    CHECK(capped.tanks == 3 && capped.healers == 4 && capped.dps == 2);
    CHECK(capped.roster.size() == 9);

    // The free raid seats cut it too: 36 members leave four seats.
    in = AllowedInput();
    CHECK(Parse("3t 4h 12d", in.request, error));
    in.groupMembers = 36;
    in.groupIsRaid = true;
    RaidPlan const seats = PlanHireRaid(in);
    CHECK(seats.verdict == RaidVerdict::Ok && seats.planned == 4 && seats.capped);
    CHECK(seats.tanks == 3 && seats.healers == 1);

    // A full raid refuses with the raid-full code and an empty roster.
    in.groupMembers = 40;
    RaidPlan const full = PlanHireRaid(in);
    CHECK(full.verdict == RaidVerdict::GroupFull && full.code == "raid-full");
    CHECK(full.roster.empty());

    // The per-player cap refuses before the seats do.
    in = AllowedInput();
    CHECK(Parse("3t 4h 12d", in.request, error));
    in.owned = in.maxCompanions;
    RaidPlan const cappedOut = PlanHireRaid(in);
    CHECK(cappedOut.verdict == RaidVerdict::CapReached && cappedOut.code == "cap");

    // More than 39 companions is a request error, not a silent cut.
    in = AllowedInput();
    CHECK(Parse("20t 20h", in.request, error));
    RaidPlan const tooMany = PlanHireRaid(in);
    CHECK(tooMany.verdict == RaidVerdict::TooMany && tooMany.code == "too-many");
    CHECK(tooMany.roster.empty());
}

void TestPartyConversionAndRefusals()
{
    std::string error;

    // A party that would overflow needs its leader and a non-instance map.
    RaidPlanInput in = AllowedInput();
    CHECK(Parse("3t 4h 12d", in.request, error));
    in.groupMembers = 3;
    in.groupIsParty = true;
    in.isLeader = true;
    RaidPlan const convert = PlanHireRaid(in);
    CHECK(convert.verdict == RaidVerdict::Ok && convert.convertParty);

    in.isLeader = false;
    RaidPlan const notLeader = PlanHireRaid(in);
    CHECK(notLeader.verdict == RaidVerdict::NotLeader && notLeader.code == "not-leader");
    CHECK(notLeader.roster.empty());

    in = AllowedInput();
    CHECK(Parse("3t 4h 12d", in.request, error));
    in.groupMembers = 3;
    in.groupIsParty = true;
    in.isLeader = true;
    in.raidsEnabled = false;
    RaidPlan const raidsOff = PlanHireRaid(in);
    CHECK(raidsOff.verdict == RaidVerdict::RaidsOff && raidsOff.code == "raids-off");

    // An existing raid needs the same switch for its members to log into it.
    in = AllowedInput();
    CHECK(Parse("2t", in.request, error));
    in.groupMembers = 2;
    in.groupIsRaid = true;
    in.raidsEnabled = false;
    RaidPlan const raidOff = PlanHireRaid(in);
    CHECK(raidOff.verdict == RaidVerdict::RaidsOff && raidOff.roster.empty());

    in = AllowedInput();
    CHECK(Parse("3t 4h 12d", in.request, error));
    in.groupMembers = 3;
    in.groupIsParty = true;
    in.isLeader = true;
    in.raidsEnabled = true;
    in.hirerInFivePlayerInstance = true;
    RaidPlan const instance = PlanHireRaid(in);
    CHECK(instance.verdict == RaidVerdict::PartyInInstance && instance.code == "party-in-instance");

    // The base gates, in order, with no roster.
    struct GateCase
    {
        void (*set)(RaidPlanInput&);
        RaidVerdict verdict;
        char const* code;
    };
    GateCase const cases[] = {
        { [](RaidPlanInput& x) { x.realPlayer = false; }, RaidVerdict::Failed, "failed" },
        { [](RaidPlanInput& x) { x.enabled = false; }, RaidVerdict::Disabled, "disabled" },
        { [](RaidPlanInput& x) { x.accountAllowed = false; }, RaidVerdict::NoPermission, "no-permission" },
        { [](RaidPlanInput& x) { x.pvpAllowedNow = false; }, RaidVerdict::Failed, "failed" },
        { [](RaidPlanInput& x) { x.hireAnywhere = false; }, RaidVerdict::RecruiterRequired, "recruiter-required" },
        { [](RaidPlanInput& x) { x.jobAlreadyRunning = true; }, RaidVerdict::Busy, "busy" },
    };
    for (GateCase const& gate : cases)
    {
        RaidPlanInput gated = AllowedInput();
        CHECK(Parse("3t 4h 12d", gated.request, error));
        gate.set(gated);
        RaidPlan const plan = PlanHireRaid(gated);
        CHECK(plan.verdict == gate.verdict);
        CHECK(plan.code == gate.code);
        CHECK(plan.roster.empty());
    }

    // A required class the faction cannot field refuses the whole plan.
    RaidPlanInput missing = AllowedInput();
    CHECK(Parse("1 druid 1 mage", missing.request, error));
    missing.availableClassMask = (1u << kHireClassMage);
    RaidPlan const badClass = PlanHireRaid(missing);
    CHECK(badClass.verdict == RaidVerdict::BadChoice && badClass.code == "bad-choice");
    CHECK(badClass.message.find("cannot field") != std::string::npos);
    CHECK(badClass.roster.empty());

    // A role no available class can fill refuses too.
    missing = AllowedInput();
    CHECK(Parse("1t", missing.request, error));
    missing.availableClassMask = (1u << kHireClassMage);
    RaidPlan const badRole = PlanHireRaid(missing);
    CHECK(badRole.verdict == RaidVerdict::BadChoice);
    CHECK(badRole.roster.empty());

    // A locked tier refuses before the first character.
    RaidPlanInput locked = AllowedInput();
    CHECK(Parse("2t t6", locked.request, error));
    locked.highestUnlockedTier = 2;
    RaidPlan const tierLocked = PlanHireRaid(locked);
    CHECK(tierLocked.verdict == RaidVerdict::TierLocked && tierLocked.code == "tier-locked");
    CHECK(tierLocked.roster.empty());

    // The tier is ignored below 60, exactly as single hiring does.
    RaidPlanInput below = AllowedInput();
    CHECK(Parse("2t t6", below.request, error));
    below.hireLevel = 42;
    RaidPlan const lowLevel = PlanHireRaid(below);
    CHECK(lowLevel.verdict == RaidVerdict::Ok && lowLevel.tier == 0);
}

} // namespace

int main()
{
    TestCompositionGrammar();
    TestPresetsAndAliases();
    TestRosterAndQuote();
    TestAffordabilityAndWaiver();
    TestSeatsAndCaps();
    TestPartyConversionAndRefusals();
    std::printf("PASS: hire raid plan (%d checks)\n", checks);
    return 0;
}
