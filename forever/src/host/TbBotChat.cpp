#include "host/TbBotChat.h"
#include "host/TbBotChatPure.h"
#include "host/TbText.h"

#include "Config.h"

namespace tbhost
{
namespace botchat
{

bool SuggestEnabled()
{
    return sConfigMgr->GetBoolDefault("TortoiseBots.Chat.Suggest", false);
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
    return sConfigMgr->GetBoolDefault("TortoiseBots.Chat.Rpg", false);
}

std::string RpgLine(std::uint32_t pick)
{
    if (!RpgEnabled())
        return std::string();
    return TortoiseBots::tbtext::For(nullptr, TortoiseBots::botchat::pure::RpgLine(pick));
}

}
}
