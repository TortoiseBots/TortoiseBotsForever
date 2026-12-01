// The listeners behind AiPlayerbot.RaidReactions: the trigger and action objects the five universal raid rows in
// ReactionRowsPolicy.h name (ReactionStrategy.cpp registers the rows). They used to live in the legacy engine's
// DungeonActions.cpp/DungeonTriggers.cpp, which the ForeverCore-only build no longer compiles, so the rows named
// objects no context created. Here they are: every check is creature type, spell id, group position or geometry from
// the live map, never a per-boss branch or a Turtle-only id.
#include "host/TbCoreGlue.h"
#include "host/TbRaidReactions.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
// The worn-blast move checks (Inferno) are the slice's: the header and its definitions exist only in the SLICE1 build.
#include "playerbot/BossTacticsStand.h"
#include "SpellAuras.h"
#include "Group.h"
#include "Map.h"
#include "Pet.h"
#include "Player.h"
#include "PlayerbotAIStorage.h"
#include "Timer.h"
#include "playerbot/BombRunoutPolicy.h"
#include "playerbot/CastKeepsRunningPolicy.h"
#include "playerbot/CombatSpreadPolicy.h"
#include "playerbot/DragonFlankPolicy.h"
#include "playerbot/FourHorsemenRotationPolicy.h"
#include "playerbot/GroupMembers.h"
#include "playerbot/playerbot.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/actions/MovementActions.h"
#include "playerbot/strategy/triggers/GenericTriggers.h"
#include "playerbot/strategy/values/LastMovementValue.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
// Where a reaction step may land: in line of sight, on a pathable spot, and not inside the aggro reach of an unpulled
// hostile, so a step-out cannot drag the group into the next pack. The reads are the engine's cached values; no grid
// scan and no pathfinding per candidate beyond the one the move itself does.
bool FindReactionStep(PlayerbotAI* ai, Player* bot, ai::WorldPosition const& from, float angle, float distance,
    ai::WorldPosition& out)
{
    out = from + ai::WorldPosition(0, distance * cos(angle), distance * sin(angle), 1.0f);
    out.setZ(out.GetHeight());
    if (!bot->IsWithinLOS(out.getX(), out.getY(), out.getZ() + bot->GetCollisionHeight()))
        return false;
    if (!from.canPathTo(out, bot))
        return false;
    // A step whose navmesh route ends in, or passes through, a boss's worn blast (Inferno) is no step: the bomb runout
    // and the raid spread both take their candidates from here, and try the next angle.
    if (ai::BossBlastHoldsMove(ai, bot, out.getX(), out.getY(), out.getZ()))
        return false;
    std::list<ObjectGuid> const& units = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible targets")->Get();
    for (ObjectGuid const& guid : units)
    {
        Unit* unit = ai->GetUnit(guid);
        if (!unit || !unit->IsAlive() || unit == bot)
            continue;
        if (unit->GetVictim())
            continue;
        float const d = unit->GetDistance2d(out.getX(), out.getY());
        if (d < sPlayerbotAIConfig.aggroDistance)
            return false;
    }
    return true;
}

void CollectRunoutMembers(Player* bot, bool requireHealer, std::vector<ai::DebuffAnchor>& members,
    std::vector<ai::DebuffAnchor>& healers)
{
    if (!bot)
        return;
    Group* group = bot->GetGroup();
    if (!group)
        return;
    for (Player* member : LiveGroupMembers(group))
    {
        if (!member || member == bot || !member->IsAlive())
            continue;
        if (member->GetMapId() != bot->GetMapId())
            continue;
        ai::DebuffAnchor anchor;
        anchor.x = member->GetPositionX();
        anchor.y = member->GetPositionY();
        members.push_back(anchor);
        if (requireHealer && PlayerbotAI::IsHeal(member))
            healers.push_back(anchor);
    }
}

bool NeedsBombRunout(Player* bot, float radius)
{
    if (!bot)
        return false;
    std::vector<ai::DebuffAnchor> members;
    std::vector<ai::DebuffAnchor> healers;
    CollectRunoutMembers(bot, false, members, healers);
    float const runout = radius > 0.0f ? radius : sPlayerbotAIConfig.bombRunoutDistance;
    return ai::ShouldBombRunout(bot->GetPositionX(), bot->GetPositionY(), members.data(), members.size(), runout);
}
}

