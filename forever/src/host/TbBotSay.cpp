#include "host/TbBotSay.h"
#include "host/TbBotSayPure.h"
#include "host/TbText.h"

#include "Config.h"

namespace tbhost
{
namespace botsay
{

bool Enabled()
{
    return sConfigMgr->GetBoolDefault("TortoiseBots.Chat.Say", false);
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
