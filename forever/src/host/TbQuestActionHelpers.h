// ForeverCore side of the both-core quest helpers (W3: quests). The quest operations and the eligibility sets are the
// host's (host/TbQuestHelpers.h); the names below forward to them for the call sites that still use them.
#pragma once

#include "QuestPackets.h"

#include "host/TbQuestHelpers.h"

struct QuestTriageViewCompat
{
    struct Item { uint32 id = 0; uint32 count = 0; };
    bool inactive = false;
    bool hasItemObjective = false;
    bool deliver = false;
    uint32 level = 0;
    uint32 levelForPlayer = 0;
    uint32 type = 0;
    uint32 suggestedPlayers = 0;
    int32 rewardOrRequiredMoney = 0;
    std::vector<Item> items;
};

inline std::string QuestTitleCompat(Quest const* quest)
{
    return quest ? quest->GetLogTitle() : std::string();
}

inline void RemoveQuestFromLogCompat(Player* bot, uint32 questId)
{
    tbhost::quest::RemoveFromLog(bot, questId);
}

inline std::vector<std::pair<uint32, uint32>> QuestRequiredItemsCompat(Quest const* quest)
{
    return tbhost::quest::RequiredItems(quest);
}

inline bool QuestHasItemObjectiveCompat(Quest const* quest) { return tbhost::quest::HasItemObjective(quest); }
inline bool QuestIsDeliverCompat(Quest const* quest) { return tbhost::quest::HasDeliverObjective(quest); }

inline bool QuestHasRequiredDeliverItemsCompat(Player* bot, Quest const* quest)
{
    return tbhost::quest::HasRequiredDeliverItems(bot, quest);
}

inline bool QuestHasObjectiveProgressCompat(Player* bot, Quest const* quest)
{
    return tbhost::quest::HasObjectiveProgress(bot, quest);
}

// ForeverCore's classic quests carry no required-target table, so no entry is added (the source-item step finds no
// destination - LESS).
inline std::vector<int32> QuestRequiredTargetEntriesCompat(uint32 /*itemId*/)
{
    return {};
}

inline int32 QuestRewOrReqMoneyCompat(Quest const* quest) { return tbhost::quest::RewardOrRequiredMoney(quest); }
inline bool QuestIsActiveCompat(Quest const* quest) { return quest != nullptr; }
inline uint32 QuestTypeCompat(Quest const* quest) { return quest ? quest->GetQuestInfoID() : 0u; }
inline bool QuestIsAutoCompleteCompat(Quest const* quest) { return quest && quest->IsTurnIn(); }
inline uint32 QuestAllowableClassesCompat(Quest const* quest) { return quest ? quest->GetAllowableClasses() : 0u; }
inline uint32 QuestLevelForPlayerCompat(Player const* bot, Quest const* quest) { return tbhost::quest::LevelForPlayer(bot, quest); }

inline QuestTriageViewCompat QuestTriageViewOfCompat(Player* bot, Quest const* quest)
{
    QuestTriageViewCompat view;
    if (!quest)
        return view;
    view.inactive = false;
    view.hasItemObjective = QuestHasItemObjectiveCompat(quest);
    view.deliver = QuestIsDeliverCompat(quest);
    int32 const level = quest->GetClassicQuestLevel();
    view.level = level > 0 ? uint32(level) : 0u;
    view.levelForPlayer = bot ? QuestLevelForPlayerCompat(bot, quest) : view.level;
    view.type = quest->GetQuestInfoID();
    view.suggestedPlayers = quest->GetSuggestedPlayers();
    view.rewardOrRequiredMoney = QuestRewOrReqMoneyCompat(quest);
    for (auto const& item : QuestRequiredItemsCompat(quest))
        view.items.push_back({ item.first, item.second });
    return view;
}

inline uint32 QuestMenuCountCompat(QuestMenu const& menu) { return menu.GetMenuItemCount(); }
inline uint32 QuestMenuItemIdCompat(QuestMenuItem const& item) { return item.QuestId; }
inline uint8 QuestMenuItemIconCompat(QuestMenuItem const& item) { return item.QuestIcon; }
inline bool QuestMenuItemIsAvailableCompat(QuestMenuItem const& item) { return item.QuestIcon == 2; }

inline bool ObjectHasQuestCompat(WorldObject const* obj, uint32 questId)
{
    return obj && obj->hasQuest(questId);
}

inline bool QuestIsAcceptedStatusCompat(QuestStatus status) { return status != QUEST_STATUS_NONE; }
inline bool QuestIsAvailableStatusCompat(QuestStatus status) { return status == QUEST_STATUS_NONE; }

