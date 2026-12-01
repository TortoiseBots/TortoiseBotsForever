// ForeverCore side of the both-core helpers and names of slice 9, package L9 (item loot, group loot rolls, the item usage value).
// The loot window, money, bag floor, roll vote and the packet-event polls are the host's (host/TbLootHelpers.h); the names
// below forward to it for the call sites that still use them.
#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "host/TbLootHelpers.h"
#include "host/TbQuestActionHelpers.h"
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "host/TbReadyCheck.h"
#include "host/TbHostMimic.h"
#include "host/TbFeedback.h"
#endif
#include "host/TbRollMethodsPure.h"
#include "host/TbRollVote.h"

// The roll vote the bot's code carries. F's `RollVote` is a scoped enum of the core's own votes, and its unscoped ROLL_*
// constants are `RollType` (same numbers 0..3). MAX_ROLL_FROM_CLIENT: the votes a client may send (pass, need, greed).
using BotRollVote = RollType;
constexpr uint8 MAX_ROLL_FROM_CLIENT = 3;

inline void NoteLootWindowAnnouncedCompat(Player const* bot, ObjectGuid const& owner)
{
    tbhost::loot::MarkWindowAnnounced(bot, owner);
}

inline bool BotRollsInGroupLootCompat(Player const* bot, Loot const* loot)
{
    return tbhost::loot::RollsInGroupLoot(bot, loot);
}

template <class TriggerType>
inline void PollItemPush(Player* bot, tbhost::loot::BotLootMemo& memo, TriggerType& trigger)
{
    tbhost::loot::PollItemPush(bot, memo, trigger);
}

// The events a bot's trigger asks for by name; the quest share one is answered by the quest helpers, the ready check
// one by the host's session capture (host/TbReadyCheck.h; engine builds only, so the include and the branch carry the
// same guard the header does).
template <class TriggerType>
inline void PollPacketEventCompat(Player* bot, std::string const& name, TriggerType& trigger)
{
    if (name == "quest share")
    {
        PollQuestShareCompat(bot, trigger);
        return;
    }
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    if (name == "ready check")
    {
        tbhost::readycheck::Poll(bot, trigger);
        return;
    }
    if (name == "master use item")
    {
        tbhost::mimic::Poll(bot, trigger);
        return;
    }
    // The failed buy / equip the session copied for this bot, one trigger per row.
    if (tbhost::feedback::PollFor(name.c_str()) != tbhost::feedback::FailurePoll::None)
    {
        tbhost::feedback::Poll(bot, name, trigger);
        return;
    }
#endif
    tbhost::loot::PollPacketEvent(bot, name, trigger);
}

inline bool RollVoteCompat(Player* bot, Group* /*group*/, ObjectGuid const& ownerGuid, uint32 slot, BotRollVote vote)
{
    return tbhost::loot::CastRollVote(bot, ownerGuid, slot, vote);
}

inline bool LootBagFloorCompat(Player* bot, uint32 itemId, uint32 count)
{
    return tbhost::loot::BagFloor(bot, itemId, count);
}

inline LootItem* LootItemOfSlotCompat(Loot* loot, uint32 slot, Player* /*bot*/)
{
    return tbhost::loot::ItemOfSlot(loot, slot);
}

inline LootItem* LootItemAtIndexCompat(Loot* loot, uint32 slot)
{
    return tbhost::loot::ItemAtIndex(loot, slot);
}

inline bool LootItemAllowedForCompat(LootItem const* item, Player const* member, Creature* /*lootTarget*/, Loot const* loot)
{
    return tbhost::loot::ItemAllowedFor(item, member, loot);
}

inline bool MemberInLootRangeCompat(Player* member, Creature* target)
{
    return tbhost::loot::MemberInLootRange(member, target);
}

// ForeverCore keeps the roll's end time private: 0, which the caller reads as "the window already resolved: vote now".
inline uint32 GroupLootTimerCompat(Creature* /*creature*/) { return 0; }

inline void RandomRollCompat(Player* bot, int32 minimum, int32 maximum)
{
    tbhost::loot::RandomRoll(bot, minimum, maximum);
}

// ForeverCore has no random property (the id reads 0), so nothing is added to the summary.
template <class Summary>
inline void AddRandomPropertyStatsCompat(Summary& /*summary*/, int32 /*randomPropertyId*/) {}

// ===============================================================================================================
// ITEM USAGE (ItemUsageValue.cpp) — the readers of the core's stores this code still names
// ===============================================================================================================
// `Item* item = sAuctionMgr->GetAItem(...)` when itemGuidLow is set, or the populated itemCount.
inline uint32 AuctionItemCountCompat(AuctionEntry const& auction)
{
    if (auction.itemCount)
        return auction.itemCount;
    if (auction.itemGuidLow)
        if (Item* item = sAuctionMgr->GetAItem(ObjectGuid::Create<HighGuid::Item>(auction.itemGuidLow)))
            return item->GetCount();
    return 0;
}

// Is the quest in the bot's log still incomplete.
inline bool QuestIncompleteCompat(Player* player, Quest const* quest) { return player->GetQuestStatus(quest->GetQuestId()) == QUEST_STATUS_INCOMPLETE; }

// The items a quest hands out at its start (ForeverCore keeps one: GetSrcItemId / GetSrcItemCount).
constexpr int QuestSourceSlotsCompat = 4;
inline bool QuestSourceItemCompat(Quest const* quest, int index, uint32& itemId, uint32& count)
{
    if (index != 0 || !quest->GetSrcItemId())
        return false;
    itemId = quest->GetSrcItemId();
    count = quest->GetSrcItemCount();
    return true;
}

// DB2 field names of the skill line stores.
inline uint32 SkillLineIdCompat(SkillLineEntry const* line) { return line->ID; }
inline int32 SkillLineCategoryCompat(SkillLineEntry const* line) { return line->CategoryID; }
inline uint32 SkillLineAbilitySkillCompat(SkillLineAbilityEntry const* ability) { return ability->SkillLine; }
inline uint32 SkillLineAbilitySpellCompat(SkillLineAbilityEntry const* ability) { return uint32(ability->Spell); }

// The equipped ammo: this client has no ammo slot, so 0.
inline uint32 PlayerAmmoIdCompat(Player* /*player*/) { return 0; }

// The legacy vendor queries name a 1.12 table that does not exist here: true = the caller keeps its lists empty.
inline bool VendorItemListsUnportedCompat() { return true; }
