#pragma once

#include <cstdint>

// How long the seller's trading lease lasts after a lift. A lifted bot posts on a later seller pass, so the
// lease has to outlive the pass that teleported it. It is bounded at both ends: below the floor the lease
// would expire before the next default pass, and above the cap a bot that never reaches the house would sit
// out every other errand for hours.

namespace ai
{

inline constexpr std::uint32_t kTradingTripLeaseMinMs = 180000;
inline constexpr std::uint32_t kTradingTripLeaseMaxMs = 600000;
inline constexpr std::uint32_t kTradingTripLeaseMarginMs = 60000;

// marketIntervalMs is the clamped seller interval.
inline std::uint32_t TradingTripLeaseMs(std::uint32_t marketIntervalMs)
{
    std::uint64_t lease = std::uint64_t(marketIntervalMs) * 2 + kTradingTripLeaseMarginMs;
    if (lease < kTradingTripLeaseMinMs)
        lease = kTradingTripLeaseMinMs;
    if (lease > kTradingTripLeaseMaxMs)
        lease = kTradingTripLeaseMaxMs;
    return std::uint32_t(lease);
}

} // namespace ai
