#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// The decision layer of the `keep` whisper word, kept free of core and engine
// headers so tools/test_keep_item_policy.cpp compiles it alone. The word names
// the pin first (`keep need <item>`) or only the item (`keep <item>`, which
// pins it kept); `?` lists what is pinned and `none` clears a pin.
//
// The pin numbers are the stored ForceItemUsage values (ItemUsageValue.h);
// KeepItemAction.cpp static_asserts that they still match.

namespace ai
{
namespace keepitem
{

enum class Pin : std::uint8_t
{
    None = 0,   // no pin: normal sell, equip and roll rules apply
    Keep = 1,   // never sell or destroy it
    Equip = 2,  // always wear it over another piece
    Greed = 3,  // roll greed on it
    Need = 4,   // roll need on it
    Bag = 5,    // leave it in the bags, never equip it
};

struct Command
{
    bool ok = false;            // false only for a bare `keep`, which answers with the usage line
    bool list = false;          // `?`: report the pin of each named item, or of every pinned item
    Pin pin = Pin::None;        // the policy to set (None clears the pin)
    std::string query;          // item link, item name, or bag/bank search
};

struct ParsedPin
{
    bool ok = false;
    Pin pin = Pin::None;
};

inline std::string_view Trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
        text.remove_suffix(1);
    return text;
}

// The six policy words, matched exactly (chat words are case-sensitive here, as every other whisper word is).
inline ParsedPin PolicyOfWord(std::string_view word)
{
    ParsedPin parsed;
    if (word == "none")
        parsed = { true, Pin::None };
    else if (word == "keep")
        parsed = { true, Pin::Keep };
    else if (word == "equip")
        parsed = { true, Pin::Equip };
    else if (word == "greed")
        parsed = { true, Pin::Greed };
    else if (word == "need")
        parsed = { true, Pin::Need };
    else if (word == "bag")
        parsed = { true, Pin::Bag };
    return parsed;
}

inline Command Parse(std::string const& text)
{
    Command command;
    std::string_view const whole = Trim(text);
    if (whole.empty())
        return command;   // bare `keep`: usage

    std::string_view const word = whole.substr(0, whole.find_first_of(" \t"));
    std::string_view tail;
    if (whole.size() > word.size())
        tail = Trim(whole.substr(word.size() + 1));

    if (word == "?")
    {
        command.ok = true;
        command.list = true;
        command.query = std::string(tail);
        return command;
    }
    ParsedPin const policy = PolicyOfWord(word);
    if (policy.ok)
    {
        // A policy word needs an item to act on: `keep` and `keep equip` answer with the usage line.
        if (tail.empty())
            return command;
        command.ok = true;
        command.pin = policy.pin;
        command.query = std::string(tail);
        return command;
    }

    command.ok = true;

    // No policy word: the whole text names the item, and keeping it is the default.
    command.pin = Pin::Keep;
    command.query = std::string(whole);
    return command;
}

// The words a `?` answer prints for a pin, TB's keepName table.
inline char const* Label(Pin pin)
{
    switch (pin)
    {
        case Pin::None: return "do not keep";
        case Pin::Keep: return "keep";
        case Pin::Equip: return "equip";
        case Pin::Greed: return "buy or greed";
        case Pin::Need: return "buy or need";
        case Pin::Bag: return "keep in bag";
    }
    return "do not keep";
}

// The pin a stored ForceItemUsage value stands for; an out-of-range byte means no pin.
inline Pin PinOfValue(std::uint8_t value)
{
    switch (value)
    {
        case 1: return Pin::Keep;
        case 2: return Pin::Equip;
        case 3: return Pin::Greed;
        case 4: return Pin::Need;
        case 5: return Pin::Bag;
    }
    return Pin::None;
}

// The item id in a saved value name ("force item usage::123"), or 0 when the name is not a pin.
inline std::uint32_t PinnedItemId(std::string_view storedName)
{
    constexpr std::string_view prefix = "force item usage::";
    if (storedName.size() <= prefix.size() || storedName.compare(0, prefix.size(), prefix) != 0)
        return 0;

    std::uint64_t id = 0;
    for (char c : storedName.substr(prefix.size()))
    {
        if (c < '0' || c > '9')
            return 0;
        id = id * 10 + std::uint64_t(c - '0');
        if (id > 0xFFFFFFFFull)
            return 0;
    }
    return static_cast<std::uint32_t>(id);
}

}  // namespace keepitem
}  // namespace ai
