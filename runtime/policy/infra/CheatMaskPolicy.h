#pragma once

// Parser for `AiPlayerbot.BotCheats` and `AiPlayerbot.RndBotCheats` (TortoiseBots
// PlayerbotAIConfig.cpp reads both through CheatAction::GetCheatMask). The value is
// a comma-separated list of words; the empty string selects no cheat, an unknown
// word selects nothing and is reported by the caller. Words are matched exactly,
// as in the baseline name table (`BotCheatMaskName`).
//
// The bit order is BotCheatMask's (ai/playerbot/PlayerbotAIConfig.h); the slice
// definition static_asserts the two against each other so a reordered enum stops
// the build instead of silently renaming cheats. `maxMask` is the enum's sentinel
// and not a word.
//
// Core-free (standalone test: tools/test_cheat_mask_policy.cpp).

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace cheatmask
{

enum Bit : std::uint32_t
{
    kNone = 0,
    kTaxi = 1u << 0,
    kGold = 1u << 1,
    kHealth = 1u << 2,
    kMana = 1u << 3,
    kPower = 1u << 4,
    kItem = 1u << 5,
    kCooldown = 1u << 6,
    kRepair = 1u << 7,
    kMovespeed = 1u << 8,
    kAttackSpeed = 1u << 9,
    kBreath = 1u << 10,
    kQuest = 1u << 11,
};

inline constexpr char const* kWords[] = {
    "taxi", "gold", "health", "mana", "power", "item",
    "cooldown", "repair", "movespeed", "attackspeed", "breath", "quest",
};

inline constexpr std::size_t kWordCount = sizeof(kWords) / sizeof(kWords[0]);

inline std::uint32_t MaskForWord(std::string_view word)
{
    for (std::size_t i = 0; i < kWordCount; ++i)
    {
        if (word == kWords[i])
            return 1u << i;
    }
    return kNone;
}

// The words joined by commas. An unknown word is left out of the mask; when
// `unknown` is given it receives each one (empty list entries are skipped).
inline std::uint32_t ParseCheatMask(std::string_view list, std::vector<std::string>* unknown = nullptr)
{
    std::uint32_t mask = kNone;
    std::size_t start = 0;
    while (true)
    {
        std::size_t const comma = list.find(',', start);
        std::string_view const word = list.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
        if (std::uint32_t const bit = MaskForWord(word))
            mask |= bit;
        else if (!word.empty() && unknown)
            unknown->emplace_back(word);
        if (comma == std::string_view::npos)
            break;
        start = comma + 1;
    }
    return mask;
}

} // namespace cheatmask
} // namespace TortoiseBots
