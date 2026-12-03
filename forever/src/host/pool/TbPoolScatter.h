// The login scatter of a fresh pool bot (TortoiseBots `BotManager::TryRandomTeleport`): a bot that spawned at level
// 10 or above is moved once to a random generic role-play destination inside its +-5 validated level window, never a
// capital, isolated custom starting zone, enemy home zone, no-levelling zone or hostile guarded town. The destination is
// checked on the overworld map with loaded terrain and navmesh and a ground or water height the point sits within; any
// miss leaves the bot where it spawned and is retried on a later login or scheduler tick. The scheduler then corrects a
// long-standing pool bot that sits in a zone ten or more levels below its own (or on an island start map), once, when
// it is free of a trip, errand, group, order or master.
//
// The eligible bot, the scatter marker and the misplaced-zone rule are runtime/PoolSpawnPolicy.h and TbPoolSpawn.cpp.
// Slice-only (needs the engine's travel data), world thread only.
#pragma once

class Player;

namespace TortoiseBots
{
namespace poolspawn
{
// Called from PlayerScript::OnLogin after the start level, the level-bound syncs and the spawn kit: scatters the spawn
// once, retries an earlier missed scatter, or leaves the bot at its racial start position.
void ScatterFreshBot(Player* bot);

// The pool scheduler's once-a-second sweep for one in-world pool bot: retries a missed scatter, then (at most once per
// bot) moves a misplaced one to a level-fitting zone. Returns true when it attempted a move; the caller allows one
// attempt a pass so a start with many misplaced bots never stalls the world loading terrain for all of them at once.
bool ScatterSweepBot(Player* bot);
} // namespace poolspawn
} // namespace TortoiseBots
