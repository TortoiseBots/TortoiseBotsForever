// Blackwing Lair's boss rules that the shared row engine cannot express: the
// suppression-room sapper sequence, Razorgore's and Broodlord's ranged spacing,
// Chromaggus' hourglass sand and Nefarian's Wild Magic answer. The fight rules
// themselves (Razorgore cone, Vael's adrenaline flee, Nefarian's class-call add
// order) are rows in forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql.
//
// Every trigger is behind the boss-tactics gate (AiPlayerbot.DungeonTactics or a
// commanded group, and the shipped rows loaded for map 469), so a server that
// turns boss tactics off sees exactly the old behaviour.

#include "playerbot/playerbot.h"
#include "playerbot/BossTacticsFiveManPolicy.h"
#include "playerbot/BossTacticsMgr.h"
#include "playerbot/BossTacticsStand.h"
#include "playerbot/strategy/actions/BlackwingLairDungeonActions.h"
#include "playerbot/strategy/generic/RaidDungeonStrategies.h"
#include "playerbot/strategy/triggers/BlackwingLairDungeonTriggers.h"
#include "runtime/CommandedGroupQuery.h"
#include "Creature.h"
#include "GameObject.h"
#include "Map.h"
#include "SpellMgr.h"

#include <cmath>
#include <cstdio>
#include <list>
#include <string>
#include <utility>
#include <vector>

using namespace ai;

namespace
{
bool BwlWanted(Player* bot)
{
    return bot && bot->IsInWorld() && !bot->IsBeingTeleported() && bot->GetMapId() == kBwlMapId &&
        BossTacticsWanted(sPlayerbotAIConfig.dungeonTactics,
            TortoiseBots::BotCommands::IsInCommandedGroup(bot), GetBossTactics().HasMap(kBwlMapId));
}

bool SappersAvailable(PlayerbotAI* ai, Player* bot)
{
    return ai && BwlWanted(bot) && bot->GetClass() == CLASS_ROGUE &&
        IsSuppressionSapper(true, ai->HasSpell("stealth"), ai->HasSpell(kDisarmTrapSpellId));
}

SpellInfo const* DisarmSpell()
{
    return sSpellMgr->GetSpellInfo(kDisarmTrapSpellId, DIFFICULTY_NONE);
}

bool IsInDisarmReach(Player* bot, GameObject* object)
{
    return bot && object && object->IsAtInteractDistance(bot, DisarmSpell());
}

// A suppression device the rogue can see, or a ready one it can reach. The
// nearest game objects value is queried by entry so the scan stays one grid
// visit; the readiness and distance are checked here.
GameObject* FindSuppressionDevice(PlayerbotAI* ai, Player* bot, bool closeOnly)
{
    if (!ai || !bot)
        return nullptr;
    GameObject* best = nullptr;
    float bestDistance = 0.0f;
    std::list<ObjectGuid> const devices = ai->GetAiObjectContext()
        ->GetValue<std::list<ObjectGuid>>("nearest game objects no los", std::to_string(kSuppressionDeviceEntry))->Get();
    for (ObjectGuid guid : devices)
    {
        GameObject* object = ai->GetGameObject(guid);
        if (!object || !object->IsInWorld() || object->GetMapId() != bot->GetMapId())
            continue;
        if (!SuppressionDeviceArmed(object->getLootState() == GO_READY,
                object->GetGoState() == GO_STATE_READY, object->HasFlag(GO_FLAG_IN_USE)))
            continue;
        float const distance = bot->GetDistance2d(object);
        if (closeOnly)
        {
            if (!IsInDisarmReach(bot, object) || !bot->IsWithinLOSInMap(object))
                continue;
        }
        else if (!bot->IsWithinLOSInMap(object))
            continue;
        if (!best || distance < bestDistance)
        {
            best = object;
            bestDistance = distance;
        }
    }
    return best;
}

GameObject* FindDisarmableSuppressionDevice(PlayerbotAI* ai, Player* bot)
{
    return FindSuppressionDevice(ai, bot, true);
}

GameObject* FindApproachSuppressionDevice(PlayerbotAI* ai, Player* bot)
{
    GameObject* const object = FindSuppressionDevice(ai, bot, false);
    if (!object)
        return nullptr;
    return IsInDisarmReach(bot, object) ? nullptr : object;
}

Unit* EngagedBoss(PlayerbotAI* ai, Player* bot, std::uint32_t entry)
{
    if (!ai || !bot)
        return nullptr;
    // The two lists ScanBossTactics reads: "attackers" holds only the marked unit under `focus rti targets`, so the
    // boss is also looked for among every possible target, with the same engagement test (FindEngagedBossIn).
    std::vector<std::vector<Unit*>> lists;
    for (char const* key : { "attackers", "possible targets no los" })
    {
        std::vector<Unit*> units;
        for (ObjectGuid guid : ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>(key)->Get())
            units.push_back(ai->GetUnit(guid));
        lists.push_back(std::move(units));
    }
    return FindEngagedBossIn(lists, entry, [](Unit* unit) { return unit->GetEntry(); },
        [bot](Unit* unit) { return BossTacticsUnitEngaged(bot, unit); });
}

bool RazorgoreBackOffDue(PlayerbotAI* ai, Player* bot, Unit** bossOut)
{
    if (!ai || !bot || !BwlWanted(bot) || !ai->IsRanged(bot))
        return false;
    Unit* boss = EngagedBoss(ai, bot, kRazorgoreEntry);
    if (!boss)
        return false;
    float const distance = bot->GetDistance2d(boss);
    // The shared behind row measures center-to-center, so defer to it on the
    // same distance and do not leave a band where neither action moves.
    bool const insideCone = RazorgoreConeCovers(boss->HasInArc(float(M_PI), bot), boss->GetExactDist2d(bot),
        kRazorgoreConeRadiusYd);
    if (!ShouldBackOffRazorgore(true, boss->GetVictim() == bot, boss->HasAura(kRazorgorePossessSpellId), insideCone,
            distance))
        return false;
    if (bossOut)
        *bossOut = boss;
    return true;
}

bool BroodlordBackOffDue(PlayerbotAI* ai, Player* bot, Unit** bossOut)
{
    if (!ai || !bot || !BwlWanted(bot) || !ai->IsRanged(bot))
        return false;
    Unit* boss = EngagedBoss(ai, bot, kBroodlordEntry);
    if (!boss)
        return false;
    if (!ShouldBackOffBroodlord(true, boss->GetVictim() == bot, bot->GetDistance2d(boss)))
        return false;
    if (bossOut)
        *bossOut = boss;
    return true;
}

// The point one step directly away from the boss. The action itself calls the
// protected MovementAction::MoveTo, so this free helper only computes the point.
bool StepAwayTarget(PlayerbotAI* ai, Player* bot, Unit* boss, float distance, float& x, float& y, float& z)
{
    if (!ai || !bot || !boss)
        return false;
    // The trigger measures GetDistance2d, which subtracts both combat reaches.
    // Put the destination out by the same reaches so arriving clears the trigger.
    float const centerDistance = distance + bot->GetCombatReach() + boss->GetCombatReach();
    return StepAwayPoint(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), boss->GetPositionX(),
        boss->GetPositionY(), boss->GetOrientation(), centerDistance, x, y, z);
}
}

