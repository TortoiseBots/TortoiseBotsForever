// Guild bots on ForeverCore: a pool bot that accepts a real player's guild invite is remembered as that guild's bot
// (runtime/ClaimLifecycle.h, table `tortoise_bots_claimed`) until it leaves the guild or the guild disbands. The claimer and
// the guild's officers (the rank that may edit officer notes) control it like their own bot.
#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace claim
{
// World start (TbScripts.cpp, OnWorldInitialized): creates the table when missing and loads the claims once.
void LoadAtStartup();

// The free bot's invite leg accepted an invite (host/TbHostGuildJoin.cpp): claims the bot for the player who sent it, when
// that was a real player and the bot is a pool bot nobody hired.
void NoteGuildJoined(Player* bot, std::uint64_t guildId);

// The GuildScript hooks: who invited whom, a member leaving, a guild disbanding.
void AddScripts();
} // namespace claim
} // namespace TortoiseBots
