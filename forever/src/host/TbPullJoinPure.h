// The wait a commanded pull or pullback puts on the held party before the
// damage dealers join. Pull and pullback each have their own configured
// default (AiPlayerbot.PullDpsJoinDelay, AiPlayerbot.PullBackDpsJoinDelay);
// an order that names its own seconds wins over both.
//
// No core includes; tools/test_pull_join_delay.cpp drives it directly.
#pragma once

#include "ai/playerbot/PullOpeningPolicy.h"

#include <cstdint>

namespace TortoiseBots
{
namespace h3
{
struct PullJoinDefaults
{
    std::uint32_t pull;      // AiPlayerbot.PullDpsJoinDelay
    std::uint32_t pullback;  // AiPlayerbot.PullBackDpsJoinDelay
};

inline std::uint32_t PullJoinSeconds(bool pullback, PullJoinDefaults const& defaults, ai::PullOrderOption const& option)
{
    if (option.hasSeconds)
        return option.seconds;
    return pullback ? defaults.pullback : defaults.pull;
}
} // namespace h3
} // namespace TortoiseBots
