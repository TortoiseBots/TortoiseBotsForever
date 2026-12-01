// The live TBM:LOOT push: as a bot loots or votes, every real player in its
// group gets the same TBM:LOOT row the `lootlog` history sends, so the addon's
// Loot tab updates without a fresh page request. The row shaping and the
// 250-byte fit stay in the existing formatter (host/TbAddonLootLogPure.h over
// ai/playerbot/policy/loot/LootHistoryPolicy.h).
#pragma once

#include "host/TbAddonChannel.h"
#include "host/TbAddonLootLogPure.h"

#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"

#include <string>
#include <utility>

namespace ai
{
inline void PushLootAddonRow(PlayerbotAI* ai, TortoiseBots::lootlog::LootWireRow row)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!group)
        return;
    row.timestamp = sPlayerbotAIConfig.GetTimestampStr() + "+00";
    row.bot = bot->GetName();
    std::string const line = TortoiseBots::lootlog::FormatLootLine(std::move(row));
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (!member || member == bot || !member->IsInWorld() || !ai->IsRealPlayer(member))
            continue;
        TortoiseBots::addon::Send(member, line);
    }
}
} // namespace ai
