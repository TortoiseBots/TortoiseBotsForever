// The alt level-zone start move: an alt that begins playing on its own, outside the zone band that fits its
// level, is moved once to a graveyard of a zone that does. Data: host/data/TbAltLevelSpots.gen.h; rules:
// host/TbAltLevelZonePure.h. Slice-only (the TbHost name keeps it out of the option-OFF build), world thread only.
#pragma once

class Player;

namespace tbhost
{
namespace altlevelzone
{
// TortoiseBots.AltBots.LevelZone, read by OnConfigLoad so `.reload config` applies.
void LoadConfig();

// Once, after the area, map and graveyard stores and the engine's world area levels are loaded: keeps the rows whose
// point the core's terrain places in the zone the row names, read from the destination's loaded tile, rates them by
// the world's own zone level, and warns about the levels no row covers.
void BuildIndex();

// Moves `bot` once when it starts on its own outside its level band. True only when a teleport was queued; every
// refusal is logged and answers false, and the caller ignores the answer (the alt then plays from where it stands).
bool TryMove(Player* bot);
} // namespace altlevelzone
} // namespace tbhost
