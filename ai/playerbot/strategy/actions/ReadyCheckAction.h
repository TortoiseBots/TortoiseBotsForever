// The bot's answer to a ready check (TB's ReadyCheckAction): the engine action the incoming check's trigger fires and
// the one `.bot action ready` runs (host/TbReadyCheck.cpp Run), so both paths answer and report identically.
//
// The action only reads this bot's facts; the checkers, TB's thresholds, the report line and the answer packet are the
// host's (host/TbReadyCheckPure.h, host/TbReadyCheck.cpp). TB's deferred force-rebuff confirm
// (AiPlayerbot.ForceRebuffOnReadyCheck) and the `ready check finished`/`ready reply`/`force rebuff` rows are not part
// of this port: the answer leaves at once.
#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/Action.h"

namespace ai
{
    class ReadyCheckAction : public Action
    {
    public:
        ReadyCheckAction(PlayerbotAI* ai, std::string name = "ready check") : Action(ai, name) {}
        virtual bool Execute(Event& event) override;
    };
}
