#pragma once

#include <array>
#include <cstdint>

// Profession specialization grants for pool bots. Players earn these through
// exclusive quest chains, but pool bots never run those chains, so the skill
// pass grants the branch spells directly once the skill reaches the gate:
// Engineering Goblin/Gnomish at 200, Blacksmithing Armorsmith/Weaponsmith
// (plus the weapon masters under Weaponsmith) at 200, Leatherworking
// Dragonscale/Elemental/Tribal at 225.
//
// Why one branch per bot is not enforced by the core: spell_chain lists the
// two Engineering and the two Smithing branches as siblings under one artisan
// parent with req 0, skill_line_ability rows carry learn_on_get 0, no trainer
// row teaches a branch spell or its gated recipe, and nothing unlearns a
// sibling. The only exclusivity is the quest ExclusiveGroup, which a direct
// grant bypasses. So mode 2 (every branch) is safe; mode 1 keeps one branch
// per bot picked by guid parity, fixed for that bot.
//
// ForeverCore data: the branch spells are the reward auras of the chain
// (quest 3630 Engineering Pledge at skill 202/200; quest 5143 Leatherworking
// at 165/225; the armoursmith/weaponsmith quests reward 9790/9789, which
// learn 9788/9787). Jewelcrafting exists as a trainer profession on this
// core, but its client spell data has no Gemology/Goldsmith specialization
// spells, so it has no group here.
//
// Gated recipes are not listed: the host learns them from item_template
// RequiredSpell, which is ForeverCore's own world data (see
// host/TbAutoProfs.cpp).
//
// Pure decision rules, pinned by tools/test_profession_specialization_policy.cpp.

