// The summon service (behavior/PlayerConvenience.h): one place that decides where a bot lands beside its master, applies the donor
// condition dials, hands a live pet over to the core, and restores (or holds) the follow on arrival.
//
// The transfer itself is h4::TeleportBotNextTo (host/TbH4.cpp), which owns the map, instance, entry, combat and death rules: this file
// only picks the landing spot and tracks the arrival.
//
// Threading: every function runs on the world thread (BotMgr::Update, chat commands, the engine tick). The session packet copies that
// feed the accept paths live in TbHostSummonFlow.cpp.

#include "host/TbCoreGlue.h"
#include "host/TbH3.h"
#include "host/TbH4.h"
#include "host/TbEngineBrain.h"
#include "TbBotMgr.h"

#include "behavior/PlayerConvenience.h"
#include "behavior/SummonConditionPolicy.h"
#include "behavior/SummonPointPolicy.h"
#include "behavior/SummonSpotPure.h"
#include "playerbot/SummonPetFollowPolicy.h"

#include "Log.h"
#include "GridDefines.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "Position.h"
#include "SharedDefines.h"
#include "WorldSession.h"

#include <cmath>
#include <cstdlib>
#include <ctime>

namespace TortoiseBots
{
namespace
{
constexpr uint32 kSummonArrivalTimeoutMs = 10000;
// The donor's landing distance: five yards beside the summoner, not on its feet.
constexpr float kSummonBesideYd = 5.0f;

// The summon point's angle: the summoner's own orientation, turned by up to 30 degrees so repeated summons do not stack one spot.
float SummonAngle(Player* origin)
{
    constexpr float kPi = 3.14159265358979323846f;
    return origin->GetOrientation() + float(std::rand() % 60 - 30) * kPi / 180.0f;
}

// The two questions the beside-spot walk asks of the world: the floor under a ring point (Map's height search, the way
// WorldObject::UpdateGroundPositionZ asks it) and the summoner's line of sight to that point, raised by the moving
// character's collision height.
class PlayerSpotProbe final : public SummonSpotProbe
{
public:
    PlayerSpotProbe(Player* origin, Player* moved) : _origin(origin), _moved(moved) {}

    float OriginX() const override { return _origin->GetPositionX(); }
    float OriginY() const override { return _origin->GetPositionY(); }
    float OriginZ() const override { return _origin->GetPositionZ(); }

    bool Ground(float& x, float& y, float& z) const override
    {
        float const ground = _origin->GetMapHeight(x, y, z);
        if (ground <= INVALID_HEIGHT)
            return false;
        z = ground + 0.05f;   // the lift WorldObject::UpdateGroundPositionZ applies to the floor it found
        return true;
    }

