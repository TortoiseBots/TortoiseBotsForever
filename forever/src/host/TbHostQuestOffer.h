#pragma once

// #42 host side: the pool bot that offers a real player a group when both fight the same quest mob. The rule without the
// core is host/TbQuestOfferPure.h (round 1); this is the live half: it reads the world, sends the invite and the whisper,
// follows the invite through accept, expiry or a decline, and returns the bot to the pool when the group ends.
//
// Threading: everything runs on the world thread, from BotMgr::Update (the tick) and BotMgr::OnPlayerLogout (the forget
// hooks). State is RAM only, keyed by guid low, and holds no Player pointer across ticks.
//
// Slice OFF: this file is not compiled (CMakeLists.txt globs host/TbHost*.cpp into the slice build only) and BotMgr makes
// no call, so the feature does not exist there.

#include "ObjectGuid.h"

#include <cstdint>

namespace tbhost
{
namespace quest_offer
{

// One pass of BotMgr::Update. Scans every kScanIntervalMs of tick time while TortoiseBots.World.QuestGroupOffer is on,
// clears its memory at once while it is off (the default costs one branch a tick).
void Tick(std::uint32_t diff);

// A real player left the world: an invite still standing is taken down and a buddy is released back to the pool.
void ForgetPlayer(ObjectGuid guid);

// A bot left the world: its invite and its offer cooldown go with it.
void ForgetBot(ObjectGuid guid);

// `.bot offers on|off`: the Battle.net account's opt-out from every offer. RAM only, kept across logouts and Stop() until
// the server restarts; account 0 (no Battle.net account) is never stored.
void SetOptOut(std::uint32_t bnetAccount, bool off);
bool OptedOut(std::uint32_t bnetAccount);

} // namespace quest_offer
} // namespace tbhost
