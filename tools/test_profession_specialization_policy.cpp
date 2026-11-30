// Standalone regression test for the profession specialization rules
// (runtime/ProfessionSpecializationPolicy.h): pool bots at the skill gate
// earn the quest-chain branch spells directly, because they never run the
// exclusive quest chains. Pins the gates, the branch table, the guid-parity
// pick and the mode/requires-parent decisions the host pass applies.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_profession_specialization_policy.cpp -o /tmp/test_profession_spec
//   /tmp/test_profession_spec

#include "../runtime/ProfessionSpecializationPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace TortoiseBots;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static constexpr std::uint32_t kEngSlot = 0;
static constexpr std::uint32_t kBsSlot = 1;
static constexpr std::uint32_t kLwSlot = 2;

static SpecializationFacts Facts(SpecializationMode mode, std::uint32_t guidLow = 0)
{
    SpecializationFacts facts;
    facts.mode = mode;
    facts.guidLow = guidLow;
    return facts;
}

static bool Grants(SpecializationPlan const& plan, std::uint32_t spellId)
{
    for (std::uint32_t i = 0; i < plan.count; ++i)
        if (plan.spells[i] == spellId)
            return true;
    return false;
}

static void Know(SpecializationFacts& facts, std::uint32_t spellId)
{
    int const slot = SpellSlot(spellId);
    CHECK(slot >= 0);
    if (slot >= 0)
        facts.knownSpell[slot] = true;
}

// The skill gates mirror the quest requirements (Engineering 200,
// Blacksmithing 200, Leatherworking 225).
static void TestThresholds()
{
    CHECK(SPEC_REQ_ENGINEERING == 200);
    CHECK(SPEC_REQ_BLACKSMITHING == 200);
    CHECK(SPEC_REQ_LEATHERWORKING == 225);
    CHECK(!QualifiesForSpecialization(199, SPEC_REQ_ENGINEERING));
    CHECK(QualifiesForSpecialization(200, SPEC_REQ_ENGINEERING));
    CHECK(!QualifiesForSpecialization(224, SPEC_REQ_LEATHERWORKING));
    CHECK(QualifiesForSpecialization(225, SPEC_REQ_LEATHERWORKING));
}

// The table covers every branch ForeverCore's data carries: Engineering
// Goblin/Gnomish, Blacksmithing Armorsmith/Weaponsmith plus Swordsmith/
// Hammersmith/Axesmith, Leatherworking Dragonscale/Elemental/Tribal.
// Jewelcrafting is a trainer profession on this core but its client spell
// data has no Gemology/Goldsmith specialization spells, so it is absent.
static void TestGroupContents()
{
    CHECK(kSpecializationGroupCount == 4);
    CHECK(kSpecializationGroups[0].skillId == SPEC_SKILL_ENGINEERING);
    CHECK(kSpecializationGroups[0].requiredValue == SPEC_REQ_ENGINEERING);
    CHECK(kSpecializationGroups[0].spellCount == 2);
    CHECK(kSpecializationGroups[0].spells[0] == SPELL_GOBLIN_ENGINEER);
    CHECK(kSpecializationGroups[0].spells[1] == SPELL_GNOMISH_ENGINEER);
    CHECK(kSpecializationGroups[0].requiresSpell == 0);

    CHECK(kSpecializationGroups[1].skillId == SPEC_SKILL_BLACKSMITHING);
    CHECK(kSpecializationGroups[1].requiredValue == SPEC_REQ_BLACKSMITHING);
    CHECK(kSpecializationGroups[1].spellCount == 2);
    CHECK(kSpecializationGroups[1].spells[0] == SPELL_ARMORSMITH);
    CHECK(kSpecializationGroups[1].spells[1] == SPELL_WEAPONSMITH);

    CHECK(kSpecializationGroups[2].skillId == SPEC_SKILL_BLACKSMITHING);
    CHECK(kSpecializationGroups[2].spellCount == 3);
    CHECK(kSpecializationGroups[2].spells[0] == SPELL_MASTER_SWORDSMITH);
    CHECK(kSpecializationGroups[2].spells[1] == SPELL_MASTER_HAMMERSMITH);
    CHECK(kSpecializationGroups[2].spells[2] == SPELL_MASTER_AXESMITH);
    // The weapon masters extend Weaponsmith, never Armorsmith.
    CHECK(kSpecializationGroups[2].requiresSpell == SPELL_WEAPONSMITH);

    CHECK(kSpecializationGroups[3].skillId == SPEC_SKILL_LEATHERWORKING);
    CHECK(kSpecializationGroups[3].requiredValue == SPEC_REQ_LEATHERWORKING);
    CHECK(kSpecializationGroups[3].spellCount == 3);
    CHECK(kSpecializationGroups[3].spells[0] == SPELL_DRAGONSCALE_LW);
    CHECK(kSpecializationGroups[3].spells[1] == SPELL_ELEMENTAL_LW);
    CHECK(kSpecializationGroups[3].spells[2] == SPELL_TRIBAL_LW);
    CHECK(kSpecializationGroups[3].requiresSpell == 0);

    for (std::uint32_t skillId : kSpecializationSkills)
        CHECK(skillId != 755); // no Jewelcrafting group
    CHECK(kSpecializationSkillCount == 3);
    CHECK(kSpecializationSpellCount == 10);

    for (std::uint32_t i = 0; i < kSpecializationSkillCount; ++i)
        CHECK(SkillSlot(kSpecializationSkills[i]) == int(i));
    CHECK(SkillSlot(755) == -1);
    CHECK(SkillSlot(186) == -1);
    for (std::uint32_t i = 0; i < kSpecializationSpellCount; ++i)
        CHECK(SpellSlot(kSpecializationSpells[i]) == int(i));
    CHECK(SpellSlot(0) == -1);
    CHECK(SpellSlot(57551) == -1); // no Gemology spell on this core
    CHECK(SpellSlot(57553) == -1); // no Goldsmith spell on this core
}

