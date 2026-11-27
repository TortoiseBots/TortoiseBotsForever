// The downtime town errand (`.bot downtime`): an owned alt following its player walks to its class
// trainer, sells its junk and repairs its gear, then comes back. The host walks the bot itself while
// the window is open (the engine tick and Think's follow stand down), so the hand-back is just the
// erased window.
//
// Rules: host/TbHostDowntimePure.h. Destinations: a spawn index built once at world init from the
// core's creature data. No database work at run time, bounded work per tick, world thread only.
#pragma once

#include "host/TbHostDowntimePure.h"
#include "ObjectGuid.h"

#include <cstdint>
#include <string>

class Player;

namespace tbhost
{
namespace downtime
{

// TortoiseBots.World.Downtime (default 0), .MaxDistance (300, clamped 50..1000 yd) and .MaxMinutes
// (15, clamped 1..60).
void LoadConfig();
bool Enabled();

// World thread, once the core's creature, trainer and vendor stores are loaded (the module's
// OnWorldInitialized). Safe to call again: the index is replaced.
void BuildIndex();

// `.bot downtime [bot]`: opens the window and returns the line for the player (no "TortoiseBots: "
// prefix). `ok` is false on every refusal and `refusal` names it; a refusal changes nothing.
std::string Start(Player* bot, Player* master, bool& ok, Refusal* refusal = nullptr);

// The world tick for an owned bot. Ticks the window every kTickMs; no-op without a window.
void Tick(Player* bot, uint32_t diffMs);

bool IsActive(ObjectGuid const& bot);

// Ends the window now: `note` is the end of the master's whisper (kNoteFinished etc.), `silent` skips
// the whisper. A no-op without a window. `handBack` picks the hand-back policy: ToOwner is the run's own
// end, where a recall refused for a passing reason is retried from Tick until the core has landed the bot
// with its owner (an owner on a dungeon loading screen is waited for), and the owner hears when it cannot
// land at all; ToOrder is an end an accepted owner order caused, which gets one recall try and no retry.
void End(Player* bot, char const* note, bool silent, HandBack handBack = HandBack::ToOwner);
// An accepted owner order takes the bot: a pending hand-off to its owner is dropped.
void CancelHandoff(ObjectGuid const& bot);
// The bot leaves the world: nothing to restore, the window goes.
void OnBotLogout(ObjectGuid const& bot);
// The owner's Battle.net account logs out: every window it opened goes.
void OnOwnerLogout(uint32_t ownerBnet);

} // namespace downtime
} // namespace tbhost
