// Core-free decision rules for autonomous level-5 profession grants on pool bots.
// Standalone-tested by forever/tools/test_auto_profs.cpp.
#pragma once

#include "ai/playerbot/policy/profession/ProfessionPickPolicy.h"
#include "runtime/ProfessionGrantPolicy.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace autoprofs
{

inline constexpr std::uint16_t kMaxClassicSkill = 300;
inline constexpr std::uint32_t kMaxClassicLevel = 60;
inline constexpr std::uint32_t kSkillPointsPerLevel = 5;
inline constexpr std::int32_t kClassicParentTierIndex = 4;

// Classic rank 1..4 (Apprentice, Journeyman, Expert, Artisan) spell IDs verified against ForeverCore data.
inline constexpr std::uint32_t SpellApprenticeFirstAid      = 3273;
inline constexpr std::uint32_t SpellApprenticeCooking       = 2550;
inline constexpr std::uint32_t SpellApprenticeBlacksmithing = 2018;
inline constexpr std::uint32_t SpellApprenticeLeatherworking = 2108;
inline constexpr std::uint32_t SpellApprenticeAlchemy       = 2259;
inline constexpr std::uint32_t SpellApprenticeHerbalism     = 2366;
inline constexpr std::uint32_t SpellApprenticeMining        = 2575;
inline constexpr std::uint32_t SpellApprenticeTailoring     = 3908;
inline constexpr std::uint32_t SpellApprenticeEngineering   = 4036;
inline constexpr std::uint32_t SpellApprenticeEnchanting    = 7411;
inline constexpr std::uint32_t SpellApprenticeSkinning      = 8613;

inline constexpr std::array<std::uint32_t, 4> RankSpellsForSkill(std::uint32_t skillId)
{
    switch (skillId)
    {
        case prof::SkillFirstAid:       return { 3273, 3274, 7924, 10846 };
        case prof::SkillCooking:        return { 2550, 3102, 3413, 18260 };
        case prof::SkillBlacksmithing:  return { 2018, 3100, 3538, 9785 };
        case prof::SkillLeatherworking: return { 2108, 3104, 3811, 10662 };
        case prof::SkillAlchemy:        return { 2259, 3101, 3464, 11611 };
        case prof::SkillHerbalism:      return { 2366, 2368, 3570, 11993 };
        case prof::SkillMining:         return { 2575, 2576, 3564, 10248 };
        case prof::SkillTailoring:      return { 3908, 3909, 3910, 12180 };
        case prof::SkillEngineering:    return { 4036, 4037, 4038, 12656 };
        case prof::SkillEnchanting:     return { 7411, 7412, 7413, 13920 };
        case prof::SkillSkinning:       return { 8613, 8617, 8618, 10768 };
        default:                        return { 0, 0, 0, 0 };
    }
}

inline std::uint32_t ApprenticeSpellForSkill(std::uint32_t skillId)
{
    return RankSpellsForSkill(skillId)[0];
}

inline std::uint16_t SkillStepForValue(std::uint16_t value)
{
    if (value <= 75)
        return 1;
    if (value <= 150)
        return 2;
    if (value <= 225)
        return 3;
    return 4;
}

inline std::uint16_t SkillStepCap(std::uint16_t step)
{
    switch (step)
    {
        case 1:  return 75;
        case 2:  return 150;
        case 3:  return 225;
        default: return step == 0 ? 0 : kMaxClassicSkill;
    }
}

// Deterministic level-appropriate skill value in [4*level, 5*level] (clamped to [1, 300]),
// matching TB's SetRandomSkill band while staying stable across logins at the same level
// and rising monotonically on each level-up.
inline std::uint16_t TargetSkillForLevel(std::uint32_t level, std::uint64_t guidCounter, std::uint32_t skillId)
{
    std::uint32_t const clampedLevel = std::min<std::uint32_t>(std::max<std::uint32_t>(level, 1u), kMaxClassicLevel);
    std::uint32_t const maxForLevel = clampedLevel * kSkillPointsPerLevel;
    std::uint32_t const minForLevel = maxForLevel - clampedLevel;
    std::uint64_t const mix = (guidCounter * 2654435761ull) ^ (static_cast<std::uint64_t>(skillId) * 40503ull);
    std::uint32_t const pct = static_cast<std::uint32_t>(mix % 101ull);
    std::uint32_t const target = minForLevel + ((maxForLevel - minForLevel) * pct) / 100u;
    return static_cast<std::uint16_t>(std::clamp<std::uint32_t>(target, 1u, kMaxClassicSkill));
}

struct SkillGrowthInputs
{
    std::uint32_t level = 1;
    std::uint64_t guidCounter = 0;
    std::uint32_t skillId = 0;
    std::uint16_t currentValue = 0;
    std::uint16_t currentMax = 0;
    std::uint16_t currentStep = 0;
};

struct SkillGrowthPlan
{
    bool needsUpdate = false;
    std::uint16_t newValue = 0;
    std::uint16_t newMax = 0;
    std::uint16_t newStep = 0;
};

inline SkillGrowthPlan PlanSkillGrowth(SkillGrowthInputs const& in)
{
    SkillGrowthPlan plan;
    if (!prof::IsSupportedProfession(in.skillId))
        return plan;

    std::uint16_t const targetValue = TargetSkillForLevel(in.level, in.guidCounter, in.skillId);
    plan.newValue = std::max<std::uint16_t>(in.currentValue, targetValue);
    plan.newStep = std::max<std::uint16_t>(in.currentStep, SkillStepForValue(plan.newValue));
    plan.newMax = std::max<std::uint16_t>(in.currentMax, SkillStepCap(plan.newStep));
    plan.needsUpdate = (plan.newValue > in.currentValue) || (plan.newMax > in.currentMax) || (plan.newStep > in.currentStep);
    return plan;
}

// Retail DB2 child skill lines start at ParentTierIndex 4 for Classic and increase per expansion.
inline bool IsClassicSkillLineTier(std::uint32_t parentSkillLineId, std::int32_t parentTierIndex)
{
    return parentSkillLineId == 0 || parentTierIndex <= kClassicParentTierIndex;
}

inline bool CanAutoLearnRecipe(std::uint32_t botSkill, std::uint32_t botLevel,
    std::uint32_t reqSkillRank, std::uint32_t reqLevel)
{
    if (reqSkillRank > kMaxClassicSkill || reqLevel > kMaxClassicLevel)
        return false;
    return botSkill >= reqSkillRank && botLevel >= reqLevel;
}

// Deterministic, class-sensible primary profession pair keyed by bot guid counter.
// Every pair is either gathering + matching craft, two gatherings, or Tailoring + Enchanting (1 in 3 cloth bots).
inline std::pair<std::uint32_t, std::uint32_t> PickAutoProfessionPair(std::uint8_t classId, std::uint64_t guidCounter)
{
    switch (classId)
    {
        case prof::ClassWarrior:
        case prof::ClassPaladin:
        {
            static constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 2> kPlatePairs = {{
                { prof::SkillMining, prof::SkillBlacksmithing },
                { prof::SkillMining, prof::SkillEngineering },
            }};
            return kPlatePairs[guidCounter % kPlatePairs.size()];
        }
        case prof::ClassHunter:
        case prof::ClassRogue:
        case prof::ClassShaman:
        case prof::ClassDruid:
        {
            static constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 3> kLeatherMailPairs = {{
                { prof::SkillSkinning, prof::SkillLeatherworking },
                { prof::SkillMining,   prof::SkillEngineering },
                { prof::SkillSkinning, prof::SkillMining },
            }};
            return kLeatherMailPairs[guidCounter % kLeatherMailPairs.size()];
        }
        case prof::ClassPriest:
        case prof::ClassMage:
        case prof::ClassWarlock:
        {
            std::uint32_t const tailorRoll = static_cast<std::uint32_t>(guidCounter % TAILOR_ENCHANT_SHARE_DENOMINATOR);
            if (RollsTailorEnchantPair(classId, tailorRoll))
                return { prof::SkillTailoring, prof::SkillEnchanting };

            static constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 4> kClothGatherPairs = {{
                { prof::SkillHerbalism, prof::SkillAlchemy },
                { prof::SkillHerbalism, prof::SkillMining },
                { prof::SkillMining,    prof::SkillSkinning },
                { prof::SkillHerbalism, prof::SkillSkinning },
            }};
            return kClothGatherPairs[(guidCounter / TAILOR_ENCHANT_SHARE_DENOMINATOR) % kClothGatherPairs.size()];
        }
        default:
            return { 0u, 0u };
    }
}

struct AutoProfInputs
{
    std::uint32_t level = 1;
    std::uint8_t classId = 0;
    std::uint64_t guidCounter = 0;
    bool isPoolBot = false;
    bool hasPrimaryProfession = false;
    bool hasFirstAid = false;
    bool hasCooking = false;
};

struct AutoProfPlan
{
    std::vector<std::uint32_t> skillsToLearn;
};

inline AutoProfPlan PlanAutoProfessions(AutoProfInputs const& in)
{
    AutoProfPlan plan;
    if (!in.isPoolBot || in.level < PRIMARY_PROFESSION_MIN_LEVEL)
        return plan;

    ProfessionGrantInputs grantIn;
    grantIn.level = in.level;
    grantIn.isPoolBot = in.isPoolBot;
    grantIn.hasPrimaryProfession = in.hasPrimaryProfession;

    if (DecideProfessionGrant(grantIn) == ProfessionGrantDecision::GrantAll)
    {
        auto const pair = PickAutoProfessionPair(in.classId, in.guidCounter);
        if (pair.first != 0)
            plan.skillsToLearn.push_back(pair.first);
        if (pair.second != 0 && pair.second != pair.first)
            plan.skillsToLearn.push_back(pair.second);
    }

    if (!in.hasFirstAid)
        plan.skillsToLearn.push_back(prof::SkillFirstAid);
    if (!in.hasCooking)
        plan.skillsToLearn.push_back(prof::SkillCooking);

    return plan;
}

} // namespace autoprofs
} // namespace TortoiseBots
