#pragma once

// Core-free rules of the bot /say lines (TBF #335): the say rows the strategy may fire, the catalog keys each row picks
// from, and the repeat window. The host part (host/TbBotSay.cpp) turns the key into text and the engine action sends it.
// Tested standalone by forever/tools/test_bot_say_pure.cpp.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace TortoiseBots
{
namespace botsay
{
namespace pure
{

enum class SayKind : std::uint8_t
{
    CriticalHealth = 0,
    LowHealth,
    LowMana,
    Aoe,
    LowAmmo,
    NoAmmo,
    Count,
};

inline constexpr std::size_t kSayKindCount = static_cast<std::size_t>(SayKind::Count);

// One bot speaks at most once in this many seconds across all say rows; the trigger still fires every turn under it.
inline constexpr std::int64_t kRepeatSeconds = 30;

inline constexpr char const* kCriticalHealthLines[] = {
    "tb_say_critical_health_1",
    "tb_say_critical_health_2",
    "tb_say_critical_health_3",
};
inline constexpr char const* kLowHealthLines[] = {
    "tb_say_low_health_1",
    "tb_say_low_health_2",
    "tb_say_low_health_3",
};
inline constexpr char const* kLowManaLines[] = {
    "tb_say_low_mana_1",
    "tb_say_low_mana_2",
    "tb_say_low_mana_3",
};
inline constexpr char const* kAoeLines[] = {
    "tb_say_aoe_1",
    "tb_say_aoe_2",
    "tb_say_aoe_3",
};
inline constexpr char const* kLowAmmoLines[] = {
    "tb_say_low_ammo_1",
    "tb_say_low_ammo_2",
    "tb_say_low_ammo_3",
};
inline constexpr char const* kNoAmmoLines[] = {
    "tb_say_no_ammo_1",
    "tb_say_no_ammo_2",
    "tb_say_no_ammo_3",
};

struct KindLines
{
    SayKind kind;
    char const* qualifier;   // the NextAction qualifier, after "say::"
    char const* const* lines;
    std::size_t count;
};

inline constexpr KindLines kKinds[] = {
    { SayKind::CriticalHealth, "critical health", kCriticalHealthLines, sizeof(kCriticalHealthLines) / sizeof(kCriticalHealthLines[0]) },
    { SayKind::LowHealth, "low health", kLowHealthLines, sizeof(kLowHealthLines) / sizeof(kLowHealthLines[0]) },
    { SayKind::LowMana, "low mana", kLowManaLines, sizeof(kLowManaLines) / sizeof(kLowManaLines[0]) },
    { SayKind::Aoe, "aoe", kAoeLines, sizeof(kAoeLines) / sizeof(kAoeLines[0]) },
    { SayKind::LowAmmo, "low ammo", kLowAmmoLines, sizeof(kLowAmmoLines) / sizeof(kLowAmmoLines[0]) },
    { SayKind::NoAmmo, "no ammo", kNoAmmoLines, sizeof(kNoAmmoLines) / sizeof(kNoAmmoLines[0]) },
};

inline KindLines const* FindKind(std::string_view qualifier)
{
    if (qualifier.empty())
        return nullptr;
    for (KindLines const& row : kKinds)
        if (qualifier == row.qualifier)
            return &row;
    return nullptr;
}

// A random pick may be any value: it wraps inside the row rather than reading past it.
inline char const* PickLine(KindLines const& row, std::uint32_t pick)
{
    if (!row.lines || row.count == 0)
        return "";
    return row.lines[pick % row.count];
}

// `lastSaid` is when the bot last spoke any say row, not when it may next speak. A negative stamp means never.
inline bool MaySay(std::int64_t lastSaid, std::int64_t now, std::int64_t repeatSeconds = kRepeatSeconds)
{
    return lastSaid < 0 || now - lastSaid >= repeatSeconds;
}

} // namespace pure
} // namespace botsay
} // namespace TortoiseBots
