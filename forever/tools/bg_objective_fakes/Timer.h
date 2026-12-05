#pragma once

#include <cstdint>

namespace bgtest
{
inline uint32_t nowMs = 1000;
}

inline uint32_t getMSTime() { return bgtest::nowMs; }

inline uint32_t getMSTimeDiff(uint32_t oldMSTime, uint32_t newMSTime)
{
    return newMSTime >= oldMSTime ? newMSTime - oldMSTime : 0xFFFFFFFFu - oldMSTime + newMSTime + 1;
}
