#pragma once

// The few distances and waits of BG1 that are not data: how close a ghost must stand to an area spirit healer before the core
// accepts its queue request (the core refuses beyond MAX_AREA_SPIRIT_HEALER_RANGE, Player.h:1225, so the header keeps one yard
// of margin), how far the healer is searched for, and how far a bot must move between two one-second looks to count as moving.
//
// Pure, so the host side (forever/src/host/bg/) holds no float literal at all: the wiring test (forever/tools/test_bg1_wiring.py)
// rejects one, which is how "a position never typed in" stays checkable. POSITIONS are not here: they come from the core's spawn
// data (host/bg/TbBgMapData).

#include <cstdint>

namespace TortoiseBots
{
namespace bg
{

// The core refuses a queue request beyond MAX_AREA_SPIRIT_HEALER_RANGE (20 yd, Player.h:1225); one yard of margin keeps the
// server-side check out of rounding.
inline constexpr float kSpiritHealerQueueYd = 19.0f;
inline constexpr float kSpiritHealerSearchYd = 40.0f;      // the grid radius the ghost looks in
inline constexpr float kMoveSampleYd = 0.5f;               // one-second movement sample below this is standing still
inline constexpr std::uint32_t kSpiritHealerWalkRetryMs = 3000;
// The core's area spirit heal channel (spell 22011) triggers the resurrecting spell 22012 once per period (30 s); a bot
// waits in a healer's queue for one full interval before the host completes the wave itself, so it never rises earlier
// than a player who joined the queue right after a wave could.
inline constexpr std::uint32_t kSpiritHealerWaveMs = 30000;

// BG2 (BgTargetPolicy.h, spec D9): how far a bot takes a fight in a battleground.
inline constexpr float kBgFlagCarrierYd = 40.0f;           // the enemy flag carrier is worth a chase this far, and a bound bot assists its human this far
inline constexpr float kBgDefendYd = 40.0f;                // an enemy hitting our carrier or a healer is taken this far
inline constexpr float kBgNearYd = 30.0f;                  // an enemy healer and the weakest enemy are taken only inside this range
inline constexpr float kBgLeashYd = 40.0f;                 // a chase is dropped beyond this distance from the bot's objective (the carrier excepted)

// R2 (AvObjectivePolicy.h, SPEC-tbf-303): the Alterac Valley objective step.
inline constexpr float kAvObjectiveMoveYd = 5.0f;          // the shared layer walks only when farther than this from its point
inline constexpr float kAvClickYd = 8.0f;                  // a node banner is used inside this (the core's own check is INTERACTION_DISTANCE, 5 yd: ObjectDefines.h:24)
inline constexpr float kAvBannerSearchYd = 12.0f;          // search radius around the bot for a node banner near the objective point
inline constexpr float kAvAssaultHoldYd = 15.0f;           // an attacker waits this close to a node it assaulted, until it flips
inline constexpr float kAvDefendStandYd = 10.0f;           // a defender with nothing to save stands this far from its tower
inline constexpr std::uint32_t kAvObjectiveRouteRetryMs = 5000;  // an objective with no walkable route is tried again after this, not every tick
inline constexpr std::uint32_t kAvObjectiveRouteBlockMs = 60000; // a node whose objective could not be routed is skipped by the step for this long

// BG3/BG4 (WsgObjectivePolicy.h, AbObjectivePolicy.h): the Warsong Gulch flag round and the Arathi Basin node round.
inline constexpr float kBgClickSearchYd = 12.0f;           // a flag or node banner is searched this far around the bot
inline constexpr float kWsgDroppedSearchYd = 800.0f;       // fallback grid search when a drop has no cached carrier point (the gulch is about 650 yd long)
inline constexpr float kWsgDroppedPickupYd = 20.0f;        // a dropped flag is found around the cached drop point inside this (a second of carrier movement plus margin)
inline constexpr float kWsgDefendStandYd = 12.0f;          // a defender with nothing to do stands this far from its own flag stand
inline constexpr float kWsgEscortYd = 8.0f;                // an escort walks to within this of its carrier
inline constexpr float kWsgAssistYd = 60.0f;               // a flag on the ground is picked up or returned by a non-specialist only inside this
inline constexpr float kAbHoldYd = 8.0f;                   // a bot waits this close to a node it is taking until it flips
inline constexpr float kAbDefendStandYd = 10.0f;           // a defender with nothing to save stands this far from the node it guards
inline constexpr float kAbBannerMatchYd = 10.0f;           // the core identifies a faction banner by this distance from the node's neutral banner point
inline constexpr std::uint32_t kAbObjectiveRouteBlockMs = 60000;   // a node whose objective could not be routed is skipped for this long
inline constexpr std::uint32_t kAbClickBlockMs = 60000;    // a node whose banner did not change the node's state after the retries is skipped for this long
inline constexpr std::uint8_t kAbMaxClickAttempts = 6;     // seconds a bot stands at a banner before the node counts as unusable


} // namespace bg
} // namespace TortoiseBots
