#pragma once

// The town role-play steps' decisions, core-free so tools/test_town_roleplay_policy.cpp compiles them standalone.
// CastRandomSpellAction::AcceptSpell and CraftRandomItemAction::Execute ask these; the Turtle rows they replace
// decided the same way inline (RpgSubActions.h and CastCustomSpellAction.cpp).

#include <cstdint>

namespace ai
{
namespace rpgtown
{
// A random buff cast: a spell that costs mana and is not a profession recipe, and whose cooldown a bot with a real
// player master must not spend on scenery. A trade-skill spell creates an item from reagents on the first effect.
inline bool AcceptsRandomCast(bool hasManaCost, bool firstEffectCreatesItem, std::uint32_t firstReagentCount,
                              std::uint32_t schoolId, std::uint32_t recoveryTimeMs, bool hasActivePlayerMaster)
{
    const bool tradeSkill = firstEffectCreatesItem && firstReagentCount > 0 && schoolId == 0;
    const bool ready = recoveryTimeMs < 60u * 1000u || !hasActivePlayerMaster;
    return hasManaCost && !tradeSkill && ready;
}

// A recipe the craft step may use where the bot stands: it can pay for it, it still wants the result, it takes no
// stock a guild order owns, and a focus recipe needs the object in front of the bot to carry its focus.
inline bool CraftFitsTarget(bool requiresFocus, std::uint32_t focusId, bool targetIsFocusObject,
                            std::uint32_t targetFocusId, bool canCraft, bool shouldCraft, bool eatsOrderStock)
{
    if (!canCraft || !shouldCraft || eatsOrderStock)
        return false;
    if (!requiresFocus)
        return true;
    return targetIsFocusObject && targetFocusId == focusId;
}

// A craft raises the skill while the bot is below the recipe's grey level, the core's own threshold
// (Player::UpdateCraftSkill's TrivialSkillLineRankHigh).
inline bool CraftRaisesSkill(std::uint32_t skillValue, std::uint32_t maxSkillValue, std::uint32_t trivialHigh)
{
    return maxSkillValue > 0 && skillValue < maxSkillValue && skillValue < trivialHigh;
}
} // namespace rpgtown
} // namespace ai