namespace ai
{
// The carrier's escape, shared by the universal bomb runout (DungeonActions.h's declaration): run once directly away
// from the centre of the living same-map group until no member is within `radius`, then stay put. Two passes over the
// candidate angles (PickRunoutAngle): with `requireHealer` a healable end point beats a clear one that strands the
// carrier; the hard-coded bomb runout passes false.
bool RunOutFromGroup(MovementAction& mover, PlayerbotAI* ai, Player* bot, float radius, bool requireHealer)
{
    if (!bot || !bot->GetGroup())
        return false;
    std::vector<DebuffAnchor> members;
    std::vector<DebuffAnchor> healers;
    CollectRunoutMembers(bot, requireHealer, members, healers);
    float const runout = radius > 0.0f ? radius : sPlayerbotAIConfig.bombRunoutDistance;
    float const botX = bot->GetPositionX();
    float const botY = bot->GetPositionY();
    float centreX = 0.0f, centreY = 0.0f, nearestDist = 0.0f;
    std::size_t nearestIdx = 0;
    if (!BombRunoutCentre(botX, botY, members.data(), members.size(), centreX, centreY, nearestDist, nearestIdx))
        return false;
    if (IsBombRunoutClear(nearestDist, runout))
        return false;
    float const away = BombRunoutAwayAngle(botX, botY, centreX, centreY, members[nearestIdx].x, members[nearestIdx].y);
    WorldPosition const botPos(bot);
    WorldPosition out(botPos);
    float const angles[] = { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f };
    int const picked = PickRunoutAngle(botX, botY, angles, sizeof(angles) / sizeof(angles[0]), away, nearestDist,
        runout, members.data(), members.size(), healers.data(), healers.size(),
        [&](std::size_t idx, float step)
        {
            float const angle = away + angles[idx];
            // FindReactionStep refuses a step into or through a boss's worn blast (Inferno): the next angle is tried.
            if (!FindReactionStep(ai, bot, botPos, angle, step, out) ||
                !mover.MoveTo(bot->GetMapId(), out.getX(), out.getY(), out.getZ(), false, mover.IsReaction(),
                    false, true, "group_runout"))
                return false;
            // The walk may outlive the (capped) reaction: note its spline, so a carrier hold can stop it later.
            NoteRunoutWalk(bot);
            // Hold the reaction until the carrier arrives, so it is not re-planned every tick on the way out.
            if (mover.IsReaction())
                mover.WaitForReach(step);
            return true;
        });
    return picked >= 0;
}
}

namespace TortoiseBots::raidreactions
{
// The Turtle row's trigger name over the module's generic environmental-hazard sensor (traps, ground clouds, trigger
// NPCs: AoeThreatNearbyTrigger, the one "avoid aoe" already reads). One sensor, two names: the Onyxia ground
// multiplier and the reaction row spell the Turtle name.
class EnvironmentalHazardNearbyTrigger : public ai::AoeThreatNearbyTrigger
{
public:
    explicit EnvironmentalHazardNearbyTrigger(PlayerbotAI* ai) : AoeThreatNearbyTrigger(ai) { name = "environmental hazard nearby"; }
};

class MoveAwayFromHazardAction : public ai::AvoidAoeAction
{
public:
    explicit MoveAwayFromHazardAction(PlayerbotAI* ai) : AvoidAoeAction(ai) { name = "move away from hazard"; }
};

// Bomb/plague carrier: the spell ids are BombRunoutPolicy.h's one list (Living Bomb, Burning Adrenaline, Mutating
// Injection, Emerald Rot, Detonate Mana). ReactionEngine::HasReactionAuraWork probes the same list, so the pass runs
// for a bot whose only danger is the aura.
// Burning Adrenaline on the tank Vaelastrasz is fighting: that carrier stays (BombRunoutPolicy.h, #666 review). Living
// Bomb, Mutating Injection and the rest keep the plain runout.
static bool HoldsAsVictim(PlayerbotAI* ai, Player* bot)
{
    bool holdSpell = false;
    for (uint32 spellId : ai::kVictimHoldBombSpellIds)
        if (ai->HasAura(spellId, bot))
            holdSpell = true;
    return ai::BombCarrierHolds(holdSpell && ai::CarrierIsCurrentVictim(bot->getAttackers(), bot), holdSpell);
}

class RaidBombDebuffTrigger : public ai::Trigger
{
public:
    explicit RaidBombDebuffTrigger(PlayerbotAI* ai) : Trigger(ai, "raid bomb debuff", 1) {}
    bool IsActive() override
    {
        if (!bot->IsInWorld() || bot->IsBeingTeleported() || !bot->IsAlive())
            return false;
        bool hasBomb = false;
        for (uint32 spellId : ai::kRaidBombSpellIds)
        {
            if (ai->HasAura(spellId, bot))
            {
                hasBomb = true;
                break;
            }
        }
        if (!hasBomb)
            return false;
        if (HoldsAsVictim(ai, bot))
        {
            // The boss turned to the carrier: a runout walk that outlived its reaction stops here.
            ai::BossCarrierHoldStopsRunout(ai, bot);
            return false;
        }
        return NeedsBombRunout(bot, sPlayerbotAIConfig.bombRunoutDistance);
    }
};

class RaidBombRunoutAction : public ai::MovementAction
{
public:
    explicit RaidBombRunoutAction(PlayerbotAI* ai) : MovementAction(ai, "raid bomb runout") {}
    bool isUseful() override
    {
        return MovementAction::isUseful() && !HoldsAsVictim(ai, bot) &&
            NeedsBombRunout(bot, sPlayerbotAIConfig.bombRunoutDistance);
    }
    bool Execute(Event& event) override
    {
        (void)event;
        // Re-read at execution: picked one update, run a later one; Vaelastrasz may have turned to the carrier.
        if (HoldsAsVictim(ai, bot))
            return false;
        if (!ai::RunOutFromGroup(*this, ai, bot, sPlayerbotAIConfig.bombRunoutDistance, false))
            return false;
        // The carrier's run-out (Living Bomb 20475 and the rest of kRaidBombSpellIds): which aura, how far it runs.
        uint32 carried = 0;
        for (uint32 spellId : ai::kRaidBombSpellIds)
            if (!carried && ai->HasAura(spellId, bot))
                carried = spellId;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "spell=%u radius=%.1f", carried, sPlayerbotAIConfig.bombRunoutDistance);
        ai::NoteBossTacticEvery(bot, "bomb-runout", GetTarget(), buf);
        return true;
    }
    bool isPossible() override { return MovementAction::isPossible() && ai->CanMove(); }
    // A runout held as a reaction (WaitForReach) ends, its walk stopped, when Vaelastrasz turns to the Burning Adrenaline
    // carrier mid-run (it holds from then on) or a boss's worn blast (Inferno) lands on the bot or its walk.
    bool ReactionAborted() override { return ai::BossCarrierHoldAbortsWalk(ai, bot) || ai::BossBlastAbortsWalk(ai, bot); }
    // MoveTo interrupts any running cast only once a valid runout path is committed.
    bool ShouldReactionInterruptCast() const override { return false; }
    bool ShouldReactionInterruptMovement() const override { return false; }
};