// Mode enum matches the config values.
static void TestModeValues()
{
    CHECK(int(SpecializationMode::Off) == 0);
    CHECK(int(SpecializationMode::OnePerBot) == 1);
    CHECK(int(SpecializationMode::All) == 2);
}

// Mode 1 pick is guid parity: deterministic per bot, never flips.
static void TestOnePerBotPickIsStable()
{
    CHECK(PickSpecializationIndex(0, 2) == 0);
    CHECK(PickSpecializationIndex(1, 2) == 1);
    CHECK(PickSpecializationIndex(2, 2) == 0);
    CHECK(PickSpecializationIndex(1001, 2) == 1);
    CHECK(PickSpecializationIndex(1000, 2) == 0);
    for (std::uint32_t guid = 0; guid < 64; ++guid)
    {
        CHECK(PickSpecializationIndex(guid, 2) == guid % 2);
        CHECK(PickSpecializationIndex(guid, 3) == guid % 3);
    }
    CHECK(PickSpecializationIndex(7, 0) == 0);
}

// Off is off, whatever the skill.
static void TestOffGrantsNothing()
{
    SpecializationFacts facts = Facts(SpecializationMode::Off);
    facts.skillValue[kEngSlot] = 300;
    facts.skillValue[kBsSlot] = 300;
    facts.skillValue[kLwSlot] = 300;
    CHECK(PlanSpecializations(facts).count == 0);
}

// Below the gate grants nothing; at the gate all mode grants every branch.
static void TestGateAndAllMode()
{
    SpecializationFacts facts = Facts(SpecializationMode::All);
    facts.skillValue[kEngSlot] = 199;
    facts.skillValue[kBsSlot] = 199;
    facts.skillValue[kLwSlot] = 224;
    CHECK(PlanSpecializations(facts).count == 0);

    facts.skillValue[kEngSlot] = 200;
    SpecializationPlan const eng = PlanSpecializations(facts);
    CHECK(eng.count == 2);
    CHECK(Grants(eng, SPELL_GOBLIN_ENGINEER));
    CHECK(Grants(eng, SPELL_GNOMISH_ENGINEER));

    facts = Facts(SpecializationMode::All);
    facts.skillValue[kBsSlot] = 200;
    SpecializationPlan const bs = PlanSpecializations(facts);
    // Armorsmith, Weaponsmith and all three weapon masters: the plan sees the
    // Weaponsmith grant it makes earlier in the same pass.
    CHECK(bs.count == 5);
    CHECK(Grants(bs, SPELL_ARMORSMITH));
    CHECK(Grants(bs, SPELL_WEAPONSMITH));
    CHECK(Grants(bs, SPELL_MASTER_SWORDSMITH));
    CHECK(Grants(bs, SPELL_MASTER_HAMMERSMITH));
    CHECK(Grants(bs, SPELL_MASTER_AXESMITH));

    facts = Facts(SpecializationMode::All);
    facts.skillValue[kLwSlot] = 224;
    CHECK(PlanSpecializations(facts).count == 0);
    facts.skillValue[kLwSlot] = 225;
    SpecializationPlan const lw = PlanSpecializations(facts);
    CHECK(lw.count == 3);
    CHECK(Grants(lw, SPELL_DRAGONSCALE_LW));
    CHECK(Grants(lw, SPELL_ELEMENTAL_LW));
    CHECK(Grants(lw, SPELL_TRIBAL_LW));
}

