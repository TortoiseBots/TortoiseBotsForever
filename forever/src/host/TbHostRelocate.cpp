// Post-revive rescue: the host half of host/TbHostRelocate.h. Compiled only with TORTOISEBOTS_SLICE1 (the TbHost
// name keeps it out of the option-OFF build), because every fact it reads is the engine's: the death count, the
// hostile-town loop, the travel target.
#include "host/TbHostRelocate.h"

#include "host/TbHostAltLevelZone.h"
#include "host/TbAltLevelZonePure.h"
#include "TbBotMgr.h"
#include "runtime/AltBotService.h"
#include "runtime/BotActivityLease.h"
#include "runtime/GuildOrderStore.h"
#include "runtime/PlayerbotAIStorage.h"

#include "playerbot/LowbieGraveyardPolicy.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/RandomBotFacade.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/policy/death/RelocationPolicy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"

#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "WorldSession.h"

namespace TortoiseBots
{
namespace relocate
{
namespace
{
// A real player in the bot's party: a bot-only party is nobody's business (the same test the abandoned-instance
// service makes).
bool GroupHasRealPlayer(Player* bot)
{
    Group* const group = bot->GetGroup();
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* const member = ObjectAccessor::FindPlayer(slot.guid);
        if (!member || member == bot || !member->IsInWorld() || !member->GetSession())
            continue;
        if (!member->GetSession()->IsBot())
            return true;
    }
    return false;
}

// The bots a rescue may move: the ones that play alone. On this host a pool bot, a console free bot and an alt
// playing on its own all answer `IsFreeBot` (the free kit); a commanded bot, a hire and an owned companion do not,
// and the master check below closes the window between a binding and the flag.
ai::RescueScope ScopeFor(Player* bot)
{
    ai::RescueScope scope;
    scope.switchOn = sPlayerbotAIConfig.relocateHopelessDeaths;
    scope.headlessSession = bot->GetSession() && bot->GetSession()->IsBot();
    scope.inWorld = bot->IsInWorld();
    scope.beingTeleported = bot->IsBeingTeleported();
    scope.battleground = bot->InBattleground();
    scope.groupedWithPlayer = GroupHasRealPlayer(bot);
    scope.autonomous = sRandomBotFacade.IsFreeBot(bot) ||
        AltBotService::Instance().IsAutonomous(bot->GetGUID());
    scope.hasMaster = !BotMgr::Instance().MasterOf(bot->GetGUID()).IsEmpty();
    scope.pinned = sRandomBotFacade.IsPinnedBot(bot->GetGUID().GetCounter());
    scope.dungeonCrew = BotActivityLeaseManager::Instance().GetActivity(bot->GetGUID().GetCounter()) ==
        BotActivity::Dungeon;
    return scope;
}

// A bot-only group is left before a move so the others do not pull the rescued bot back.
void LeaveBotOnlyGroup(Player* bot)
{
    if (Group* const group = bot->GetGroup())
        group->RemoveMember(bot->GetGUID(), GROUP_REMOVEMETHOD_DEFAULT);
}

uint32 DeathCount(PlayerbotAI* ai)
{
    ai::AiObjectContext* const context = ai ? ai->GetAiObjectContext() : nullptr;
    ai::Value<uint32>* const value = context ? context->GetValue<uint32>("death count") : nullptr;
    return value ? value->Get() : 0;
}

void ResetDeathCount(PlayerbotAI* ai)
{
    ai::AiObjectContext* const context = ai ? ai->GetAiObjectContext() : nullptr;
    if (ai::Value<uint32>* const value = context ? context->GetValue<uint32>("death count") : nullptr)
        value->Reset();
}

// The travel target that led the bot through the guards would walk it back from wherever it lands.
void DropTravelTarget(PlayerbotAI* ai)
{
    ai::AiObjectContext* const context = ai ? ai->GetAiObjectContext() : nullptr;
    ai::Value<ai::TravelTarget*>* const holder = context ? context->GetValue<ai::TravelTarget*>("travel target") : nullptr;
    ai::TravelTarget* const target = holder ? holder->Get() : nullptr;
    if (!target)
        return;
    sTravelMgr.SetNullTravelTarget(target);
    target->SetStatus(ai::TravelStatus::TRAVEL_STATUS_EXPIRED);
    target->SetExpireIn(1000);
}

// The racial start a sub-10 bot belongs at; the home bind when the store has no row for the race and class.
bool MoveToStart(Player* bot)
{
    PlayerInfo const* const info = sObjectMgr->GetPlayerInfo(bot->GetRace(), bot->GetClass());
    if (info && bot->TeleportTo(info->createPosition.Loc))
        return true;
    return bot->TeleportTo(bot->m_homebind);
}

// A bot working a farm order farms around where it stands; the plan only
// ever holds zones on the bot's own map. Carrying it to another continent
// left the row pointing at points it could never reach, and the travel log
// repeated crossmap/nolink until the order was cancelled.
bool LiveFarmOrder(Player* bot)
{
    std::optional<TortoiseBots::GuildOrders::OrderRecord> const row =
        TortoiseBots::GuildOrders::Find(bot->GetGUID().GetCounter());
    return row && !row->cancelled && row->type == TortoiseBots::GuildOrders::OrderType::Farm &&
        !TortoiseBots::GuildOrders::IsFinished(row->state);
}

bool Hopeless(Player* bot, PlayerbotAI* ai, ai::RescueScope const& scope)
{
    ai::HopelessFacts facts;
    facts.botLevel = bot->GetLevel();
    facts.inInstance = bot->GetMap() && bot->GetMap()->Instanceable();
    facts.allowIsolatedZones = sPlayerbotAIConfig.allowIsolatedCustomStartingZones;
    facts.isolatedZone = PlayerbotAIConfig::IsIsolatedCustomZone(bot->GetAreaId()) ||
        PlayerbotAIConfig::IsIsolatedCustomZone(bot->GetZoneId());
    facts.avoidTowns = sPlayerbotAIConfig.avoidHostileTowns;
    facts.hostileTown = sPlayerbotAIConfig.avoidHostileTowns &&
        ai::WorldPosition(bot).IsGuardedHostileTownFor(bot, 120.0f, false);
    facts.townLoop = sPlayerbotAIConfig.avoidHostileTowns &&
        ai->GetRecentHostileTownDeaths() >= PlayerbotAI::kHostileTownLoopDeaths;
    if (uint32 const areaId = bot->GetAreaId())
        sTravelMgr.TryGetValidatedAreaLevel(areaId, facts.areaLevel);
    facts.deathCount = DeathCount(ai);

    ai::RelocateDecision const decision = ai::CheckHopeless(scope, facts);
    if (!ai::RelocateEligible(decision))
    {
        TC_LOG_DEBUG("server", "TortoiseBots: hopeless check {} level {} area {}: {}", bot->GetName(), bot->GetLevel(),
            bot->GetAreaId(), ai::RelocateRefusalText(decision.refusal));
        return false;
    }

    LeaveBotOnlyGroup(bot);
    // A live order keeps the bot on its own continent: a sub-10 bot whose
    // start lies elsewhere stays put, and an older one is only rescued to a
    // spot on the map it already farms.
    bool const orderHolds = LiveFarmOrder(bot);
    bool moved = false;
    if (bot->GetLevel() < ai::LOWBIE_GRAVEYARD_MAX_LEVEL)
    {
        PlayerInfo const* const info = sObjectMgr->GetPlayerInfo(bot->GetRace(), bot->GetClass());
        if (orderHolds && info && info->createPosition.Loc.GetMapId() != bot->GetMapId())
        {
            TC_LOG_INFO("tortoisebots", "TortoiseBots: farm order keeps {} level {} on map {}: its start is on map {}",
                bot->GetName(), bot->GetLevel(), bot->GetMapId(), info->createPosition.Loc.GetMapId());
            return false;
        }
        moved = MoveToStart(bot);
    }
    else
        moved = tbhost::altlevelzone::TryRelocate(bot,
            orderHolds ? bot->GetMapId() : tbhost::altlevelzone::pure::kAnyMap);
    if (!moved)
        return false;

    bot->SaveToDB();
    ResetDeathCount(ai);
    ai->ClearHostileTownDeaths();
    if (decision.townLoop)
        DropTravelTarget(ai);
    TC_LOG_INFO("tortoisebots", "TortoiseBots: relocated {} bot {} level {} from area {} (level {}), deaths {}",
        decision.townLoop ? "town-loop" : "hopeless", bot->GetName(), bot->GetLevel(), bot->GetAreaId(),
        facts.areaLevel, facts.deathCount);
    return true;
}

// A sub-10 bot woken outside its level band (a valley's spirit healer stands in the next town) goes home instead of
// walking back through mobs it cannot survive. The home area must itself fit (ShouldSendLowbieHome fails closed).
bool LowbieHome(Player* bot)
{
    // A rescue already queued a teleport (or the bot is mid-transfer): a second one would fight it.
    if (!bot->IsInWorld() || bot->IsBeingTeleported())
        return false;
    if (bot->GetLevel() >= ai::LOWBIE_GRAVEYARD_MAX_LEVEL)
        return false;

    int32 areaLevel = 0;
    if (!bot->GetAreaId() || !sTravelMgr.TryGetValidatedAreaLevel(bot->GetAreaId(), areaLevel) || areaLevel <= 0)
        return false;
    int32 homeLevel = 0;
    if (!bot->m_homebindAreaId || !sTravelMgr.TryGetValidatedAreaLevel(bot->m_homebindAreaId, homeLevel) ||
        homeLevel <= 0)
        return false;
    if (!ai::ShouldSendLowbieHome(bot->GetLevel(), true, areaLevel, homeLevel))
        return false;

    LeaveBotOnlyGroup(bot);
    if (!bot->TeleportTo(bot->m_homebind))
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: lowbie-home teleport failed for bot {}, retaining position",
            bot->GetName());
        return false;
    }
    bot->SaveToDB();

    PlayerbotAI* const ai = PlayerbotAIStorage::Instance().GetAI(bot);
    DropTravelTarget(ai);
    ResetDeathCount(ai);
    TC_LOG_INFO("tortoisebots", "TortoiseBots: sent stranded lowbie {} level {} home from area level {}",
        bot->GetName(), bot->GetLevel(), areaLevel);
    return true;
}
} // namespace

bool PostRevive(Player* bot)
{
    if (!bot)
        return false;

    ai::RescueScope const scope = ScopeFor(bot);
    if (ai::CheckRescueScope(scope) != ai::RelocateRefusal::None)
        return false;

    PlayerbotAI* const ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (ai && Hopeless(bot, ai, scope))
        return true;
    return LowbieHome(bot);
}
} // namespace relocate
} // namespace TortoiseBots
