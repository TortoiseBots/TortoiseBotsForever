// The chat link scan both the bot brain and the ForeverCore pure parser read item links with: core-free (standard headers only), so
// forever/tools/test_chat_link.cpp proves the same code the world thread runs, and one rule means `items=` and `quals=` cannot disagree.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ai
{
namespace chatlink
{
namespace detail
{
inline bool IsDigit(char c) { return c >= '0' && c <= '9'; }
}

// One numeric qualifier field: 1-9 digits as a value, else 0. Never throws; a longer run is not a field this port reads (and cannot
// overflow the 32-bit id space), and a field with anything but digits is no number.
inline std::uint32_t FieldValue(std::string_view field)
{
    if (field.empty() || field.size() > 9)
        return 0;
    std::uint32_t value = 0;
    for (char c : field)
    {
        if (!detail::IsDigit(c))
            return 0;
        value = value * 10 + (c - '0');
    }
    return value;
}

// The id and qualifier of every `Hitem:` link in the order written: the qualifier is the text between `Hitem:` and the next '|'.
// An unterminated link has no qualifier and ends the scan; a link whose id field is not a 1-9 digit number is not an item.
struct ItemLink
{
    std::uint32_t id;
    std::string qualifier;
};

inline std::vector<ItemLink> ItemLinks(std::string_view text)
{
    std::vector<ItemLink> links;
    std::size_t pos = 0;
    while ((pos = text.find("Hitem:", pos)) != std::string_view::npos)
    {
        std::size_t const begin = pos + 6;
        std::size_t const end = text.find('|', begin);
        if (end == std::string_view::npos)
            break;
        std::size_t const colon = text.find(':', begin);
        std::size_t const idEnd = (colon == std::string_view::npos || colon > end) ? end : colon;
        std::uint32_t const id = FieldValue(text.substr(begin, idEnd - begin));
        if (id)
            links.push_back(ItemLink{id, std::string(text.substr(begin, end - begin))});
        pos = end;
    }
    return links;
}
}
}