    bool InLineOfSight(float x, float y, float z) const override
    {
        return _origin->IsWithinLOS(x, y, z + _moved->GetCollisionHeight(), LINEOFSIGHT_ALL_CHECKS);
    }

private:
    Player* _origin;
    Player* _moved;
};

void CountCancel(std::unordered_map<uint64, uint32>& cancels, ObjectGuid botGuid)
{
    ++cancels[botGuid.GetCounter()];
}
} // namespace

PlayerConvenience& PlayerConvenience::Instance()
{
    static PlayerConvenience instance;
    return instance;
}

PlayerConvenience::SummonOutcome PlayerConvenience::RequestSummon(Player* requester, Player* bot, Player* anchor, bool requireMaster)
{
    return Request(requester, bot, anchor, requireMaster, false, false);
}

// The donor summon-on-group-accept: the dials gate the summon and may raise and repair the bot around it. Only the inviter's own
// bot is ever summoned (the accept hook gates owned/hired). A combat summon is a reposition, never a free rez: the revive only runs
// for a fight the switch opened, and the repair after arrival follows the same rule.
PlayerConvenience::SummonOutcome PlayerConvenience::RequestGroupSummon(Player* requester, Player* bot,
    SummonConditions const& conditions, bool requireMaster, bool joinDestParty)
{
    SummonOutcome outcome;
    if (!requester || !bot)
        return Refuse(outcome, "bad-target", "no such character");
    if (!requester->IsInWorld() || requester->IsBeingTeleported() || requester->IsInFlight())
        return Refuse(outcome, "master-unavailable", "you are being teleported or riding a taxi");
    if (!bot->IsInWorld() || bot->IsBeingTeleported() || bot->IsInFlight())
        return Refuse(outcome, "bot-unavailable", "the bot is being teleported or riding a taxi");

    SummonConditionFacts facts;
    facts.masterAlive = requester->IsAlive();
    facts.masterInCombat = requester->IsInCombat();
    facts.botAlive = bot->IsAlive();
    facts.botInCombat = bot->IsInCombat();
    if (conditions.cooldown > 0)
    {
        auto const it = m_groupSummonAt.find(bot->GetGUID().GetCounter());
        facts.cooldownActive = it != m_groupSummonAt.end() &&
            time(nullptr) - it->second < static_cast<time_t>(conditions.cooldown);
    }

    SummonConditionPlan const plan = PlanSummon(facts, conditions);
    switch (plan.gate)
    {
        case SummonGate::Allowed:
            break;
        case SummonGate::MasterDead:
            return Refuse(outcome, "master-dead", "you are dead: a dead master cannot summon a bot");
        case SummonGate::InCombat:
            return Refuse(outcome, "in-combat", "one of you is in combat");
        case SummonGate::Cooldown:
            return Refuse(outcome, "on-cooldown", "that bot was summoned moments ago");
        case SummonGate::BotDead:
            return Refuse(outcome, "bot-dead", "that bot is dead; raise it first");
        case SummonGate::NotRevivable:
            return Refuse(outcome, "bot-not-revived", "that bot is dead and this summon does not raise it");
    }

    if (plan.revive)
    {
        bot->ResurrectPlayer(1.0f, false);
        bot->SpawnCorpseBones();
        if (!bot->IsAlive())
            return Refuse(outcome, "bot-dead", "the core left the bot dead");
    }

    outcome = Request(requester, bot, nullptr, requireMaster, conditions.allowInCombat, conditions.allowMasterDead, joinDestParty);
    if (!outcome.started)
        return outcome;

    if (conditions.cooldown > 0)
        m_groupSummonAt[bot->GetGUID().GetCounter()] = time(nullptr);
    if (plan.repair)
        bot->DurabilityRepairAll(false, 0.0f, false);
    return outcome;
}

PlayerConvenience::SummonOutcome PlayerConvenience::Request(Player* requester, Player* bot, Player* anchor, bool requireMaster,
    bool allowCombat, bool allowDeadDestination, bool joinDestParty)
{
    SummonOutcome outcome;
    if (!requester || !bot)
        return Refuse(outcome, "bad-target", "no such character");

    // The summon point: the master, or the anchor the caller names.
    Player* origin = anchor ? anchor : requester;
    if (origin == bot || !origin->IsInWorld() || origin->IsBeingTeleported() || origin->IsInFlight())
        return Refuse(outcome, "master-unavailable", "the summon point is not available");
    if (!allowDeadDestination && !origin->IsAlive())
        return Refuse(outcome, "master-dead", "the summon point is dead");
    if (!bot->IsInWorld() || !bot->GetSession() || !bot->GetSession()->IsBot() || bot->IsBeingTeleported() ||
        bot->IsInFlight())
        return Refuse(outcome, "bot-unavailable", "the bot is not available");
    if (!bot->IsAlive())
        return Refuse(outcome, "bot-dead", "that bot is dead; raise it first");

    // The stale on-transport purge PlayerbotAI::Reset does (issue #216): a bot still holding transport data for a transport it no
    // longer sits on must never enter the summon flow frozen. A bot legitimately on a transport is left alone; the teleport
    // detaches it cleanly.
    if (!bot->GetTransport() && !bot->m_movementInfo.transport.guid.IsEmpty())
        bot->m_movementInfo.transport.Reset();

    if (requireMaster && BotMgr::Instance().MasterOf(bot->GetGUID()) != requester->GetGUID())
        return Refuse(outcome, "not-master", "that bot's master is not you");
    if (IsBusy(bot->GetGUID()))
        return Refuse(outcome, "busy", "that bot is already being summoned");

    PlayerSpotProbe probe(origin, bot);
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!SummonSpotBeside(probe, kSummonBesideYd, SummonAngle(origin), kMaxSummonGroundDrop, x, y, z))
        return Refuse(outcome, "no-spot", "there is no room to summon next to you");

    WorldLocation const landing(origin->GetMapId(), x, y, z, origin->GetOrientation());
    h3::Rec rec("summon");
    rec.S("bot", bot->GetName()).S("to", origin->GetName());
    h4::TeleportResult const tele = h4::TeleportBotNextTo(bot, origin, false, rec, &landing, allowCombat, allowDeadDestination, true,
        joinDestParty);
    if (!tele)
    {
        outcome.code = tele.code;
        outcome.text = tele.text;
        return outcome;
    }

    SummonState state;
    state.botGuid = bot->GetGUID();
    // The engine paths arrive at their master, so the requester is both the landing point and the follow target. `.bot summon` is
    // addressed by ownership: the bot lands beside the caller, but the follow it gets back is its own master's, or the caller's
    // when it had none.
    ObjectGuid const followTarget = BotMgr::Instance().MasterOf(bot->GetGUID());
    state.masterGuid = followTarget.IsEmpty() ? requester->GetGUID() : followTarget;
    state.originGuid = origin->GetGUID();
    state.requireMaster = requireMaster;
    state.destX = x;
    state.destY = y;
    state.destZ = z;
    state.destMap = origin->GetMapId();
    m_summons[bot->GetGUID().GetCounter()] = state;

