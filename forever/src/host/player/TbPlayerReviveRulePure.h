// The `.bot revive` rule without the core: which refusal stops a raise, which bots an `all` sweeps, and how the arguments read.
// No core header and no legacy type; tested standalone by forever/tools/test_player_revive_rule.cpp. The host half that reads the
// live objects is forever/src/host/player/TbPlayerCmd.cpp (`HandleRevive`); the per-bot wait reuses `SummonCooldownLeft`
// (TbPlayerAuthPure.h).
#pragma once

#include "host/player/TbPlayerAuthPure.h"

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace player
{
// The facts one dead bot is judged by. Alive comes first: a raise that has nothing to raise answers that before any placement rule.
struct ReviveFacts
{
    bool botAlive = false;
    bool botInBattleground = false;
    bool botTeleporting = false;
    bool callerAlive = true;
    bool callerInCombat = false;
    bool botInCombat = false;
    bool hardcoreRealm = false;
};

// TortoiseBots.Player.Revive (the switch) and TortoiseBots.Player.ReviveTestMode (a test server lifting the caller-side rules).
struct ReviveSettings
{
    bool enabled = true;
    bool testMode = false;
};

enum class ReviveRefusal
{
    None,
    Off,
    NotDead,
    Hardcore,
    InBattleground,
    Teleporting,
    RequesterDead,
    InCombat,
};

// The first failing check answers, in the order a raise reads best: the switch, nothing to raise, permanent death, the
// battleground, the bot mid-teleport, then the caller-side rules the test mode lifts for a non-GM. Where the bot stands is never a
// rule: an instance or a party of its own does not matter, only that the caller owns it (`DecideOwnerOrHirer` in the host half).
inline ReviveRefusal DecideRevive(bool gm, ReviveFacts const& facts, ReviveSettings const& settings)
{
    if (!gm && !settings.enabled)
        return ReviveRefusal::Off;
    if (facts.botAlive)
        return ReviveRefusal::NotDead;
    if (facts.hardcoreRealm)
        return ReviveRefusal::Hardcore;
    if (facts.botInBattleground)
        return ReviveRefusal::InBattleground;
    if (facts.botTeleporting)
        return ReviveRefusal::Teleporting;
    if (!gm && !settings.testMode)
    {
        if (!facts.callerAlive)
            return ReviveRefusal::RequesterDead;
        if (facts.callerInCombat || facts.botInCombat)
            return ReviveRefusal::InCombat;
    }
    return ReviveRefusal::None;
}

inline char const* ReviveCodeOf(ReviveRefusal refusal)
{
    switch (refusal)
    {
        case ReviveRefusal::None:           return "";
        case ReviveRefusal::Off:            return "revive-off";
        case ReviveRefusal::NotDead:        return "not-dead";
        case ReviveRefusal::Hardcore:       return "hardcore";
        case ReviveRefusal::InBattleground: return "in-battleground";
        case ReviveRefusal::Teleporting:    return "teleporting";
        case ReviveRefusal::RequesterDead:  return "requester-dead";
        case ReviveRefusal::InCombat:       return "in-combat";
    }
    return "";
}

// `.bot revive all`: which dead bots the sweep considers, before the per-bot rules answer each one. Ownership is the whole answer
// (`OwnsBot`: the caller's Battle.net account or its recorded hire), with no party, raid or master binding asked, so a bot whose
// master was cleared is still the caller's. A GameMaster sweeps the bots bound to it, never the whole world. A dead bot of the
// caller's in a running run is still a candidate: its row then says `in-run`, as the named form does.
inline bool ReviveAllCandidate(Caller const& caller, BotFacts const& bot, bool botDead, bool boundToCaller)
{
    if (!botDead)
        return false;
    if (caller.gm)
        return boundToCaller;
    return OwnsBot(caller, bot);
}

// `.bot revive <bot|all> [here]`: the target name (`all` case-insensitively is the flag, never a name), the `here` flag, and
// `error` = "usage" for anything else (no target, a word after the target that is not `here`, a third word).
struct ReviveArgs
{
    std::string target;
    bool all = false;
    bool here = false;
    std::string error;
};

inline std::vector<std::string_view> WordsOf(std::string_view text)
{
    std::vector<std::string_view> words;
    std::size_t i = 0;
    while (i < text.size())
    {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])))
            ++i;
        std::size_t const begin = i;
        while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i])))
            ++i;
        if (i > begin)
            words.push_back(text.substr(begin, i - begin));
    }
    return words;
}

inline bool SameWordIgnoreCase(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
        return false;
    for (std::size_t i = 0; i < left.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(left[i])) != std::tolower(static_cast<unsigned char>(right[i])))
            return false;
    return true;
}

inline ReviveArgs ParseReviveArgs(std::string_view tail)
{
    ReviveArgs args;
    std::vector<std::string_view> const words = WordsOf(tail);
    if (words.empty() || words.size() > 2 || (words.size() == 2 && !SameWordIgnoreCase(words[1], "here")))
    {
        args.error = "usage";
        return args;
    }
    if (SameWordIgnoreCase(words.front(), "all"))
        args.all = true;
    else
        args.target = std::string(words.front());
    args.here = words.size() == 2;
    return args;
}
}
}
