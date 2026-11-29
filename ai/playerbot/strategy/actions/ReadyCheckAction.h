// The bot's answer to a ready check (TB's ReadyCheckAction): the engine action the incoming check's trigger fires and
// the one `.bot action ready` runs (host/TbReadyCheck.cpp Run), so both paths answer and report identically.
//
// The action only reads this bot's facts; the checkers, TB's thresholds, the report line and the answer packet are the
// host's (host/TbReadyCheckPure.h, host/TbReadyCheck.cpp). TB's deferred force-rebuff confirm is here too: with
// AiPlayerbot.ForceRebuffOnReadyCheck on, an incoming check that finds the bot out of combat is reported at once, opens
// the top-off window and is answered later by the ready reply (ai/playerbot/ReadyRebuffPolicy.h has the decision rules).
// A manual "ready" order always answers at once and settles any held confirm.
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

    // The held confirm of a deferred ready check (TB's ReadyReplyAction): answers the check the session is holding for
    // this bot once the top-off settles (grace passed, no buff cast running) or the cap hits. The "force rebuff pending"
    // trigger fires it.
    class ReadyReplyAction : public Action
    {
    public:
        ReadyReplyAction(PlayerbotAI* ai, std::string name = "ready reply") : Action(ai, name) {}
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
    };
}
