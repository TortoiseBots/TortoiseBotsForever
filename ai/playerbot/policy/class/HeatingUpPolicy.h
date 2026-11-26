#pragma once

#include <cstdint>

// Pure decision rule for the Forever mage Heating Up proc (talent 400624, proc aura 400625; Fire and the
// Arcane preset, which buys the same fire talent).
//
// What the client says (build 70959): "Non-periodic critical strikes with Fireball, Frostfire Bolt, Fire
// Blast, and Scorch reduce the cast time of your next Pyroblast cast within $400625d by $400625s1%,
// stacking up to $400625s2 times." The SpellAuraOptions row of 400625 answers `s2` with CumulativeAura 3
// (the same field Sunder Armor stores its 5 in), so the cap is 3 stacks; one stack already shortens the
// cast. The aura is consumed by the Pyroblast and otherwise simply expires after 20 s (the live check saw
// every proc removed exactly 20 s after it applied, never consumed).
//
// Waiting for the full stack therefore spends the proc only when the crits come three inside 20 s. At the
// bots' levels a Fire mage crits about once every 20 s, so the full-stack gate alone kept the row silent.
// This rule keeps the cap and adds the other half of the talent's value: spend a partial stack just before
// the aura runs out, so a charge that would expire becomes a Pyroblast.
//
// No core includes: MageTriggers.cpp translates the aura into these plain inputs, so the rule is testable
// in tools/test_heating_up_policy.cpp without the server.

namespace ai
{
    // Forever fire talent Heating Up: the proc aura critical strikes stack (the talent itself is 400624).
    constexpr std::uint32_t HEATING_UP_PROC = 400625;

    // Spend a partial stack once the aura has this much time left. Well under the Pyroblast cast at one
    // stack, so the cast finishes (or starts) while the reduced cast time still applies.
    constexpr std::int32_t HEATING_UP_SPEND_WITHIN_MS = 3000;

    struct HeatingUpState
    {
        bool hasProc;             // the bot carries its own aura 400625
        std::uint32_t stacks;     // that aura's stack count
        std::int32_t remainingMs; // its remaining time (Aura::GetAuraDuration)
    };

    // `maxStacks` is the proc spell's CumulativeAura (StackAmount); 0 means the bot's spell store has no row
    // for it, and then any stack counts, as the row's first version decided.
    inline bool ShouldCastHeatingUpPyroblast(HeatingUpState const& state, std::uint32_t maxStacks)
    {
        if (!state.hasProc || state.stacks == 0)
            return false;
        if (maxStacks == 0)
            return true;
        if (state.stacks >= maxStacks)
            return true;
        return state.remainingMs <= HEATING_UP_SPEND_WITHIN_MS;
    }
}
