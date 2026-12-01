#include "playerbot/playerbot.h"
#include "GuildTriggers.h"
#include "playerbot/strategy/actions/GuildCreateActions.h"

using namespace ai;

bool BuyTabardTrigger::IsActive()
{
    return WantsGuildTabard(ai, bot);
}
