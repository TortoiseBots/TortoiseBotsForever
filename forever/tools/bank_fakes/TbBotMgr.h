#pragma once
#include "ObjectGuid.h"

#include <cstdint>
#include <set>

namespace TortoiseBots
{

// Is the sender a bot? The chat claim leaves a bot's own whisper alone; the test registers the bots it creates.
class BotMgr
{
public:
    static BotMgr& Instance()
    {
        static BotMgr mgr;
        return mgr;
    }

    bool IsBot(ObjectGuid const& guid) const { return _bots.count(guid.GetCounter()) != 0; }
    void MarkBot(ObjectGuid const& guid) { _bots.insert(guid.GetCounter()); }
    void ClearBots() { _bots.clear(); }

private:
    std::set<uint32_t> _bots;
};

} // namespace TortoiseBots