// Mode 1 grants exactly one branch per group, always the same one for a guid.
static void TestOnePerBotChoice()
{
    SpecializationFacts even = Facts(SpecializationMode::OnePerBot, 2);
    even.skillValue[kEngSlot] = 200;
    SpecializationPlan const evenPlan = PlanSpecializations(even);
    CHECK(evenPlan.count == 1);
    CHECK(Grants(evenPlan, SPELL_GOBLIN_ENGINEER)); // index 0
    CHECK(!Grants(evenPlan, SPELL_GNOMISH_ENGINEER));

    SpecializationFacts odd = Facts(SpecializationMode::OnePerBot, 3);
    odd.skillValue[kEngSlot] = 200;
    SpecializationPlan const oddPlan = PlanSpecializations(odd);
    CHECK(oddPlan.count == 1);
    CHECK(Grants(oddPlan, SPELL_GNOMISH_ENGINEER)); // index 1

    // Same guid, same skill: same pick, and a repeated pass grants nothing
    // once the spell is known.
    SpecializationFacts again = even;
    Know(again, SPELL_GOBLIN_ENGINEER);
    CHECK(PlanSpecializations(again).count == 0);

    // A bot that already holds the other branch keeps it and gains no second.
    SpecializationFacts sibling = even;
    Know(sibling, SPELL_GNOMISH_ENGINEER);
    CHECK(PlanSpecializations(sibling).count == 0);
}

// The weapon masters need Weaponsmith: an Armorsmith draw skips them, a
// Weaponsmith draw earns one master.
static void TestWeaponMastersNeedWeaponsmith()
{
    SpecializationFacts armorsmith = Facts(SpecializationMode::OnePerBot, 2); // picks Armorsmith
    armorsmith.skillValue[kBsSlot] = 200;
    SpecializationPlan const a = PlanSpecializations(armorsmith);
    CHECK(a.count == 1);
    CHECK(Grants(a, SPELL_ARMORSMITH));
    CHECK(!Grants(a, SPELL_MASTER_SWORDSMITH));
    CHECK(!Grants(a, SPELL_MASTER_HAMMERSMITH));
    CHECK(!Grants(a, SPELL_MASTER_AXESMITH));

    SpecializationFacts weaponsmith = Facts(SpecializationMode::OnePerBot, 3); // picks Weaponsmith
    weaponsmith.skillValue[kBsSlot] = 200;
    SpecializationPlan const w = PlanSpecializations(weaponsmith);
    CHECK(w.count == 2);
    CHECK(Grants(w, SPELL_WEAPONSMITH));
    std::uint32_t masters = 0;
    for (std::uint32_t spell : { SPELL_MASTER_SWORDSMITH, SPELL_MASTER_HAMMERSMITH, SPELL_MASTER_AXESMITH })
        if (Grants(w, spell))
            ++masters;
    CHECK(masters == 1);

    // Known Weaponsmith, no master yet: mode 1 picks one master.
    SpecializationFacts master = Facts(SpecializationMode::OnePerBot, 5);
    master.skillValue[kBsSlot] = 200;
    Know(master, SPELL_WEAPONSMITH);
    Know(master, SPELL_ARMORSMITH);
    SpecializationPlan const m = PlanSpecializations(master);
    CHECK(m.count == 1);
    CHECK(Grants(m, SPELL_MASTER_AXESMITH)); // 5 % 3 = 2
}

// Mode 2 is idempotent: a second pass with the granted spells known grants
// nothing.
static void TestAllModeIdempotent()
{
    SpecializationFacts facts = Facts(SpecializationMode::All, 0);
    facts.skillValue[kEngSlot] = 300;
    facts.skillValue[kBsSlot] = 300;
    facts.skillValue[kLwSlot] = 300;
    SpecializationPlan const first = PlanSpecializations(facts);
    CHECK(first.count == 10);

    for (std::uint32_t i = 0; i < first.count; ++i)
        Know(facts, first.spells[i]);
    CHECK(PlanSpecializations(facts).count == 0);
}

// A skill the bot does not hold is 0 and never qualifies.
static void TestUnheldSkillNeverQualifies()
{
    SpecializationFacts facts = Facts(SpecializationMode::All);
    CHECK(PlanSpecializations(facts).count == 0);
    facts.skillValue[kEngSlot] = 75;
    facts.skillValue[kBsSlot] = 1;
    facts.skillValue[kLwSlot] = 1;
    CHECK(PlanSpecializations(facts).count == 0);
}

int main()
{
    TestThresholds();
    TestGroupContents();
    TestModeValues();
    TestOnePerBotPickIsStable();
    TestOffGrantsNothing();
    TestGateAndAllMode();
    TestOnePerBotChoice();
    TestWeaponMastersNeedWeaponsmith();
    TestAllModeIdempotent();
    TestUnheldSkillNeverQualifies();
    std::printf("profession specialization policy: %d checks passed\n", checks);
    return 0;
}