namespace
{
void AddFourHorsemanFrom(uint32 mapId, Unit* unit, ai::HorsemanSpot* spots, Unit** horsemen)
{
    if (!unit || !unit->IsAlive() || unit->GetMapId() != mapId)
        return;
    int const idx = ai::FourHorsemenIndexForEntry(unit->GetEntry());
    if (idx < 0 || horsemen[idx])
        return;
    horsemen[idx] = unit;
    spots[idx].alive = true;
    spots[idx].x = unit->GetPositionX();
    spots[idx].y = unit->GetPositionY();
}

void CollectFourHorsemenState(PlayerbotAI* ai, Player* bot, ai::HorsemanSpot* spots, Unit** horsemen)
{
    for (std::size_t i = 0; i < ai::kFourHorsemenCount; ++i)
    {
        spots[i] = ai::HorsemanSpot();
        horsemen[i] = nullptr;
        if (Aura* aura = ai->GetAura(ai::kFourHorsemenMarks[i], bot))
            spots[i].stacks = aura->GetStackAmount();
    }
    // The bot's "attackers" value collapses to the raid mark under "focus rti targets", which hides the other
    // corners and stalls the tank swap. Take the fight's own units instead: whoever attacks a live group member.
    uint32 const mapId = bot->GetMapId();
    if (Group* group = bot->GetGroup())
    {
        for (Player* member : LiveGroupMembers(group))
        {
            if (!member || !member->IsAlive() || member->GetMapId() != mapId)
                continue;
            for (Unit* attacker : member->getAttackers())
                AddFourHorsemanFrom(mapId, attacker, spots, horsemen);
            if (Pet* pet = member->GetPet())
                for (Unit* attacker : pet->getAttackers())
                    AddFourHorsemanFrom(mapId, attacker, spots, horsemen);
        }
        return;
    }
    for (Unit* attacker : bot->getAttackers())
        AddFourHorsemanFrom(mapId, attacker, spots, horsemen);
}

int NearestLivingHorseman(Player* bot, Unit* const* horsemen)
{
    int currentIdx = -1;
    float currentDist = FLT_MAX;
    for (std::size_t i = 0; i < ai::kFourHorsemenCount; ++i)
    {
        if (!horsemen[i])
            continue;
        float const dist = bot->GetDistance2d(horsemen[i]);
        if (dist < currentDist)
        {
            currentDist = dist;
            currentIdx = static_cast<int>(i);
        }
    }
    return currentIdx;
}

void CollectFourHorsemenTankFacts(PlayerbotAI* ai, Player* bot, ai::HorsemanSpot const* spots,
    Unit* const* horsemen, std::vector<ai::HorsemanTankFacts>& tanks, int* holderTankIdx)
{
    for (std::size_t i = 0; i < ai::kFourHorsemenCount; ++i)
        holderTankIdx[i] = -1;
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!ai || !bot || !group)
        return;

