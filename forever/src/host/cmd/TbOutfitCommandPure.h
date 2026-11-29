// The pure half of the `outfit` whisper word (TBF #623): what the words after `outfit` ask for. No core header,
// no legacy type; tested standalone by tools/test_outfit_command.cpp
// (g++ -std=c++17 -I. tools/test_outfit_command.cpp).
//
// The item ids themselves are not parsed here: the action keeps the existing PlayerbotAI outfit parsing
// (InventoryParseOutfitName / InventoryParseOutfitItems, the stored `name=id,id` form) and ChatHelper::parseItems
// for links and item names, so a saved set stays the same record it is today.
#pragma once

#include <cstddef>
#include <string>

namespace TortoiseBots
{
namespace outfit
{
enum class Verb : unsigned char
{
    Usage,
    List,
    Save,     // the stored `name=id,id` form: save the set as given
    Equip,    // a bare name, or `name equip`
    Replace,  // `name replace`: unequip everything first
    Reset,    // `name reset`: forget the set
    Update,   // `name update`: snapshot the worn items into the set
    Add,      // `name <item links>`
    Remove    // `name -<item links>`
};

struct Command
{
    Verb verb = Verb::Usage;
    std::string name;
    std::string items; // the text the action hands to ChatHelper::parseItems / InventoryParseOutfitItems
};

inline std::string Trim(std::string const& text)
{
    std::size_t begin = text.find_first_not_of(" \t");
    if (begin == std::string::npos)
        return std::string();
    std::size_t end = text.find_last_not_of(" \t");
    return text.substr(begin, end - begin + 1);
}

// `?`/`list` list the sets; a bare name wears the set (its first form in the whisper docs); a name followed by a
// verb or item links saves, removes or edits it. A `name=...` line is the stored form and saves directly, as the
// legacy word did.
inline Command Parse(std::string const& param)
{
    std::string text = Trim(param);
    if (text.empty())
        return Command();

    if (text == "?" || text == "list")
        return Command{ Verb::List, std::string(), std::string() };

    std::size_t const space = text.find(' ');
    std::size_t const equals = text.find('=');
    if (equals != std::string::npos && (space == std::string::npos || equals < space))
    {
        std::string name = Trim(text.substr(0, equals));
        if (name.empty())
            return Command(); // "=10001,10002" names no set
        return Command{ Verb::Save, name, Trim(text.substr(equals + 1)) };
    }

    if (space == std::string::npos)
        return Command{ Verb::Equip, text, std::string() };

    std::string name = text.substr(0, space);
    std::string rest = Trim(text.substr(space + 1));
    if (rest.empty() || rest == "equip")
        return Command{ Verb::Equip, name, std::string() };
    if (rest == "replace")
        return Command{ Verb::Replace, name, std::string() };
    if (rest == "reset")
        return Command{ Verb::Reset, name, std::string() };
    if (rest == "update")
        return Command{ Verb::Update, name, std::string() };
    if (rest[0] == '=')
        return Command{ Verb::Save, name, Trim(rest.substr(1)) };
    if (rest[0] == '-')
        return Command{ Verb::Remove, name, Trim(rest.substr(1)) };
    return Command{ Verb::Add, name, rest };
}
}
}
