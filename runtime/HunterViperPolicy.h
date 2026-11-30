#pragma once

#include <cstdint>

// Hunter Aspect of the Viper on low mana (AiPlayerbot.HunterViperOnLowMana,
// default 1). Pure decision rules with no core types: the hunter triggers in
// ai/playerbot/strategy/hunter/HunterTriggers.{h,cpp} translate game state into
// these plain inputs, so the hysteresis is unit-tested on its own
// (tools/test_hunter_viper_policy.cpp).
//
// Thresholds: the Viper comes on below 20 % mana, a fixed owner decision
// (2026-10-13). mod-playerbots (79bd428) used LowMana / 2 here, about 7 % with
// the default LowMana of 15. AspectOfTheHawkTrigger keeps the combat aspect off
// while the Viper is up until mana reaches 60 %; that exit follows
// mod-playerbots. Between the two the hunter simply stays in the aspect it has,
// so it cannot flip every tick.
//
// ForeverCore: Aspect of the Viper is spell 415423, on the Beast Mastery line
// but with no trainer row, preset node or class-line grant, so a pooled hunter
// reports HasSpell false and neither rule is reached until a GM teaches it
// (`.tb learn <bot> 415423`).

namespace TortoiseBots
{

// Mana percent below which the hunter switches to the Viper. Fixed, not read
// from AiPlayerbot.LowMana (the donor used LowMana / 2).
inline constexpr uint8_t HUNTER_VIPER_ENTER_MANA_PCT = 20;

// Mana percent at which the Viper hands back to the combat aspect (donor: >= 60).
inline constexpr uint8_t HUNTER_VIPER_EXIT_MANA_PCT = 60;

struct HunterViperInputs
{
    bool toggleOn = false;          // AiPlayerbot.HunterViperOnLowMana
    bool inViper = false;           // bot has the Viper aura
    bool movementAspect = false;    // Cheetah or Pack is up (escape or flag run): leave it alone
    bool playerAspectOrder = false; // a player-given "aspect <x>" strategy is set
    uint8_t manaPct = 100;
};

// Cast Aspect of the Viper now.
inline bool ShouldSwitchToViper(HunterViperInputs const& in)
{
    if (!in.toggleOn || in.inViper || in.movementAspect || in.playerAspectOrder)
        return false;
    return in.manaPct < HUNTER_VIPER_ENTER_MANA_PCT;
}

// Keep the combat aspect (Hawk) from being recast over a Viper that has not
// recovered yet. False with the toggle off, so today's behaviour is untouched.
inline bool ViperHoldsCombatAspect(HunterViperInputs const& in)
{
    if (!in.toggleOn || !in.inViper || in.playerAspectOrder)
        return false;
    return in.manaPct < HUNTER_VIPER_EXIT_MANA_PCT;
}

} // namespace TortoiseBots