namespace ai
{
bool MoveToSuppressionDeviceAction::isPossible()
{
    return MovementAction::isPossible() && ai->CanMove() && SappersAvailable(ai, bot);
}

bool MoveToSuppressionDeviceAction::isUseful()
{
    return MovementAction::isUseful() && !ai->HasStrategy("stay", BotState::BOT_STATE_COMBAT) &&
        !ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT) && SappersAvailable(ai, bot) &&
        ai->HasAura("stealth", bot) && FindApproachSuppressionDevice(ai, bot);
}

bool MoveToSuppressionDeviceAction::Execute(Event&)
{
    if (!isUseful())
        return false;
    GameObject* const object = FindApproachSuppressionDevice(ai, bot);
    if (!object)
        return false;
    return MoveTo(object->GetMapId(), object->GetPositionX(), object->GetPositionY(), object->GetPositionZ(), false,
        IsReaction(), false, false, "bwl_device");
}

bool DisarmSuppressionDeviceAction::isPossible()
{
    return SappersAvailable(ai, bot);
}

bool DisarmSuppressionDeviceAction::isUseful()
{
    return SappersAvailable(ai, bot) && FindDisarmableSuppressionDevice(ai, bot);
}

bool DisarmSuppressionDeviceAction::Execute(Event&)
{
    GameObject* const object = FindDisarmableSuppressionDevice(ai, bot);
    if (!object)
        return false;
    return ai->CastSpell(kDisarmTrapSpellId, object);
}

namespace
{
// The step-out's log line (rule=step-out), at most once per bot per kTacticNoteEveryMs: the boss, how close he was, the
// distance the step keeps, and the step's length.
void NoteStepOut(Player* bot, Unit* boss, float bossYd, float wantYd, float stepYd)
{
    char buf[96];
    std::snprintf(buf, sizeof(buf), "boss_yd=%.1f want_yd=%.1f step_yd=%.1f", bossYd, wantYd, stepYd);
    NoteBossTacticEvery(bot, "step-out", boss, buf);
}
}

bool RazorgoreBackOffAction::isPossible()
{
    return MovementAction::isPossible() && ai->CanMove();
}

