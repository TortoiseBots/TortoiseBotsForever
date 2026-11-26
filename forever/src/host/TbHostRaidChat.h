#pragma once

// Raid chat calls: the bots' opt-in, group-useful mechanic lines in party and raid chat. The rules are in
// TbRaidChatPure.h; this header is the host seam TbScripts.cpp and the `.bot raidchat` command call.
//
// Compiled in the slice build only (the TbHost* filter in CMakeLists.txt): the calls are class AI, so the
// registration and the config load sit under TORTOISEBOTS_SLICE1. World thread only, except the two hooks the
// core fires on a map thread: those queue a plain event and the world tick sends it.

#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace raidchat
{

// Reads the eight TortoiseBots.RaidChat.* keys, resolves the bomb spell ids on this core, and drops the state when
// the switch is off. Called from the world config load, so `.reload config` applies it.
void LoadConfig();

// The world tick, the bot cast hook and the unit death hook. Called once, from AddSC_tortoisebots.
void AddScripts();

bool Enabled();

// A player's own opt-out (`.bot raidchat off|on`), per Battle.net account: a line is sent only to the group members
// who have not opted out, so a group where every real player opted out hears nothing. Kept in RAM, like
// `.bot language`, and forgotten on a restart.
void SetOptOut(std::uint32_t bnet, bool optOut);
bool OptedOut(std::uint32_t bnet);

// One line for `.tb raidchat status`.
std::string StatusLine();

} // namespace raidchat
} // namespace TortoiseBots
