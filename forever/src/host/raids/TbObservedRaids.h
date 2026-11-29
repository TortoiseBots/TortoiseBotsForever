// The Raids tab's observed-raid feed: the raid groups that stand without a commander binding. Collect runs inside the
// dashboard's 2 s snapshot cycle and names the groups the RAIDS datagram lists; Update feeds their combat books at 1 Hz,
// so an unbound raid gets the same live window and finished fights a bound group gets. Both read the world on the world
// thread only and are gated by AiPlayerbot.ObservabilityRaids (and .ObservabilityRaidsDetail for the ready/debuff rows).
#pragma once

#include "Define.h"
#include "runtime/RaidTelemetry.h"

#include <vector>

class Group;
class Player;

namespace TortoiseBots
{
namespace raids
{
// One RAIDS row per raid group that holds a bot, bound or not: leader, members, the copy it is filed under, the bound
// commander's name, and - with the raid observability keys on - the unbound group's live fight window and its member
// detail. The rows are sorted by map, instance and group id.
void Collect(std::vector<Player*> const& bots, std::vector<Player*> const& players,
    std::vector<RaidTelemetry::GroupInfo>& out);
// The 1 Hz combat sample of every collected unbound group's copy. Closes and forgets the books it fed when the flag or
// the monitor goes off, or the group leaves the raid.
void Update(uint32 diff);
// The two keys the feed answers to, read from the engine config.
bool RaidsOn();
bool RaidsDetailOn();
}
}
