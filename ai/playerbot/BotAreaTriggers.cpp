#include "playerbot/playerbot.h"
#include "BotAreaTriggers.h"

#include "ConditionMgr.h"
#include "DB2Stores.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "ScriptMgr.h"
#include "../../runtime/CommandedGroupQuery.h"

#include <algorithm>
#include <unordered_map>

using namespace ai;

namespace
{
    using BotAreaTriggerIndex = std::unordered_map<uint32, std::vector<BotAreaTriggerShape>>;

    // Built once, on the world thread, from the loaded world; read-only after.
    // Only scripted triggers on non-raid dungeon maps, listed or not: an unlisted one
    // is armed only while a run's current move step names it.
    BotAreaTriggerIndex const& GetIndex()
    {
        static BotAreaTriggerIndex index;
        static bool built = false;
        if (built)
            return index;
        built = true;

        uint32 count = 0;
        uint32 listed = 0;
        for (AreaTriggerEntry const* at : sAreaTriggerStore)
        {
            if (!at)
                continue;
            MapEntry const* map = sMapStore.LookupEntry(at->ContinentID);
            // ForeverCore has no battleground-entrance trigger table: those entrances are not
            // client area triggers here, so the last filter is always false.
            if (!IsBotIndexableAreaTrigger(sObjectMgr->GetAreaTriggerScriptId(at->ID) != 0,
                                           map && map->IsNonRaidDungeon(),
                                           sObjectMgr->GetAreaTrigger(at->ID) != nullptr,
                                           sObjectMgr->IsTavernAreaTrigger(at->ID),
                                           false))
                continue;

            BotAreaTriggerShape shape;
            shape.id = at->ID;
            shape.x = at->Pos.X;
            shape.y = at->Pos.Y;
            shape.z = at->Pos.Z;
            shape.radius = at->Radius;
            shape.boxX = at->BoxLength;
            shape.boxY = at->BoxWidth;
            shape.boxZ = at->BoxHeight;
            shape.boxOrientation = at->BoxYaw;
            shape.listed = IsListedAreaTrigger(sPlayerbotAIConfig.botAreaTriggerIds, at->ID);
            index[at->ContinentID].push_back(shape);
            ++count;
            if (shape.listed)
                ++listed;
        }
        sLog.outString("TortoiseBots: %u listed area triggers on %u dungeon maps can fire for bots "
                       "(%u scripted in all; an unlisted one only at a run's move step that names it).",
                       listed, uint32(index.size()), count);
        return index;
    }
}