    std::vector<Player*> tankMembers;
    for (Player* member : LiveGroupMembers(group))
    {
        if (!member || !member->IsAlive() || member->GetMapId() != bot->GetMapId())
            continue;
        if (!PlayerbotAI::IsTank(member))
            continue;
        ai::HorsemanTankFacts fact;
        fact.id = static_cast<uint64_t>(member->GetGUID().GetCounter());
        fact.isSelf = (member == bot);
        PlayerbotAI* memberAi = fact.isSelf ? ai : PlayerbotAIStorage::Instance().GetAI(member);
        fact.isBot = (memberAi != nullptr);
        fact.canMove = memberAi ?
            (!memberAi->HasStrategy("stay", BotState::BOT_STATE_COMBAT) &&
             !memberAi->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT)) : false;
        fact.currentIdx = NearestLivingHorseman(member, horsemen);
        ai::HorsemanSpot memberSpots[ai::kFourHorsemenCount];
        for (std::size_t i = 0; i < ai::kFourHorsemenCount; ++i)
        {
            memberSpots[i] = spots[i];
            if (Aura* aura = ai->GetAura(ai::kFourHorsemenMarks[i], member))
                fact.stacks[i] = aura->GetStackAmount();
            memberSpots[i].stacks = fact.stacks[i];
        }
        if (memberAi && memberAi->GetAiObjectContext())
        {
            AiObjectContext* ctx = memberAi->GetAiObjectContext();
            int const mFrom = ctx->GetValue<int32>("manual int", ai::kFourHorsemenFromKey)->Get() - 1;
            int const mTo = ctx->GetValue<int32>("manual int", ai::kFourHorsemenToKey)->Get() - 1;
            if (ai::FourHorsemenChoiceHolds(memberSpots, mFrom, mTo))
                fact.committedToIdx = mTo;
        }
        tankMembers.push_back(member);
        tanks.push_back(fact);
    }

    for (std::size_t i = 0; i < ai::kFourHorsemenCount; ++i)
    {
        if (!horsemen[i] || !horsemen[i]->IsAlive())
            continue;
        Unit* victim = horsemen[i]->GetVictim();
        if (!victim || !victim->IsAlive() || victim->GetMapId() != bot->GetMapId())
            continue;
        for (std::size_t t = 0; t < tankMembers.size(); ++t)
        {
            if (tankMembers[t] == victim)
            {
                holderTankIdx[i] = static_cast<int>(t);
                break;
            }
        }
    }
}
}

// Three stacks of a Four Horsemen mark: the threshold and the mark spell ids are FourHorsemenRotationPolicy.h's data.
class FourHorsemenMarkTrigger : public ai::Trigger
{
public:
    explicit FourHorsemenMarkTrigger(PlayerbotAI* ai) : Trigger(ai, "four horsemen mark", 1) {}
    bool IsActive() override
    {
        if (!bot->IsInWorld() || bot->IsBeingTeleported() || !bot->IsAlive())
            return false;
        for (uint32 spellId : ai::kFourHorsemenMarks)
        {
            if (Aura* aura = ai->GetAura(spellId, bot))
            {
                if (aura->GetStackAmount() >= ai::kFourHorsemenRotateStacks)
                    return true;
            }
        }
        if (!ai->IsTank(bot) || !bot->GetGroup() || !bot->GetMap() || !bot->GetMap()->IsRaid())
            return false;
        ai::HorsemanSpot spots[ai::kFourHorsemenCount];
        Unit* horsemen[ai::kFourHorsemenCount] = { nullptr, nullptr, nullptr, nullptr };
        CollectFourHorsemenState(ai, bot, spots, horsemen);
        bool anyAlive = false;
        for (std::size_t i = 0; i < ai::kFourHorsemenCount; ++i)
            anyAlive = anyAlive || (horsemen[i] != nullptr);
        if (!anyAlive)
            return false;
        std::vector<ai::HorsemanTankFacts> tanks;
        int holderTankIdx[ai::kFourHorsemenCount];
        CollectFourHorsemenTankFacts(ai, bot, spots, horsemen, tanks, holderTankIdx);
        ai::HorsemanReliefPlan const relief =
            ai::FourHorsemenCoordinateRelief(spots, holderTankIdx, tanks.data(), tanks.size());
        if (relief.role == ai::HorsemanReliefRole::Relieve)
            return true;
        int const storedFrom = AI_VALUE2(int32, "manual int", ai::kFourHorsemenFromKey) - 1;
        int const storedTo = AI_VALUE2(int32, "manual int", ai::kFourHorsemenToKey) - 1;
        return storedFrom < 0 && storedTo >= 0 &&
            storedTo < static_cast<int>(ai::kFourHorsemenCount) &&
            (!horsemen[storedTo] || horsemen[storedTo]->GetVictim() != bot);
    }
};

