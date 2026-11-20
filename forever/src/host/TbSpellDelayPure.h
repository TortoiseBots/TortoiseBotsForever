// S2: how much a pushback the core reported on the bot's own cast bar (SMSG_SPELL_DELAYED) adds to the engine's wait. Core-free, so a unit
// test proves it (forever/tools/test_spell_delay.cpp); TbEngineBrain::DeliverCastResult asks it before it lengthens the wait.
#pragma once

#include <cstdint>

namespace TortoiseBots
{
namespace sd
{
// The legacy packet case (PlayerbotAIPackets.cpp:202-217) added the reported delay to the engine's internal update when it was at most
// 1000 ms and ignored anything above; 0 adds nothing. A negative or out-of-range value adds nothing too: an unknown delay never shortens
// the wait the engine keeps for a cast bar, and the bar itself keeps its core length either way.
inline uint32_t PushbackExtraMs(int64_t delayMs)
{
    return delayMs >= 1 && delayMs <= 1000 ? uint32_t(delayMs) : 0U;
}
}
}
