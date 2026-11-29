#include "playerbot/playerbot.h"
#include "AcceptQuestAction.h"
#include "playerbot/policy/pull/PullRegenPolicy.h"
#include "playerbot/policy/quest/QuestLogPolicy.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "../../../runtime/HireLifecycle.h"
#include "../../../runtime/policy/hire/HireQuestPolicy.h"
#include "../../../../runtime/AltBotService.h"
#include "../../../../runtime/AltBotPolicy.h"
#include "host/TbAltBotHelpers.h"
#include "host/TbQuestHelpers.h"
#include "host/text/TbBotTexts.h"
#include "host/text/TbBotTextsPure.h"
#include "TbBotSession.h"
using namespace ai;

// The offer that left this bot with a pending share: only the game's automatic party offer is taken with no quest giver. A hand
// share gets the manual path even when the quest is marked to push itself to the party on accept, because the core wrote the same
// pending record for both and only the packet the session saw tells them apart.
static tbhost::quest::ShareOffer QuestShareOfferOf(Player* bot, uint32 questId)
{
    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot ? bot->GetSession() : nullptr);
    // Bound to the core's pending share (its quest AND its sharer) and consumed here, so a stale record of an earlier offer
    // of the same quest, or one from another sharer, can never classify this one.
    if (session && bot->GetSharedQuestID() == questId &&
        session->TakeQuestShareOffer(questId, bot->GetPlayerSharingQuest()) == SMSG_QUEST_CONFIRM_ACCEPT)
        return tbhost::quest::ShareOffer::PartyConfirm;
    return tbhost::quest::ShareOffer::Manual;
}

static bool IsFixedRewardUpgrade(AiObjectContext* context, Quest const* quest)
{
    for (uint8 i = 0; i < quest->GetRewItemsCount(); ++i)
    {
        ItemUsage usage = AI_VALUE2_LAZY(ItemUsage, "item usage", (quest)->RewardItemId[i]);
        if (usage == ItemUsage::ITEM_USAGE_EQUIP || usage == ItemUsage::ITEM_USAGE_BAD_EQUIP)
            return true;
    }
    return false;
}

