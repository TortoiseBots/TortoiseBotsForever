#pragma once

// "Has reagents for": how many casts of one spell a bot's bags pay for. The
// answer is the smallest floor(held / needed) over the spell's reagents, zero
// as soon as one reagent is short, and unlimited when nothing limits the cast
// (the spell needs no reagent, or the item cheat is on). Callers compare it
// with zero; the count is kept as the cast semantic instead of a bool.
// Core-free so tools/test_reagent_count_policy.cpp checks it standalone.

#include <cstddef>
#include <cstdint>

namespace TortoiseBots
{
namespace ReagentCount
{

// The answer for a cast no reagent limits. It matches the legacy value's
// sentinel, far above any recipe a bot can afford from its bags.
constexpr std::uint32_t kUnlimitedCasts = 9999;

struct ReagentStock
{
    std::uint32_t needed = 0;
    std::uint32_t held = 0;
};

// Casts one reagent stock pays for on its own; a zero need limits nothing.
inline std::uint32_t CastsForStock(ReagentStock const& stock)
{
    if (stock.needed == 0)
        return kUnlimitedCasts;
    if (stock.held < stock.needed)
        return 0;
    return stock.held / stock.needed;
}

inline std::uint32_t AffordableCasts(ReagentStock const* stocks, std::size_t count)
{
    std::uint32_t casts = kUnlimitedCasts;
    for (std::size_t i = 0; i < count; ++i)
    {
        std::uint32_t const limited = CastsForStock(stocks[i]);
        if (limited == 0)
            return 0;
        if (limited < casts)
            casts = limited;
    }
    return casts;
}

inline std::uint32_t AffordableCasts(bool itemCheat, ReagentStock const* stocks, std::size_t count)
{
    return itemCheat ? kUnlimitedCasts : AffordableCasts(stocks, count);
}

} // namespace ReagentCount
} // namespace TortoiseBots
