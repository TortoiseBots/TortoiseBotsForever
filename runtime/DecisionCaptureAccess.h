#pragma once

// Who may read a finished run's kept decision rows (#318). The ownership guard
// that a live `.tb run decisions` read applies is derived from the leader's
// current commander, master and party; none of those survive the leader
// leaving the world, so the host freezes them when the run starts and the
// finished window is read against that immutable copy instead.
//
// Plain data, no game type: the guid words are ObjectGuid::GetRawValue(0) and
// (1), so the capture registry can hold the scope after the leader is gone.

#include <cstdint>

namespace TortoiseBots
{
namespace DecisionCapture
{

struct AccessGuid
{
    std::uint64_t low = 0;
    std::uint64_t high = 0;
};

struct AccessScope
{
    // The host resolved this from the live owner at run start. A capture a
    // path that resolves no owner started keeps no addressable finished
    // window: FindFinished answers no name and no run id for it.
    bool resolved = false;
    AccessGuid binding;
    AccessGuid master;
    bool masterIsBot = false;
    AccessGuid partyLeader;
    bool partyLeaderIsBot = false;
    // The commander chain from the leader ends at a real player, so even a GM
    // observer is refused: the run's rows are that player's.
    bool chainEndsAtPlayer = false;
};

} // namespace DecisionCapture
} // namespace TortoiseBots
