// The guild bot store the pool reset asks: the guids in `fakeClaimedBots` are guild bots.
#pragma once

#include <cstdint>
#include <set>

namespace TortoiseBots
{
inline std::set<uint32_t> fakeClaimedBots;

class ClaimLifecycle
{
public:
    static ClaimLifecycle& Instance()
    {
        static ClaimLifecycle instance;
        return instance;
    }
    bool IsClaimed(uint32_t botGuidLow) const { return fakeClaimedBots.count(botGuidLow) != 0; }
};
} // namespace TortoiseBots