//The quest-log policy this action applies before it takes a quest. Exposed so
//the idle nearby-service rule can ask a giver the same question instead of
//walking to one whose only quest is blocked here (leave-the-valley quest
//level below 10, banned and war-effort turn-ins, the hardcore challenge,
//the Tortoise rogue quests, grey quests with a useless reward) - one
//policy, so the two cannot drift.
bool AcceptAllQuestsAction::WouldAcceptQuest(PlayerbotAI* ai, Player* bot, Quest const* quest, WorldObject* questGiver)
{
    AiObjectContext* context = ai->GetAiObjectContext();

    // Leave-the-valley hand-ins (end-of-start-zone deliveries) are not
    // taken early: their taker sits in the next town while the bot is
    // level 1-2, and the trip out dies on the way. A pool bot below 10
    // only takes a quest rated at most one above its own level (same +1
    // as the grind order cap, QuestTakerTripFits); the trip is offered
    // again once the bot reaches the quest's level. QuestLevel 0 is
    // scaling content, never blocked; owned/hired bots follow the player.
    // Donor mod-playerbots IsQuestCapableDoing (NewRpgBaseAction.cpp:573)
    // refuses +3 at any level; the pool uses +1 below 10.
    if (!ai::QuestTakerTripFits((int)(quest)->GetClassicQuestLevel(), false, bot->GetLevel(),
        sRandomBotFacade.IsFreeBot(bot) && !ai->HasRealPlayerMaster()))
        return false;

    // Solo-capability gate (RPG-A2): a masterless random bot refuses at
    // accept the over-level / elite / group quests the log triage would
    // later drop, so nearby givers and travel cannot pick up a quest the
    // log pass deletes. Grouped-and-able bots (can fight boss) keep them;
    // owned/hired bots follow the player. Donor mod-playerbots
    // IsQuestCapableDoing, same +3 / type / suggested numbers.
    if (!tbhost::quest::IsVanillaEligible(quest))
        return false;

    if (sRandomBotFacade.IsFreeBot(bot) && !ai->HasRealPlayerMaster() &&
        !ai::QuestAcceptSoloCapable((int)(quest)->GetClassicQuestLevel(), bot->GetLevel(),
            (quest ? (quest)->GetQuestInfoID() : 0u), quest->GetSuggestedPlayers(),
            AI_VALUE(bool, "can fight boss")))
        return false;

    // Accept/drop churn: banned quests (CLUCK!, inactive templates) never,
    // war-effort item turn-ins never for upkeep bots (same predicate the
    // clean action drops with, so accept and drop cannot drift).
    {
        bool hasItemObjective = tbhost::quest::HasItemObjective(quest);
        bool upkeepBot = sPlayerbotAIConfig.botQuestLogUpkeep &&
            !ai->HasActivePlayerMaster() && sRandomBotFacade.IsRandomBot(bot);
        if (ai::ShouldRefuseQuestAtAccept(quest->GetQuestId(), !(quest != nullptr),
            quest->GetZoneOrSort(), hasItemObjective, upkeepBot))
            return false;
    }

    // Challenge quests (Hardcore mode, etc.) - must never be taken by bots.
    if (quest->GetQuestId() == 80388)
        return false;

    if (questGiver && (questGiver->GetEntry() == 81030 || questGiver->GetEntry() == 62609))
        return false;

    // A hired companion never takes a quest from a <Mercenary Hire>
    // recruiter, even on an explicit order. Pool bots and owned alts are
    // untouched.
    if (questGiver && TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID()) &&
        TortoiseBots::IsHireQuestRecruiterEntry(questGiver->GetEntry()))
        return false;

    // Tortoise-wow rogue-only quests with excessive walking and poor reward.
    static const std::unordered_set<uint32> tortoiseOnlyBlacklist = {
        50000, // Professor Malkovich
        50003, // Professor Papucho
    };
    if (tortoiseOnlyBlacklist.count(quest->GetQuestId()))
        return false;

    // Quest-log upkeep for masterless random bots (donor IsQuestWorthDoing
    // idea, own code): skip grey quests unless the reward is worth it. Grey
    // here is quest level + low-level-hide-diff < bot level; the need-reward
    // check below is the same "need quest reward" value the travel layer
    // consults before fetching grey givers (QuestValues.cpp, TravelMgr.cpp),
    // extended to fixed RewItemId upgrades as well as choice rewards.
    if (sPlayerbotAIConfig.botQuestLogUpkeep &&
        !ai->HasActivePlayerMaster() &&
        (sRandomBotFacade.IsRandomBot(bot) ||
            TortoiseBots::AltBotService::Instance().IsAutonomous(bot->GetGUID())) &&
        !(quest ? (quest)->GetAllowableClasses() : 0u) &&
        (quest)->GetClassicQuestLevel() > 0 &&
        bot->GetLevel() > tbhost::quest::LevelForPlayer(bot, quest) + (uint32)int32(sWorld->getIntConfig(CONFIG_QUEST_LOW_LEVEL_HIDE_DIFF)) + 1)
    {
        if (!AI_VALUE2(bool, "need quest reward", (int32)quest->GetQuestId()) && !IsFixedRewardUpgrade(context, quest))
            return false;
    }

    // Issue #872: an autonomous alt keeps free quest-log slots for the player
    // (10). Count the log the same way FreeQuestLogSlotValue does.
    if (TortoiseBots::AltBotService::Instance().IsAutonomous(bot->GetGUID()))
    {
        uint32 held = 0;
        for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
            if (((bot) && (slot) < MAX_QUEST_LOG_SIZE ? (bot)->GetQuestSlotQuestId(slot) : 0))
                ++held;
        if (!TortoiseBots::AltBotMayAcceptQuest(held))
            return false;
    }

    return true;
}

//Any quest in this giver's menu that WouldAcceptQuest() accepts and the bot can
//pick up right now. The idle nearby-service rule walks to a giver only when this
//is true, so it cannot park itself at a giver whose quests are all blocked.
bool AcceptAllQuestsAction::OffersAcceptableQuest(PlayerbotAI* ai, Player* bot, WorldObject* questGiver)
{
    if (!questGiver)
        return false;

    bot->PrepareQuestMenu(questGiver->GetGUID());
    QuestMenu& menu = bot->PlayerTalkClass->GetQuestMenu();

    for (uint32 i = 0; i < (menu).GetMenuItemCount(); ++i)
    {
        QuestMenuItem const& item = menu.GetItem(i);

        if (!((item).QuestIcon == 2)) //Only what the bot could take now.
            continue;

        Quest const* quest = sObjectMgr->GetQuestTemplate((item).QuestId);

        if (quest && WouldAcceptQuest(ai, bot, quest, questGiver))
            return true;
    }

    return false;
}

