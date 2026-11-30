#pragma once

// Charter signing for a bot that is not a player's own alt: a pool bot, a free bot or a hired companion answers the
// guild charter a player hands it. The bot session copies the petition offer into the host's slot; the world tick
// decides and signs through the guild seam. Nothing here runs on the sending thread.
//
// The bot's existing security check chooses the inviter, as TortoiseBots does: the owner, a group member, or a
// stranger the check allows. A player's own alt keeps host/TbHostAltGuild (its account test and its switch); this
// service is the pool/free path and never runs for an owned bot.

#include "ObjectGuid.h"

class Player;

namespace tbhost
{
namespace charter
{

// World thread: consume the newest captured charter offer for this bot, decide and sign when accepted. Cheap while
// nothing was captured. The caller runs it only for a bot that is not an owned alt, and only with guilds on.
void Tick(Player* bot);

} // namespace charter
} // namespace tbhost
