#pragma once

// Free-bot guild participation decisions: what a free bot does with a guild invite, when it leaves a
// guild that is too large, when it may buy, sign or turn in a charter, and which owner whisper is a guild
// management command. Core-free: every fact is passed in, so forever/tools/test_guild_join_pure.cpp proves the
// decisions without the server.
//
// A guild at 1000 members is the point where a free bot refuses an invitation and walks out of a guild it is in,
// so the pool can never fill a player's guild to the client's hard cap. A charter belongs to a bot above level 10,
// the level where the charter price starts being reserved.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tbhost
{
namespace guildjoin
{

inline constexpr std::uint32_t GuildMemberLimit = 1000;
inline constexpr std::uint32_t CharterMinLevel = 10;

// An outstanding invite may be accepted when the bot has no guild, the guild is not too large and the two are on
// the same side (or the core allows two-side guilds).
inline bool InviteAcceptable(bool inGuild, bool invited, bool sameTeam, bool twoSideGuilds, std::uint32_t memberCount)
{
    if (inGuild || !invited)
        return false;
    if (!sameTeam && !twoSideGuilds)
        return false;
    return memberCount < GuildMemberLimit;
}

// A pool bot that plays for a master is no longer free (BotMgr::BindMaster), and a hire never is, so the free-bot leg
// above never sees their invites, and the core keeps an unanswered invite until the bot logs out. Such a bot answers
// every invite on its next visit, so none is ever left standing on it (the core keeps one standing invite per player
// and refuses every other while it stands, the owner's own included):
//   - it accepts only the player it acts for: a hire's recorded hirer (the hire ledger, never the current master,
//     which a binding can change), a bound pool bot's master;
//   - every accept needs the inviter in the invited guild and InviteAcceptable (side, room, the guild exists);
//   - everything else is declined at once, silently (a log line). A pool bot with no master left (`.tb ungroup`)
//     declines every invite.
//
// A hire joins no guild but its hirer's (HireMayJoinGuild): a hired companion never signs a charter (its player paid
// for it, TbHostCharterSignPure.h), and in a stranger's guild it could be handed the leadership, which the hire's
// deletion refuses. An invite to another guild is declined.
//
// The party (in a battleground the original group, not the battleground raid: RealParty in the host) only names the
// reason a non-owner was refused: not-master for a party member, not-in-bots-party for anyone else.
//
// The captured sender counts only for the invite it came with: the packet names the guild, and a capture for any
// other guild than the core's standing invite is stale and never paired with it.
enum class PartyInviteVerdict
{
    Accept,
    NoInviter,          // the invite arrived without a captured sender (or the sender is offline)
    StaleCapture,       // the captured sender came with an invite to another guild
    InviterIsBot,       // another bot: a party bot joins a guild for a person, never for a bot
    NotInBotsParty,     // the sender is not the bot's owner and not in its party (or the bot has none)
    NotMaster,          // a pool bot's party member who is not its master
    NotHirer,           // the bot is a hire and the sender is not its recorded hirer
    NotHirersGuild,     // the bot is a hire and the invite is not to its hirer's guild
    WrongGuild,         // the sender is not in the guild the core invited to (a stale or foreign invite)
    Unacceptable,       // InviteAcceptable said no (guilded, other side, full guild, no such guild)
};

// The captured sender belongs to the core's standing invite: one was captured, and it named that same guild.
inline bool CaptureMatchesInvite(bool captured, std::uint64_t capturedGuild, std::uint64_t invitedGuild)
{
    return captured && capturedGuild != 0 && capturedGuild == invitedGuild;
}

struct PartyInviteFacts
{
    bool captured = false;       // a sender was captured for this bot since the last answer
    bool captureMatches = false; // CaptureMatchesInvite(...): that capture named the guild the core invited to
    bool inviterOnline = false;  // the captured sender name resolves to a connected player
    bool inviterIsBot = false;   // that player is a bot of this module
    bool botInGroup = false;     // the bot has a party
    bool sameGroup = false;      // the sender is in that same party
    bool botIsHire = false;      // the bot is a hired companion (the hire ledger has it)
    bool inviterIsHirer = false; // the ledger records the sender as this hire's hirer
    bool inviterIsMaster = false; // the sender is the bot's master (the player it plays for)
    bool hirersGuild = false;    // a hire: the invited guild is its hirer's own guild
    bool inviterInGuild = false; // the sender belongs to the guild the core invited the bot to
    bool acceptable = false;     // InviteAcceptable(...) for that guild
};

inline PartyInviteVerdict DecidePartyBotInvite(PartyInviteFacts const& f)
{
    if (!f.captured)
        return PartyInviteVerdict::NoInviter;
    if (!f.captureMatches)
        return PartyInviteVerdict::StaleCapture;
    if (!f.inviterOnline)
        return PartyInviteVerdict::NoInviter;
    if (f.inviterIsBot)
        return PartyInviteVerdict::InviterIsBot;
    if (f.botIsHire)
    {
        // A hire's own hirer only, whatever the party, and only into the hirer's guild.
        if (!f.hirersGuild)
            return PartyInviteVerdict::NotHirersGuild;
        if (!f.inviterIsHirer)
            return PartyInviteVerdict::NotHirer;
    }
    else if (!f.inviterIsMaster)
        return f.botInGroup && f.sameGroup ? PartyInviteVerdict::NotMaster : PartyInviteVerdict::NotInBotsParty;
    if (!f.inviterInGuild)
        return PartyInviteVerdict::WrongGuild;
    if (!f.acceptable)
        return PartyInviteVerdict::Unacceptable;
    return PartyInviteVerdict::Accept;
}

// The party a member really belongs to: in a battleground the current group is the battleground raid and the party
// waits in the original group. A stranger of the same battleground is not in the bot's party; a party member who
// stayed outside it still is.
template <class G>
inline G* PickRealParty(G* group, bool groupIsBattleground, G* originalGroup)
{
    return group && groupIsBattleground ? originalGroup : group;
}

// A hire joins only its hirer's guild (0 = the hirer has none, so no guild at all).
inline bool HireMayJoinGuild(std::uint64_t invitedGuild, std::uint64_t hirersGuild)
{
    return invitedGuild != 0 && invitedGuild == hirersGuild;
}

// `guild join` accepts a standing invite (a bound pool bot or a hire never has one: the party leg answers every invite
// on its next visit, so the word finds none). Every accept also needs InviteAcceptable: a full guild or one on the
// other side is refused here as on every other path.
enum class JoinVerdict
{
    Accept,
    NoInvite,
    Unacceptable,
};

inline JoinVerdict DecideJoin(bool invited, bool acceptable)
{
    if (!invited)
        return JoinVerdict::NoInvite;
    if (!acceptable)
        return JoinVerdict::Unacceptable;
    return JoinVerdict::Accept;
}

inline char const* PartyInviteCode(PartyInviteVerdict v)
{
    switch (v)
    {
        case PartyInviteVerdict::Accept:         return "accept";
        case PartyInviteVerdict::NoInviter:      return "no-inviter";
        case PartyInviteVerdict::StaleCapture:   return "stale-capture";
        case PartyInviteVerdict::InviterIsBot:   return "inviter-is-bot";
        case PartyInviteVerdict::NotInBotsParty: return "not-in-bots-party";
        case PartyInviteVerdict::NotMaster:      return "not-master";
        case PartyInviteVerdict::NotHirer:       return "not-hirer";
        case PartyInviteVerdict::NotHirersGuild: return "not-hirers-guild";
        case PartyInviteVerdict::WrongGuild:     return "wrong-guild";
        case PartyInviteVerdict::Unacceptable:   return "unacceptable";
    }
    return "unknown";
}

// A free bot leaves a guild that reached the configured member limit (AiPlayerbot.GuildMaxBotLimit), so the bot rank
// never takes the last seats a player could use. An explicit 0 in the key means no cap.
inline bool ShouldLeaveOversized(std::uint32_t memberCount, std::uint32_t memberLimit)
{
    return memberLimit != 0 && memberCount >= memberLimit;
}

inline bool FoundingLevelEligible(std::uint32_t level)
{
    return level > CharterMinLevel;
}

// The buy leg: unguilded, no invite, no charter yet, high enough and able to pay the core's charter price.
inline bool FoundingEligible(bool inGuild, bool invited, bool hasCharter, std::uint32_t level,
    std::uint64_t money, std::uint32_t charterCost)
{
    if (inGuild || invited || hasCharter)
        return false;
    return FoundingLevelEligible(level) && money >= charterCost;
}

// The turn-in leg: every signature the core asks for is on the charter.
inline bool CharterComplete(std::size_t signs, std::uint32_t required)
{
    return required != 0 && signs >= required;
}

enum class Command
{
    None,
    Invite,
    Join,
    Leave,
    Promote,
    Demote,
    Remove,
    Leader,
};

struct Whisper
{
    Command command = Command::None;
    std::string argument;
};

namespace detail
{
inline bool EqualsIgnoreCase(std::string_view a, char const* b)
{
    std::size_t i = 0;
    for (; i < a.size() && b[i]; ++i)
    {
        char const x = a[i];
        char const y = b[i];
        char const xl = (x >= 'A' && x <= 'Z') ? char(x - 'A' + 'a') : x;
        char const yl = (y >= 'A' && y <= 'Z') ? char(y - 'A' + 'a') : y;
        if (xl != yl)
            return false;
    }
    return i == a.size() && b[i] == '\0';
}
} // namespace detail

// "guild <verb> [name]": the owner's guild management whisper words.
// Anything else answers None, so the line still reaches the engine's own chat commands.
inline Whisper ParseGuildWhisper(std::string_view text)
{
    Whisper out;

    std::size_t pos = 0;
    auto nextWord = [&](std::string_view& word) -> bool
    {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t'))
            ++pos;
        if (pos >= text.size())
            return false;
        std::size_t const start = pos;
        while (pos < text.size() && text[pos] != ' ' && text[pos] != '\t')
            ++pos;
        word = text.substr(start, pos - start);
        return true;
    };

    std::string_view first;
    std::string_view verb;
    if (!nextWord(first) || !detail::EqualsIgnoreCase(first, "guild"))
        return out;
    if (!nextWord(verb))
        return out;

    if (detail::EqualsIgnoreCase(verb, "invite"))
        out.command = Command::Invite;
    else if (detail::EqualsIgnoreCase(verb, "join"))
        out.command = Command::Join;
    else if (detail::EqualsIgnoreCase(verb, "leave"))
        out.command = Command::Leave;
    else if (detail::EqualsIgnoreCase(verb, "promote"))
        out.command = Command::Promote;
    else if (detail::EqualsIgnoreCase(verb, "demote"))
        out.command = Command::Demote;
    else if (detail::EqualsIgnoreCase(verb, "remove"))
        out.command = Command::Remove;
    else if (detail::EqualsIgnoreCase(verb, "leader"))
        out.command = Command::Leader;
    else
        return out;

    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t'))
        ++pos;
    if (pos < text.size())
    {
        std::size_t end = text.size();
        while (end > pos && (text[end - 1] == ' ' || text[end - 1] == '\t'))
            --end;
        out.argument.assign(text.substr(pos, end - pos));
    }
    return out;
}

// Only the bot's owner (its host master) or a game master may manage its guild; other players cannot.
inline bool WhisperAuthorized(bool owner, bool gm)
{
    return owner || gm;
}

// The owner words that change the guild roster. `guild join`, `guild leave` and
// `guild leader` are not among them: they move the bot itself or hand the guild
// over, they do not rank or remove members.
inline bool IsRosterManagementWord(Command command)
{
    return command == Command::Invite || command == Command::Promote
        || command == Command::Demote || command == Command::Remove;
}

// A guild whose bots share one bot rank (a real player member is present) refuses
// those four words: the bot's rank would fight the roster the player owns.
inline bool RefuseManagementWord(bool mixedGuildBlocked, Command command)
{
    return mixedGuildBlocked && IsRosterManagementWord(command);
}

} // namespace guildjoin
} // namespace tbhost