namespace
{
bool TryFourHorsemenTaunt(PlayerbotAI* ai, Player* bot, Unit* target)
{
    if (!ai || !bot || !target || !target->IsAlive() || target->GetVictim() == bot)
        return false;
    char const* spell = nullptr;
    switch (bot->GetClass())
    {
    case CLASS_WARRIOR:
        if (!ai->HasAura("defensive stance", bot) &&
            ai->CanCastSpell("defensive stance", bot, 0, nullptr, true, true, true) &&
            ai->CastSpell("defensive stance", bot))
            return true;
        spell = "taunt";
        break;
    case CLASS_DRUID:
        if (!ai->HasAnyAuraOf(bot, "bear form", "dire bear form", NULL))
        {
            if (ai->CanCastSpell("dire bear form", bot, 0, nullptr, true, true, true) &&
                ai->CastSpell("dire bear form", bot))
                return true;
            if (ai->CanCastSpell("bear form", bot, 0, nullptr, true, true, true) &&
                ai->CastSpell("bear form", bot))
                return true;
        }
        spell = "growl";
        break;
    case CLASS_PALADIN:
        spell = "hand of reckoning";
        break;
    case CLASS_SHAMAN:
        spell = "earthshaker slam";
        break;
    default:
        break;
    }
    if (!spell)
        return false;
    if (!ai->CanCastSpell(spell, target, 0, nullptr, false, true, true))
        return false;
    return ai->CastSpell(spell, target);
}
}

class FourHorsemenRotateAction : public ai::MovementAction
{
public:
    explicit FourHorsemenRotateAction(PlayerbotAI* ai) : MovementAction(ai, "four horsemen rotate") {}
    bool isPossible() override { return MovementAction::isPossible() && ai->CanMove(); }
    // A stay order (.bot action stay, a pull hold) vetoes the move in any engine state: the player parked this bot
    // on purpose.
    bool isUseful() override
    {
        return MovementAction::isUseful() &&
            !ai->HasStrategy("stay", BotState::BOT_STATE_COMBAT) &&
            !ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT);
    }
    bool Execute(Event& event) override
    {
        (void)event;
        ai::HorsemanSpot spots[ai::kFourHorsemenCount];
        Unit* horsemen[ai::kFourHorsemenCount] = { nullptr, nullptr, nullptr, nullptr };
        CollectFourHorsemenState(ai, bot, spots, horsemen);
        int const stackingIdx = ai::FourHorsemenStackingIndex(spots);
        int const currentIdx = NearestLivingHorseman(bot, horsemen);
        // Keep the corner chosen earlier while that choice holds, so a bot walking diagonally is not captured by
        // whichever horseman is nearest mid-walk.
        int const storedFrom = AI_VALUE2(int32, "manual int", ai::kFourHorsemenFromKey) - 1;
        int const storedTo = AI_VALUE2(int32, "manual int", ai::kFourHorsemenToKey) - 1;
        bool const isTank = ai->IsTank(bot);
        ai::HorsemanReliefPlan relief;
        if (isTank)
        {
            std::vector<ai::HorsemanTankFacts> tanks;
            int holderTankIdx[ai::kFourHorsemenCount];
            CollectFourHorsemenTankFacts(ai, bot, spots, horsemen, tanks, holderTankIdx);
            relief = ai::FourHorsemenCoordinateRelief(spots, holderTankIdx, tanks.data(), tanks.size());
        }
        bool const relieving = isTank && relief.role == ai::HorsemanReliefRole::Relieve &&
            relief.targetIdx >= 0 && relief.targetIdx < static_cast<int>(ai::kFourHorsemenCount) &&
            horsemen[relief.targetIdx] != nullptr;
        if (stackingIdx < 0 && !relieving)
        {
            if (storedFrom < 0 && storedTo >= 0)
            {
                SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenFromKey, 0);
                SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenToKey, 0);
            }
            return false;
        }
        bool const keepChoice = ai::FourHorsemenChoiceHolds(spots, storedFrom, storedTo);
        int const nextIdx = relieving
            ? relief.targetIdx
            : ai::FourHorsemenNextIndex(spots, stackingIdx, keepChoice ? storedTo : currentIdx);
        if (nextIdx < 0)
            return false;
        ai::HorsemanHandoverFacts handover;
        if (currentIdx >= 0 && horsemen[currentIdx])
        {
            Unit* current = horsemen[currentIdx];
            handover.horsemanAlive = current->IsAlive();
            if (Unit* victim = current->GetVictim())
            {
                handover.victimAlive = victim->IsAlive();
                handover.victimSameMap = victim->GetMapId() == bot->GetMapId();
                handover.victimIsSelf = victim == bot;
                if (Group* group = bot->GetGroup())
                {
                    for (Player* member : LiveGroupMembers(group))
                    {
                        if (!member || member == bot || !member->IsAlive())
                            continue;
                        if (member->GetMapId() != bot->GetMapId() || !PlayerbotAI::IsTank(member))
                            continue;
                        if (member == victim)
                        {
                            handover.victimIsGroupTank = true;
                            break;
                        }
                    }
                }
            }
        }
        // A tank only leaves a corner once the horseman's live victim is another living group tank: walking off
        // before relief takes aggro drags the horseman through the raid. Coordinated relief designates one tank to
        // initiate when no free tank is available.
        if (ai::FourHorsemenMustWaitForHandover(isTank, currentIdx, nextIdx, handover, relieving))
        {
            if (storedFrom >= 0 || storedTo >= 0)
            {
                SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenFromKey, 0);
                SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenToKey, 0);
            }
            return false;
        }
        Unit* next = horsemen[nextIdx];
        bool const healer = ai->IsHeal(bot);
        bool const standOff = healer || (!isTank && ai->IsRanged(bot));
        float const offset = standOff ? ai::kFourHorsemenRangedOffsetYd : ai::kFourHorsemenMeleeOffsetYd;
        bool const arrived = ai::FourHorsemenArrived(currentIdx == nextIdx, bot->GetDistance2d(next), offset);
        bool moved = false;
        if (!arrived)
        {
            float x = 0.0f, y = 0.0f;
            ai::FourHorsemenCornerSpot(spots, nextIdx, offset, x, y);
            WorldPosition point(bot->GetMapId(), x, y, next->GetPositionZ());
            point.setZ(point.GetHeight());
            moved = MoveTo(bot->GetMapId(), point.getX(), point.getY(), point.getZ(), false, IsReaction(), false, true,
                "horsemen_rotate");
        }
        if (!ai::FourHorsemenShouldCommitChoice(arrived, moved))
        {
            if (storedFrom >= 0 || storedTo >= 0)
            {
                SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenFromKey, 0);
                SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenToKey, 0);
            }
            return false;
        }
        // Commit the destination only after arrival or a successful move, so a failed move cannot leave a stored
        // target override behind.
        int const commitFrom = stackingIdx >= 0 ? stackingIdx : -1;
        if (!keepChoice || nextIdx != storedTo || storedFrom != commitFrom)
        {
            SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenFromKey, commitFrom + 1);
            SET_AI_VALUE2(int32, "manual int", ai::kFourHorsemenToKey, nextIdx + 1);
        }
        // Tanks pick the horseman up, DPS hit the one they now stand at; healers keep their heal target.
        if (!healer && AI_VALUE(Unit*, "current target") != next)
            SET_AI_VALUE(Unit*, "current target", next);
        bool const tauntReach = arrived || ai::FourHorsemenInCornerReach(bot->GetDistance2d(next), offset);
        if (ai::FourHorsemenIncomingShouldTaunt(isTank, tauntReach, next->GetVictim() == bot))
        {
            if (TryFourHorsemenTaunt(ai, bot, next))
                return true;
        }
        if (!arrived)
            return moved;
        return false;
    }
};