    sLog.outString("TortoiseBots: Summon started for bot %s beside %s at %.1f,%.1f,%.1f map %u",
        bot->GetName().c_str(), origin->GetName().c_str(), x, y, z, state.destMap);
    outcome.started = true;
    return outcome;
}

PlayerConvenience::SummonOutcome PlayerConvenience::Refuse(SummonOutcome& outcome, char const* code, char const* text)
{
    outcome.started = false;
    outcome.code = code ? code : "";
    outcome.text = text ? text : "";
    return outcome;
}

bool PlayerConvenience::IsBusy(ObjectGuid botGuid) const
{
    return m_summons.find(botGuid.GetCounter()) != m_summons.end();
}

uint32 PlayerConvenience::SummonCancels(ObjectGuid botGuid) const
{
    auto const it = m_summonCancels.find(botGuid.GetCounter());
    return it == m_summonCancels.end() ? 0 : it->second;
}

bool PlayerConvenience::NoteHoldOrder(ObjectGuid botGuid)
{
    auto it = m_summons.find(botGuid.GetCounter());
    if (it == m_summons.end())
        return false;
    it->second.restore.NoteHoldOrder();
    return true;
}

bool PlayerConvenience::NoteComeOrder(ObjectGuid botGuid)
{
    auto it = m_summons.find(botGuid.GetCounter());
    if (it == m_summons.end())
        return false;
    it->second.restore.NoteComeOrder();
    return true;
}

void PlayerConvenience::Update(uint32 diff)
{
    UpdateSummons(diff);
}

void PlayerConvenience::UpdateSummons(uint32 diff)
{
    for (auto it = m_summons.begin(); it != m_summons.end(); )
    {
        SummonState& state = it->second;
        state.elapsedMs += diff;

        Player* bot = ObjectAccessor::FindPlayer(state.botGuid);
        Player* master = ObjectAccessor::FindPlayer(state.masterGuid);
        Player* origin = ObjectAccessor::FindPlayer(state.originGuid);

        // A bot between maps (a far teleport in the air) is still this summon's: the arrival branch below waits for it.
        bool const gone = !bot || !bot->GetSession() || !bot->GetSession()->IsBot() ||
            !origin || !origin->IsInWorld() || origin->IsBeingTeleported() || origin->IsInFlight() ||
            origin->GetMapId() != state.destMap;
        if (gone)
        {
            if (bot)
                CountCancel(m_summonCancels, state.botGuid);
            it = m_summons.erase(it);
            continue;
        }

        // The master changed while the bot is on its way: the summon is no longer the latest order's. `.bot summon` was addressed
        // by ownership, not by the binding, so its arrival does not care.
        if (state.requireMaster && BotMgr::Instance().MasterOf(state.botGuid) != state.masterGuid)
        {
            sLog.outString("TortoiseBots: Summon dropped for bot %s because its master changed", bot->GetName().c_str());
            it = m_summons.erase(it);
            continue;
        }

        if (bot->IsBeingTeleported() || bot->GetMapId() != state.destMap)
        {
            if (state.elapsedMs > kSummonArrivalTimeoutMs)
            {
                sLog.outError("TortoiseBots: Summon arrival timed out for bot %s", state.botGuid.ToString().c_str());
                CountCancel(m_summonCancels, state.botGuid);
                it = m_summons.erase(it);
            }
            else
                ++it;
            continue;
        }

        if (!bot->IsAlive() || bot->IsInCombat() || bot->IsInFlight())
        {
            // The teleport itself happened; only the follow restore is skipped (a combat summon lands in the fight by design).
            sLog.outString("TortoiseBots: Summon finished for bot %s without the follow restore: it became incompatible before the landing",
                bot->GetName().c_str());
            it = m_summons.erase(it);
            continue;
        }

        if (!state.restore.ShouldRestoreFollow())
        {
            // The player ordered stay/guard/hold after asking for the summon: the bot keeps holding, anchored where it landed.
            engine::AnchorBotAt(bot, state.destMap, state.destX, state.destY, state.destZ);
            sLog.outString("TortoiseBots: Summon finished for bot %s; follow restore skipped because a stay/guard/hold order came after it",
                bot->GetName().c_str());
            it = m_summons.erase(it);
            continue;
        }

        engine::FollowMaster(bot, master);
        sLog.outString("TortoiseBots: Summon finished for bot %s with follow restored to %s", bot->GetName().c_str(),
            master ? master->GetName().c_str() : "nobody (its master is gone)");
        it = m_summons.erase(it);
    }
}

} // namespace TortoiseBots
