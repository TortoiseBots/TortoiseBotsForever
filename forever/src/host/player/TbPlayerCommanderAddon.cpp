// The addon channel's `commander` verb (TBF #300 round R1): the TBFM addon sends `commander bind <LeadBot> [<Bot> ...] inparty`,
// `commander unbind` and `commander status` (BotRun.lua). It is a dedicated verb, never the generic passthrough: the handler
// answers its own intent (`commander bind`, ...), so the passthrough's bare-verb summary would answer the wrong stream.
//
// The verb runs the same player handler with the reply sink set and sends every captured line — the human ones, then the one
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
void HandleCommanderVerb(Player* requester, std::string_view args)
{
    std::vector<std::string> lines;
    SetReplySink(&lines);
    std::string const rest = args.empty() ? std::string("commander") : std::string("commander ") + std::string(args);
    bool const claimed = Dispatch(requester, rest);
    SetReplySink(nullptr);
    if (!claimed)
    {
        addon::Err(requester, "commander", "disabled", "the bot module is off");
        return;
    }
    if (lines.empty())
    {
        addon::Err(requester, "commander", "unknown", "no reply");
        return;
    }
    for (std::string const& line : lines)
        if (!line.empty())
            addon::Send(requester, line);
}
}

void RegisterAddonVerbsCommander()
{
    addon::RegisterVerb("commander", &HandleCommanderVerb);   // advertises the bare `commander` verb
    addon::Advertise("commander:bind");
    addon::Advertise("commander:unbind");
    addon::Advertise("commander:status");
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