// Dragon breath/tail risk: a dragonkin current target on a raid map, in the front breath arc or the rear tail arc.
// Creature type and raid-map context are the data (no per-boss entry list); the geometry is DragonFlankPolicy.h's,
// shared with the step.
namespace
{
bool DragonFlankEligible(Player* bot, PlayerbotAI* ai, Unit* target)
{
    if (!bot || !ai || !bot->IsInWorld() || bot->IsBeingTeleported() || !bot->IsAlive())
        return false;
    if (!target)
        return false;
    Unit* victim = target->GetVictim();
    return ai::ShouldDragonFlank(
        bot->GetMap() && bot->GetMap()->IsRaid(),
        target->IsAlive(),
        target->GetCreatureType() == CREATURE_TYPE_DRAGONKIN,
        ai->IsTank(bot),
        victim != nullptr,
        victim && victim->GetGUID() == bot->GetGUID(),
        bot->GetDistance(target),
        sPlayerbotAIConfig.spellDistance + 10.0f,
        target->GetOrientation(),
        target->GetAbsoluteAngle(bot));
}
}

class DragonBreathRiskTrigger : public ai::Trigger
{
public:
    explicit DragonBreathRiskTrigger(PlayerbotAI* ai) : Trigger(ai, "dragon breath risk", 1) {}
    std::string GetTargetName() override { return "current target"; }
    bool IsActive() override
    {
        return DragonFlankEligible(bot, ai, GetTarget());
    }
};

class DragonFlankAction : public ai::MovementAction
{
public:
    explicit DragonFlankAction(PlayerbotAI* ai) : MovementAction(ai, "dragon flank") {}
    bool isUseful() override
    {
        return MovementAction::isUseful() && DragonFlankEligible(bot, ai, AI_VALUE(Unit*, "current target"));
    }
    bool isPossible() override { return MovementAction::isPossible() && ai->CanMove(); }
    bool Execute(Event& event) override
    {
        (void)event;
        Unit* target = AI_VALUE(Unit*, "current target");
        if (!DragonFlankEligible(bot, ai, target))
            return false;
        ai::WorldPosition const bossPos(target);
        ai::WorldPosition const botPos(bot);
        // Flank = 90 degrees off the facing axis, the nearer side first. Only the two side points are candidates: a
        // side that fails line of sight or the path check is skipped, and when both fail the bot stays put rather
        // than walking into the breath or the tail sweep.
        ai::DragonFlankPoint points[ai::kDragonFlankPointCount];
        ai::DragonFlankPoints(target->GetOrientation(), bossPos.GetAngleTo(botPos), points);
        float const dist = std::max(botPos.distance(bossPos), 8.0f);
        int const chosen = ai::PickDragonFlankPoint(points, [&](ai::DragonFlankPoint const& point)
        {
            ai::WorldPosition destination = bossPos + ai::WorldPosition(0, dist * cos(point.angle), dist * sin(point.angle), 1.0f);
            destination.setZ(destination.GetHeight());
            return bot->IsWithinLOS(destination.getX(), destination.getY(),
                       destination.getZ() + bot->GetCollisionHeight()) &&
                bossPos.canPathTo(destination, bot) &&
                MoveTo(bot->GetMapId(), destination.getX(), destination.getY(), destination.getZ(), false,
                    IsReaction(), false, true, "dragon_flank");
        });
        return chosen >= 0;
    }
};

