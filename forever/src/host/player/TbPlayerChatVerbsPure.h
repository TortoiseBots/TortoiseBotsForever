// The restored player chat verbs (`.bot command`, `status`, `lease`, `cc`, `ready`, `loot`, `focus`,
// `release`, `corpse run`, `learn`) without the core: the argument shapes TortoiseBots accepts, the `action` intent most
// of them run, and the focus mark the live half writes. No core header and no legacy type; tested standalone by
// tools/test_player_chat_verbs.cpp. The live half is host/player/TbPlayerCmd.cpp (reads and forwarding) and
// host/player/TbPlayerOps.cpp (the action intents and the per-bot focus mark).
#pragma once

#include "../TbAddonActionsPure.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace TortoiseBots
{
namespace playercmd
{
inline std::string TrimText(std::string_view text)
{
    return action::Trim(std::string(text));
}

// `command <bot> <words>`: the bot is one word, the words are handed on verbatim (they may carry spaces and the
// command separator), so a macro can route an order without knowing the bot's whisper name.
struct ForwardRequest
{
    bool ok = false;
    std::string bot;
    std::string words;
};

inline ForwardRequest ParseForward(std::string_view tail)
{
    ForwardRequest out;
    std::string const input = TrimText(tail);
    std::size_t const separator = input.find_first_of(" \t");
    if (separator == std::string::npos)
        return out;
    out.bot = input.substr(0, separator);
    out.words = action::Trim(input.substr(separator + 1));
    out.ok = !out.bot.empty() && !out.words.empty();
    return out;
}

// `status <bot>` / `ready <bot>`: one bot name and nothing else.
struct BotRequest
{
    bool ok = false;
    std::string bot;
};

inline BotRequest ParseBotName(std::string_view tail)
{
    BotRequest out;
    std::string const input = TrimText(tail);
    if (input.empty() || input.find_first_of(" \t") != std::string::npos)
        return out;
    out.bot = input;
    out.ok = true;
    return out;
}

// `cc <mark> [bot]` and `cc clear [bot]`: the mark words are the raid icons, `clear` is the dismissal. The intent is
// the `action` executor's own `cc ...` form, which resolves a named bot or TB's target/party scope.
struct CcRequest
{
    bool ok = false;
    std::string mark;
    std::string bot;
};

inline CcRequest ParseCc(std::string_view tail)
{
    CcRequest out;
    std::string const input = TrimText(tail);
    std::size_t const separator = input.find_first_of(" \t");
    out.mark = action::Lower(input.substr(0, separator));
    std::string const rest = separator == std::string::npos ? std::string() : action::Trim(input.substr(separator + 1));
    if (out.mark.empty() || rest.find_first_of(" \t") != std::string::npos)
        return out;
    if (out.mark != "clear" && !action::IsRaidTargetMark(out.mark))
        return out;
    out.bot = rest;
    out.ok = true;
    return out;
}

inline std::string CcIntent(CcRequest const& request)
{
    return "cc " + request.mark + (request.bot.empty() ? std::string() : " " + request.bot);
}

// `loot [on|off]`: TortoiseBots takes no other word (`status` is an `action` intent, not this verb).
struct LootRequest
{
    bool ok = false;
    std::string mode;
};

inline LootRequest ParseLoot(std::string_view tail)
{
    LootRequest out;
    std::string const word = action::Lower(TrimText(tail));
    if (!word.empty() && word != "on" && word != "off")
        return out;
    out.mode = word;
    out.ok = true;
    return out;
}

inline std::string LootIntent(LootRequest const& request)
{
    return request.mode.empty() ? std::string("loot") : "loot " + request.mode;
}

// `focus <bot|party> <mark|clear|status>`: the mark a damage dealer or tank attacks first. `clear` restores the
// default (Skull); `status` reads the mark back.
enum class FocusOp
{
    Set,
    Clear,
    Status,
};

struct FocusRequest
{
    bool ok = false;
    bool party = false;
    std::string bot;
    FocusOp op = FocusOp::Status;
    std::string mark;
};

inline FocusRequest ParseFocus(std::string_view tail)
{
    FocusRequest out;
    std::string const input = TrimText(tail);
    if (input.empty())
        return out;
    std::size_t firstSeparator = input.find_first_of(" \t");
    if (firstSeparator == std::string::npos)
        return out;
    std::string const scope = input.substr(0, firstSeparator);
    std::string const rest = action::Trim(input.substr(firstSeparator + 1));
    if (rest.empty() || rest.find_first_of(" \t") != std::string::npos)
        return out;
    std::string const scopeWord = action::Lower(scope);
    out.party = scopeWord == "party" || scopeWord == "raid";
    if (!out.party)
        out.bot = scope;
    std::string const mark = action::Lower(rest);
    if (mark == "status")
        out.op = FocusOp::Status;
    else if (mark == "clear")
        out.op = FocusOp::Clear;
    else if (action::IsRaidTargetMark(mark))
    {
        out.op = FocusOp::Set;
        out.mark = mark;
    }
    else
        return out;
    out.ok = true;
    return out;
}

// `release [bot]`, `learn [bot]`: no bot name keeps the current scope.
struct ScopeRequest
{
    bool ok = false;
    std::string bot;
};

inline ScopeRequest ParseScopeBot(std::string_view tail)
{
    ScopeRequest out;
    std::string const input = TrimText(tail);
    if (input.find_first_of(" \t") != std::string::npos)
        return out;
    out.bot = input;
    out.ok = true;
    return out;
}

// `corpse run [bot]`: the word `run` is required, a bot name is optional. A bare `corpse` is the same order.
struct CorpseRequest
{
    bool ok = false;
    std::string bot;
};

inline CorpseRequest ParseCorpseRun(std::string_view tail)
{
    CorpseRequest out;
    std::string const input = TrimText(tail);
    if (input.empty())
    {
        out.ok = true;
        return out;
    }
    std::size_t const separator = input.find_first_of(" \t");
    if (action::Lower(input.substr(0, separator)) != "run")
        return out;
    std::string const rest = separator == std::string::npos ? std::string() : action::Trim(input.substr(separator + 1));
    if (rest.find_first_of(" \t") != std::string::npos)
        return out;
    out.bot = rest;
    out.ok = true;
    return out;
}

// `lease [status]`: both forms read the same rows.
inline bool ParseLease(std::string_view tail)
{
    std::string const word = action::Lower(TrimText(tail));
    return word.empty() || word == "status";
}
} // namespace playercmd
} // namespace TortoiseBots
