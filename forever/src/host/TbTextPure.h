#pragma once

// Core-free lookup, fallback and placeholder rules for bot whispers (#43).
// Tested standalone by forever/tools/test_text_pure.cpp.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace tbtext
{

struct TextRow
{
    char const* key;
    char const* cell[12];
};

inline int FallbackLocale(uint8_t locale)
{
    if (locale == 7)
        return 6;
    if (locale == 5)
        return 4;
    return -1;
}

inline std::string_view Pick(TextRow const& row, uint8_t locale)
{
    if (locale < 12 && locale != 9 && row.cell[locale] && row.cell[locale][0] != '\0')
        return std::string_view(row.cell[locale]);
    int const fb = FallbackLocale(locale);
    if (fb >= 0 && fb < 12 && fb != 9 && row.cell[fb] && row.cell[fb][0] != '\0')
        return std::string_view(row.cell[fb]);
    return row.cell[0] ? std::string_view(row.cell[0]) : std::string_view();
}

inline std::string Fill(std::string_view text, std::vector<std::string> const& args)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '{' && i + 2 < text.size() && text[i + 1] >= '1' && text[i + 1] <= '9' && text[i + 2] == '}')
        {
            std::size_t const idx = static_cast<std::size_t>(text[i + 1] - '1');
            if (idx < args.size())
            {
                out.append(args[idx]);
                i += 2;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

inline TextRow const* Find(TextRow const* rows, std::size_t count, std::string_view key)
{
    if (!rows || key.empty())
        return nullptr;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (rows[i].key && std::string_view(rows[i].key) == key)
            return &rows[i];
    }
    return nullptr;
}

inline char const* LocaleTag(uint8_t locale)
{
    static constexpr char const* kTags[12] = {
        "enUS", "koKR", "frFR", "deDE", "zhCN", "zhTW",
        "esES", "esMX", "ruRU", "none", "ptBR", "itIT",
    };
    return locale < 12 ? kTags[locale] : "enUS";
}

} // namespace tbtext
} // namespace TortoiseBots