// Was the quest ever handed in: ForeverCore writes the rewarded list and drops the row from the log.
inline bool QuestEverRewardedCompat(Player* bot, uint32 questId) { return bot && bot->IsQuestRewarded(questId); }

// The reward of a quest ForeverCore still keeps in the log is always pending: the core drops the row when it is paid out.
inline bool QuestRewardPendingCompat(Player* bot, uint32 questId) { return bot && bot->IsActiveQuest(questId); }

inline uint8 QuestLogCapacityCompat() { return tbhost::quest::LogCapacity(); }

inline bool AcceptQuestDirectCompat(Player* bot, Quest const* quest, WorldObject* giver)
{
    return tbhost::quest::AcceptDirect(bot, quest, giver);
}

inline bool CanRewardQuestCompat(Player* bot, Quest const* quest, bool msg)
{
    return tbhost::quest::CanReward(bot, quest, msg);
}

inline bool CanRewardQuestChoiceCompat(Player* bot, Quest const* quest, uint32 rewardIndex, bool msg)
{
    return tbhost::quest::CanRewardWithChoice(bot, quest, rewardIndex, msg);
}

inline void RewardQuestDirectCompat(Player* bot, Quest const* quest, uint32 rewardIndex, WorldObject* questGiver, bool announce)
{
    tbhost::quest::RewardDirect(bot, quest, rewardIndex, questGiver, announce);
}

inline void PushQuestToPartyCompat(Player* bot, uint32 questId)
{
    tbhost::quest::PushToParty(bot, questId);
}

// Visits the quest ids a creature (positive entry) or a game object (negative entry) gives or takes.
template <class Fn>
inline void ForEachQuestRelationCompat(int32 entry, bool starter, Fn const& fn)
{
    tbhost::quest::ForEachRelation(entry, starter, fn);
}

using QuestEligibilitySets = tbhost::quest::EligibilitySets;

inline QuestEligibilitySets& QuestEligibilitySetsCompat()
{
    return tbhost::quest::Eligibility();
}

inline void RebuildQuestEligibilityCompat()
{
    tbhost::quest::RebuildEligibility();
}

inline void ClearQuestEligibilityCompat()
{
    tbhost::quest::ClearEligibility();
}

inline bool QuestIsVanillaEligibleCompat(Quest const* quest)
{
    return tbhost::quest::IsVanillaEligible(quest);
}

inline std::string GameObjectNameCompat(GameObjectTemplate const* info) { return info ? info->name : std::string(); }

inline bool PlayerSharingQuestCompat(Player* player)
{
    return player && !player->GetPlayerSharingQuest().IsEmpty();
}

inline Object* QuestGiverObjectCompat(Player* bot, ObjectGuid giverGuid)
{
    return bot ? ObjectAccessor::GetWorldObject(*bot, giverGuid) : nullptr;
}

inline bool AcceptQuestByGiverCompat(Player* bot, Quest const* quest, ObjectGuid giverGuid)
{
    return tbhost::quest::AcceptByGiver(bot, quest, giverGuid);
}

// ForeverCore does not sync a quest with the player who accepted it (that also stops quest-item looting).
inline bool SyncQuestWithPlayerAllowedCompat() { return false; }

template <class TriggerType>
inline void PollQuestShareCompat(Player* bot, TriggerType& trigger)
{
    if (!bot || !bot->IsInWorld())
        return;
    if (bot->GetPlayerSharingQuest().IsEmpty() || bot->GetSharedQuestID() == 0)
        return;
    // A pending share dies with the party relation that allowed it. Clear it
    // before the action sees it, even when the bot's quest strategy is off;
    // otherwise a later enable would answer a share from a player who has
    // already left, disbanded, been kicked or logged out.
    ObjectGuid const sharerGuid = bot->GetPlayerSharingQuest();
    Player* const sharer = ObjectAccessor::FindPlayer(sharerGuid);
    if (!sharer || !bot->IsInSameRaidWith(sharer))
    {
        bot->ClearQuestSharingInfo();
        return;
    }
    WorldPacket event;
    event << uint32(bot->GetSharedQuestID());
    trigger.ExternalEvent(event, nullptr);
}

inline tbhost::quest::ShareConfirm AcceptQuestShareDirectCompat(Player* bot, Player* requester, uint32 questId, Quest const* qInfo,
                                                               bool allowAccept = true)
{
    return tbhost::quest::AcceptShareDirect(bot, requester, questId, qInfo, allowAccept);
}