namespace
{
// A stacked ranged bot in combat with no hold order: the row's gate. `optIn` is the "spread" strategy (the player
// asked for spacing), where the manual spread distance or the role default is the radius.
bool SpreadApplies(PlayerbotAI* ai, Player* bot, bool optIn)
{
    if (optIn)
    {
        return ai::ShouldOptInSpread(bot->IsInCombat(),
            ai->HasStrategy("stay", BotState::BOT_STATE_COMBAT),
            ai->HasStrategy("follow", BotState::BOT_STATE_COMBAT),
            ai->HasStrategy("guard", BotState::BOT_STATE_COMBAT),
            ai->HasStrategy("wait for attack", BotState::BOT_STATE_COMBAT),
            ai->HasStrategy("grind", BotState::BOT_STATE_COMBAT));
    }
    // On a raid map the reaction is raid survival, so companions spread too; outside it a player's own companions
    // keep their player's spacing.
    return ai::ShouldRaidSurvivalSpread(bot->IsInCombat(), ai->HasRealPlayerMaster(), ai->IsOwnedBot(),
        bot->GetMap() && bot->GetMap()->IsRaid(),
        ai::ShouldSpreadStayVeto(ai->HasStrategy("stay", BotState::BOT_STATE_COMBAT), false),
        ai->HasStrategy("follow", BotState::BOT_STATE_COMBAT),
        ai->HasStrategy("wait for attack", BotState::BOT_STATE_COMBAT),
        ai->HasStrategy("grind", BotState::BOT_STATE_COMBAT));
}

// Nearest other living group member on this map, or nullptr.
Player* NearestStackedAlly(Player* bot, float& distance)
{
    distance = FLT_MAX;
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    Player* nearest = nullptr;
    for (Player* member : LiveGroupMembers(group))
    {
        if (!member || member == bot || !member->IsAlive())
            continue;
        if (member->GetMapId() != bot->GetMapId())
            continue;
        float const dist = bot->GetDistance2d(member);
        if (dist < distance)
        {
            distance = dist;
            nearest = member;
        }
    }
    return nearest;
}
}

// The row's trigger: another living groupmate inside the spacing radius, while fighting. The opt-in "spread" strategy
// asks the same question under its own name and its own radius.
class RaidSpreadNeededTrigger : public ai::Trigger
{
public:
    RaidSpreadNeededTrigger(PlayerbotAI* ai, std::string name = "raid spread needed", bool optIn = false)
        : Trigger(ai, name, 2)
        , optIn(optIn) {}
    bool IsActive() override
    {
        if (!bot->IsInWorld() || bot->IsBeingTeleported() || !bot->IsAlive())
            return false;
        if (!GetTarget())
            return false;
        if (!SpreadApplies(ai, bot, optIn))
            return false;
        // Melee and tanks stack by design; spread is a ranged survival behavior.
        if (!ai->IsRanged(bot))
            return false;
        float nearest = FLT_MAX;
        if (!NearestStackedAlly(bot, nearest))
            return false;
        return nearest < Radius();
    }
private:
    float Radius() const
    {
        if (!optIn)
            return ai::kSpreadSettledDistance;
        return ai::SpreadRadius(AI_VALUE(float, "spread distance"), ai->IsRanged(bot));
    }
    bool optIn;
};

