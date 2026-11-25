// Issue #14 round 1: the host side of the ritual fill. A real player who uses a multi-user object (a type-18 ritual, like the
// Uldaman altars, or a scripted altar like UBRS's Blackrock Altar) is joined by the bots of the player's own group: they walk to
// the object, use it and stand still until it is done. The decisions are in host/TbObjectUsePure.h (tested standalone by
// forever/tools/test_object_use_policy.cpp); this header is the world half and stays core-free, so both builds may include it.
//
// Why the host drives it: a held bot's engine does nothing (ai/playerbot/PlayerbotAI.cpp:2561), so an engine action would be dead
// while it matters. The holds go into the engine's own RitualHoldSet (runtime/RemoteCommanderTasks.h:414-432), which stops the
// bot's craft and casts (PlayerbotAISpells.cpp:632) as well as its actions.
//
// Threading: Tick and NoteLogout are world thread only. OnPacket runs from ServerScript::OnPacketReceive, which the core may call
// off the world thread (CMSG_GAME_OBJ_USE is PROCESS_INPLACE, Opcodes.cpp:467): it only copies two guids and a timestamp under a
// mutex, and touches no world object.
#pragma once

#include <cstdint>

class Player;
class GameObject;
class WorldPacket;
class WorldSession;

namespace tbhost
{
namespace ritualfill
{
// ServerScript::OnPacketReceive: records a real player's `use` of a game object for the next tick, only while the fill is on.
// A bot's own use is ignored; the object is re-read (and type-checked) on the world thread.
void OnPacket(WorldSession* session, WorldPacket& packet);

// BotMgr::Update (world thread): the fill runs once a second, `diffMs` only drives that clock.
void Tick(std::uint32_t diffMs);

// PlayerScript::OnLogout: forgets the bot's hold (a later character reusing the guid must not inherit it) and the targets the
// player started. World thread.
void NoteLogout(Player* player);

// The owner rule of every word and every hold: the bot's master, or the commander its binding names (`chatin::Authorized`'s
// first two answers, and the rule `ritual` and `soulstone` already used). Bare membership of the bot's party is not enough to
// move it. World thread.
bool OwnedBy(Player* bot, Player* player);

// Round 2: a bot ordered to use one object (`use <name|entry>`, host/TbHostObjectUse.cpp), always by its owner. It walks,
// uses the object once and stands there until the same exits every hold has: the object is done/gone/out of range, the owner
// leaves the group, the map or the world, combat, death, an explicit order or HoldSeconds. False when the bot cannot take the
// hold now (already held for another object, or held by another system). World thread.
bool HoldNamed(Player* bot, GameObject* go, Player* initiator, std::uint32_t casters);

// Whether a type-18 object still has room for one more user, by the fill's own count (clicks, held bots, walking). `casters`
// is the object template's ritual.casters. World thread.
bool HasRoomForUser(GameObject* go, std::uint32_t casters);

// Ends a named-use hold (`follow`/`stay`/`attack` from an authorized sender, or `.bot follow|stay|attack`). False when this
// bot is not held by `use`, so the order still reaches the engine. World thread.
bool ReleaseNamed(Player* bot);

// Whether this bot already holds this object for the fill (an explicit `use` upgrades that hold to a named one). World thread.
bool HoldsObject(Player* bot, GameObject* go);
}
}