bool RazorgoreBackOffAction::Execute(Event&)
{
    Unit* boss = nullptr;
    if (!RazorgoreBackOffDue(ai, bot, &boss))
        return false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!StepAwayTarget(ai, bot, boss, kRazorgoreRangedDistanceYd, x, y, z))
        return false;
    float const bossYd = bot->GetDistance2d(boss);
    float const stepYd = bot->GetDistance2d(x, y);
    if (!MoveTo(bot->GetMapId(), x, y, z, false, IsReaction(), false, true, "bwl_step_out"))
        return false;
    NoteStepOut(bot, boss, bossYd, kRazorgoreRangedDistanceYd, stepYd);
    return true;
}

bool BroodlordMoveAwayAction::isPossible()
{
    return MovementAction::isPossible() && ai->CanMove();
}

bool BroodlordMoveAwayAction::Execute(Event&)
{
    Unit* boss = nullptr;
    if (!BroodlordBackOffDue(ai, bot, &boss))
        return false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!StepAwayTarget(ai, bot, boss, kBroodlordRangedDistanceYd, x, y, z))
        return false;
    float const bossYd = bot->GetDistance2d(boss);
    float const stepYd = bot->GetDistance2d(x, y);
    if (!MoveTo(bot->GetMapId(), x, y, z, false, IsReaction(), false, true, "bwl_step_out"))
        return false;
    NoteStepOut(bot, boss, bossYd, kBroodlordRangedDistanceYd, stepYd);
    return true;
}

bool SuppressionDeviceNeedStealthTrigger::IsActive()
{
    return SappersAvailable(ai, bot) && !ai->HasAura("stealth", bot) && FindApproachSuppressionDevice(ai, bot);
}

bool SuppressionDeviceInSightTrigger::IsActive()
{
    return SappersAvailable(ai, bot) && ai->HasAura("stealth", bot) && FindApproachSuppressionDevice(ai, bot);
}

bool SuppressionDeviceCloseTrigger::IsActive()
{
    return SappersAvailable(ai, bot) && FindDisarmableSuppressionDevice(ai, bot);
}

bool RazorgoreRangedTrigger::IsActive()
{
    return RazorgoreBackOffDue(ai, bot, nullptr);
}

bool BroodlordRangedTrigger::IsActive()
{
    return BroodlordBackOffDue(ai, bot, nullptr);
}

bool ChromaggusBronzeAfflictionTrigger::IsActive()
{
    return BwlWanted(bot) && ai->HasAura(kBronzeAfflictionSpellId, bot);
}

bool NefarianWildMagicTrigger::IsActive()
{
    return BwlWanted(bot) && bot->GetClass() == CLASS_MAGE && ai->HasAura(kWildMagicSpellId, bot);
}

void BlackwingLairDungeonStrategy::InitCombatTriggers(std::list<TriggerNode*>& triggers)
{
    RaidDungeonStrategy::InitCombatTriggers(triggers);
    triggers.push_back(new TriggerNode("suppression device close",
        NextAction::array(0, new NextAction("disarm suppression device", ACTION_HIGH + 4), nullptr)));
    triggers.push_back(new TriggerNode("chromaggus bronze affliction",
        NextAction::array(0, new NextAction("use hourglass sand", ACTION_EMERGENCY + 5), nullptr)));
    triggers.push_back(new TriggerNode("nefarian wild magic",
        NextAction::array(0, new NextAction("ice block", ACTION_EMERGENCY + 5), nullptr)));
    triggers.push_back(new TriggerNode("broodlord ranged",
        NextAction::array(0, new NextAction("move away from broodlord", ACTION_EMERGENCY + 5), nullptr)));
}

void BlackwingLairDungeonStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("suppression device need stealth",
        NextAction::array(0, new NextAction("stealth", ACTION_HIGH + 3), nullptr)));
    // Chromaggus marks the encounter complete without removing Brood Affliction. A survivor can leave
    // combat still carrying Bronze (and its stun), so the sand answer must also run out of combat.
    triggers.push_back(new TriggerNode("chromaggus bronze affliction",
        NextAction::array(0, new NextAction("use hourglass sand", ACTION_EMERGENCY + 5), nullptr)));
    triggers.push_back(new TriggerNode("suppression device in sight",
        NextAction::array(0, new NextAction("move to suppression device", ACTION_HIGH + 2), nullptr)));
    triggers.push_back(new TriggerNode("suppression device close",
        NextAction::array(0, new NextAction("disarm suppression device", ACTION_MOVE + 2), nullptr)));
}

void BlackwingLairDungeonStrategy::InitReactionTriggers(std::list<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("razorgore ranged",
        NextAction::array(0, new NextAction("back off razorgore", ACTION_EMERGENCY + 4), nullptr)));
}
}
