// Core-free half of the bot text table: the row shape, the random pick, the locale fallback and TB's
// placeholder rules. Tested standalone by forever/tools/test_bot_texts_pure.cpp, so no core header may come in here.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace bottexts
{

// One `ai_playerbot_texts` row: the English text and the eight locale cells (`text_loc1`..`text_loc8` are the cells of
// LocaleConstant 1..8; the other entries of loc stay empty). A table row is one variant of a name, so a name has a list.
struct Entry
{
    std::string text;
    std::array<std::string, 12> loc;
};

// The loaded table: name -> its variants, in seed id order.
using Table = std::map<std::string, std::vector<Entry>>;

// TB's pick (PlayerbotTextMgr.cpp:65): one variant at random, the English text when no locale has priority (-1) or the
// locale's cell is empty.
inline std::string Pick(std::vector<Entry> const& list, std::uint32_t rnd, std::int32_t locale)
{
    if (list.empty())
        return std::string();
    Entry const& entry = list[rnd % list.size()];
    if (locale >= 0 && static_cast<std::size_t>(locale) < entry.loc.size() && !entry.loc[static_cast<std::size_t>(locale)].empty())
        return entry.loc[static_cast<std::size_t>(locale)];
    return entry.text;
}

// TB's ReplaceAll (PlayerbotTextMgr.cpp:23): an empty search text is skipped, and the scan resumes after the replacement,
// so a replacement that carries the search text ("x" -> "yx") still terminates.
inline void ReplaceAll(std::string& str, std::string const& from, std::string const& to)
{
    if (from.empty())
        return;
    std::size_t start = 0;
    while ((start = str.find(from, start)) != std::string::npos)
    {
        str.replace(start, from.size(), to);
        start += to.size();
    }
}

inline void ReplacePlaceholders(std::string& text, std::map<std::string, std::string> const& placeholders)
{
    for (auto const& placeholder : placeholders)
        ReplaceAll(text, placeholder.first, placeholder.second);
}

// A server that ran the donor seed already holds its own spellings: the French quest cells say `%quête`, and the legacy
// `use_command` row says `<target>` for the item slot. The engine fills `%quest` and `%target`, so rewrite both on load
// or the player sees the raw placeholder. The taunt rows' literal `<target>` is not one of the slots this table fills.
inline void NormalizeEntry(std::string const& name, Entry& entry)
{
    auto normalize = [&name](std::string& cell)
    {
        ReplaceAll(cell, "%quête", "%quest");
        if (name == "use_command")
            ReplaceAll(cell, "<target>", "%target");
    };
    normalize(entry.text);
    for (std::string& cell : entry.loc)
        normalize(cell);
}

// With bot texts enabled, quest-accept confirmations whisper the requester privately instead of announcing to party/raid;
// with the switch off, keep isPrivate=false so the disabled transcript stays unchanged.
inline bool QuestAcceptIsPrivate(bool success, bool botTextsEnabled)
{
    return success && botTextsEnabled;
}

// The one-argument lookup: off or no row answers the empty text (as the stand-in did, and as TB does with no rows).
inline std::string GetBotText(Table const& table, bool enabled, std::string const& name, std::uint32_t rnd, std::int32_t locale = -1)
{
    if (!enabled)
        return std::string();
    auto const it = table.find(name);
    if (it == table.end())
        return std::string();
    return Pick(it->second, rnd, locale);
}

// The placeholder form (TB GetBotText(name, placeholders)): with the switch on a missing row falls back to the name itself,
// then every placeholder is replaced. That fallback is how the engine passes a literal line as its own key
// (ItemUsageValue.cpp). With the switch off it answers the empty text, like the one-argument form: the name is an internal
// key there, and a reply made of it would print that key to the player instead of saying nothing.
inline std::string GetBotText(Table const& table, bool enabled, std::string const& name,
    std::map<std::string, std::string> const& placeholders, std::uint32_t rnd, std::int32_t locale = -1)
{
    if (!enabled)
        return std::string();
    std::string text = GetBotText(table, enabled, name, rnd, locale);
    if (text.empty())
        text = name;
    ReplacePlaceholders(text, placeholders);
    return text;
}

} // namespace bottexts
} // namespace TortoiseBots
