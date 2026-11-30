#pragma once

// The count of ranged shots each player actually fired (a hunter's Auto Shot, a wand's Shoot): the run leader's
// evidence of real progress for a member on another floor (DungeonRun::MemberFact::actedMs, MemberParticipates).
//
// Why a counter, never a snapshot of the ranged attack or auto-repeat state: Auto Shot and a wand are auto-repeating,
// so the auto-repeat spell pointer stays set between shots (and, for Auto Shot, while the shot keeps failing out of
// range), and a shot every 1.4 to 3 s can fall between two 1 Hz reads whatever the timer shows at the two instants. A
// counter moves only when a shot executes, so any read after a shot sees it, at any phase.
//
// The host side (forever/src/TbScripts.cpp, PlayerScript::OnSpellCast) records a shot from the core's player spell-cast
// hook, which Spell::cast runs once the spell's targets are filled in: a shot CheckCast refused is never counted. The
// hook runs on map threads, so the ledger is locked. Keys are player guids (ObjectGuid::GetCounter), never pointers.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace TortoiseBots
{
namespace DungeonRun
{

// Whether a shot fired between the last read of a player and this one. `observed` is false for the first read (no
// earlier count to compare with). The counts are compared for inequality: a count wraps, and the ledger may have
// dropped an entry under its bound (the count then restarts at zero), which reads as a shot: the safe direction.
inline bool RangedShotFiredSince(bool observed, std::uint32_t lastCount, std::uint32_t count)
{
    return observed && count != lastCount;
}

// The shot evidence cannot be trusted: no host hook ever armed the ledger, so no shot can be counted. A player with
// an auto-repeat spell on is then held out of the rescue, since nothing can tell its shots from silence.
inline bool RangedShotEvidenceMissing(bool armed, bool autoRepeatOn)
{
    return !armed && autoRepeatOn;
}

class RangedShotLedger
{
public:
    static constexpr std::size_t kMaxEntries = 1024;

    static RangedShotLedger& Instance()
    {
        static RangedShotLedger ledger;
        return ledger;
    }

    // The host hook is registered: shots are recorded from now on.
    void Arm()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_armed = true;
    }

    bool Armed() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_armed;
    }

    // A shot of the player with this guid executed.
    void Record(std::uint32_t guid)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_counts.size() >= kMaxEntries && m_counts.find(guid) == m_counts.end())
            m_counts.erase(m_counts.begin());   // bounded: any entry goes; its player restarts at 0 (reads as a shot)
        ++m_counts[guid];
    }

    // The shots recorded for this guid so far (0 for none).
    std::uint32_t Count(std::uint32_t guid) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto const it = m_counts.find(guid);
        return it == m_counts.end() ? 0 : it->second;
    }

    std::size_t Size() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_counts.size();
    }

private:
    mutable std::mutex m_mutex;
    bool m_armed = false;
    std::unordered_map<std::uint32_t, std::uint32_t> m_counts;
};

} // namespace DungeonRun
} // namespace TortoiseBots
