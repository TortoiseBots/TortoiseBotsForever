// Core-free half of the chat filter chain: the `@...` strip, the level/gear/group range parser, the gear tier bands
// and the item-link tail. Tested standalone by forever/tools/test_help_filters_pure.cpp.
#pragma once

#include "playerbot/ChatLinkScan.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace chatfilter
{

// TB ChatFilter::Filter (ChatFilter.cpp:11): a line without `@` is the line; otherwise the filter text and the space
// after it are removed. An empty filter removes the first word (the `@...` one). With no space the donor returns the
// line unchanged (its substr starts at 0), and so does this.
inline std::string Strip(std::string const& message, std::string const& filter)
{
    if (message.find('@') == std::string::npos)
        return message;
    if (filter.empty())
    {
        std::size_t const space = message.find(' ');
        return space == std::string::npos ? message : message.substr(space + 1);
    }
    std::size_t const at = message.find(filter);
    if (at == std::string::npos)
        return message;
    std::size_t const space = at + filter.size();
    return space < message.size() && message[space] == ' ' ? message.substr(space + 1) : message;
}

inline bool StartsWith(std::string const& message, std::string const& word)
{
    return message.rfind(word, 0) == 0;
}

// The text between `marker` and the first space after it (the whole rest when there is no space).
inline std::string ValueAfter(std::string const& message, std::string const& marker)
{
    if (!StartsWith(message, marker))
        return std::string();
    std::string const rest = message.substr(marker.size());
    std::size_t const space = rest.find(' ');
    return space == std::string::npos ? rest : rest.substr(0, space);
}

struct Range
{
    std::uint32_t from = 0;
    std::uint32_t to = 0;
    bool ok = false;
};

// `N` or `N-M`, the form the level, gear and group filters take (`@60`, `@10-20`, `@tier2-3`, `@group4-6`). A value
// that does not start with a number is no filter for that subject, so `@warrior` reaches the class filter next.
inline Range ParseRange(std::string const& value)
{
    Range range;
    std::size_t const dash = value.find('-');
    std::uint32_t from = 0;
    std::uint32_t to = 0;
    if (dash == std::string::npos)
    {
        if (!ai::chatlink::ParseUnsigned(value, from))
            return range;
        to = from;
    }
    else if (!ai::chatlink::ParseUnsigned(value.substr(0, dash), from) ||
        !ai::chatlink::ParseUnsigned(value.substr(dash + 1), to))
    {
        return range;
    }
    range.ok = true;
    range.from = from;
    range.to = to;
    return range;
}

inline bool InRange(std::uint32_t value, Range const& range)
{
    return range.ok && value >= range.from && value <= range.to;
}

// TB GearChatFilter (ChatFilter.cpp:299): the gear score bands of the donor server, in their order. The 232-245 band
// overlaps the 225-232 one; the donor's if/else chain gives 232 to tier 8.
inline std::uint32_t GearTier(std::uint32_t gearScore)
{
    if (gearScore > 60 && gearScore < 70)
        return 1;
    if (gearScore >= 71 && gearScore <= 76)
        return 2;
    if (gearScore >= 77 && gearScore <= 99)
        return 3;
    if (gearScore >= 120 && gearScore <= 132)
        return 4;
    if (gearScore >= 133 && gearScore <= 145)
        return 5;
    if (gearScore >= 146 && gearScore <= 154)
        return 6;
    if (gearScore >= 200 && gearScore <= 213)
        return 7;
    if (gearScore >= 225 && gearScore <= 232)
        return 8;
    if (gearScore >= 232 && gearScore <= 245)
        return 9;
    if (gearScore >= 251 && gearScore <= 277)
        return 10;
    return 0;
}

// The tail after the first `|r ` of an item or quest link: the command the filter passes on ("follow"). False when
// the text carries no link ending.
inline bool AfterLink(std::string const& message, std::string& rest)
{
    std::size_t const end = message.find("|r ");
    if (end == std::string::npos)
        return false;
    rest = message.substr(end + 3);
    return true;
}

// The quest id a `@quest=` value names in front of the command ("123 follow" -> 123). False for anything that is not
// a plain number.
inline bool QuestNumber(std::string const& value, std::uint32_t& out)
{
    std::size_t const space = value.find(' ');
    std::string const token = space == std::string::npos ? value : value.substr(0, space);
    return ai::chatlink::ParseUnsigned(token, out);
}

} // namespace chatfilter
} // namespace TortoiseBots
