#include "host/TbBotChat.h"
#include "host/TbBotChatPure.h"
#include "host/TbText.h"

#include <atomic>

#include "Config.h"

namespace tbhost
{
namespace botchat
{

namespace
{
// Read once per config load: the engine asks per trigger and per bot, and an old live file without a key must not make
// the config manager warn on every check.
std::atomic<bool> g_suggestEnabled{false};
std::atomic<bool> g_rpgEnabled{false};
}

void LoadConfig()
{
    g_suggestEnabled.store(sConfigMgr->GetBoolDefault("TortoiseBots.Chat.Suggest", false), std::memory_order_relaxed);
    g_rpgEnabled.store(sConfigMgr->GetBoolDefault("TortoiseBots.Chat.Rpg", false), std::memory_order_relaxed);
}

bool SuggestEnabled()
{
    return g_suggestEnabled.load(std::memory_order_relaxed);
}

std::string SuggestLine(std::string_view qualifier, std::uint32_t pick, std::vector<std::string> const& args)
{
    if (!SuggestEnabled())
        return std::string();
    TortoiseBots::botchat::pure::LineRow const* row = TortoiseBots::botchat::pure::FindSuggestRow(qualifier);
    if (!row)
        return std::string();
    return TortoiseBots::tbtext::For(nullptr, TortoiseBots::botchat::pure::PickLine(*row, pick), args);
}

bool RpgEnabled()
{
    return g_rpgEnabled.load(std::memory_order_relaxed);
}

std::string RpgLine(std::uint32_t pick)
{
    if (!RpgEnabled())
        return std::string();
    return TortoiseBots::tbtext::For(nullptr, TortoiseBots::botchat::pure::RpgLine(pick));
}

}
}
