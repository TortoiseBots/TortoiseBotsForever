// The addon channel's player-commander verbs (TBF #300): the TBFM addon sends `commander bind <LeadBot> [<Bot> ...] inparty`,
// `commander unbind`, `commander status` (BotRun.lua) and the orders as `cmd <order>`. Each is a dedicated verb, never the
// generic passthrough: the handler answers its own intent (`commander bind`, `cmd stay`, ...), so the passthrough's bare-verb
// summary would answer the wrong stream.
//
// A verb runs the same player handler with the reply sink set and sends every captured line — the human ones, then the one
// ACK/ERR — as addon messages, so one builder answers both transports.
#include "host/player/TbPlayerCommander.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/player/TbPlayerCmd.h"

#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots
{
namespace player
{
namespace cmdr
{
namespace
{
void HandleCapturedVerb(Player* requester, std::string_view word, std::string_view args)
{
    std::vector<std::string> lines;
    SetReplySink(&lines);
    std::string const rest = args.empty() ? std::string(word) : std::string(word) + " " + std::string(args);
    bool const claimed = Dispatch(requester, rest);
    SetReplySink(nullptr);
    if (!claimed)
    {
        addon::Err(requester, word, "disabled", "the bot module is off");
        return;
    }
    if (lines.empty())
    {
        addon::Err(requester, word, "unknown", "no reply");
        return;
    }
    for (std::string const& line : lines)
        if (!line.empty())
            addon::Send(requester, line);
}

void HandleCommanderVerb(Player* requester, std::string_view args)
{
    HandleCapturedVerb(requester, "commander", args);
}

void HandleCmdVerb(Player* requester, std::string_view args)
{
    HandleCapturedVerb(requester, "cmd", args);
}
}

void RegisterAddonVerbsCommander()
{
    addon::RegisterVerb("commander", &HandleCommanderVerb);   // advertises the bare `commander` verb
    addon::Advertise("commander:bind");
    addon::Advertise("commander:unbind");
    addon::Advertise("commander:status");
    addon::RegisterVerb("cmd", &HandleCmdVerb);               // advertises the bare `cmd` verb
    addon::Advertise("cmd");
}
}
}
}

#else   // no engine: nothing answers the verb, so the addon keeps to the bridge

namespace TortoiseBots
{
namespace player
{
namespace cmdr
{
void RegisterAddonVerbsCommander() { }
}
}
}

#endif
