#pragma once

// Core-free rules of the optional idle chat (TBF #335): the suggestion rows and the role-play lines the Turtle build
// kept in EmoteStrategy/RpgStrategy. The host part (host/TbBotChat.cpp) turns a key into text; the actions pick a row.
// Tested standalone by forever/tools/test_bot_chat_pure.cpp.
//
// The Turtle suggestion action posted to city, trade and general channels through BroadcastHelper and its text tables;
// those are gone. This build says the same rows in /say from a small checked-in catalog, so the rows stay local and a
// server switch (TortoiseBots.Chat.Suggest, TortoiseBots.Chat.Rpg; both off) gates them.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace TortoiseBots
{
namespace botchat
{
namespace pure
{

// One bot suggests or chats at most once in this many seconds across its rows. The "often" trigger still fires every five
// seconds; the actions do the spacing.
inline constexpr std::int64_t kSuggestRepeatSeconds = 300;
inline constexpr std::int64_t kRpgRepeatSeconds = 300;

enum class SuggestKind : std::uint8_t
{
    Instance = 0,
    Quest,
    Something,
    Sell,
    Count,
};

inline constexpr char const* kInstanceLines[] = {
    "tb_suggest_instance_1",
    "tb_suggest_instance_2",
    "tb_suggest_instance_3",
    "tb_suggest_instance_4",
};
inline constexpr char const* kQuestLines[] = {
    "tb_suggest_quest_1",
    "tb_suggest_quest_2",
    "tb_suggest_quest_3",
};
inline constexpr char const* kSomethingLines[] = {
    "tb_suggest_something_1",
    "tb_suggest_something_2",
    "tb_suggest_something_3",
};
inline constexpr char const* kSellLines[] = {
    "tb_suggest_sell_1",
    "tb_suggest_sell_2",
    "tb_suggest_sell_3",
};

struct LineRow
{
    SuggestKind kind;
    char const* qualifier;   // the row name the action asks for
    char const* const* lines;
    std::size_t count;
};

inline constexpr LineRow kSuggestRows[] = {
    { SuggestKind::Instance, "instance", kInstanceLines, sizeof(kInstanceLines) / sizeof(kInstanceLines[0]) },
    { SuggestKind::Quest, "quest", kQuestLines, sizeof(kQuestLines) / sizeof(kQuestLines[0]) },
    { SuggestKind::Something, "something", kSomethingLines, sizeof(kSomethingLines) / sizeof(kSomethingLines[0]) },
    { SuggestKind::Sell, "sell", kSellLines, sizeof(kSellLines) / sizeof(kSellLines[0]) },
};

inline LineRow const* FindSuggestRow(std::string_view qualifier)
{
    if (qualifier.empty())
        return nullptr;
    for (LineRow const& row : kSuggestRows)
        if (qualifier == row.qualifier)
            return &row;
    return nullptr;
}

// A random pick may be any value: it wraps inside the row rather than reading past it.
inline char const* PickLine(LineRow const& row, std::uint32_t pick)
{
    if (!row.lines || row.count == 0)
        return "";
    return row.lines[pick % row.count];
}

// The Turtle instance suggestion list, level-gated the same way. A level below every entry has no instance to name.
struct DungeonLevel
{
    char const* name;
    std::uint8_t minLevel;
};

inline constexpr DungeonLevel kDungeons[] = {
    { "Ragefire Chasm", 15 },
    { "The Deadmines", 18 },
    { "Wailing Caverns", 18 },
    { "Shadowfang Keep", 25 },
    { "Blackfathom Deeps", 20 },
    { "The Stockade", 20 },
    { "Gnomeregan", 35 },
    { "Razorfen Kraul", 35 },
    { "Maraudon", 50 },
    { "Scarlet Monastery", 40 },
    { "Uldaman", 45 },
    { "Dire Maul", 58 },
    { "Scholomance", 59 },
    { "Razorfen Downs", 40 },
    { "Stratholme", 59 },
    { "Zul'Farrak", 45 },
    { "Blackrock Depths", 55 },
    { "Temple of Atal'Hakkar", 55 },
    { "Lower Blackrock Spire", 57 },
};

// `pick` indexes the level-appropriate entries, not the whole list, so a pick cannot name an instance the bot cannot enter.
inline char const* DungeonFor(std::uint8_t level, std::uint32_t pick)
{
    std::size_t allowed = 0;
    for (DungeonLevel const& dungeon : kDungeons)
        if (level >= dungeon.minLevel)
            ++allowed;
    if (!allowed)
        return "";

    std::size_t index = pick % allowed;
    for (DungeonLevel const& dungeon : kDungeons)
    {
        if (level < dungeon.minLevel)
            continue;
        if (index == 0)
            return dungeon.name;
        --index;
    }
    return "";
}

// `lastSaid` is when the bot last spoke this row group, not when it may next speak. A negative stamp means never.
inline bool MaySay(std::int64_t lastSaid, std::int64_t now, std::int64_t repeatSeconds = kSuggestRepeatSeconds)
{
    return lastSaid < 0 || now - lastSaid >= repeatSeconds;
}

inline constexpr char const* kRpgLines[] = {
    "tb_rpg_chat_1",
    "tb_rpg_chat_2",
    "tb_rpg_chat_3",
    "tb_rpg_chat_4",
    "tb_rpg_chat_5",
    "tb_rpg_chat_6",
};

inline char const* RpgLine(std::uint32_t pick)
{
    return kRpgLines[pick % (sizeof(kRpgLines) / sizeof(kRpgLines[0]))];
}

} // namespace pure
} // namespace botchat
} // namespace TortoiseBots