void ai::UpdateBotAreaTriggers(Player* bot, BotAreaTriggerState& state, std::vector<uint32_t> const* runArmed)
{
    // Only a living bot in a group, inside a dungeon (not a raid), not on a taxi and not
    // mid-teleport: the state a client sends CMSG_AREATRIGGER from.
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported() || bot->IsInFlight() ||
        !bot->IsAlive() || !bot->GetGroup() || !bot->GetMap() || !bot->GetMap()->IsNonRaidDungeon())
    {
        state.Clear();
        return;
    }

    BotAreaTriggerIndex const& index = GetIndex();
    auto const itr = index.find(bot->GetMapId());
    if (itr == index.end())
    {
        state.Clear();
        return;
    }

    float const x = bot->GetPositionX();
    float const y = bot->GetPositionY();
    float const z = bot->GetPositionZ();
    std::vector<uint32_t> insideNow;
    std::vector<uint32_t> nearNow;
    for (BotAreaTriggerShape const& shape : itr->second)
    {
        if (!IsBotAreaTriggerArmed(shape.listed, shape.id, runArmed))
            continue;
        // The core's inside test decides entry: phase visibility, the declared shape
        // (a polygon trigger too) and the dead/ghost rules, so a phase change on the
        // way in does not count. The leave margin is tested separately, or a bot on
        // the rim would look like it left and re-entered on every check.
        AreaTriggerEntry const* at = sAreaTriggerStore.LookupEntry(shape.id);
        NoteBotAreaTriggerHit(shape, at && bot->IsInAreaTrigger(at), x, y, z, insideNow, nearNow);
    }

    // Asked only while the bot stands inside a trigger. A human member close by is
    // resolved through the group's own slots (a GroupReference pointer can outlive a
    // relogging bot).
    auto partyAllowed = [bot]()
    {
        bool humanNearby = false;
        for (Group::MemberSlot const& slot : bot->GetGroup()->GetMemberSlots())
        {
            Player* member = ObjectAccessor::FindPlayer(slot.guid);
            if (member && member != bot && member->IsInWorld() && member->GetSession() &&
                HasNetworkTransportCompat(member->GetSession()) && member->GetMapId() == bot->GetMapId() &&
                member->GetInstanceId() == bot->GetInstanceId() &&
                member->IsWithinDist(bot, kBotAreaTriggerHumanRange))
            {
                humanNearby = true;
                break;
            }
        }
        // Bound to a remote commander: every run-leader run is.
        bool const commanded = TortoiseBots::BotCommands::IsInCommandedGroup(bot);
        return IsBotAreaTriggerPartyAllowed(commanded, humanNearby);
    };

    // The run's armed ids, copied before any script runs: a fired one is erased from the
    // run's own vector (runArmed points into it), so it is not read after a script.
    std::vector<uint32_t> const armedIds = runArmed ? *runArmed : std::vector<uint32_t>();
    for (uint32_t id : state.Step(bot->GetMapId(), bot->GetInstanceId(), insideNow, nearNow, partyAllowed))
    {
        // Re-read the entry from the store: the index keeps copies, never pointers into it.
        AreaTriggerEntry const* at = sAreaTriggerStore.LookupEntry(id);
        if (!at)
            continue;
        // The player opcode's own gates: its inside test and the trigger's
        // client-triggered conditions. A trigger a player in the bot's place would
        // be refused never reaches its script.
        InstanceScript* instance = bot->GetInstanceScript();
        bool const coreInside = bot->IsInAreaTrigger(at);
        bool const conditionsMet =
            coreInside && sConditionMgr->IsObjectMeetingNotGroupedConditions(
                              CONDITION_SOURCE_TYPE_AREATRIGGER_CLIENT_TRIGGERED, at->ID, bot);
        // The core records a one-shot trigger a human already ran in this instance;
        // the module records its own, so a second bot does not run the same event.
        bool const instanceDone = instance && instance->IsAreaTriggerDone(id);
        if (DecideBotAreaTriggerDispatch(coreInside, conditionsMet, instanceDone) != BotAreaTriggerDispatch::Run)
            continue;
        sLog.outInfo("TortoiseBots: %s fires area trigger %u (map %u, instance %u).",
                     bot->GetName().c_str(), id, bot->GetMapId(), bot->GetInstanceId());
        bool const armedByRun = std::find(armedIds.begin(), armedIds.end(), id) != armedIds.end();
        bool const ran = sScriptMgr->OnAreaTrigger(bot, at, true);
        // One event per instance, however many bots (or a human's own client) walked
        // in: a fresh instance starts empty and can fire it again.
        if (ran && instance)
            instance->MarkAreaTriggerDone(id);
        // A run-armed trigger counts as fired for the run only when its script ran
        // (at_zumrah returns false while Zum'rah is not within 30 yd); a refusal keeps
        // it armed and this bot tries again in kBotAreaTriggerRetryMs while it stays inside.
        if (armedByRun)
        {
            if (ran)
                TortoiseBots::BotCommands::NoteRunAreaTriggerFired(bot, id);
            else
                state.Refused(id);
        }
        // The script may have teleported, killed or ungrouped the bot.
        if (!bot->IsInWorld() || bot->IsBeingTeleported())
            break;
    }
}
