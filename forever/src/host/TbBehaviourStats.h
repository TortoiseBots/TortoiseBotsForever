#pragma once
// The in-memory bot side of the player behaviour baselines (#278): the engine's death, trip and item sites note one
// event each, the store keeps a fixed 3 x 8 tally, and the dashboard reads one JSON block out of it.
//
// Everything here is core-free on purpose: forever/src/host files compiled by both builds may not include an engine
// header, and no counter reads or writes the database.

#include "host/TbBehaviourPure.h"

#include <cstdint>
#include <string>

namespace TortoiseBots::behaviour
{

// TortoiseBots.Dashboard.Behaviour. On starts the tally clock; off stops counting and removes the JSON block, and
// turning it back on resumes the same tally (nothing is reset by a config reload).
void SetEnabled(bool on);
bool Enabled();

// One call per death / trip / successful item use, with `counted` = no active player master and not in a battleground
// (the engine's own rule for its death count). The store drops a call with counted == false and any call while off.
void NoteDeath(bool counted, bool environment, bool killerKnown, bool killerIsPlayer, bool inInstance);
void NoteTrip(bool counted, TripKind kind);
void NoteItem(bool counted, ItemFacts const& facts);
// A meal the bot did not take from a bag (the item cheat): adds one to the kind and one to the free-meal count.
void NoteCheatMeal(bool counted, ItemKind kind);

// The `behaviour` object of SERVER_INFO; "" while disabled.
std::string BuildJson(uint32_t uptimeSec);
// One INFO line per group, the far-off list, and (when a kind is still at zero after an hour) the use check at WARN.
void HourlyLog(uint32_t uptimeSec);

} // namespace TortoiseBots::behaviour

// The engine sites call this store through the host seam's short namespace, beside tbhost::itemcast and the rest.
namespace tbhost
{
namespace behaviour = TortoiseBots::behaviour;
}
