// Server-owned bot LFG crews: the live half of host/TbBotLfgPure.h.
//
// With AiPlayerbot.BotLfgGroups = 1 and AiPlayerbot.DungeonSelfClear = 1, a crew of four free world bots forms from a
// proven plan (`ai_bot_lfg_plan`), leaves one role open for a real player, advertises in LookingForGroup and invites a
// player who whispers `inv`. Without a player by AiPlayerbot.BotLfgFillAfterMinutes a bot takes the open slot, and the
// bot-filled group is released after two minutes. The group's LFG role bits are set, the bots' kits are forced to the
// roles they play, and every bot returns to the free pool when the crew ends. The decisions are pure
// (host/TbBotLfgPure.h); this header only names the world entry points.
//
// A whisper to the crew leader is claimed by chatin::Resolve (host/chat/TbChatIn.cpp) before the engine inbox, so a
// stranger reaches the crew and never the bot's chat commands.
#pragma once

#include <string>

class ObjectGuid;
class Player;

namespace TortoiseBots
{
namespace botlfg
{
// The WorldScript that forms, advertises, ticks and releases the crews. Registers only when the engine is built in
// (called from lfg::RegisterScripts, host/TbHostLfgFill.cpp).
void RegisterScripts();

// A real player's whisper to a crew leader. True when the line belonged to a crew (an answer may still have been
// skipped by the reply gap); the engine's inbox must not see it then. World thread only.
bool HandleWhisper(Player* leader, Player* sender, std::string const& text);

// True while the bot belongs to an active server-formed LFG crew (exempts waiting crews from the abandoned-party sweep).
bool IsCrewMember(ObjectGuid const& guid);
} // namespace botlfg
} // namespace TortoiseBots
