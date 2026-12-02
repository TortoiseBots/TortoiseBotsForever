// Helmet and cloak display for pool bots (TortoiseBots RandomBotShowHelmet /
// RandomBotShowCloak): a login re-applies the two settings so a config change
// reaches existing pool characters. Hired companions and claimed guild bots
// are skipped, as in the baseline. The decision is core-free in
// TbHostCosmeticPure.h; this file applies it to the bot's visible items.
#pragma once

class Player;

namespace tbhost
{
namespace cosmetic
{

// PlayerScript::OnLogin for a bot, after the login gear syncs. Idempotent.
void ApplyOnLogin(Player* bot);

} // namespace cosmetic
} // namespace tbhost
