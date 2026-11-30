#pragma once
#include "ItemTemplate.h"

#include <cstdint>
#include <string>

namespace ai
{

// The bank word's item link: the real helper prints the client's chat link; the test only reads the name and count.
class ChatHelper
{
public:
    static std::string formatItem(ItemTemplate const* proto, int32_t count = -1, uint32_t /*duration*/ = 0)
    {
        if (!proto)
            return "?";
        std::string out = "[" + proto->name + "]";
        if (count > 1)
            out += "x" + std::to_string(count);
        return out;
    }
};

} // namespace ai
