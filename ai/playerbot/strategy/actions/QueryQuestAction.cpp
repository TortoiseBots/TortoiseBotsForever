#include "playerbot/playerbot.h"
#include "QueryQuestAction.h"

using namespace ai;

bool QueryQuestAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::string text = event.GetParam();

    PlayerbotChatHandler ch(bot);
    uint32 questId = ch.extractQuestId(text);
    if (!questId)
    {
        for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        {
            uint32 logQuest = bot->GetQuestSlotQuestId(slot);

            Quest const* quest = sObjectMgr->GetQuestTemplate(logQuest);
            if (!quest)
                continue;

            if (text.find(quest->GetLogTitle()) != std::string::npos)
            {
                questId = quest->GetQuestId();
                break;
            }
        }
    }

    if (!questId)
    {
        ai->TellPlayer(requester, "Give me a quest id or a quest from my log");
        return false;
    }

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        if (questId != bot->GetQuestSlotQuestId(slot))
            continue;

        Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
        if (!quest)
            continue;

        std::ostringstream out;
        out << "--- " << chat->formatQuest(quest) << " ";
        if (bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE)
        {
            out << "|c0000FF00completed|r ---";
            ai->TellPlayer(requester, out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }
        else
        {
            out << "|c00FF0000not completed|r ---";
            ai->TellPlayer(requester, out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            TellObjectives(requester, questId);
        }

        return true;
    }

    ai->TellPlayer(requester, "That quest is not in my log");
    return false;
}

void QueryQuestAction::TellObjectives(Player* requester, uint32 questId)
{
    Quest const* questTemplate = sObjectMgr->GetQuestTemplate(questId);
    if (!questTemplate)
        return;

    for (QuestObjective const& objective : questTemplate->GetObjectives())
    {
        if (objective.Amount <= 0)
            continue;

        std::string name = objective.Description;
        if (name.empty())
        {
            if (objective.Type == QUEST_OBJECTIVE_ITEM)
            {
                if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(uint32(std::max(0, objective.ObjectID))))
                    name = chat->formatItem(proto);
            }
            else if (objective.Type == QUEST_OBJECTIVE_MONSTER)
            {
                if (CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(uint32(std::max(0, objective.ObjectID))))
                    name = info->Name;
            }
            else if (objective.Type == QUEST_OBJECTIVE_GAMEOBJECT)
            {
                if (GameObjectTemplate const* info = sObjectMgr->GetGameObjectTemplate(uint32(std::max(0, objective.ObjectID))))
                    name = info->name;
            }
        }

        if (name.empty())
            name = "objective " + std::to_string(objective.ID);

        int32 const available = std::max(0, bot->GetQuestObjectiveData(questId, objective.ID));
        TellObjective(requester, name, available, objective.Amount);
    }
}

void QueryQuestAction::TellObjective(Player* requester, const std::string& name, int available, int required)
{
    ai->TellPlayer(requester, chat->formatQuestObjective(name, available, required), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
}
