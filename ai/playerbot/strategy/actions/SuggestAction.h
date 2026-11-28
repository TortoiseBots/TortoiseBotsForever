#pragma once

#include "playerbot/strategy/Action.h"

namespace ai
{
    // Idle suggestion rows of the Turtle EmoteStrategy: pool bots only, never grouped, never in an instance, and only
    // while a real player is near enough to hear /say. TortoiseBots.Chat.Suggest gates both the rows and the lines.
    class SuggestActionBase : public Action
    {
    public:
        SuggestActionBase(PlayerbotAI* ai, std::string name) : Action(ai, name) {}

        virtual bool isUseful() override;
        virtual bool isUsefulWhenStunned() override { return true; }
        virtual bool ConsumesTurn() const override { return false; }

    protected:
        // A row that spoke stamps both its own key and the shared one, so neither row speaks again for five minutes;
        // a row that had nothing to say stamps only its own, so the other row can still speak.
        void StampSpoken(bool said);
    };

    class SuggestWhatToDoAction : public SuggestActionBase
    {
    public:
        SuggestWhatToDoAction(PlayerbotAI* ai) : SuggestActionBase(ai, "suggest what to do") {}

        virtual bool Execute(Event& event) override;

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "suggest what to do"; }
        virtual std::string GetHelpDescription()
        {
            return "The bot says a dungeon, quest or general suggestion in /say. Needs TortoiseBots.Chat.Suggest = 1.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return { "last said" }; }
#endif
    };

    class SuggestTradeAction : public SuggestActionBase
    {
    public:
        SuggestTradeAction(PlayerbotAI* ai) : SuggestActionBase(ai, "suggest trade") {}

        virtual bool Execute(Event& event) override;

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "suggest trade"; }
        virtual std::string GetHelpDescription()
        {
            return "The bot offers a stack of trade goods in /say. Needs TortoiseBots.Chat.Suggest = 1.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return { "last said" }; }
#endif
    };
}
