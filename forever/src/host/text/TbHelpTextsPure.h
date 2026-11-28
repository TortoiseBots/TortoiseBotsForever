// Core-free half of the playerbot help topics: the list formatter, the placeholder replacement and the
// `[h:code|name]` link parser. Tested standalone by forever/tools/test_help_filters_pure.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace helptexts
{

// TB PlayerbotHelpMgr::replace (PlayerbotHelpMgr.cpp:31): an empty search text is skipped, and the scan resumes after
// the replacement, so a replacement that carries the search text still terminates.
inline void ReplaceAll(std::string& text, std::string const& from, std::string const& to)
{
    if (from.empty())
        return;
    std::size_t start = 0;
    while ((start = text.find(from, start)) != std::string::npos)
    {
        text.replace(start, from.size(), to);
        start += to.size();
    }
}

// TB PlayerbotHelpMgr::makeList (PlayerbotHelpMgr.cpp:41): each part in `partFormat` with `<part>` replaced, wrapped at
// `maxLength` characters, one newline between lines and a single space between the parts of a line. A part that alone
// fills a line is kept whole (the donor makes no second cut).
inline std::string MakeList(std::vector<std::string> const& parts, std::string partFormat = "<part>",
    std::uint32_t maxLength = 254)
{
    std::string text;
    std::string line;
    for (std::string const& part : parts)
    {
        if (!line.empty() && part.size() + line.size() > maxLength)
        {
            line.pop_back();
            text += line + "\n";
            line.clear();
        }
        std::string item = partFormat;
        ReplaceAll(item, "<part>", part);
        line += item + " ";
    }
    return text + line;
}

// Replaces every `[h:code|name]` and `[c:code|name]` in `text`, the donor's order (all help links first, then command
// links). `makeLink(kind, code, name)` returns the clickable text; `kind` is 'h' or 'c'. A help link whose code has no
// colon of its own gets one plus the name (the donor's shortcut for `[h:subject|name]`). A link with no `|` before its
// `]` is left as it is, and a `[h:`/`[c:` with no `]` stops that kind's scan, exactly as the donor loop does.
template <class MakeLink>
void FormatLinks(std::string& text, MakeLink makeLink)
{
    for (char kind : { 'h', 'c' })
    {
        std::string const marker = std::string("[") + kind + ":";
        std::size_t start = 0;
        while ((start = text.find(marker, start)) != std::string::npos)
        {
            std::size_t const end = text.find(']', start);
            if (end == std::string::npos)
                break;
            std::size_t const bar = text.find('|', start);
            if (bar == std::string::npos || bar > end)
            {
                start = end;
                continue;
            }
            std::string code = text.substr(start + 3, bar - (start + 3));
            std::string const name = text.substr(bar + 1, end - (bar + 1));
            if (kind == 'h' && code.find(':') == std::string::npos)
                code += ":" + name;
            std::string const link = makeLink(kind, code, name);
            text.replace(start, end - start + 1, link);
            start += link.size();
        }
    }
}

// A topic name matches a search word anywhere in it, as the donor's FindBotText does.
inline bool NameMatches(std::string const& name, std::string const& word)
{
    return name.find(word) != std::string::npos;
}

} // namespace helptexts
} // namespace TortoiseBots
