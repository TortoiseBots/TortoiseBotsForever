// `.tb snapshot` (#323): the read-only bot snapshot the realism bench reads — class, spec and level; every spent talent as
// its rank-1 spell id and the rank spent; every worn item as item id, item level, required level, quality, its stats and
// the enchant id, plus where the item came from when the module knows it. It never changes a bot, and it never names
// another player's character: the address is a bot the caller controls, or the caller's own pool bots.
//
// Reply grammar version 2, `forever/docs/TB-COMMANDS.md` section 25. The paging rules and the source word live in
// host/TbSnapshotPure.h (tested by forever/tools/test_snapshot.cpp); this file only reads the world.
#pragma once

#include "ChatCommand.h"

class ChatHandler;

namespace TortoiseBots
{
namespace snap
{
bool HandleSnapshot(ChatHandler* handler, Trinity::ChatCommands::Tail args);   // .tb snapshot <bot|party [leader]> [limit=] [page=] [#token]
} // namespace snap
} // namespace TortoiseBots
