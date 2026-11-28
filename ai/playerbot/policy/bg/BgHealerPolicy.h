#pragma once

// BG1 (BATTLEGROUNDS-SPEC.md, decision D6): the spirit healer step of a dead bot in a battleground.
//
// A player's ghost asks the area spirit healer to queue it (CMSG_AREA_SPIRIT_HEALER_QUEUE, Player::SetAreaSpiritHealer:
// the core stores the healer's GUID and puts the Waiting to Resurrect aura on the ghost) and the healer's 30 s area
// wave (spells 22011 -> 22012, Spell::EffectSpiritHeal) revives every ghost whose stored GUID names THAT healer.
// A bot has no client, so the host sends the same request; this header decides from the core's own state what the
// host does next. It never revives early: after the wait the host completes the wave itself, so a bot rises at worst
// one full wave interval after joining the queue, exactly the longest a player who joined right after a wave waits.
// A ghost that never gets a usable healer (none at its graveyard, the guide replaced or of the other team, or it cannot
// walk in) is also revived there by the host after that interval, with the same spirit-heal outcome: a battleground
// cannot stall because a headless session cannot finish a player's healer interaction.
//
// Pure and core-free: the host turns the live healer, the player and Player::GetSpiritHealerGUID into BgHealerFacts.

#include <cstdint>

#include "BgLimits.h"

namespace TortoiseBots
{
namespace bg
{

enum class BgHealerStep : std::uint8_t
{
    None = 0,   // no area spirit healer of the bot's own team in reach: nothing this second
    Walk,       // one is in reach but outside the core's queue range: walk to it
    Queue,      // in range and the core does not hold the bot in THIS healer's queue: send the request
    Wait,       // the core holds it in this healer's queue, and the wave's interval has not passed yet
    Revive,     // still a ghost after a full interval in this healer's queue: complete the wave at the healer
    ReviveHere, // no usable healer after a full interval as a ghost: complete the wave where the bot stands (its graveyard)
};

struct BgHealerFacts
{
    bool healerFound = false;
    // The core's wave only assists targets of its own team (SpellInfo::CheckTarget -> IsValidAssistTarget), so a healer
    // of the other team can be queued in name but never revives. A player is never offered one.
    bool healerFriendly = false;
    float healerYd = 0;
    // Player::GetSpiritHealerGUID names this healer. A queue at another (replaced, despawned, other-team) healer is not
    // this healer's queue: the host clears it and asks again.
    bool queuedAtThisHealer = false;
    std::uint32_t queuedForMs = 0;   // time since the core first held the bot in this healer's queue
    // The bot has been a ghost at its graveyard for a full wave interval while no usable healer was in queue range (none
    // found, one of the other team, or one it still cannot walk to). A player would have been revived by now at a graveyard
    // that works; the host does not leave a bot dead because a headless session cannot finish the interaction.
    bool waitedFullWave = false;
};

inline BgHealerStep BgHealerStepFor(BgHealerFacts const& facts)
{
    bool const usable = facts.healerFound && facts.healerFriendly;
    if (!usable || facts.healerYd > kSpiritHealerQueueYd)
    {
        if (facts.waitedFullWave)
            return BgHealerStep::ReviveHere;
        return usable ? BgHealerStep::Walk : BgHealerStep::None;
    }
    if (!facts.queuedAtThisHealer)
        return BgHealerStep::Queue;
    if (facts.queuedForMs >= kSpiritHealerWaveMs)
        return BgHealerStep::Revive;
    return BgHealerStep::Wait;
}

} // namespace bg
} // namespace TortoiseBots
