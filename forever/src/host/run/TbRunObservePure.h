// Run observability (#809), with no game type (pure functions and a small table: forever/tools/test_run_observe.cpp).
//  - The cause of a member death: the slice feed (host/TbHostBehaviourFeed.cpp, the only file that sees the Unit) records it
//    when the core reports the death, keyed by the victim's 64-bit key (GuidKeyCompat); the run takes it once, at the tick
//    that reads the death (TbRun.cpp NoteDeath). A death nobody recorded reads as unknown. Production goes through the one
//    locked entry, host/run/TbRunDeathCause.h: the hook runs on map threads and the run tick on the world thread.
//  - The wipe rule: every member of the party that is in the world is dead, and at least one is. A party whose members are
//    all out of the world (logged out, between maps) is not a wipe.
//  - The seen-dead marks across an absence, the members that really left the world, and the event text of a death and of a
//    member that left it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace TortoiseBots
{
namespace run
{

// Who dealt the killing blow to a member, as the slice feed read it.
struct DeathCause
{
    bool environment = false;       // a fall, lava, drowning, fatigue: no unit did it
    bool killerKnown = false;       // false: the core named no unit and the bot remembered none
    bool killerIsPlayer = false;
    std::string killerName;
    std::uint32_t killerEntry = 0;  // creature entry (0 for a player or the environment)
    std::string killerGuid;         // the killer's guid text; empty when only the last-attacker fallback is known (no unit to read it from)
    std::uint32_t atMs = 0;         // the run clock (GameTime::GetGameTimeMS) when the death was reported
    std::uint64_t seq = 0;          // record order, for dropping the oldest when the table is full
};

// A cause older than this is not the death the run is reading (its hook was missed, or the run was paused across it): it is no cause.
constexpr std::uint32_t kDeathCauseMaxAgeMs = 120000;

// The table keeps the causes not yet read; it is single-threaded here and production access is locked in host/run/TbRunDeathCause.cpp.
// Every player's death is recorded (the hook runs for all of them), so it is capped: the oldest entry goes when a new one would pass
// the cap. 256 entries of a few hundred bytes each is well under 100 KB.
constexpr std::size_t kDeathCauseKeep = 256;

inline std::map<std::uint64_t, DeathCause>& DeathCauseTable()
{
    static std::map<std::uint64_t, DeathCause> table;
    return table;
}

inline std::uint64_t& DeathCauseSeq()
{
    static std::uint64_t seq = 0;
    return seq;
}

// Records the cause of the victim's latest death (a second death of the same victim replaces the first).
inline void RecordDeathCause(std::uint64_t victim, DeathCause cause)
{
    auto& table = DeathCauseTable();
    if (!table.count(victim) && table.size() >= kDeathCauseKeep)
    {
        auto oldest = table.begin();
        for (auto it = table.begin(); it != table.end(); ++it)
            if (it->second.seq < oldest->second.seq)
                oldest = it;
        table.erase(oldest);
    }
    cause.seq = ++DeathCauseSeq();
    table[victim] = std::move(cause);
}

// Takes (and forgets) the recorded cause of the victim's death, when it was reported no more than kDeathCauseMaxAgeMs before `nowMs`.
// False when none was recorded or the record is too old.
inline bool TakeDeathCause(std::uint64_t victim, std::uint32_t nowMs, DeathCause& out)
{
    auto& table = DeathCauseTable();
    auto it = table.find(victim);
    if (it == table.end())
        return false;
    DeathCause cause = std::move(it->second);
    table.erase(it);
    if (nowMs < cause.atMs || nowMs - cause.atMs > kDeathCauseMaxAgeMs)
        return false;
    out = std::move(cause);
    return true;
}

// A wipe: no member in the world is alive (`alive` counts the living members in the world), and at least one member is in the world.
// `total` counts every member of the party, `absent` the ones out of the world.
inline bool PartyWiped(std::uint32_t total, std::uint32_t absent, std::uint32_t alive)
{
    return alive == 0 && total > absent;
}

// The seen-dead marks of the next tick: every member dead in the world, plus every absent member that already had one. A member
// cannot die out of the world, so its mark carries across the absence and a dead member that logs out and comes back dead is not a
// second death; a mark of a member back in the world alive is dropped (its next death is a new one).
inline std::set<std::string> SeenDeadNext(std::set<std::string> const& seen, std::set<std::string> const& deadInWorld,
    std::set<std::string> const& absent)
{
    std::set<std::string> out = deadInWorld;
    for (std::string const& name : absent)
        if (seen.count(name))
            out.insert(name);
    return out;
}

// The absent members that really left the world: a member the core still has connected is between maps (a zone-in, a teleport) and
// did not leave. `connected` holds the absent names the core still has (ObjectAccessor::FindConnectedPlayerByName).
inline std::set<std::string> GoneFromWorld(std::set<std::string> const& absent, std::set<std::string> const& connected)
{
    std::set<std::string> out;
    for (std::string const& name : absent)
        if (!connected.count(name))
            out.insert(name);
    return out;
}

// The text of a cc event: the order handed to the bot and the unit the mark went on, by entry, name and low guid (the low guid
// tells two pack members of one entry apart). A cc order names its target by handle only, so this is what identifies it.
inline std::string DescribeCcTarget(std::string const& order, std::int32_t entry, std::string const& name, std::uint64_t guidLow)
{
    char low[16];
    std::snprintf(low, sizeof low, "%X", std::uint32_t(guidLow));
    return order + " on " + std::to_string(entry) + " " + name + " guid " + low;
}

// The text of a member death event: the member, what killed it (the killer's name, entry and guid, or unknown), and where it fell.
// `placed` is false when the member could not be found (the position is then left out as unknown).
inline std::string DescribeDeath(std::string const& member, DeathCause const& cause, bool placed, float x, float y, float z)
{
    std::string out = member + " killed by ";
    if (cause.environment)
        out += "the environment";
    else if (!cause.killerKnown)
        out += "unknown";
    else
    {
        out += cause.killerName.empty() ? std::string("unknown") : cause.killerName;
        out += cause.killerIsPlayer ? " (player" : " (entry " + std::to_string(cause.killerEntry);
        out += ", guid " + (cause.killerGuid.empty() ? std::string("unknown") : cause.killerGuid) + ")";
    }
    if (placed)
    {
        char pos[96];
        std::snprintf(pos, sizeof pos, " at %.1f %.1f %.1f", double(x), double(y), double(z));
        out += pos;
    }
    else
        out += " at unknown";
    return out;
}

// The text of a member that left the world (logout or disconnect; a member between maps is still the core's and did not leave).
inline std::string LeftWorldText(std::string const& member)
{
    return "member left the world: " + member;
}

// A member out of the world is written as left once per absence: true when the name is not marked yet (the caller writes the event
// and keeps the mark). Both writers go through this: the tick that reads an absent member, and the logout hook that sees the member
// while the party still has it. The tick drops a member's mark again once the member is back in the world (its `gone` set no longer
// has the name), so the next absence writes a new event.
inline bool LeftOnce(std::set<std::string>& seenAbsent, std::string const& member)
{
    return seenAbsent.insert(member).second;
}

} // namespace run
} // namespace TortoiseBots
