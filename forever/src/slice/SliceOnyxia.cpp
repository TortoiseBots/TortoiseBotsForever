#include "playerbot/playerbot.h"
#include "playerbot/strategy/actions/OnyxiaAirActions.h"
#include "playerbot/strategy/triggers/OnyxiaAirTriggers.h"
#include "playerbot/policy/raid/OnyxiaAirPolicy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/actions/ChooseTargetActions.h"
#include "playerbot/strategy/generic/RaidDungeonStrategies.h"
#include "Creature.h"
#include "GameObject.h"
#include "Map.h"
#include "Player.h"
#include "Spell.h"
#include "SpellInfo.h"

#include <cmath>
#include <list>
#include <string>
#include <vector>

namespace ai
{
namespace
{
bool HasExplicitOrder(PlayerbotAI* ai)
{
    return ai && !ai->GetAiObjectContext()->GetValue<ObjectGuid>("explicit attack target")->Get().IsEmpty();
}

// Onyxia in the bot's reach. The cached attacker and possible-target lists are the fight's own view (no grid sweep);
// the current target is the fallback for a tick where she is on the bot but the lists have not caught up.
Unit* OnyxiaBoss(PlayerbotAI* ai, Player* bot)
{
    if (!ai || !bot || bot->GetMapId() != kOnyxiaMapId)
        return nullptr;
    for (char const* key : {"attackers", "possible targets no los"})
        for (ObjectGuid guid : ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>(key)->Get())
        {
            Unit* unit = ai->GetUnit(guid);
            if (unit && unit->GetEntry() == kOnyxiaEntry && unit->IsAlive() && unit->GetMap() == bot->GetMap() &&
                bot->GetDistance(unit) <= 80.0f)
                return unit;
        }
    Unit* current = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (current && current->GetEntry() == kOnyxiaEntry && current->IsAlive() && current->GetMap() == bot->GetMap() &&
        bot->GetDistance(current) <= 80.0f)
        return current;
    return nullptr;
}

bool Airborne(Unit* boss)
{
    return boss && IsOnyxiaAirborne(boss->HasAura(kOnyxiaHoverSpell), boss->IsFlying());
}

std::uint32_t CurrentCast(Unit* boss)
{
    Spell* spell = boss ? boss->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
    return spell ? spell->GetSpellInfo()->Id : 0;
}

bool BreathWarning(Unit* boss)
{
    if (!Airborne(boss))
        return false;
    bool const stoppedNoTarget = boss->IsStopped() && boss->GetTarget().IsEmpty();
    return OnyxiaBreathWarning(true, stoppedNoTarget, CurrentCast(boss));
}

bool WhelpFeature(Player* bot)
{
    return bot && sPlayerbotAIConfig.onyxiaWhelpsAndEggs && bot->GetMapId() == kOnyxiaMapId;
}

bool WhelpDuty(PlayerbotAI* ai, Player* bot)
{
    return WhelpFeature(bot) &&
        IsOnyxiaWhelpHunter(std::uint8_t(bot->GetClass()), PlayerbotAI::IsTank(bot), PlayerbotAI::IsHeal(bot),
            ai->IsRanged(bot));
}

// The spawned eggs the bot's cached game object search sees (one query a second, qualified by the egg entry).
std::vector<OnyxiaPoint> EggPoints(PlayerbotAI* ai)
{
    std::vector<OnyxiaPoint> eggs;
    if (!ai)
        return eggs;
    Value<std::list<ObjectGuid>>* value = ai->GetAiObjectContext()
        ->GetValue<std::list<ObjectGuid>>("nearest game objects no los", std::to_string(kOnyxiaEggEntry));
    if (!value)
        return eggs;
    for (ObjectGuid guid : value->Get())
    {
        GameObject* egg = ai->GetGameObject(guid);
        if (egg && egg->isSpawned())
            eggs.push_back({egg->GetPositionX(), egg->GetPositionY(), egg->GetPositionZ()});
    }
    return eggs;
}

struct WhelpScan
{
    bool bossAirborne = false;
    Unit* whelp = nullptr;
};

// One pass over the fight's cached lists: the nearest live whelp that is in reach and not standing in an egg's
// trigger circle. The egg points are read only for a whelp inside the egg field.
WhelpScan ScanWhelps(PlayerbotAI* ai, Player* bot, Unit* boss)
{
    WhelpScan scan;
    scan.bossAirborne = Airborne(boss);
    if (!ai || !bot || !boss)
        return scan;
    std::vector<OnyxiaPoint> eggs;
    bool eggsLoaded = false;
    float bestDistance = 0.0f;
    for (char const* key : {"attackers", "possible targets no los"})
        for (ObjectGuid guid : ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>(key)->Get())
        {
            Unit* unit = ai->GetUnit(guid);
            if (!unit || !unit->IsAlive() || unit->GetEntry() != kOnyxianWhelpEntry)
                continue;
            float const distance = bot->GetDistance(unit);
            if (distance > kOnyxiaWhelpEngageRange)
                continue;
            bool nearEgg = false;
            if (IsInOnyxiaEggZone(unit->GetPositionX(), unit->GetPositionY()))
            {
                if (!eggsLoaded)
                {
                    eggs = EggPoints(ai);
                    eggsLoaded = true;
                }
                for (OnyxiaPoint const& egg : eggs)
                    if (std::hypot(unit->GetPositionX() - egg.x, unit->GetPositionY() - egg.y) <
                        kOnyxiaEggTriggerRadius)
                    {
                        nearEgg = true;
                        break;
                    }
            }
            if (!IsOnyxiaWhelpPickable(true, distance, nearEgg))
                continue;
            if (!scan.whelp || distance < bestDistance)
            {
                scan.whelp = unit;
                bestDistance = distance;
            }
        }
    return scan;
}

// The unbroken egg whose trap circle holds the bot, if any.
GameObject* EggInDanger(PlayerbotAI* ai, Player* bot)
{
    if (!bot || bot->GetMapId() != kOnyxiaMapId ||
        !IsInOnyxiaEggZone(bot->GetPositionX(), bot->GetPositionY()))
        return nullptr;
    Value<std::list<ObjectGuid>>* value = ai->GetAiObjectContext()
        ->GetValue<std::list<ObjectGuid>>("nearest game objects no los", std::to_string(kOnyxiaEggEntry));
    if (!value)
        return nullptr;
    GameObject* nearest = nullptr;
    float bestDistance = 0.0f;
    for (ObjectGuid guid : value->Get())
    {
        GameObject* egg = ai->GetGameObject(guid);
        if (!egg || !egg->isSpawned())
            continue;
        float const distance = std::hypot(bot->GetPositionX() - egg->GetPositionX(),
            bot->GetPositionY() - egg->GetPositionY());
        if (!IsInsideOnyxiaEggDanger(distance))
            continue;
        if (!nearest || distance < bestDistance)
        {
            nearest = egg;
            bestDistance = distance;
        }
    }
    return nearest;
}

bool GroundHeight(Player* bot, OnyxiaPoint const& point, float& z)
{
    z = bot->GetMap()->GetHeight(bot->GetPhaseShift(), point.x, point.y, point.z + 5.0f);
    return std::isfinite(z);
}
}

// --- Deep Breath -------------------------------------------------------------------------------------------------

bool OnyxiaBreathSafeZoneAction::isUseful()
{
    if (!MovementAction::isUseful() || !ai->CanMove())
        return false;
    Unit* boss = OnyxiaBoss(ai, bot);
    if (!boss || !BreathWarning(boss))
        return false;
    int axis = BreathAxisFromSpell(CurrentCast(boss));
    if (axis < 0)
        axis = BreathAxisFromFacing(boss->GetOrientation());
    return ShouldMoveToBreathSafeZone(true, OnyxiaInBreathSafeZone(axis, bot->GetPositionX(), bot->GetPositionY()));
}

bool OnyxiaBreathSafeZoneAction::Execute(Event&)
{
    Unit* boss = OnyxiaBoss(ai, bot);
    if (!boss || !BreathWarning(boss) || !ai->CanMove())
        return false;
    int axis = BreathAxisFromSpell(CurrentCast(boss));
    if (axis < 0)
        axis = BreathAxisFromFacing(boss->GetOrientation());
    if (OnyxiaInBreathSafeZone(axis, bot->GetPositionX(), bot->GetPositionY()))
        return false;
    OnyxiaBreathPick const pick = PickOnyxiaBreathSafeSpot(axis, boss->GetPositionX(), boss->GetPositionY(),
        boss->GetOrientation(), bot->GetPositionX(), bot->GetPositionY());
    if (!pick.valid)
        return false;
    float z = 0.0f;
    if (!GroundHeight(bot, pick.spot, z))
        return false;
    bot->AttackStop();
    bot->CastStop();
    return MoveTo(kOnyxiaMapId, pick.spot.x, pick.spot.y, z, false, IsReaction(), false, true, "onyxia_breath");
}

// --- Whelps ------------------------------------------------------------------------------------------------------

bool OnyxiaKillWhelpsAction::Execute(Event&)
{
    if (!WhelpDuty(ai, bot) || HasExplicitOrder(ai))
        return false;
    Unit* boss = OnyxiaBoss(ai, bot);
    if (!Airborne(boss))
        return false;
    Unit* current = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (current && current->IsAlive() && current->GetEntry() == kOnyxianWhelpEntry)
        return false;
    WhelpScan const scan = ScanWhelps(ai, bot, boss);
    if (!scan.whelp)
        return false;
    return Attack(bot, scan.whelp);
}

// --- Eggs --------------------------------------------------------------------------------------------------------

bool OnyxiaAvoidEggsAction::Execute(Event&)
{
    if (!WhelpFeature(bot) || !bot->IsAlive() || !MovementAction::isUseful() || !ai->CanMove())
        return false;
    if (!ShouldAvoidOnyxiaEggs(true, true, IsInOnyxiaEggZone(bot->GetPositionX(), bot->GetPositionY()),
            EggInDanger(ai, bot) != nullptr))
        return false;
    OnyxiaPoint const& exit = kOnyxiaEggExits[NearestOnyxiaEggExit(bot->GetPositionX(), bot->GetPositionY())];
    float z = 0.0f;
    if (!GroundHeight(bot, exit, z))
        return false;
    return MoveTo(kOnyxiaMapId, exit.x, exit.y, z, false, IsReaction(), false, true, "onyxia_eggs");
}

// --- The boss duty -----------------------------------------------------------------------------------------------

bool OnyxiaAttackBossAction::Execute(Event&)
{
    if (HasExplicitOrder(ai))
        return false;
    Unit* boss = OnyxiaBoss(ai, bot);
    if (!Airborne(boss) || !boss->IsInCombat() || !bot->IsValidAttackTarget(boss))
        return false;
    if (!IsOnyxiaBossDuty(PlayerbotAI::IsTank(bot), PlayerbotAI::IsHeal(bot), ai->IsRanged(bot), WhelpDuty(ai, bot)))
        return false;
    Unit* current = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (current == boss || bot->GetVictim() == boss)
        return false;
    return Attack(bot, boss);
}

float OnyxiaWhelpHoldMultiplier::GetValue(Action* action)
{
    if (!action || !WhelpFeature(bot))
        return 1.0f;
    if (!dynamic_cast<DpsAssistAction*>(action) && !dynamic_cast<TankAssistAction*>(action) &&
        !dynamic_cast<DpsAoeAction*>(action))
        return 1.0f;
    if (!WhelpDuty(ai, bot))
        return 1.0f;
    Unit* boss = OnyxiaBoss(ai, bot);
    if (!boss || !Airborne(boss))
        return 1.0f;
    Unit* current = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    bool const targetIsWhelp = current && current->IsAlive() && current->GetEntry() == kOnyxianWhelpEntry;
    return ShouldHoldOnyxiaWhelpTarget(true, true, true, true, HasExplicitOrder(ai), targetIsWhelp) ? 0.0f : 1.0f;
}

// --- Triggers ----------------------------------------------------------------------------------------------------

bool OnyxiaDeepBreathTrigger::IsActive()
{
    return bot->IsAlive() && BreathWarning(OnyxiaBoss(ai, bot));
}

bool OnyxiaWhelpsTrigger::IsActive()
{
    if (!WhelpDuty(ai, bot) || !bot->IsAlive() || HasExplicitOrder(ai))
        return false;
    Unit* boss = OnyxiaBoss(ai, bot);
    if (!Airborne(boss))
        return false;
    Unit* current = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    bool const onWhelp = current && current->IsAlive() && current->GetEntry() == kOnyxianWhelpEntry;
    WhelpScan const scan = ScanWhelps(ai, bot, boss);
    return ShouldHuntOnyxiaWhelps(true, true, scan.bossAirborne, true, false, onWhelp, scan.whelp != nullptr);
}

bool OnyxiaEggsNearTrigger::IsActive()
{
    return WhelpFeature(bot) && bot->IsAlive() &&
        ShouldAvoidOnyxiaEggs(true, true, IsInOnyxiaEggZone(bot->GetPositionX(), bot->GetPositionY()),
            EggInDanger(ai, bot) != nullptr);
}

bool OnyxiaAirborneTrigger::IsActive()
{
    if (!bot->IsAlive() || HasExplicitOrder(ai))
        return false;
    Unit* boss = OnyxiaBoss(ai, bot);
    if (!Airborne(boss) || !boss->IsInCombat() || !bot->IsValidAttackTarget(boss))
        return false;
    bool const bossDuty = IsOnyxiaBossDuty(PlayerbotAI::IsTank(bot), PlayerbotAI::IsHeal(bot), ai->IsRanged(bot),
        WhelpDuty(ai, bot));
    Unit* current = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    bool const onBoss = current == boss || bot->GetVictim() == boss;
    return ShouldKeepOnyxiaBossTarget(true, true, bossDuty, false, true, onBoss);
}

// --- The shared per-encounter fight strategy ---------------------------------------------------------------------

void RaidBossFightStrategy::InitCombatTriggers(std::list<TriggerNode*>& triggers)
{
    // Everyone out of the breath lane first: a landed breath costs more than any damage the raid holds.
    triggers.push_back(new TriggerNode("onyxia deep breath",
        NextAction::array(0, new NextAction("onyxia breath safe zone", ACTION_EMERGENCY + 5), nullptr)));
    triggers.push_back(new TriggerNode("onyxia eggs near",
        NextAction::array(0, new NextAction("onyxia avoid eggs", ACTION_EMERGENCY), nullptr)));
    triggers.push_back(new TriggerNode("onyxia whelps",
        NextAction::array(0, new NextAction("onyxia kill whelps", ACTION_HIGH + 1), nullptr)));
    // The ranged damage dealers off the whelp crew keep her as their target; the melee cannot reach her in the air.
    triggers.push_back(new TriggerNode("onyxia airborne",
        NextAction::array(0, new NextAction("onyxia attack boss", ACTION_HIGH + 1), nullptr)));
}

void RaidBossFightStrategy::InitReactionTriggers(std::list<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("onyxia deep breath",
        NextAction::array(0, new NextAction("onyxia breath safe zone", ACTION_EMERGENCY + 5), nullptr)));
}

void RaidBossFightStrategy::InitCombatMultipliers(std::list<Multiplier*>& multipliers)
{
    multipliers.push_back(new OnyxiaWhelpHoldMultiplier(ai));
}
}
