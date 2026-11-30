#pragma once

// Grants missing Classic profession tools (into a free bag slot, once, no
// duplicates) to pool/free bots on login and level-up. Sync never touches real
// players or owned alts; EnsureLockpickingTools is the lockbox service's own
// cast prerequisite and does cover an owned rogue (see its comment).

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace autotools
{

// TortoiseBots.AutoTools (default 1), read by OnConfigLoad.
void LoadConfig();
bool Enabled();

// Grants any missing tools for the bot's learned professions; returns how many
// items were added. `why` labels the log line ("login" or "level").
uint32_t Sync(Player* bot, char const* why);

// Thieves' Tools (5060) for a rogue that is about to pick a lock, whatever
// owns it: Pick Lock 1804 names the tool as its totem, so the core refuses the
// pick without it. True when the bot holds the tool (or just received one);
// unlike Sync this is a service prerequisite, not the profession kit, so it
// covers hired and owned rogues too. `why` labels the log line.
bool EnsureLockpickingTools(Player* bot, char const* why);

} // namespace autotools
} // namespace TortoiseBots
