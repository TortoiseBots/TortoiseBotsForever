#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The `ss` whisper word: lists, adds to and clears the spells the bot may not cast.
    class SkipSpellsListAction : public ChatCommandAction
    {
    public:
        SkipSpellsListAction(PlayerbotAI* ai) : ChatCommandAction(ai, "skip spells list") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }

    private:
        std::vector<std::string> ParseSpells(const std::string& text);
    };
}
