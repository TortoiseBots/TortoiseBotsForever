#pragma once

// BG1's death rule D6 (BATTLEGROUNDS-SPEC.md): a ghost in a battleground waits at the nearest area spirit healer for the core's
// resurrect wave. The core keeps the healer's GUID on the player until a resurrect or an explicit cancel, and Waiting to
// Resurrect (2584) never expires, so a healer that despawned leaves the GUID lying: the bot would wait for a wave from a creature
// that no longer exists. Alterac Valley does exactly that, because its graveyard spirit guides are spawn-group creatures that are
// despawned and respawned (with a new GUID) every time the graveyard changes hands.
//
// This decides, from the core's own state, whether the queue entry still points at a healer that can reach the bot, and which of
// the four things the host does next: keep waiting, walk back to a live queued healer, queue at a live one in reach, or walk to
// one out of reach. Pure and core-free: the host (forever/src/host/bg/TbBgQueue.cpp) turns the player's GUID and the creature
// lookup into BgSpiritHealerFacts.

#include <cstdint>

namespace TortoiseBots
{
namespace bg
{

enum class SpiritHealerStep : std::uint8_t
{
    None = 0,       // no live area spirit healer inside the search radius
    Walk,           // a live one is there but beyond the core's queue range
    Queue,          // a live one is inside the range and the bot is not queued
    Wait,           // queued at a live healer that is close enough for the wave
};

struct SpiritHealerFacts
{
    bool queued = false;            // Player::GetSpiritHealerGUID() is set
    bool queuedHealerAlive = false; // that GUID still names an alive area spirit healer in the bot's map
    bool queuedInRange = false;     // ... and the bot stands within the core's queue range of it
    bool nearestAlive = false;      // a live area spirit healer is inside the search grid
    bool nearestInRange = false;    // ... and within the queue range
};

// The queue entry names a healer that is gone: the wave cannot come, so the host cancels the entry
// (Player::SetAreaSpiritHealer(nullptr)) and finds a live healer instead of waiting out the match.
inline bool SpiritHealerQueueStale(SpiritHealerFacts const& facts)
{
    return facts.queued && !facts.queuedHealerAlive;
}

// A live queued healer out of range still serves the wave once the ghost is back in range, so it is walked to rather than
// cancelled; only a healer that is gone drops the entry.
inline SpiritHealerStep SpiritHealerStepFor(SpiritHealerFacts const& facts)
{
    if (facts.queued && facts.queuedHealerAlive)
        return facts.queuedInRange ? SpiritHealerStep::Wait : SpiritHealerStep::Walk;
    if (!facts.nearestAlive)
        return SpiritHealerStep::None;
    return facts.nearestInRange ? SpiritHealerStep::Queue : SpiritHealerStep::Walk;
}

// True when the walk this step orders goes back to the healer the bot is still queued at (keep the entry) rather than to the
// nearest live healer (a fresh queue request after the walk).
inline bool SpiritHealerWalksToQueued(SpiritHealerFacts const& facts)
{
    return facts.queued && facts.queuedHealerAlive;
}

} // namespace bg
} // namespace TortoiseBots
