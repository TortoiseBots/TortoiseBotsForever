// The bot text table on ForeverCore: `ai_playerbot_texts`, the rows the engine asks for by name.
// World thread only (one load when the engine reads its configuration, then a lookup per whisper or command). The
// switch is read at that load, so TortoiseBots.BotTexts.Enable takes a restart; with it off nothing is queried and
// every lookup answers empty.
#pragma once

#include <map>
#include <string>

namespace TortoiseBots
{
namespace bottexts
{

bool Enabled();
void Load();

// The one-argument lookup (TB PlayerbotTextMgr::GetBotText(name)): the empty text with the switch off or no row.
std::string Get(std::string const& name);

// TB's placeholder form: a missing text answers the name itself, then the placeholders are replaced. With the switch off it
// answers empty like the one-argument lookup, so no internal key is ever whispered.
std::string Get(std::string const& name, std::map<std::string, std::string> const& placeholders);

} // namespace bottexts
} // namespace TortoiseBots
