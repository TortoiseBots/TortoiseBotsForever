// The player .bot verbs beside the player entry (TBF #301 part B) without the core: the formation and
// strategy argument shapes TB accepts, and the one reply shape the action executor's TBM lines fold into
// the `.bot` chat convention. No core header and no legacy type; tested standalone by
// tools/test_player_ops_policy.cpp. The live half is host/player/TbPlayerOps.cpp.
#pragma once

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace playerops
{
inline std::string Lower(std::string_view word)
{
    std::string out;
    out.reserve(word.size());
    for (char c : word)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

inline std::string Trim(std::string_view text)
{
    std::size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t'))
        ++begin;
    std::size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t'))
        --end;
    return std::string(text.substr(begin, end - begin));
}

inline std::vector<std::string> Words(std::string_view text)
{
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < text.size())
    {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t'))
            ++pos;
        std::size_t const start = pos;
        while (pos < text.size() && text[pos] != ' ' && text[pos] != '\t')
            ++pos;
        if (pos > start)
            out.push_back(std::string(text.substr(start, pos - start)));
    }
    return out;
}

// ---- formation ----

// TB's public formation words (commands/Party.cpp IsPublicFormation); the engine also takes `reset` and a
// free name for its custom formations, which are not player words.
inline bool IsPublicFormation(std::string_view word)
{
    return word == "default" || word == "melee" || word == "queue" || word == "chaos" || word == "circle" ||
        word == "line" || word == "shield" || word == "arrow" || word == "near" || word == "far";
}

// `.bot formation [botName] <formation>`: one public word means the dynamic scope, two mean that bot only.
struct FormationRequest
{
    bool ok = false;
    bool hasBot = false;
    std::string bot;
    std::string formation;
};

inline FormationRequest ParseFormation(std::string_view tail)
{
    FormationRequest out;
    std::vector<std::string> const words = Words(tail);
    if (words.size() == 1)
    {
        out.formation = Lower(words[0]);
        out.ok = IsPublicFormation(out.formation);
        return out;
    }
    if (words.size() == 2)
    {
        out.hasBot = true;
        out.bot = words[0];
        out.formation = Lower(words[1]);
        out.ok = IsPublicFormation(out.formation);
        return out;
    }
    return out;
}

inline std::string const& FormationUsage()
{
    static std::string const usage =
        "Usage: .bot formation [botName] <default/melee/queue/chaos/circle/line/shield/arrow/near/far>";
    return usage;
}

// ---- strategy ----

// The role suffixes `.bot strategy ... @role` accepts (TB StrategyRoleMatches reads melee/ranged off the
// engine's role category, the other three off its role).
enum class RoleFilter
{
    None,
    Invalid,
    Tank,
    Heal,
    Dps,
    Ranged,
    Melee,
};

inline RoleFilter ParseRoleFilter(std::string_view word)
{
    std::string const lower = Lower(word);
    if (lower == "@tank")
        return RoleFilter::Tank;
    if (lower == "@heal")
        return RoleFilter::Heal;
    if (lower == "@dps")
        return RoleFilter::Dps;
    if (lower == "@ranged")
        return RoleFilter::Ranged;
    if (lower == "@melee")
        return RoleFilter::Melee;
    return RoleFilter::Invalid;
}

// One change of a comma list: the operator and the strategy name (`+pull back`, `-aoe`, `~grind`).
struct StrategyChange
{
    char op = 0;
    std::string name;
};

struct ChangeList
{
    bool ok = false;
    std::vector<StrategyChange> items;
};

inline ChangeList ParseChanges(std::string_view text)
{
    ChangeList out;
    std::string const trimmed = Trim(text);
    if (trimmed.empty() || trimmed.back() == ',')
        return out;
    std::size_t start = 0;
    while (start <= trimmed.size())
    {
        std::size_t const comma = trimmed.find(',', start);
        std::string const piece = Trim(std::string_view(trimmed).substr(
            start, comma == std::string::npos ? std::string::npos : comma - start));
        if (piece.size() < 2 || (piece[0] != '+' && piece[0] != '-' && piece[0] != '~'))
            return out;
        StrategyChange change;
        change.op = piece[0];
        change.name = Trim(std::string_view(piece).substr(1));
        if (change.name.empty())
            return out;
        out.items.push_back(change);
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }
    out.ok = !out.items.empty();
    return out;
}

// The change a bot context does not register ("" when every one is known), in the list's order: the list is
// all-or-nothing, exactly as TB's KnownStrategyChange decides it.
inline std::string FirstUnknownChange(ChangeList const& changes, std::vector<std::string> const& known)
{
    for (StrategyChange const& change : changes.items)
    {
        bool found = false;
        for (std::string const& name : known)
            if (name == change.name)
            {
                found = true;
                break;
            }
        if (!found)
            return change.name;
    }
    return std::string();
}

inline bool LooksLikeStrategyChange(std::string_view text)
{
    std::string const trimmed = Trim(text);
    return !trimmed.empty() && (trimmed[0] == '+' || trimmed[0] == '-' || trimmed[0] == '~');
}

// ---- the action executor's reply, folded into the `.bot` convention ----

// TBM:ACTION_ACK|<intent>|<scope>|<count>|<detail> / TBM:ACTION_ERR|<intent>|<code>|<message>
// (host/TbAddonPure.h). The fields never hold '|': the writer replaces it before the line is built.
struct ActionReply
{
    bool ok = false;
    std::string intent;
    std::string scope;   // "bot:<name>" or "party"
    std::uint32_t count = 0;
    std::string detail;  // "-" when the intent has none
    std::string code;    // error only
    std::string message; // error only
};

inline std::vector<std::string> SplitFields(std::string_view line)
{
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (start <= line.size())
    {
        std::size_t const bar = line.find('|', start);
        fields.push_back(std::string(line.substr(start, bar == std::string_view::npos ? std::string_view::npos : bar - start)));
        if (bar == std::string_view::npos)
            break;
        start = bar + 1;
    }
    return fields;
}

inline bool ParseActionReply(std::string_view line, ActionReply& out)
{
    std::vector<std::string> const fields = SplitFields(line);
    if (fields.size() < 2)
        return false;
    if (fields[0] == "TBM:ACTION_ACK" && fields.size() == 5)
    {
        out.ok = true;
        out.intent = fields[1];
        out.scope = fields[2];
        out.count = static_cast<std::uint32_t>(std::strtoul(fields[3].c_str(), nullptr, 10));
        out.detail = fields[4];
        return true;
    }
    if (fields[0] == "TBM:ACTION_ERR" && fields.size() == 4)
    {
        out.ok = false;
        out.intent = fields[1];
        out.code = fields[2];
        out.message = fields[3];
        return true;
    }
    return false;
}

// `TortoiseBots: <verb> <Bot>: ok [<detail>]` for one bot, `TortoiseBots: <verb>: ok <count> bot(s) [<detail>]`
// for the party, `TortoiseBots: <verb>: refused <code>: <message>` for a refusal (the player layer's shape,
// which the addon passthrough folds back into ACTION_ACK/ACTION_ERR).
inline std::string PlayerLine(std::string_view verb, ActionReply const& reply)
{
    std::string line = "TortoiseBots: " + std::string(verb);
    if (!reply.ok)
    {
        line += ": refused " + (reply.code.empty() ? std::string("failed") : reply.code) + ": " +
            (reply.message.empty() ? std::string("request rejected") : reply.message);
        return line;
    }
    bool const single = reply.scope.compare(0, 4, "bot:") == 0;
    if (single)
        line += " " + reply.scope.substr(4) + ": ok";
    else
        line += ": ok " + std::to_string(reply.count) + " bot(s)";
    if (!reply.detail.empty() && reply.detail != "-")
        line += " " + reply.detail;
    return line;
}
} // namespace playerops
} // namespace TortoiseBots