namespace TortoiseBots
{

inline constexpr std::uint32_t SPEC_SKILL_ENGINEERING = 202;
inline constexpr std::uint32_t SPEC_SKILL_BLACKSMITHING = 164;
inline constexpr std::uint32_t SPEC_SKILL_LEATHERWORKING = 165;

inline constexpr std::uint32_t SPEC_REQ_ENGINEERING = 200;
inline constexpr std::uint32_t SPEC_REQ_BLACKSMITHING = 200;
inline constexpr std::uint32_t SPEC_REQ_LEATHERWORKING = 225;

inline constexpr std::uint32_t SPELL_GNOMISH_ENGINEER = 20219;
inline constexpr std::uint32_t SPELL_GOBLIN_ENGINEER = 20222;
inline constexpr std::uint32_t SPELL_ARMORSMITH = 9788;
inline constexpr std::uint32_t SPELL_WEAPONSMITH = 9787;
inline constexpr std::uint32_t SPELL_MASTER_SWORDSMITH = 17039;
inline constexpr std::uint32_t SPELL_MASTER_HAMMERSMITH = 17040;
inline constexpr std::uint32_t SPELL_MASTER_AXESMITH = 17041;
inline constexpr std::uint32_t SPELL_DRAGONSCALE_LW = 10656;
inline constexpr std::uint32_t SPELL_ELEMENTAL_LW = 10658;
inline constexpr std::uint32_t SPELL_TRIBAL_LW = 10660;

// A profession's specialization branches: spells granted together under
// mode 2, one guid-parity pick under mode 1.
struct SpecializationGroup
{
    std::uint32_t skillId;
    std::uint32_t requiredValue;
    std::array<std::uint32_t, 3> spells; // unused slots are 0
    std::uint32_t spellCount;
    // A branch spell that must already be known (or granted earlier in the
    // same plan) before this group's spells are granted. Only the weapon
    // masters use it: they extend Weaponsmith, so an Armorsmith never holds a
    // master rank without its parent.
    std::uint32_t requiresSpell = 0;
};

inline constexpr SpecializationGroup kSpecializationGroups[] = {
    { SPEC_SKILL_ENGINEERING, SPEC_REQ_ENGINEERING, { { SPELL_GOBLIN_ENGINEER, SPELL_GNOMISH_ENGINEER, 0 } }, 2 },
    { SPEC_SKILL_BLACKSMITHING, SPEC_REQ_BLACKSMITHING, { { SPELL_ARMORSMITH, SPELL_WEAPONSMITH, 0 } }, 2 },
    { SPEC_SKILL_BLACKSMITHING, SPEC_REQ_BLACKSMITHING, { { SPELL_MASTER_SWORDSMITH, SPELL_MASTER_HAMMERSMITH, SPELL_MASTER_AXESMITH } }, 3, SPELL_WEAPONSMITH },
    { SPEC_SKILL_LEATHERWORKING, SPEC_REQ_LEATHERWORKING, { { SPELL_DRAGONSCALE_LW, SPELL_ELEMENTAL_LW, SPELL_TRIBAL_LW } }, 3 },
};

inline constexpr std::uint32_t kSpecializationGroupCount =
    sizeof(kSpecializationGroups) / sizeof(kSpecializationGroups[0]);

// Every skill a group gates on; the host reads one value per slot.
inline constexpr std::array<std::uint32_t, 3> kSpecializationSkills = {
    SPEC_SKILL_ENGINEERING,
    SPEC_SKILL_BLACKSMITHING,
    SPEC_SKILL_LEATHERWORKING,
};
inline constexpr std::uint32_t kSpecializationSkillCount = kSpecializationSkills.size();

// Every branch spell, flattened so the host and the test can map a spell to a
// slot without walking the groups.
inline constexpr std::array<std::uint32_t, 10> kSpecializationSpells = {
    SPELL_GOBLIN_ENGINEER,
    SPELL_GNOMISH_ENGINEER,
    SPELL_ARMORSMITH,
    SPELL_WEAPONSMITH,
    SPELL_MASTER_SWORDSMITH,
    SPELL_MASTER_HAMMERSMITH,
    SPELL_MASTER_AXESMITH,
    SPELL_DRAGONSCALE_LW,
    SPELL_ELEMENTAL_LW,
    SPELL_TRIBAL_LW,
};
inline constexpr std::uint32_t kSpecializationSpellCount = kSpecializationSpells.size();

inline int SkillSlot(std::uint32_t skillId)
{
    for (std::uint32_t i = 0; i < kSpecializationSkillCount; ++i)
        if (kSpecializationSkills[i] == skillId)
            return int(i);
    return -1;
}

inline int SpellSlot(std::uint32_t spellId)
{
    for (std::uint32_t i = 0; i < kSpecializationSpellCount; ++i)
        if (kSpecializationSpells[i] == spellId)
            return int(i);
    return -1;
}

// Mode for AiPlayerbot.BotProfessionSpecializations.
enum class SpecializationMode : int
{
    Off = 0,        // no automatic grants
    OnePerBot = 1,  // one branch per group, guid parity, fixed forever
    All = 2,        // every branch of each qualified profession
};

// Deterministic branch pick for mode 1: guid parity. Never flips for a bot.
inline std::uint32_t PickSpecializationIndex(std::uint32_t guidLow, std::uint32_t branchCount)
{
    return branchCount ? guidLow % branchCount : 0;
}

// Qualification gate: skill value at or above the quest's requirement.
inline bool QualifiesForSpecialization(std::uint32_t skillValue, std::uint32_t requiredValue)
{
    return skillValue >= requiredValue;
}

// What the host observed on the bot. Values of a skill the bot does not hold
// stay 0, which fails every gate.
struct SpecializationFacts
{
    std::uint32_t guidLow = 0;
    SpecializationMode mode = SpecializationMode::Off;
    std::array<std::uint16_t, kSpecializationSkillCount> skillValue = {};
    std::array<bool, kSpecializationSpellCount> knownSpell = {};
};

struct SpecializationPlan
{
    std::array<std::uint32_t, kSpecializationSpellCount> spells = {};
    std::uint32_t count = 0;
};

namespace specialization_detail
{

inline bool Known(SpecializationFacts const& facts, std::uint32_t spellId)
{
    int const slot = SpellSlot(spellId);
    return slot >= 0 && facts.knownSpell[slot];
}

inline bool Planned(SpecializationPlan const& plan, std::uint32_t spellId)
{
    for (std::uint32_t i = 0; i < plan.count; ++i)
        if (plan.spells[i] == spellId)
            return true;
    return false;
}

} // namespace specialization_detail

// The spells this bot should learn now. Empty when the mode is off, the skill
// is below its gate, or every branch is already known. Weaponsmith grants are
// visible to the weapon-master group in the same plan, so mode 2 needs one
// pass, not two.
inline SpecializationPlan PlanSpecializations(SpecializationFacts const& facts)
{
    using specialization_detail::Known;
    using specialization_detail::Planned;

    SpecializationPlan plan;
    if (facts.mode == SpecializationMode::Off)
        return plan;

    for (SpecializationGroup const& group : kSpecializationGroups)
    {
        int const skillSlot = SkillSlot(group.skillId);
        if (skillSlot < 0 || !QualifiesForSpecialization(facts.skillValue[skillSlot], group.requiredValue))
            continue;

        bool const parentKnown = group.requiresSpell != 0 &&
            (Known(facts, group.requiresSpell) || Planned(plan, group.requiresSpell));
        if (group.requiresSpell != 0 && !parentKnown)
            continue;

        if (facts.mode == SpecializationMode::OnePerBot)
        {
            // A bot that already holds a branch keeps it and never gains a
            // second one.
            bool anyKnown = false;
            for (std::uint32_t i = 0; i < group.spellCount; ++i)
                if (Known(facts, group.spells[i]))
                    anyKnown = true;
            if (anyKnown)
                continue;

            std::uint32_t const pick = PickSpecializationIndex(facts.guidLow, group.spellCount);
            std::uint32_t const spell = group.spells[pick];
            if (spell != 0 && !Known(facts, spell) && !Planned(plan, spell))
                plan.spells[plan.count++] = spell;
            continue;
        }

        for (std::uint32_t i = 0; i < group.spellCount; ++i)
        {
            std::uint32_t const spell = group.spells[i];
            if (spell != 0 && !Known(facts, spell) && !Planned(plan, spell))
                plan.spells[plan.count++] = spell;
        }
    }
    return plan;
}

} // namespace TortoiseBots
