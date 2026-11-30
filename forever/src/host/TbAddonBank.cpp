// Issue #617: the `command <bot> bank ...` bridge the manager's bank panel uses (see host/TbAddonBank.h). The bank
// rules are host/TbBankPure.h and the work is host/TbHostBank.cpp; this file only parses `<bot> <word>` off the addon
// line and refuses every tail that is not a bank word, so the verb never becomes a general engine proxy.
#include "host/TbAddonBank.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/TbBankPure.h"
#include "host/TbH3.h"
#include "host/TbHostBank.h"

#include "TbBotMgr.h"

#include "Player.h"

#include <cctype>
#include <string>
#include <string_view>

namespace TortoiseBots
{
namespace addonbank
{
namespace
{
namespace bc = TortoiseBots::bankcmd;

std::string_view Trim(std::string_view text)
{
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;
    return text.substr(begin, end - begin);
}

void HandleCommand(Player* requester, std::string_view args)
{
    std::string_view const input = Trim(args);
    std::size_t const split = input.find_first_of(" \t");
    std::string_view const name = input.substr(0, split);
    std::string_view const tail = split == std::string_view::npos ? std::string_view() : Trim(input.substr(split + 1));

    if (name.empty() || tail.empty())
    {
        addon::Err(requester, "command", "usage", "use: command <bot> bank [query] | command <bot> gbank");
        return;
    }

    Player* bot = h3::FindOnline(name);
    if (!bot || !BotMgr::Instance().IsBot(bot->GetGUID()))
    {
        addon::Err(requester, "command", "no-bot", std::string(name));
        return;
    }

    bc::Word const word = bc::Parse(tail, false, bot->GetName());
    if (word.kind == bc::Word::Kind::None)
    {
        addon::Err(requester, "command", "unsupported", "only the bank words are native");
        return;
    }
    if (!tbhost::bank::HandleChat(bot, requester, false, std::string(tail)))
    {
        addon::Err(requester, "command", "refused", "only the bot's owner (or a GameMaster) may do that");
        return;
    }
    addon::Ack(requester, "command", "bot:" + bot->GetName(), 1, "forwarded");
}

} // namespace

void RegisterAddonVerbsBank()
{
    addon::RegisterVerb("command", &HandleCommand);
}

} // namespace addonbank
} // namespace TortoiseBots

#else // no engine: the addon channel has no bank word to route

namespace TortoiseBots
{
namespace addonbank
{
void RegisterAddonVerbsBank() { }
}
}

#endif
