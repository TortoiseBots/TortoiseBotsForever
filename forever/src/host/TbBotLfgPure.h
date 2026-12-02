// The decisions of the bot-formed dungeon-finder crews, with no core type and no engine header, so
// forever/tools/test_bot_lfg_policy.cpp runs them standalone.
//
// The server forms crews of four world bots from a proven plan (`ai_bot_lfg_plan`), leaves one of the party's five
// slots open for a real player, advertises in LookingForGroup and invites the player who whispers `inv`. With no player
// by AiPlayerbot.BotLfgFillAfterMinutes a bot takes the open slot, and the bot-filled group is let go after kReadyHoldMs. The count scales with the bots online (TargetGroups) and is capped by
// AiPlayerbot.BotLfgMaxGroups; a new crew forms at most once per kFormIntervalMs.
//
// The role vocabulary is the dungeon fill's (host/TbLfgFillPure.h): RoleTank, RoleHealer and RoleDps are the engine's
// role bits, and CoreRoleBits maps them to the core group's numbers.
#pragma once

#include "host/TbLfgFillPure.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace botlfg
{
using lfgfill::RoleDps;
using lfgfill::RoleHealer;
using lfgfill::RoleName;
using lfgfill::RoleNone;
using lfgfill::RoleTank;

constexpr std::uint8_t kAlliance = 1;
constexpr std::uint8_t kHorde = 2;

inline bool TeamAllowed(std::uint8_t teams, std::uint8_t team)
{
    return team != 0 && (teams & team) != 0;
}

inline bool InBand(std::uint32_t level, std::uint8_t minLevel, std::uint8_t maxLevel)
{
    return level >= minLevel && level <= maxLevel;
}

constexpr std::uint8_t kMinBotLevel = 10;
constexpr std::uint32_t kFormIntervalMs = 60000;   // one crew attempt a minute
constexpr std::uint32_t kReadyHoldMs = 120000;     // a bot-filled crew nobody joined is let go after this
constexpr std::uint32_t kMissingGraceMs = 30000;   // a member in a cross-map teleport keeps its slot this long
constexpr std::uint32_t kPostIntervalMs = 180000;  // one group's posts are 3 minutes apart
constexpr std::uint32_t kChannelGapMs = 30000;     // one faction's channel is posted at most every 30 s
constexpr std::uint32_t kInviteHoldMs = 60000;     // a player's standing invite
constexpr std::uint32_t kReplyGapMs = 10000;       // one answer per whisperer per 10 s
constexpr std::uint32_t kHintGapMs = 300000;       // a non-invite hint per whisperer per 5 min
constexpr std::uint32_t kMaxInvitesPerGroup = 2;
constexpr std::size_t kMaxInviteWords = 6;
constexpr char const* kChannel = "LookingForGroup";

// One world bot as the crew scan reads it. The live side fills these from BotMgr and the Player; nothing here is a core
// or engine type.
struct CandidateFacts
{
    bool inWorld = false;
    bool free = false;               // BotMgr::IsFreePoolBot: a pool bot playing free, never an owned alt
    bool grouped = false;
    bool hasMaster = false;
    bool hasBrain = false;
    bool inBattleground = false;
    bool inBattlegroundQueue = false;
    bool teleporting = false;
    bool flying = false;
    bool inCombat = false;
    bool alive = false;
    bool onInstanceMap = false;
    std::uint32_t level = 0;
};

enum class Skip : std::uint8_t
{
    None,
    NotInWorld,
    NotFree,
    Grouped,
    NoEngine,
    InBattleground,
    Teleporting,
    Flying,
    InCombat,
    Dead,
    InInstance,
    LowLevel,
};

inline char const* SkipCode(Skip skip)
{
    switch (skip)
    {
        case Skip::None: return "ok";
        case Skip::NotInWorld: return "not-in-world";
        case Skip::NotFree: return "not-free";
        case Skip::Grouped: return "grouped";
        case Skip::NoEngine: return "no-engine";
        case Skip::InBattleground: return "in-battleground";
        case Skip::Teleporting: return "teleporting";
        case Skip::Flying: return "in-flight";
        case Skip::InCombat: return "in-combat";
        case Skip::Dead: return "dead";
        case Skip::InInstance: return "in-instance";
        case Skip::LowLevel: return "low-level";
    }
    return "unknown";
}

// Why this bot may not join a crew; Skip::None means it may.
inline Skip CheckCandidate(CandidateFacts const& bot)
{
    if (!bot.inWorld)
        return Skip::NotInWorld;
    if (!bot.free || bot.hasMaster)
        return Skip::NotFree;
    if (bot.grouped)
        return Skip::Grouped;
    if (!bot.hasBrain)
        return Skip::NoEngine;
    if (bot.inBattleground || bot.inBattlegroundQueue)
        return Skip::InBattleground;
    if (bot.teleporting)
        return Skip::Teleporting;
    if (bot.flying)
        return Skip::Flying;
    if (bot.inCombat)
        return Skip::InCombat;
    if (!bot.alive)
        return Skip::Dead;
    if (bot.onInstanceMap)
        return Skip::InInstance;
    if (bot.level < kMinBotLevel)
        return Skip::LowLevel;
    return Skip::None;
}

// One eligible bot: the roles its own spec covers (lfgfill's role bits), its level and its faction.
struct Candidate
{
    std::uint32_t level = 0;
    std::uint8_t team = 0;
    std::uint8_t roles = 0;
};

inline bool HasRole(Candidate const& bot, std::uint8_t role)
{
    return (bot.roles & role) != 0;
}

inline bool PureForRole(Candidate const& bot, std::uint8_t role)
{
    switch (role)
    {
        case RoleTank: return HasRole(bot, RoleTank) && !HasRole(bot, RoleHealer);
        case RoleHealer: return HasRole(bot, RoleHealer) && !HasRole(bot, RoleTank);
        case RoleDps: return HasRole(bot, RoleDps) && !HasRole(bot, RoleTank) && !HasRole(bot, RoleHealer);
        default: return false;
    }
}

// The first bot that can take `role`: a specialist first, then any bot whose spec covers it. `taken` marks the bots
// already picked. -1 when none is free.
inline int PickForRole(std::vector<Candidate> const& bots, std::uint8_t role, std::vector<bool> const& taken)
{
    if (role == RoleNone)
        return -1;
    for (std::size_t i = 0; i < bots.size(); ++i)
    {
        if (i < taken.size() && taken[i])
            continue;
        if (PureForRole(bots[i], role))
            return static_cast<int>(i);
    }
    for (std::size_t i = 0; i < bots.size(); ++i)
    {
        if (i < taken.size() && taken[i])
            continue;
        if (HasRole(bots[i], role))
            return static_cast<int>(i);
    }
    return -1;
}

struct Pick
{
    std::size_t index = 0;
    std::uint8_t role = 0;
};

struct Composition
{
    bool ok = false;
    std::vector<Pick> picks;   // four bots
    int leader = -1;           // index into picks
};

inline int LeaderOf(std::vector<Pick> const& picks)
{
    int firstHealer = -1;
    int firstDamage = -1;
    for (std::size_t i = 0; i < picks.size(); ++i)
    {
        if (picks[i].role == RoleTank)
            return static_cast<int>(i);
        if (firstHealer < 0 && picks[i].role == RoleHealer)
            firstHealer = static_cast<int>(i);
        if (firstDamage < 0 && picks[i].role == RoleDps)
            firstDamage = static_cast<int>(i);
    }
    return firstHealer >= 0 ? firstHealer : firstDamage;
}

// A party holds five. The crew fills four of them and leaves one slot of `openRole` for the player: a damage open
// role leaves a tank, a healer and two damage bots; a tank open role leaves a healer and three damage bots.
inline Composition ComposeFour(std::vector<Candidate> const& sorted, std::uint8_t openRole)
{
    Composition out;
    out.picks.clear();
    out.leader = -1;
    out.ok = false;
    static std::uint8_t const kSlots[] = { RoleTank, RoleHealer, RoleDps, RoleDps, RoleDps };
    std::vector<std::uint8_t> need;
    bool openTaken = false;
    for (std::uint8_t role : kSlots)
    {
        if (role == openRole && !openTaken)
        {
            openTaken = true;
            continue;
        }
        need.push_back(role);
    }
    std::vector<bool> taken(sorted.size(), false);
    for (std::uint8_t role : need)
    {
        int const at = PickForRole(sorted, role, taken);
        if (at < 0)
            return out;
        taken[static_cast<std::size_t>(at)] = true;
        out.picks.push_back(Pick{ static_cast<std::size_t>(at), role });
    }
    out.ok = out.picks.size() == 4;
    if (out.ok)
        out.leader = LeaderOf(out.picks);
    return out;
}

// The role left open, rotated so the same slot is not always the player's.
inline std::uint8_t OpenRoleFor(std::uint32_t formedCount)
{
    static std::uint8_t const kRotation[] = { RoleDps, RoleTank, RoleDps, RoleHealer };
    return kRotation[formedCount % 4];
}

// How many crews the bots online can sustain: one per hundred bots, capped, and none while no real player is online
// when the "only with players" key is on.
inline std::uint32_t TargetGroups(std::uint32_t botsOnline, std::uint32_t per100, std::uint32_t maxGroups,
    std::uint32_t realPlayersOnline, bool onlyWithPlayers)
{
    if (onlyWithPlayers && realPlayersOnline == 0)
        return 0;
    std::uint64_t const target = std::uint64_t(botsOnline) * per100 / 100;
    return target < maxGroups ? static_cast<std::uint32_t>(target) : maxGroups;
}

inline bool FormDue(std::uint32_t activeGroups, std::uint32_t target, std::uint32_t sinceLastFormMs)
{
    return activeGroups < target && sinceLastFormMs >= kFormIntervalMs;
}

struct PlanOption
{
    std::string plan;
    std::uint8_t team = 0;
    std::uint8_t openRole = RoleNone;
    bool feasible = false;
    bool busy = false;          // a crew of this plan and faction is already active
    bool playerInBand = false;  // a real player of that faction stands in the band
    bool everFormed = false;
    std::uint32_t sinceFormedMs = 0;
    std::uint32_t candidates = 0;
};

// The plan that forms next: one a real player can join, then one never tried, then the one resting longest, then the
// plan with the most candidates, then by name and faction so the answer is stable.
inline int PickPlan(std::vector<PlanOption> const& options)
{
    int best = -1;
    for (std::size_t i = 0; i < options.size(); ++i)
    {
        PlanOption const& option = options[i];
        if (!option.feasible || option.busy)
            continue;
        if (best < 0)
        {
            best = static_cast<int>(i);
            continue;
        }
        PlanOption const& current = options[static_cast<std::size_t>(best)];
        bool better = false;
        bool worse = false;
        if (option.playerInBand != current.playerInBand)
        {
            better = option.playerInBand;
            worse = !option.playerInBand;
        }
        else if (option.everFormed != current.everFormed)
        {
            better = !option.everFormed;
            worse = option.everFormed;
        }
        else if (option.sinceFormedMs != current.sinceFormedMs)
        {
            better = option.sinceFormedMs > current.sinceFormedMs;
            worse = option.sinceFormedMs < current.sinceFormedMs;
        }
        else if (option.candidates != current.candidates)
        {
            better = option.candidates > current.candidates;
            worse = option.candidates < current.candidates;
        }
        else if (option.plan != current.plan)
        {
            better = option.plan < current.plan;
            worse = option.plan > current.plan;
        }
        else if (option.team != current.team)
        {
            better = option.team < current.team;
            worse = option.team > current.team;
        }
        if (better && !worse)
            best = static_cast<int>(i);
    }
    return best;
}

// The plan names as a player reads them in LookingForGroup; an unknown plan is title-cased from its underscore name.
inline std::map<std::string, std::string> const& DungeonNameTable()
{
    static std::map<std::string, std::string> const table = {
        { "ragefire_chasm", "Ragefire Chasm" },
        { "wailing_caverns", "Wailing Caverns" },
        { "deadmines", "Deadmines" },
        { "shadowfang_keep", "Shadowfang Keep" },
        { "stormwind_stockade", "Stockade" },
        { "blackfathom_deeps", "Blackfathom Deeps" },
        { "gnomeregan", "Gnomeregan" },
        { "razorfen_kraul", "Razorfen Kraul" },
        { "scarlet_library", "SM Library" },
        { "scarlet_armory", "SM Armory" },
        { "razorfen_downs", "Razorfen Downs" },
        { "maraudon_orange", "Maraudon Orange" },
        { "maraudon_purple", "Maraudon Purple" },
        { "blackrock_depths", "BRD" },
        { "lower_blackrock_spire", "LBRS" },
        { "dire_maul_east", "DM East" },
        { "dire_maul_north", "DM North" },
        { "scholomance", "Scholomance" },
        { "stratholme_live", "Strat Live" },
    };
    return table;
}

inline std::string DungeonName(std::string const& plan)
{
    auto const found = DungeonNameTable().find(plan);
    if (found != DungeonNameTable().end())
        return found->second;
    std::string out;
    bool upper = true;
    for (char c : plan)
    {
        if (c == '_')
        {
            out.push_back(' ');
            upper = true;
            continue;
        }
        out.push_back(upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
        upper = false;
    }
    return out;
}

inline std::string BandText(std::uint8_t minLevel, std::uint8_t maxLevel)
{
    return std::to_string(static_cast<unsigned>(minLevel)) + "-" + std::to_string(static_cast<unsigned>(maxLevel));
}

// The channel line; the three variants rotate so repeated posts do not read as spam.
inline std::string PostText(std::uint32_t variant, std::string const& dungeon, std::uint8_t openRole,
    std::uint8_t minLevel, std::uint8_t maxLevel)
{
    std::string const role = RoleName(openRole);
    std::string const band = BandText(minLevel, maxLevel);
    switch (variant % 3)
    {
        case 0: return "LF1M " + role + " " + dungeon + " " + band + ", w me inv";
        case 1: return dungeon + " need " + role + " (" + band + "), /w inv";
        default: return "LF " + role + " for " + dungeon + ", lvl " + band + ", whisper inv";
    }
}

inline bool PostDue(std::uint32_t nowMs, bool groupPosted, std::uint32_t groupLastMs, bool channelPosted,
    std::uint32_t channelLastMs)
{
    return (!groupPosted || nowMs - groupLastMs >= kPostIntervalMs) &&
        (!channelPosted || nowMs - channelLastMs >= kChannelGapMs);
}

// A short "invite me" whisper: inv, invite, join or +, alone or among a few words.
inline bool IsInviteRequest(std::string const& text)
{
    static char const* const kWords[] = { "inv", "invv", "invi", "invit", "invite", "inviet", "join", "+" };
    std::vector<std::string> words;
    std::string current;
    for (char c : text)
    {
        char const lower = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        bool const keep = (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9') || lower == '+';
        if (keep)
            current.push_back(lower);
        else if (!current.empty())
        {
            words.push_back(current);
            current.clear();
        }
    }
    if (!current.empty())
        words.push_back(current);
    if (words.empty() || words.size() > kMaxInviteWords)
        return false;
    for (std::string const& word : words)
        for (char const* key : kWords)
            if (word == key)
                return true;
    return false;
}

// A player fits the open slot: damage fits every class; a tank or healer slot needs a class with that kit and, once
// the player spent ten talent points, talents leaned that way. A player below level 10 has no talents and fits the
// class kit.
inline bool PlayerFitsRole(unsigned classId, std::uint8_t talentRoleMask, std::uint32_t talentPoints,
    std::uint8_t openRole)
{
    if (openRole == RoleDps)
        return true;
    if (!lfgfill::ClassFillsRole(classId, openRole))
        return false;
    return talentPoints < 10 || (talentRoleMask & openRole) != 0;
}

enum class Answer : std::uint8_t
{
    Ignore,
    Invite,
    Hint,
    Full,
    AlreadyInvited,
    Busy,
    InGroup,
    WrongLevel,
    WrongRole,
    InviteFailed,
};

inline char const* AnswerCode(Answer answer)
{
    switch (answer)
    {
        case Answer::Ignore: return "ignore";
        case Answer::Invite: return "invite";
        case Answer::Hint: return "hint";
        case Answer::Full: return "full";
        case Answer::AlreadyInvited: return "already-invited";
        case Answer::Busy: return "busy";
        case Answer::InGroup: return "in-group";
        case Answer::WrongLevel: return "wrong-level";
        case Answer::WrongRole: return "wrong-role";
        case Answer::InviteFailed: return "invite-failed";
    }
    return "ignore";
}

struct WhisperFacts
{
    bool sameTeam = false;
    bool repliedRecently = false;
    bool hintedRecently = false;
    bool inviteRequest = false;
    bool waiting = false;
    bool senderInvited = false;
    bool invitePending = false;
    bool senderRefusedResend = false;
    bool grouped = false;
    std::uint32_t level = 0;
    std::uint8_t minLevel = 0;
    std::uint8_t maxLevel = 0;
    bool fitsRole = false;
};

inline Answer DecideWhisper(WhisperFacts const& facts)
{
    if (!facts.sameTeam)
        return Answer::Ignore;
    if (facts.repliedRecently)
        return Answer::Ignore;
    if (!facts.inviteRequest)
    {
        if (facts.waiting && !facts.hintedRecently)
            return Answer::Hint;
        return Answer::Ignore;
    }
    if (!facts.waiting)
        return Answer::Full;
    if (facts.senderInvited && facts.invitePending)
        return Answer::AlreadyInvited;
    if (facts.senderRefusedResend)
        return Answer::Busy;
    if (facts.invitePending)
        return Answer::Busy;
    if (facts.grouped)
        return Answer::InGroup;
    if (!InBand(facts.level, facts.minLevel, facts.maxLevel))
        return Answer::WrongLevel;
    if (!facts.fitsRole)
        return Answer::WrongRole;
    return Answer::Invite;
}

inline std::string ReplyText(Answer answer, std::string const& dungeon, std::uint8_t openRole,
    std::uint8_t minLevel, std::uint8_t maxLevel)
{
    std::string const band = BandText(minLevel, maxLevel);
    switch (answer)
    {
        case Answer::Ignore: return {};
        case Answer::Invite: return "inv sent";
        case Answer::Hint:
            return "need " + std::string(RoleName(openRole)) + " for " + dungeon + " (" + band +
                "), w me inv to join";
        case Answer::Full: return "sorry, we're full now";
        case Answer::AlreadyInvited: return "already sent you an inv";
        case Answer::Busy: return "someone's joining atm, w me again in a min";
        case Answer::InGroup: return "leave your group and w me inv again";
        case Answer::WrongLevel: return "sorry, looking for " + band;
        case Answer::WrongRole: return "sorry, need a " + std::string(RoleName(openRole));
        case Answer::InviteFailed: return "couldn't inv you, got another invite open?";
    }
    return {};
}

enum class State : std::uint8_t
{
    Forming,
    Waiting,
    Ready,
    Ended,
};

inline char const* StateName(State state)
{
    switch (state)
    {
        case State::Forming: return "forming";
        case State::Waiting: return "waiting";
        case State::Ready: return "ready";
        case State::Ended: return "ended";
    }
    return "ended";
}

enum class EndReason : std::uint8_t
{
    None,
    SwitchedOff,
    PlayerJoined,
    PlayerLeft,
    LeaderLost,
    MemberLost,
    NoFill,
    ReadyHold,
    FormFailed,
    Shutdown,
};

inline char const* EndCode(EndReason reason)
{
    switch (reason)
    {
        case EndReason::None: return "none";
        case EndReason::SwitchedOff: return "switched-off";
        case EndReason::PlayerJoined: return "player-joined";
        case EndReason::PlayerLeft: return "player-left";
        case EndReason::LeaderLost: return "leader-lost";
        case EndReason::MemberLost: return "member-lost";
        case EndReason::NoFill: return "no-fill";
        case EndReason::ReadyHold: return "ready-hold";
        case EndReason::FormFailed: return "form-failed";
        case EndReason::Shutdown: return "shutdown";
    }
    return "none";
}

inline char const* EndText(EndReason reason)
{
    switch (reason)
    {
        case EndReason::None: return "none";
        case EndReason::SwitchedOff: return "bot LFG groups were switched off";
        case EndReason::PlayerJoined: return "a player joined while the crew was forming";
        case EndReason::PlayerLeft: return "the player left the group";
        case EndReason::LeaderLost: return "the leader left";
        case EndReason::MemberLost: return "a member left and no bot could take its place";
        case EndReason::NoFill: return "no bot of the open role could join in the hold time";
        case EndReason::ReadyHold: return "the bot-filled group waited past the ready hold";
        case EndReason::FormFailed: return "the crew could not be formed";
        case EndReason::Shutdown: return "server shutdown";
    }
    return "none";
}

// A member out of the world keeps its slot while it may be travelling between maps: lost only after the grace.
inline bool MissingGraceExpired(std::uint32_t missingSinceMs, std::uint32_t nowMs)
{
    return nowMs - missingSinceMs >= kMissingGraceMs;
}

inline bool InvitePending(bool invited, bool stillInvitedByGroup, std::uint32_t nowMs, std::uint32_t invitedAtMs)
{
    return invited && stillInvitedByGroup && nowMs - invitedAtMs < kInviteHoldMs;
}

inline bool FillDue(State state, std::uint32_t elapsedMs, std::uint32_t fillAfterMs)
{
    return state == State::Waiting && elapsedMs >= fillAfterMs;
}

struct CrewFacts
{
    State state = State::Forming;
    std::uint32_t elapsedMs = 0;
    std::uint32_t fillAfterMs = 600000;
    bool enabled = true;
    bool realPlayerInGroup = false;
    bool hadPlayer = false;
    bool leaderLost = false;
    std::uint32_t lostMembers = 0;
    bool replacementFound = false;
    bool fillCandidateFound = false;
    bool invitePending = false;
};

enum class Step : std::uint8_t
{
    None,
    ToWaiting,
    ToReady,
    FillWithBot,
    Replace,
    End,
};

struct Decision
{
    Step step = Step::None;
    EndReason reason = EndReason::None;
};

inline Decision DecideStep(CrewFacts const& facts)
{
    auto const end = [](EndReason reason)
    {
        Decision decision;
        decision.step = Step::End;
        decision.reason = reason;
        return decision;
    };
    if (!facts.enabled)
        return end(EndReason::SwitchedOff);
    if (facts.leaderLost)
        return end(EndReason::LeaderLost);
    // A player who joins while the crew is still forming takes it over: the crew was only ever a way to meet him.
    if (facts.realPlayerInGroup && facts.state == State::Forming)
        return end(EndReason::PlayerJoined);
    if (facts.realPlayerInGroup && facts.state == State::Waiting)
    {
        Decision decision;
        decision.step = Step::ToReady;
        return decision;
    }
    if (facts.state == State::Ready && facts.hadPlayer && !facts.realPlayerInGroup)
        return end(EndReason::PlayerLeft);
    // A lost member is replaced (or the crew ends) with or without a player in the group: a four-bot party the player
    // joined must keep its roles, not silently lose one.
    if (facts.lostMembers > 0)
    {
        Decision decision;
        decision.step = facts.replacementFound ? Step::Replace : Step::End;
        if (!facts.replacementFound)
            decision.reason = EndReason::MemberLost;
        return decision;
    }
    switch (facts.state)
    {
        case State::Forming:
        {
            Decision decision;
            decision.step = Step::ToWaiting;
            return decision;
        }
        case State::Waiting:
        {
            if (facts.invitePending)
                return Decision{};
            if (FillDue(facts.state, facts.elapsedMs, facts.fillAfterMs))
            {
                if (facts.fillCandidateFound)
                {
                    Decision decision;
                    decision.step = Step::FillWithBot;
                    return decision;
                }
                return end(EndReason::NoFill);
            }
            return Decision{};
        }
        case State::Ready:
            if (!facts.hadPlayer && facts.elapsedMs >= kReadyHoldMs)
                return end(EndReason::ReadyHold);
            return Decision{};
        case State::Ended:
            return Decision{};
    }
    return Decision{};
}

} // namespace botlfg
} // namespace TortoiseBots
