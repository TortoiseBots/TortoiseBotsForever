#include "playerbot/strategy/Action.h"
#include "WorldBuffAction.h"
#include "playerbot/AiFactory.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/WorldBuffPolicy.h"
#include "GameEventMgr.h"

using namespace ai;

bool WorldBuffAction::Execute(Event&)
{
    std::vector<uint32> const buffs = NeedWorldBuffs(bot);
    bool cast = false;
    for (uint32 spellId : buffs)
        cast = PlayerbotAI::AddAura(bot, spellId) || cast;
    return cast;
}

std::vector<uint32> WorldBuffAction::NeedWorldBuffs(Unit* unit)
{
    if (!unit || sPlayerbotAIConfig.worldBuffs.empty())
        return {};

    Player* player = unit->ToPlayer();

    ai::worldbuff::Bot state;
    state.factionId = PlayerbotAI::GetFactionReaction(unit->GetFactionTemplateEntry(), GetFactionTemplateEntryCompat(1)) >= REP_NEUTRAL ? 1 : 2;
    state.classId = unit->GetClass();
    state.specId = player ? uint32(AiFactory::GetPlayerSpecTab(player) + 1) : 0;
    state.level = unit->GetLevel();

    return ai::worldbuff::MissingBuffs(sPlayerbotAIConfig.worldBuffs, state,
        [](uint32 eventId) { return sGameEventMgr->IsActiveEvent(uint16(eventId)); },
        [unit](uint32 spellId) { return unit->HasAura(spellId); });
}
