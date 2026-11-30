#include "host/TbHostSocial.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/policy/world/FreeSocialPolicy.h"
#include "runtime/BotActivityLease.h"
#include "runtime/BotManager.h"
#include "runtime/CommandedGroupQuery.h"
#include "runtime/HireLifecycle.h"
#include "runtime/PlayerbotAIStorage.h"
#include "TbBotMgr.h"

#include "Group.h"
#include "PartyPackets.h"
#include "Player.h"
#include "WorldSession.h"
#include "WorldPacket.h"

#include <cstdint>
#include <unordered_map>
#include <utility>

namespace tbhost
{
namespace social
{
namespace
{
struct SeenParty
{
    ObjectGuid group;
    ObjectGuid master;
};

std::unordered_map<std::uint32_t, SeenParty>& Seen()
{
    static std::unordered_map<std::uint32_t, SeenParty> seen;
    return seen;
}

// The same cleanup the engine's LeaveGroupAction runs for a free bot: leave through the core handler, forget the
// durable master, drop the fill role and rebuild the leisure kit from a clean slate.
void LeaveGroupNow(Player* bot)
{
    WorldPacket raw(CMSG_LEAVE_GROUP);
    WorldPackets::Party::LeaveGroup packet(std::move(raw));
    bot->GetSession()->HandleLeaveGroupOpcode(packet);

    TortoiseBots::BotManager::Instance().ClearBotMaster(bot->GetGUID());

    if (PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot))
    {
        ai->SetForcedRole(0);
        ai->Reset(true);
        ai->ResetStrategies();
        ai->Reset();
    }
    bot->StopMoving();
}
} // namespace

void Tick(Player* bot)
{
    if (!bot || !bot->IsInWorld())
        return;

    ObjectGuid const guid = bot->GetGUID();
    std::uint32_t const key = guid.GetCounter();

    Group* group = bot->GetGroup();
    if (!group)
    {
        Seen().erase(key);
        return;
    }

    ObjectGuid const groupGuid = group->GetGUID();
    ObjectGuid const master = TortoiseBots::BotMgr::Instance().MasterOf(guid);

    SeenParty& record = Seen()[key];
    if (record.group != groupGuid)
    {
        record.group = groupGuid;
        record.master = master;
        return;
    }

    // The master this bot had in this party is gone from it: the bot leaves with him, not after the next member.
    bool const masterLeft = !record.master.IsEmpty() && !group->IsMember(record.master);
    bool const hired = TortoiseBots::HireLifecycle::Instance().IsHired(guid);
    bool const commanded = TortoiseBots::BotCommands::IsInCommandedGroup(bot);
    bool const dungeonCrew = TortoiseBots::BotActivityLeaseManager::Instance().GetActivity(key) ==
        TortoiseBots::BotActivity::Dungeon;

    if (ai::social::LeavesWithMaster(masterLeft, true, hired, commanded, dungeonCrew))
    {
        LeaveGroupNow(bot);
        Seen().erase(key);
        return;
    }

    if (!master.IsEmpty())
        record.master = master;
}

void ForgetBot(ObjectGuid guid)
{
    if (!guid.IsEmpty())
        Seen().erase(guid.GetCounter());
}

} // namespace social
} // namespace tbhost
