#include "host/TbBotSay.h"
#include "host/TbBotSayPure.h"
#include "host/TbText.h"

#include <atomic>

#include "Config.h"

namespace tbhost
{
namespace botsay
{

namespace
{
// Read once per config load: the engine asks per tick and per bot, and an old live file without the key must not make
// the config manager warn on every check.
std::atomic<bool> g_enabled{false};
}

void LoadConfig()
{
    g_enabled.store(sConfigMgr->GetBoolDefault("TortoiseBots.Chat.Say", false), std::memory_order_relaxed);
}

bool Enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

std::string Line(std::string_view qualifier, std::uint32_t pick)
{
    if (!Enabled())
        return std::string();
    TortoiseBots::botsay::pure::KindLines const* row = TortoiseBots::botsay::pure::FindKind(qualifier);
    if (!row)
        return std::string();
    return TortoiseBots::tbtext::For(nullptr, TortoiseBots::botsay::pure::PickLine(*row, pick));
}

}
}
