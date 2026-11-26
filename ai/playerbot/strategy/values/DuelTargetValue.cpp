
#include "playerbot/playerbot.h"
#include "DuelTargetValue.h"

using namespace ai;

Unit* DuelTargetValue::Calculate()
{
    ObjectGuid const opponent = bot->duel && bot->duel->Opponent ? bot->duel->Opponent->GetGUID() : ObjectGuid::Empty;
    if (opponent.IsEmpty()) return nullptr;
    return ObjectAccessor::GetUnit(*bot, opponent);
}
