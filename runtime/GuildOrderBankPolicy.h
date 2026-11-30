#pragma once

// Bank-lane timing for guild orders: how long a refused tab keeps the item
// leg off an order, and how long a guild's bank count is trusted. The core
// owns the rank right and the daily slot limit; these rules only stop the same
// refused probe from running every tick. Header-only and free of core types
// on purpose: tools/test_guild_order_bank_source.cpp exercises them.
#include <cstdint>

namespace TortoiseBots
{
namespace GuildOrders
{

// A withdrawal the core refused (rank right or daily slot limit) is retried
// once after this long: long enough that a refused tab costs one probe per
// ten-minute stretch, short enough that a tab opened by the master is picked
// up without a restart.
inline constexpr uint32_t kBankLaneRetryMs = 10 * 60 * 1000;

// One bank look per guild serves every order in it for half a minute; the
// order tick asks on each pass, the count itself comes from the characters
// database.
inline constexpr uint32_t kBankCountCacheMs = 30 * 1000;

// `deniedAtMs` is the row's bankEmptyMs: the last refusal or empty look. 0
// means a row loaded from before the stamp existed, so one probe is due.
inline bool BankLaneBlocked(bool denied, uint32_t nowMs, uint32_t deniedAtMs)
{
    if (!denied)
        return false;
    return deniedAtMs != 0 && nowMs - deniedAtMs < kBankLaneRetryMs;
}

inline bool BankCountFresh(uint32_t nowMs, uint32_t readMs)
{
    return readMs != 0 && nowMs - readMs < kBankCountCacheMs;
}

} // namespace GuildOrders
} // namespace TortoiseBots
