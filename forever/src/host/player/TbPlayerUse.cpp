// TB's `.bot use [bot]` / `action use [bot]` on ForeverCore: the object order of host/TbPlayerUse.h. The distance,
// the eligible kinds and the object state are TB's UseObjectPolicy (runtime/PlayerUseObjectPolicy.h); the walk, the
// use packet, the loot window and the lock judgement are the object task engine's.
#include "host/TbCoreGlue.h"
#include "host/player/TbPlayerUse.h"
#include "host/player/TbPlayerOps.h"
#include "host/player/TbPlayerOpsPure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1


#include "CellImpl.h"
#include "GameObject.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Player.h"
#include "SharedDefines.h"

#include <algorithm>
#include <list>
#include <string>
#include <vector>

#include "host/player/TbPlayerAuthPure.h"
#include "host/player/TbPlayerCmd.h"
#include "host/TbHostDowntime.h"   // an accepted object order ends a downtime errand window
#include "host/run/TbRunTasks.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "PlayerbotAIStorage.h"
#include "runtime/PlayerUseObjectPolicy.h"
#include "runtime/RemoteCommanderTasks.h"

namespace TortoiseBots
{
namespace useorder
{
namespace
{
namespace ou = TortoiseBots::UseObjectPolicy;
namespace RC = TortoiseBots::RemoteCommander;

// TB scans this far around the requester (the object radius plus the door/button radius).
constexpr float kScanYd = ou::kSearchRadiusYd + ou::kDoorButtonRadiusYd;

ou::ObjectKind KindOf(GameObject* go)
{
    switch (go->GetGoType())
    {
        case GAMEOBJECT_TYPE_BUTTON:     return ou::ObjectKind::Button;
        case GAMEOBJECT_TYPE_GOOBER:     return ou::ObjectKind::Goober;
        case GAMEOBJECT_TYPE_DOOR:       return ou::ObjectKind::Door;
        case GAMEOBJECT_TYPE_CHEST:      return ou::ObjectKind::Chest;
        case GAMEOBJECT_TYPE_QUESTGIVER: return ou::ObjectKind::QuestGiver;
        default:                         return ou::ObjectKind::Other;
    }
}

std::string NameOf(GameObject* go)
{
    if (!go)
        return "object";
    if (!go->GetGOInfo() || go->GetGOInfo()->name.empty())
        return std::to_string(go->GetEntry());
    return go->GetGOInfo()->name;
}

bool EligibleBot(Player* requester, Player* bot)
{
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsBeingTeleported() || bot->IsInFlight())
        return false;
    if (bot->GetMapId() != requester->GetMapId())
        return false;
    return PlayerbotAIStorage::Instance().GetAI(bot) != nullptr;
}

// One candidate of the object policy, from the live object. A lock is not judged here: the task engine judges it
// (its refusal names the key or the skill), and the next candidate is tried when it refuses.
ou::Candidate CandidateOf(Player* requester, GameObject* go)
{
    ou::Candidate candidate;
    candidate.guid = go->GetGUID().GetCounter();
    candidate.kind = KindOf(go);
    candidate.distToRequester = requester->GetDistance(go);
    candidate.x = go->GetPositionX();
    candidate.y = go->GetPositionY();
    candidate.z = go->GetPositionZ();
    candidate.spawned = go->isSpawned();
    candidate.ready = go->getLootState() != GO_ACTIVATED && go->GetGoState() == GO_STATE_READY;
    candidate.inUse = go->HasFlag(GO_FLAG_IN_USE);
    return candidate;
}
} // namespace

bool Start(Player* requester, std::string_view botArg, std::string& code, std::string& detail, std::string& usedBy,
    std::string& objectName)
{
    if (!requester || !requester->IsInWorld() || !requester->IsAlive() || requester->IsBeingTeleported())
    {
        code = "requester";
        detail = "Requester must be alive, in world, and not teleporting.";
        return false;
    }

    std::vector<Player*> candidates;
    std::string const named = playerops::Trim(botArg);
    if (!named.empty())
    {
        Player* bot = nullptr;
        std::string why;
        if (!player::ResolveBot(named, bot, why))
        {
            code = "no-bot";
            detail = "No online owned bot named " + named + ".";
            return false;
        }
        player::Verdict const verdict = player::CallerVerdict(requester, bot, player::Tier::Tactical);
        if (verdict != player::Verdict::Allowed)
        {
            code = player::CodeOf(verdict);
            detail = verdict == player::Verdict::InRun ? "The bot is in a running dungeon run." : "You may not order that bot.";
            return false;
        }
        candidates.push_back(bot);
    }
    else
    {
        bool hadCandidates = false;
        candidates = playerops::OrderScope(requester, hadCandidates);
        if (candidates.empty())
        {
            code = hadCandidates ? "not-allowed" : "no-bot";
            detail = hadCandidates ? "You may not order those bots." : "No online bots in your party.";
            return false;
        }
    }

    std::vector<Player*> eligible;
    for (Player* bot : candidates)
        if (EligibleBot(requester, bot))
            eligible.push_back(bot);
    if (eligible.empty())
    {
        code = RC::kCodeUnavailable;
        detail = "No eligible bot is available nearby.";
        return false;
    }

    std::list<GameObject*> objects;
    Trinity::GameObjectInRangeCheck check(requester->GetPositionX(), requester->GetPositionY(), requester->GetPositionZ(), kScanYd, 0);
    Trinity::GameObjectListSearcher<Trinity::GameObjectInRangeCheck> searcher(requester, objects, check);
    Cell::VisitGridObjects(requester, searcher, kScanYd);

    // The object the policy picks for a bot, and how far that bot stands from it.
    struct Pair
    {
        Player* bot;
        GameObject* go;
        float distance;
    };
    std::vector<Pair> pairs;
    for (Player* bot : eligible)
    {
        std::vector<ou::Candidate> policyCandidates;
        std::vector<GameObject*> byGuid;
        for (GameObject* go : objects)
        {
            if (!go || !go->GetGOInfo())
                continue;
            ou::Candidate const candidate = CandidateOf(requester, go);
            if (!ou::IsInteractable(candidate) || candidate.distToRequester > ou::kSearchRadiusYd)
                continue;
            policyCandidates.push_back(candidate);
            byGuid.push_back(go);
        }
        if (policyCandidates.empty())
            continue;
        ou::SelectionResult const picked = ou::SelectObject(policyCandidates);
        if (picked.outcome != ou::SelectionOutcome::Use)
            continue;
        for (std::size_t i = 0; i < policyCandidates.size(); ++i)
        {
            if (policyCandidates[i].guid != picked.guid)
                continue;
            GameObject* go = byGuid[i];
            float const distance = bot->GetDistance(go);
            if (!RC::WithinReactDistance(distance, sPlayerbotAIConfig.reactDistance))
                break;
            pairs.push_back(Pair{ bot, go, distance });
            break;
        }
    }
    if (pairs.empty())
    {
        code = "unreachable";
        detail = "I can't reach it";
        return false;
    }
    std::sort(pairs.begin(), pairs.end(), [](Pair const& left, Pair const& right)
    {
        if (left.distance != right.distance)
            return left.distance < right.distance;
        return left.bot->GetName() < right.bot->GetName();
    });

    // The lock is judged by the task engine; a refused pair (a lock the bot cannot open, or a busy bot) leaves the
    // next one to try, and the first non-lock refusal is what the caller hears when nothing is usable.
    std::string firstCode;
    std::string firstDetail;
    for (Pair const& pair : pairs)
    {
        run::tasks::TaskOrder order;
        order.verb = run::tasks::Verb::Use;
        order.bot = pair.bot->GetName();
        run::OrderAnswer const answer = run::tasks::BeginCommander(requester->GetGUID(), pair.bot, { pair.bot }, order,
            pair.go->GetGUID(), GameTime::GetGameTimeMS());
        if (answer.accepted)
        {
            // An accepted object order takes the bot: its errand's window pauses the engine, so the use
            // would otherwise wait for the errand to end. A refused use leaves the errand running.
            tbhost::downtime::End(pair.bot, tbhost::downtime::kNoteBrokeOff, false, tbhost::downtime::HandBack::ToOrder);
            usedBy = pair.bot->GetName();
            objectName = NameOf(pair.go);
            return true;
        }
        if (firstCode.empty())
        {
            firstCode = answer.code.empty() ? "failed" : answer.code;
            firstDetail = answer.text;
        }
    }
    code = firstCode.empty() ? "failed" : firstCode;
    detail = firstDetail.empty() ? "No scoped bot could use an object near you." : firstDetail;
    return false;
}
} // namespace useorder
} // namespace TortoiseBots

#else // no engine: the object order is unknown, as the other engine verbs are

namespace TortoiseBots
{
namespace useorder
{
bool Start(Player*, std::string_view, std::string& code, std::string& detail, std::string&, std::string&)
{
    code = "no-engine";
    detail = "the engine is not built in";
    return false;
}
} // namespace useorder
} // namespace TortoiseBots

#endif
