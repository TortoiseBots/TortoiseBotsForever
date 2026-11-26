#pragma once

// Core-free rules of the raid chat calls: the rate limits, the crowd-control set the bots call out, the
// early-break test and the wipe test. The host part (TbHostRaidChat.cpp) only translates game state into these
// plain inputs, so the rules stay testable without a server (forever/tools/test_raid_chat_pure.cpp).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace raidchat
{
namespace pure
{

enum class Event : std::uint8_t { Bomb = 0, Charmed, CcApplied, CcBroke, BossDown, Wipe, Count };

inline constexpr std::size_t kEventCount = static_cast<std::size_t>(Event::Count);
inline constexpr std::int64_t kGroupWindowMs = 60000;

inline char const* EventKey(Event e)
{
    switch (e)
    {
        case Event::Bomb:      return "tb_rc_bomb";
        case Event::Charmed:   return "tb_rc_charmed";
        case Event::CcApplied: return "tb_rc_cc";
        case Event::CcBroke:   return "tb_rc_cc_broke";
        case Event::BossDown:  return "tb_rc_boss_down";
        case Event::Wipe:      return "tb_rc_wipe";
        default:               return "";
    }
}

// Time-critical calls: a bomb must be answered at once and a charmed bot is about to be killed.
inline bool BypassesGroupGap(Event e)
{
    return e == Event::Bomb || e == Event::Charmed;
}

struct Limits
{
    std::int64_t botGapMs = 8000;
    std::int64_t groupGapMs = 3000;
    std::uint32_t groupPerMinute = 6;
    std::int64_t repeatMs = 30000;
    std::int64_t dedupMs = 10000;
    std::int64_t wipeMs = 120000;
};

// A negative stamp means "never": 0 is a valid tick time (the tests use one for the first line).
struct BotLog
{
    std::int64_t lastMs = -1;
    std::vector<std::pair<std::uint64_t, std::int64_t>> recent;   // event + subject, within repeatMs
};

struct GroupLog
{
    std::int64_t lastMs = -1;
    std::int64_t lastWipeMs = -1;
    std::vector<std::int64_t> sent;                               // times, within kGroupWindowMs
    std::vector<std::pair<std::uint64_t, std::int64_t>> recent;   // event + subject, within dedupMs
};

enum class Verdict : std::uint8_t { Send, BotGap, Repeat, GroupGap, GroupCap, Dedup, WipeGap };

inline char const* VerdictKey(Verdict v)
{
    switch (v)
    {
        case Verdict::Send:     return "send";
        case Verdict::BotGap:   return "bot-gap";
        case Verdict::Repeat:   return "repeat";
        case Verdict::GroupGap: return "group-gap";
        case Verdict::GroupCap: return "group-cap";
        case Verdict::Dedup:    return "dedup";
        case Verdict::WipeGap:  return "wipe-gap";
    }
    return "";
}

inline std::uint64_t SubjectKey(Event e, std::uint64_t subject)
{
    return (static_cast<std::uint64_t>(e) << 56) | (subject & 0x00FFFFFFFFFFFFFFull);
}

inline Verdict Check(BotLog const& bot, GroupLog const& group, Event e, std::uint64_t subject, std::int64_t now, Limits const& l)
{
    std::uint64_t const key = SubjectKey(e, subject);
    if (e == Event::Wipe && group.lastWipeMs >= 0 && now - group.lastWipeMs < l.wipeMs)
        return Verdict::WipeGap;
    for (auto const& recent : group.recent)
        if (recent.first == key && now - recent.second < l.dedupMs)
            return Verdict::Dedup;
    if (bot.lastMs >= 0 && now - bot.lastMs < l.botGapMs)
        return Verdict::BotGap;
    for (auto const& recent : bot.recent)
        if (recent.first == key && now - recent.second < l.repeatMs)
            return Verdict::Repeat;
    if (!BypassesGroupGap(e) && group.lastMs >= 0 && now - group.lastMs < l.groupGapMs)
        return Verdict::GroupGap;
    std::uint32_t inWindow = 0;
    for (std::int64_t const sentAt : group.sent)
        if (now - sentAt < kGroupWindowMs)
            ++inWindow;
    if (inWindow >= l.groupPerMinute)
        return Verdict::GroupCap;
    return Verdict::Send;
}

inline void Record(BotLog& bot, GroupLog& group, Event e, std::uint64_t subject, std::int64_t now, Limits const& l)
{
    std::uint64_t const key = SubjectKey(e, subject);
    bot.lastMs = now;
    bot.recent.erase(std::remove_if(bot.recent.begin(), bot.recent.end(),
        [&](std::pair<std::uint64_t, std::int64_t> const& entry) { return now - entry.second >= l.repeatMs; }),
        bot.recent.end());
    bot.recent.emplace_back(key, now);
    group.lastMs = now;
    group.sent.erase(std::remove_if(group.sent.begin(), group.sent.end(),
        [&](std::int64_t const sentAt) { return now - sentAt >= kGroupWindowMs; }),
        group.sent.end());
    group.sent.push_back(now);
    group.recent.erase(std::remove_if(group.recent.begin(), group.recent.end(),
        [&](std::pair<std::uint64_t, std::int64_t> const& entry) { return now - entry.second >= l.dedupMs; }),
        group.recent.end());
    group.recent.emplace_back(key, now);
    if (e == Event::Wipe)
        group.lastWipeMs = now;
}

// Placement crowd control the group can preserve: polymorph 17, banish 18, shackle undead 20, sapped 30 and
// sleep/hibernate 10. Fear, stun, root, freezing trap and charm break by design or sit before the pull, so a bot
// that called them out would only add noise.
inline constexpr std::uint64_t kCcMechanicMask = (1ull << 17) | (1ull << 18) | (1ull << 20) | (1ull << 30) | (1ull << 10);

inline bool IsCalledOutCc(std::uint64_t allEffectsMechanicMask, std::uint32_t spellMechanic)
{
    if (allEffectsMechanicMask & kCcMechanicMask)
        return true;
    return spellMechanic < 64 && (kCcMechanicMask & (1ull << spellMechanic)) != 0;
}

// A crowd-control aura that ended before its own maximum ran out was broken by damage; one that ran out was not.
inline bool CcBrokeEarly(bool auraPresent, bool targetAlive, bool targetInCombat, std::int64_t elapsedMs, std::int32_t maxDurationMs)
{
    if (auraPresent || !targetAlive || !targetInCombat || maxDurationMs <= 0)
        return false;
    return elapsedMs < static_cast<std::int64_t>(maxDurationMs) - 1500;
}

inline std::string IconToken(int slot)
{
    if (slot < 0 || slot > 7)
        return std::string();
    return "{rt" + std::to_string(slot + 1) + "} ";
}

inline bool IsWipe(std::uint32_t membersOnMap, std::uint32_t deadOnMap)
{
    return membersOnMap > 0 && deadOnMap >= membersOnMap;
}

} // namespace pure
} // namespace raidchat
} // namespace TortoiseBots