bool AcceptAllQuestsAction::ProcessQuest(Player* requester, Quest const* quest, WorldObject* questGiver)
{
    if (!WouldAcceptQuest(ai, bot, quest, questGiver))
        return false;

    if (AcceptQuest(requester, quest, questGiver->GetGUID()))
    {
        if (sPlayerbotAIConfig.globalSoundEffects)
            bot->PlayDistanceSound(620);
        return true;
    }

    return false;
}

bool AcceptQuestAction::Execute(Event& event)
{
    if (!TortoiseBots::HireMayDoQuests(TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID())))
        return false;

    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester)
        return false;

    Player *bot = ai->GetBot();
    ObjectGuid guid;
    uint32 quest = 0;

    std::string text = event.GetParam();
    PlayerbotChatHandler ch(requester);
    quest = ch.extractQuestId(text);

    bool hasAccept = false;

    if (event.GetPacket().empty())
    {
        std::list<ObjectGuid> npcs = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
        for (std::list<ObjectGuid>::iterator i = npcs.begin(); i != npcs.end(); i++)
        {
            Unit* unit = ai->GetUnit(*i);
            if (unit && quest && ((unit) && (unit)->hasQuest(quest)))
            {
                guid = unit->GetGUID();
                break;
            }
            if (unit && text == "*" && bot->GetDistance(unit) <= INTERACTION_DISTANCE)
                hasAccept |= QuestAction::ProcessQuests(unit);
        }
        std::list<ObjectGuid> gos = AI_VALUE(std::list<ObjectGuid>, "nearest game objects no los");
        for (std::list<ObjectGuid>::iterator i = gos.begin(); i != gos.end(); i++)
        {
            GameObject* go = ai->GetGameObject(*i);
            if (go && quest && ((go) && (go)->hasQuest(quest)))
            {
                guid = go->GetGUID();
                break;
            }
            if (go && text == "*" && bot->GetDistance(go) <= INTERACTION_DISTANCE)
                hasAccept |= QuestAction::ProcessQuests(go);
        }
        if (text == "*")
            return hasAccept;
    }
    else
    {
        WorldPacket& p = event.GetPacket();
        p.rpos(0);
        p >> guid >> quest;
    }

    if (!quest || guid.IsEmpty() || quest == 80388)
        return false;

    Quest const* qInfo = sObjectMgr->GetQuestTemplate(quest);
    if (!qInfo)
        return false;

    // Raw-id path (master packet, explicit quest link): no menu walk ran
    // WouldAcceptQuest, so the banned-quest filter runs here too.
    if (ai::IsBannedQuest(quest, !(qInfo != nullptr)) || !tbhost::quest::IsVanillaEligible(qInfo))
        return false;

    hasAccept |= AcceptQuest(requester, qInfo, guid);

    if (hasAccept)
        sPlayerbotAIConfig.logEvent(ai, "AcceptQuestAction", (qInfo)->GetLogTitle(), std::to_string(qInfo->GetQuestId()));

    return hasAccept;
}

bool AcceptQuestShareAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    Player* bot = ai->GetBot();
    if (!ai->IsSafe(requester))
        requester = bot;

    WorldPacket& p = event.GetPacket();
    if (p.size() < sizeof(uint32))
        return false;
    p.rpos(0);
    uint32 quest;
    p >> quest;
    Quest const* qInfo = sObjectMgr->GetQuestTemplate(quest);

    // Both offers arrive as packets a bot session drops, so the share poll answers them here; the offer kind the session
    // recorded says whether this is the game's automatic party acceptance (no giver) or a hand share (the sharer stays the
    // giver and is answered). Hire, banned and vanilla refusals stay inside the helper so a matching pending share is
    // cleared and the bot is not left busy for the next share.
    bool const policyAllows =
        TortoiseBots::HireMayDoQuests(TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID())) &&
        qInfo &&
        !ai::IsBannedQuest(quest, !(qInfo != nullptr)) &&
        tbhost::quest::IsVanillaEligible(qInfo);

    tbhost::quest::ShareConfirm const share =
        tbhost::quest::AcceptShareDirect(bot, requester, quest, qInfo, policyAllows, QuestShareOfferOf(bot, quest));
    if (share == tbhost::quest::ShareConfirm::NotPending || share == tbhost::quest::ShareConfirm::PolicyRefused)
        return false;
    if (share == tbhost::quest::ShareConfirm::Refused)
    {
        ai->TellError(requester, BOT_TEXT("quest_cant_take"));
        return false;
    }

    // Issue #872: remember quests the autonomous alt took itself.
    TortoiseBots::AltBotService::Instance().AddTakenQuest(bot, qInfo->GetQuestId());
    sPlayerbotAIConfig.logEvent(ai, "AcceptQuestShareAction", (qInfo)->GetLogTitle(), std::to_string(qInfo->GetQuestId()));
    ai->TellPlayer(requester, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,
        TortoiseBots::bottexts::QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled()));
    return true;
}

