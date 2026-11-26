
#include "playerbot/playerbot.h"
#include "PvpTriggers.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/TbCompatBg.h"
#include "playerbot/policy/bg/BgIds.h"
#include "playerbot/strategy/values/PositionValue.h"

using namespace ai;

bool PlayerHasNoFlag::IsActive()
{
#ifdef MANGOS
    if (ai->GetBot()->InBattleground())
    {
        if (ai->GetBot()->GetBattlegroundTypeId() == BattlegroundTypeId::BATTLEGROUND_WS)
        {
            BattleGroundWS *bg = (BattleGroundWS*)ai->GetBot()->GetBattleground();
            if (!(bg->GetFlagState(bg->getOtherTeam(bot->GetTeam())) == BG_WS_FLAG_STATE_ON_PLAYER))
                return true;
            if (bot->GetGUID() == bg->GetAllianceFlagCarrierGuid() || bot->GetGUID() == bg->GetHordeFlagCarrierGuid())
            {
                return false;
            }
            return true;
        }
        return false;
    }
#endif
    return false;
}

bool PlayerIsInBattleground::IsActive()
{
    return ai->GetBot()->InBattleground();
}

bool BgWaitingTrigger::IsActive()
{
    if (bot->InBattleground())
    {
        if (bot->GetBattleground() && bot->GetBattleground()->GetStatus() == STATUS_WAIT_JOIN)
            return true;
    }
    return false;
}

bool BgActiveTrigger::IsActive()
{
    if (bot->InBattleground())
    {
        if (bot->GetBattleground() && bot->GetBattleground()->GetStatus() == STATUS_IN_PROGRESS)
            return true;
    }
    return false;
}

bool BgObjectiveFarTrigger::IsActive()
{
    if (!bot->InBattleground() || bot->IsMounted() || bot->IsInCombat())
        return false;

    // Travel form / Ghost Wolf count as mounted too (speed > 0).
    if (AI_VALUE2(uint32, "current mount speed", "self target"))
        return false;

    Battleground* bg = bot->GetBattleground();
    if (!bg || bg->GetStatus() != STATUS_IN_PROGRESS)
        return false;

    // WSG flag carriers do not mount (CheckMountStateAction::isUseful).
    if (bot->HasAura(TortoiseBots::bg::kWsgCarrierAuraWarsong) || bot->HasAura(TortoiseBots::bg::kWsgCarrierAuraSilverwing))
        return false;

    PositionEntry pos = context->GetValue<PositionMap&>("position")->Get()["bg objective"];
    if (!pos.isSet() || pos.mapId != bot->GetMapId())
        return false;

    return BgDistanceToCompat(bot, pos.x, pos.y, pos.z) > 40.0f;
}

bool BgInviteActiveTrigger::IsActive()
{
    return false;
}

bool BgEndedTrigger::IsActive()
{
    if (bot->InBattleground())
    {
        if (bot->GetBattleground() && bot->GetBattleground()->GetStatus() == STATUS_WAIT_LEAVE)
            return true;
    }
    return false;
}

bool TimerBgTrigger::IsActive()
{
    if (!bot->InBattleground())
        return false;

    time_t now = time(nullptr);
    if (now - lastCheck >= 60)
    {
        lastCheck = now;
        return true;
    }

    return false;
}

bool PlayerIsInBattlegroundWithoutFlag::IsActive()
{
#ifdef MANGOS
    if (ai->GetBot()->InBattleground())
    {
        if (ai->GetBot()->GetBattlegroundTypeId() == BattlegroundTypeId::BATTLEGROUND_WS)
        {
            BattleGroundWS *bg = (BattleGroundWS*)ai->GetBot()->GetBattleground();
            if (!(bg->GetFlagState(bg->getOtherTeam(bot->GetTeam())) == BG_WS_FLAG_STATE_ON_PLAYER))
                return true;
            if (bot->GetGUID().GetCounter() == bg->GetAllianceFlagCarrierGuid() || bot->GetGUID().GetCounter() == bg->GetHordeFlagCarrierGuid())
            {
                return false;
            }
        }
        return true;
    }
#endif
    return false;
}

bool PlayerHasFlag::IsActive()
{
    ai::PositionEntry pos = context->GetValue<ai::PositionMap&>("position")->Get()["bg objective"];
    if (bot->InBattleground())
    {
        if (bot->GetBattlegroundTypeId() == BattlegroundTypeId::BATTLEGROUND_WS)
        {
            if (pos.isSet() && sServerFacade.GetDistance2d(bot, pos.x, pos.y) < 10.0f)
                return false;

            return BgBotCarriesFlagCompat(bot);
        }
        return false;
    }
    return false;
}

bool TeamHasFlag::IsActive()
{
#ifdef MANGOS
    if (ai->GetBot()->InBattleground())
    {
        if (ai->GetBot()->GetBattlegroundTypeId() == BattlegroundTypeId::BATTLEGROUND_WS)
        {
            BattleGroundWS *bg = (BattleGroundWS*)ai->GetBot()->GetBattleground();

            if (bot->GetGUID() == bg->GetAllianceFlagCarrierGuid() || bot->GetGUID() == bg->GetHordeFlagCarrierGuid())
            {
                return false;
            }

            if (bg->GetFlagState(bg->getOtherTeam(bot->GetTeam())) == BG_WS_FLAG_STATE_ON_PLAYER)
                return true;
        }
        return false;
    }
#endif
    return false;
}

bool EnemyTeamHasFlag::IsActive()
{
    if (ai->GetBot()->InBattleground())
    {
        if (ai->GetBot()->GetBattlegroundTypeId() == BattlegroundTypeId::BATTLEGROUND_WS)
            return BgFlagCarrierCompat(bot, false, sPlayerbotAIConfig.sightDistance, true) != nullptr;
        return false;
    }
    return false;
}

bool EnemyFlagCarrierNear::IsActive()
{
    Unit* carrier = AI_VALUE(Unit*, "enemy flag carrier");
    return carrier && sServerFacade.IsDistanceLessOrEqualThan(sServerFacade.GetDistance2d(bot, carrier), VISIBILITY_DISTANCE_SMALL);
}

bool TeamFlagCarrierNear::IsActive()
{
    Unit* carrier = AI_VALUE(Unit*, "team flag carrier");
    return carrier && sServerFacade.IsDistanceLessOrEqualThan(sServerFacade.GetDistance2d(bot, carrier), VISIBILITY_DISTANCE_SMALL);
}

bool PlayerWantsInBattlegroundTrigger::IsActive()
{
    if (bot->InBattleground())
        return false;

    if (bot->GetBattleground() && bot->GetBattleground()->GetStatus() == STATUS_WAIT_JOIN)
        return false;

    if (bot->GetBattleground() && bot->GetBattleground()->GetStatus() == STATUS_IN_PROGRESS)
        return false;

    if (!BgBotMayQueueCompat(bot))
        return false;

    return true;
};
