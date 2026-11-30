// Issue #617: the chat rules of the personal bank word (`bank`) and the guild bank word (`gbank` / `gb`), core-free so
// tools/test_bank_policy.cpp runs them with a bare g++. The world half is host/TbHostBank.cpp; the claim sits in
// host/chat/TbChatIn.cpp before the inbox push, so an answered line never reaches the engine.
//
//   whisper  `bank` / `bank ?` / `bank list`       list the personal bank
//   whisper  `bank <item link|name|id>`            deposit the named items from the bags
//   whisper  `bank -<item link|name|id>`           withdraw the named items from the bank
//   whisper  `gbank` / `gb`                        run the order's pending guild-bank work
//   party    `<BotName> bank ...` / `all bank ...`  the same words, addressed to one bot / every bot
//   party    `<BotName> gbank` / `all gbank`        the same guild-bank word
#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace TortoiseBots
{
namespace bankcmd
{

inline std::string_view Trim(std::string_view text)
{
    std::size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t'))
        ++begin;
    std::size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t'))
        --end;
    return text.substr(begin, end - begin);
}

inline bool EqualsNoCase(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
        return false;
    for (std::size_t i = 0; i < left.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(left[i])) != std::tolower(static_cast<unsigned char>(right[i])))
            return false;
    return true;
}

struct Word
{
    enum class Kind
    {
        None,
        Personal,
        Guild,
    };

    enum class Action
    {
        None,
        List,
        Deposit,
        Withdraw,
    };

    Kind kind = Kind::None;
    Action action = Action::None;
    std::string query;
};

// Reads one chat line. `party` is a party or raid line, where the bot's name or `all` may address it; a whisper names
// the bot already, so a name in front of the verb is not ours.
inline Word Parse(std::string_view text, bool party, std::string_view botName)
{
    Word out;

    auto takeVerb = [&out](std::string_view afterVerb) -> bool
    {
        std::string_view const verb = afterVerb.substr(0, afterVerb.find(' '));
        if (EqualsNoCase(verb, "gb") || EqualsNoCase(verb, "gbank"))
        {
            out.kind = Word::Kind::Guild;
            return true;
        }
        if (!EqualsNoCase(verb, "bank"))
            return false;

        out.kind = Word::Kind::Personal;
        std::string_view const argument = Trim(afterVerb.substr(verb.size()));
        if (argument.empty() || argument == "?" || EqualsNoCase(argument, "list"))
        {
            out.action = Word::Action::List;
            return true;
        }
        if (argument.front() == '-')
        {
            // `bank -<item>` withdraws. A bare `bank -` is not a bank word: the engine still sees it.
            std::string_view const query = Trim(argument.substr(1));
            if (query.empty())
            {
                out.kind = Word::Kind::None;
                return false;
            }
            out.action = Word::Action::Withdraw;
            out.query = std::string(query);
            return true;
        }
        out.action = Word::Action::Deposit;
        out.query = std::string(argument);
        return true;
    };

    std::string_view rest = Trim(text);
    if (rest.empty())
        return out;
    std::string_view const first = rest.substr(0, rest.find(' '));

    if (party)
    {
        std::string_view const afterFirst = Trim(rest.substr(first.size()));
        if (EqualsNoCase(first, "all") || EqualsNoCase(first, botName))
        {
            takeVerb(afterFirst);
            return out;
        }
    }
    takeVerb(rest);
    return out;
}

// The refusal order: authorization, then the right kind of banker, then (guild only) the guild and the pending work.
enum class Gate
{
    Ok,
    NotOwner,
    NoGuild,
    NoBanker,
    NoWork,
};

inline Gate JudgeGate(Word::Kind kind, bool ownerOrGm, bool inGuild, bool bankerInReach, bool workPending)
{
    if (!ownerOrGm)
        return Gate::NotOwner;
    if (kind == Word::Kind::Guild)
    {
        if (!inGuild)
            return Gate::NoGuild;
        if (!bankerInReach)
            return Gate::NoBanker;
        if (!workPending)
            return Gate::NoWork;
        return Gate::Ok;
    }
    if (!bankerInReach)
        return Gate::NoBanker;
    return Gate::Ok;
}

inline char const* GateWord(Gate gate)
{
    switch (gate)
    {
        case Gate::NotOwner: return "not-yours";
        case Gate::NoGuild: return "no guild";
        case Gate::NoBanker: return "no banker nearby";
        case Gate::NoWork: return "no pending bank work";
        case Gate::Ok: break;
    }
    return "";
}

// The no-banker refusal. `nearestYd` is the distance to the nearest banker the bot can see, or -1 when there is none in
// sight; naming it tells a player standing at the wrong NPC why the word refused instead of leaving them guessing.
inline std::string NoBankerWord(long nearestYd)
{
    std::string word = GateWord(Gate::NoBanker);
    if (nearestYd >= 0)
        word += " (nearest " + std::to_string(nearestYd) + " yd away)";
    return word;
}

} // namespace bankcmd
} // namespace TortoiseBots
