#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    class KeepItemAction : public ChatCommandAction
    {
    public:
        KeepItemAction(PlayerbotAI* ai, std::string name = "keep") : ChatCommandAction(ai, name) {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "keep"; } //Must equal internal name
        virtual std::string GetHelpDescription()
        {
            return "Pins what the bot must do with an item: keep it, always wear it, leave it in the bags,\n"
                "always roll greed or always roll need. The pin is saved with the bot's other AI values.\n"
                "Usage: keep [none|keep|equip|bag|greed|need|?] [item link or name]\n"
                "Example: keep equip [item link]\n"
                "Example: keep ?\n"
                "types:\n"
                "?: list the named items and their pins, or every pinned item.\n"
                "none: clear the pin.\n"
                "keep: never sell or destroy the item.\n"
                "equip: wear it over another piece.\n"
                "bag: keep it in the bags and never equip it.\n"
                "greed: get more of it and roll greed.\n"
                "need: get more of it and roll need.\n";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return { "force item usage" }; }
#endif
    };
}