class RaidSpreadAction : public ai::MovementAction
{
public:
    explicit RaidSpreadAction(PlayerbotAI* ai) : MovementAction(ai, "raid spread") {}
    bool isPossible() override { return MovementAction::isPossible() && ai->CanMove(); }
    // Most spacing passes end in a no-op, so as a reaction it must not break a healer's heal at pick time. A step it
    // really starts still breaks the cast (MoveTo).
    bool ReactionYieldsToHealCast() const override { return true; }
    // A spread step held as a reaction ends, and its walk stops, when a boss's worn blast (Inferno) lands on the bot
    // or its walk.
    bool ReactionAborted() override { return ai::BossBlastAbortsWalk(ai, bot); }
    bool Execute(Event& event) override
    {
        (void)event;
        bool const optIn = ai->HasStrategy("spread", BotState::BOT_STATE_COMBAT);
        if (!SpreadApplies(ai, bot, optIn))
            return false;
        if (optIn)
        {
            // Tanks never spread: stepping out drags the boss and its cleave through the raid.
            if (ai->IsTank(bot))
                return false;
        }
        else if (!ai->IsRanged(bot))
        {
            return false;
        }
        // One step per cooldown, and never mid-cast: a step started now cancels the bar; the trigger re-fires next
        // tick.
        if (ai::MoveBlockedByCast(bot->IsNonMeleeSpellCast(false, true, true), false))
            return false;
        ai::LastMovement& lastMove = AI_VALUE(ai::LastMovement&, "last movement");
        if (ai::IsSpreadOnCooldown(WorldTimer::getMSTime(), lastMove.lastSpreadStepMs))
            return false;
        float const radius = optIn
            ? ai::SpreadRadius(AI_VALUE(float, "spread distance"), ai->IsRanged(bot))
            : ai::kSpreadSettledDistance;
        // Step out directly away from the nearest stacked friendly, just past the trigger radius.
        float nearestDist = FLT_MAX;
        Player* nearest = NearestStackedAlly(bot, nearestDist);
        if (!nearest || nearestDist >= radius)
            return false;
        ai::WorldPosition const botPos(bot);
        // Straight away from the nearest; a bot on its very point leaves in its own direction (SpreadAwayAngle: with
        // atan2(0, 0) every stacked bot stepped the same way and landed stacked again).
        float const away = ai::SpreadAwayAngle(bot->GetPositionX() - nearest->GetPositionX(),
            bot->GetPositionY() - nearest->GetPositionY(), static_cast<uint64_t>(bot->GetGUID().GetCounter()));
        float const spread = std::min(radius + 1.0f, sPlayerbotAIConfig.hazardEvasionDistance);
        float const angles[] = { 0.0f, 0.6f, -0.6f, 1.2f, -1.2f, 3.1415926536f };
        ai::WorldPosition out(botPos);
        for (float delta : angles)
        {
            if (!FindReactionStep(ai, bot, botPos, away + delta, spread, out))
                continue;
            if (MoveTo(bot->GetMapId(), out.getX(), out.getY(), out.getZ(), false, IsReaction(), false, true,
                    "raid_spread"))
            {
                lastMove.lastSpreadStepMs = WorldTimer::getMSTime();
                char buf[128];
                std::snprintf(buf, sizeof(buf), "near_yd=%.1f near=%s radius=%.1f step_yd=%.1f", nearestDist,
                    nearest->GetName().c_str(), radius, spread);
                ai::NoteBossTacticEvery(bot, optIn ? "spread-optin" : "raid-spread", GetTarget(), buf);
                return true;
            }
        }
        return false;
    }
};

namespace
{
class ActionContext : public ai::NamedObjectContext<ai::Action>
{
public:
    ActionContext()
    {
        creators["move away from hazard"] = [](PlayerbotAI* ai) { return new MoveAwayFromHazardAction(ai); };
        creators["raid bomb runout"] = [](PlayerbotAI* ai) { return new RaidBombRunoutAction(ai); };
        creators["four horsemen rotate"] = [](PlayerbotAI* ai) { return new FourHorsemenRotateAction(ai); };
        creators["dragon flank"] = [](PlayerbotAI* ai) { return new DragonFlankAction(ai); };
        creators["raid spread"] = [](PlayerbotAI* ai) { return new RaidSpreadAction(ai); };
    }
};

class TriggerContext : public ai::NamedObjectContext<ai::Trigger>
{
public:
    TriggerContext()
    {
        creators["environmental hazard nearby"] = [](PlayerbotAI* ai) { return new EnvironmentalHazardNearbyTrigger(ai); };
        creators["raid bomb debuff"] = [](PlayerbotAI* ai) { return new RaidBombDebuffTrigger(ai); };
        creators["four horsemen mark"] = [](PlayerbotAI* ai) { return new FourHorsemenMarkTrigger(ai); };
        creators["dragon breath risk"] = [](PlayerbotAI* ai) { return new DragonBreathRiskTrigger(ai); };
        creators["raid spread needed"] = [](PlayerbotAI* ai) { return new RaidSpreadNeededTrigger(ai); };
        // The opt-in "spread" strategy asks the same question under its own name.
        creators["spread needed"] = [](PlayerbotAI* ai) { return new RaidSpreadNeededTrigger(ai, "spread needed", true); };
    }
};
}

void InstallRaidReactions(PlayerbotAI* ai)
{
    if (!ai || !ai->GetAiObjectContext())
        return;
    ai->GetAiObjectContext()->AddShared(new ActionContext());
    ai->GetAiObjectContext()->AddShared(new TriggerContext());
}
}
#else
namespace TortoiseBots::raidreactions
{
void InstallRaidReactions(PlayerbotAI*) { }
}
#endif
