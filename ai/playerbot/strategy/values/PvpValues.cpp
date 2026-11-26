
#include "playerbot/playerbot.h"
#include "PvpValues.h"
#include "playerbot/policy/bg/BgIds.h"
#include "playerbot/ServerFacade.h"

using namespace ai;

Unit* ai::BgFlagCarrier(Player* bot, bool sameTeam, float sightDistance, bool ignoreRange)
{
    Battleground* battleground = bot ? bot->GetBattleground() : nullptr;
    if (!battleground || bot->GetBattlegroundTypeId() != BATTLEGROUND_WS)
        return nullptr;

    Team const side = sameTeam ? bot->GetBGTeam() : (bot->GetBGTeam() == ALLIANCE ? HORDE : ALLIANCE);
    // Alliance players carry the Horde's flag (Warsong), Horde players the Alliance's (Silverwing): the mapping is pure (BgIds.h).
    uint32 const aura = TortoiseBots::bg::WsgCarrierAuraOf(side == ALLIANCE ? TortoiseBots::bg::BgSide::Alliance : TortoiseBots::bg::BgSide::Horde);
    for (auto const& entry : battleground->GetPlayers())
    {
        if (entry.second.Team != side)
            continue;
        Player* carrier = ObjectAccessor::GetPlayer(*bot, entry.first);
        if (!carrier || !carrier->HasAura(aura))
            continue;
        if (ignoreRange || bot->IsWithinDistInMap(carrier, sightDistance))
            return carrier;
        return nullptr;
    }
    return nullptr;
}

bool ai::BgBotCarriesFlag(Player* bot)
{
    return bot && bot->GetBattleground() && bot->GetBattlegroundTypeId() == BATTLEGROUND_WS &&
        (bot->HasAura(TortoiseBots::bg::kWsgCarrierAuraWarsong) || bot->HasAura(TortoiseBots::bg::kWsgCarrierAuraSilverwing));
}

Unit* FlagCarrierValue::Calculate()
{
    return BgFlagCarrier(bot, sameTeam, sPlayerbotAIConfig.sightDistance, ignoreRange);
}
