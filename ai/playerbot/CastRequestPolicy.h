#pragma once

#include <cstdint>
#include <string>

// Word forms of a `cast` request, shared by the action that runs one
// (ai/playerbot/strategy/actions/CastCustomSpellAction.cpp) and the two
// `.bot service` call sites that send one. No world state: plain strings in,
// plain values out, so it is tested standalone (tools/test_cast_request_policy.cpp).

namespace ai
{
namespace castreq
{

inline bool AllDigits(std::string const& word)
{
    if (word.empty())
        return false;
    for (char c : word)
        if (c < '0' || c > '9')
            return false;
    return true;
}

// The spell part of a cast parameter. The word itself when it is a name
// ("conjure water"); the trailing decimal id when a formatted target stands in
// front of it ("<target link> 7266"), which is how the engine's own callers
// write it. A trailing number with no target link is part of the word, so a
// cast count can never be mistaken for a spell id.
inline std::string SpellWord(std::string const& param)
{
    std::size_t const begin = param.find_first_not_of(" \t");
    if (begin == std::string::npos)
        return {};
    std::size_t const end = param.find_last_not_of(" \t");
    std::string const trimmed = param.substr(begin, end - begin + 1);
    std::size_t const sep = trimmed.find_last_of(" \t");
    if (sep != std::string::npos &&
        (trimmed.find('|') != std::string::npos || trimmed.find('[') != std::string::npos))
    {
        std::string const last = trimmed.substr(sep + 1);
        if (AllDigits(last))
            return last;
    }
    return trimmed;
}

// The decimal spell id `word` names, 0 for anything else. Spell ids fit in
// nine digits; a longer word is not an id.
inline std::uint32_t SpellIdWord(std::string const& word)
{
    if (word.empty() || word.size() > 9 || !AllDigits(word))
        return 0;
    std::uint32_t value = 0;
    for (char c : word)
        value = value * 10 + static_cast<std::uint32_t>(c - '0');
    return value;
}

// True for the sources of the two `.bot service` casts: those always land on
// the bot itself, while a whisper `cast` follows the caller's target.
inline bool CastsOnSelf(std::string const& source)
{
    return source == "service portal" || source == "service conjure";
}

} // namespace castreq
} // namespace ai