bool ConfirmQuestAction::Execute(Event& event)
{
    Player* bot = ai->GetBot();
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();

    WorldPacket& p = event.GetPacket();
    if (p.size() < sizeof(uint32))
        return false;
    p.rpos(0);
    uint32 quest;
    p >> quest;
    Quest const* qInfo = sObjectMgr->GetQuestTemplate(quest);

    // Party-confirm popup for PARTY_ACCEPT quests: check hire and banned-quest
    // policy, but let ConfirmPartyAccept match and consume a pending share
    // first so a refused popup does not leave the bot busy for future shares.
    bool const policyAllows =
        TortoiseBots::HireMayDoQuests(TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID())) &&
        qInfo &&
        !ai::IsBannedQuest(qInfo->GetQuestId(), !(qInfo != nullptr));

    tbhost::quest::ShareConfirm const confirm = tbhost::quest::ConfirmPartyAccept(bot, quest, qInfo, policyAllows);
    if (confirm == tbhost::quest::ShareConfirm::NotPending ||
        confirm == tbhost::quest::ShareConfirm::PolicyRefused)
        return false;
    if (confirm == tbhost::quest::ShareConfirm::Refused)
    {
        // can't take quest
        ai->TellError(requester, BOT_TEXT("quest_cant_take"));
        return false;
    }

    // Issue #872: remember quests the autonomous alt took itself.
    TortoiseBots::AltBotService::Instance().AddTakenQuest(bot, qInfo->GetQuestId());

    ai->TellPlayer(requester, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,
        TortoiseBots::bottexts::QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled()));
    return true;
}

bool QuestDetailsAction::Execute(Event& event)
{
    Player* bot = ai->GetBot();
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();

    WorldPacket& p = event.GetPacket();
    p.rpos(0);
    ObjectGuid guid;
    uint32 quest;
    p >> guid;
    p >> quest;
    Quest const* qInfo = sObjectMgr->GetQuestTemplate(quest);

    if (!qInfo)
        return false;

    // Gossip/quest-details path (single-entry menu auto-shows details):
    // banned quests are never taken here either.
    if (ai::IsBannedQuest(qInfo->GetQuestId(), !(qInfo != nullptr)))
        return false;

    quest = qInfo->GetQuestId();
    if (!bot->CanTakeQuest(qInfo, false))
    {
        // can't take quest
        ai->TellError(requester, BOT_TEXT("quest_cant_take"));
        return false;
    }

    if (bot->CanAddQuest(qInfo, false))
    {
        bot->AddQuest(qInfo, requester);
        // Issue #872: remember quests the autonomous alt took itself.
        TortoiseBots::AltBotService::Instance().AddTakenQuest(bot, quest);

        // The gossip/quest-details path is the one accept that used to be
        // invisible in bot_events.csv (the emote-time hello makes the core send
        // the details page for a single-entry quest menu). Log it under the same
        // name QuestAction::AcceptQuest uses so the quest ledger counts it.
        sPlayerbotAIConfig.logEvent(ai, "AcceptQuestAction", (qInfo)->GetLogTitle(), std::to_string(qInfo->GetQuestId()));

        if (bot->CanCompleteQuest(quest))
            bot->CompleteQuest(quest);

        if (qInfo->GetSrcSpell() > 0)
        {
            bot->CastSpell(bot, qInfo->GetSrcSpell(), true);
        }

        ai->TellPlayer(requester, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,
        TortoiseBots::bottexts::QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled()));
        return true;
    }

    return false;
}
