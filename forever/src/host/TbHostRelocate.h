// Post-revive rescue of masterless bots (TortoiseBots BotManager::RelocateHopelessBot and SendStrandedLowbieHome):
// a bot that keeps dying where its level cannot survive is moved to level-fitting ground, and a sub-10 bot woken
// outside its band goes home. The rule is ai/playerbot/policy/death/RelocationPolicy.h; this header is its one host
// entry point, called by BotMgr::TrackLife on the dead-to-alive transition (the host owns every revive path: the
// corpse reclaim, the spirit healer and the ghost rescue all end there).
//
// The option-OFF build has no engine, so no bot has a death count and nothing moves.
#pragma once

class Player;

namespace TortoiseBots
{
namespace relocate
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
// World thread only. True when the bot was moved (and its death count, town-death count and, for a town loop, its
// travel target were cleared).
bool PostRevive(Player* bot);
#else
inline bool PostRevive(Player* /*bot*/)
{
    return false;
}
#endif
} // namespace relocate
} // namespace TortoiseBots
