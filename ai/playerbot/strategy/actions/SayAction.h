#pragma once
#include "playerbot/PlayerbotAI.h"

#include "playerbot/strategy/Action.h"

namespace ai
{
    // The qualified say action behind SayStrategy's rows (`say::critical health` and so on): one line per bot per 30 s,
    // text from the host catalog (host/TbBotSay.*). It refuses while TortoiseBots.Chat.Say is 0, so the row cannot fire
    // even when a strategy edit adds it.
    class SayAction : public Action, public Qualified
    {
    public:
        SayAction(PlayerbotAI* ai) : Action(ai, "say"), Qualified() {}
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
        virtual bool isUsefulWhenStunned() override { return true; }
        virtual bool ConsumesTurn() const override { return false; }

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "say"; }
        virtual std::string GetHelpDescription()
        {
            return "This action makes the bot call out a condition in say (critical health, low health, low mana or a "
                   "crowd of attackers). It needs TortoiseBots.Chat.Say = 1.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return { "last said" }; }
#endif
    };

    class SpeakAction : public Action, public Qualified
    {
    public:
        SpeakAction(PlayerbotAI* ai) : Action(ai, "speak"), Qualified() {};
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "speak"; } //Must equal iternal name
        virtual std::string GetHelpDescription()
        {
            return "This action wil make bots speak a certain line\n"
                   "Use \\p, \\1 \\y ect to make bots use different channels.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {""}; }
#endif
    };
}
