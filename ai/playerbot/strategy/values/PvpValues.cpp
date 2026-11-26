
#include "playerbot/playerbot.h"
#include "PvpValues.h"
#include "playerbot/TbCompatBg.h"
#include "playerbot/ServerFacade.h"
#if TB_BG_BATTLEMASTER_PATH
#include "playerbot/TravelMgr.h"
#include "SharedValueContext.h"
#endif

using namespace ai;

#if TB_BG_BATTLEMASTER_PATH

std::list<std::pair<ObjectGuid::LowType const, CreatureData> const*> BgMastersValue::Calculate()
{
    BattlegroundTypeId bgTypeId = (BattlegroundTypeId)stoi(qualifier);

    std::vector<uint32> entries;
    std::map<Team, std::map<BattlegroundTypeId, std::list<uint32>>> battleMastersCache = sRandomBotFacade.GetBattleMastersCache();
    entries.insert(entries.end(), battleMastersCache[TEAM_BOTH_ALLOWED][bgTypeId].begin(), battleMastersCache[TEAM_BOTH_ALLOWED][bgTypeId].end());
    entries.insert(entries.end(), battleMastersCache[ALLIANCE][bgTypeId].begin(), battleMastersCache[ALLIANCE][bgTypeId].end());
    entries.insert(entries.end(), battleMastersCache[HORDE][bgTypeId].begin(), battleMastersCache[HORDE][bgTypeId].end());

    std::list<std::pair<ObjectGuid::LowType const, CreatureData> const*> bmGuids;

    for (auto entry : entries)
    {
        for(auto creaturePair : WorldPosition().GetCreaturesNear(0, entry))
        {
            bmGuids.push_back(creaturePair);
        }
    }

    return bmGuids;
}

std::pair<ObjectGuid::LowType const, CreatureData> const* BgMasterValue::Calculate()
{
    std::pair<ObjectGuid::LowType const, CreatureData> const* bmPair = NearestBm(false);

    if (!bmPair)
        bmPair = NearestBm(true);

    return bmPair;
}

std::pair<ObjectGuid::LowType const, CreatureData> const* BgMasterValue::NearestBm(bool allowDead)
{
    WorldPosition botPos(bot);

    std::list<std::pair<ObjectGuid::LowType const, CreatureData> const*> bmPairs = GAI_VALUE2(std::list<std::pair<ObjectGuid::LowType const, CreatureData> const*>, "bg masters", qualifier);

    float rDist;
    std::pair<ObjectGuid::LowType const, CreatureData> const* rbmPair = nullptr;

    for (auto& bmPair : bmPairs)
    {
        ObjectGuid bmGuid(HighGuid::Creature, bmPair->second.creature_id[0], bmPair->first);

        if (!bmPair)
            continue;

        WorldPosition bmPos(bmPair);

        float dist = botPos.distance(bmPos); //This is the aproximate travel distance.

        // Skip battlemasters that are not on the same map
        if (bot->GetMapId() != bmPos.GetMapId())
            continue;

        //Did we already find a closer unit that is not dead?
        if (rbmPair && rDist <= dist)
            continue;

        CreatureTemplate const* bmTemplate = sObjectMgr->GetCreatureTemplate(bmPair->second.creature_id[0]);

        if (!bmTemplate)
            continue;

        FactionTemplateEntry const* bmFactionEntry = sFactionTemplateStore.LookupEntry(bmTemplate->faction);

        //Is the unit hostile?
        if (ai->getReaction(bmFactionEntry) < REP_NEUTRAL)
            continue;

        AreaTableEntry const* area = bmPos.GetArea();

        if (!area)
            continue;

        //Is the area hostile?
        if (area->Team == 4 && bot->GetTeam() == ALLIANCE)
            continue;
        if (area->Team == 2 && bot->GetTeam() == HORDE)
            continue;

        if (!allowDead)
        {
            Unit* unit = ai->GetUnit(bmPair);

            if (!unit)
                continue;

            //Is the unit dead?
            if (unit->getDeathState() == DEAD)
                continue;
        }

        rbmPair = bmPair;
        rDist = dist;
    }

    return rbmPair;
}


BattlegroundTypeId RpgBgTypeValue::Calculate()
{
    GuidPosition guidPosition = AI_VALUE(GuidPosition, "rpg target");

    // check Deserter debuff
    if (!bot->CanJoinToBattleground())
        return BATTLEGROUND_TYPE_NONE;

    // check if has free queue slots
    if (!bot->HasFreeBattleGroundQueueId())
        return BATTLEGROUND_TYPE_NONE;

    if(guidPosition)
        for (uint32 i = 1; i < MAX_BATTLEGROUND_QUEUE_TYPES; i++)
        {
            BattlegroundQueueTypeId queueTypeId = (BattlegroundQueueTypeId)i;

            BattlegroundTypeId bgTypeId = sServerFacade.BgTemplateId(queueTypeId);

            Battleground* bg = sBattlegroundMgr->GetBattleGroundTemplate(bgTypeId);
            if (!bg)
                continue;

            if (bot->GetLevel() < bg->GetMinLevel())
                continue;

            // check if already in queue
            if (bot->InBattleGroundQueueForBattleGroundQueueType(queueTypeId))
                continue;

            std::map<Team, std::map<BattlegroundTypeId, std::list<uint32>>> battleMastersCache = sRandomBotFacade.GetBattleMastersCache();

            for (auto& entry : battleMastersCache[TEAM_BOTH_ALLOWED][bgTypeId])
                if (entry == guidPosition.GetEntry())
                    return bgTypeId;

            for (auto& entry : battleMastersCache[bot->GetTeam()][bgTypeId])
                if (entry == guidPosition.GetEntry())
                    return bgTypeId;
        }

    return BATTLEGROUND_TYPE_NONE;
}

#endif // TB_BG_BATTLEMASTER_PATH

Unit* FlagCarrierValue::Calculate()
{
    return BgFlagCarrierCompat(bot, sameTeam, sPlayerbotAIConfig.sightDistance, ignoreRange);
}
