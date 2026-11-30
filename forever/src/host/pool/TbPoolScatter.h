// One-shot login scatter of a fresh pool bot (TortoiseBots `BotManager::TryRandomTeleport`): a bot that spawned at level
// 10 or above is moved once to a random generic role-play destination inside its +-5 validated level window, never a
// capital, isolated custom starting zone, enemy home zone, no-levelling zone or hostile guarded town. The destination is
// checked on the overworld map with loaded terrain and navmesh and a ground or water height the point sits within; any
// miss keeps the bot where it spawned and logs one line. The eligible bot and the once-only marker are
// runtime/PoolSpawnPolicy.h and TbPoolSpawn.cpp. Slice-only (needs the engine's travel data), world thread only.
#pragma once

class Player;

namespace TortoiseBots
{
namespace poolspawn
{
// Called from PlayerScript::OnLogin after the start level, the level-bound syncs and the spawn kit: scatters the spawn
// once, or leaves it at its racial start position.
void ScatterFreshBot(Player* bot);
} // namespace poolspawn
} // namespace TortoiseBots
