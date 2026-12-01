
#include "playerbot/playerbot.h"
#include "RemoveAuraAction.h"
#include "playerbot/ServerFacade.h"

using namespace ai;

bool RemoveAuraAction::Execute(Event& event)
{
    std::string spell = aura;
    if (spell.empty())
    {
        spell = event.GetParam();
    }

    bool removed = ai->RemoveAura(spell);

    // Only the whispered `ra` has an owner; the strategy rows fire with none and stay quiet.
    if (event.GetOwner())
    {
        if (spell.empty())
            ai->TellPlayer(event.GetOwner(), "Tell me which aura to remove");
        else if (removed)
            ai->TellPlayer(event.GetOwner(), "Removed " + spell);
        else
            ai->TellPlayer(event.GetOwner(), "I do not have " + spell);
    }

    return removed;
}
