#include "host/TbHostGuild.h"
#include "host/TbCharStore.h"
#include "host/TbHostGuildOrderAccess.h"
#include "host/TbHostGuildPure.h"
#include "host/TbHostGuildRequestPure.h"
#include "host/pool/TbPoolRegistry.h"
#include "runtime/GuildOrderBankPolicy.h"

#include "AccountMgr.h"
#include "CellImpl.h"
#include "CharacterCache.h"
#include "DatabaseEnv.h"
#include "Creature.h"
#include "GameObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "GuildPackets.h"
#include "Item.h"
#include "Log.h"
#include "Mail.h"
#include "MailPackets.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "PetitionMgr.h"
#include "PetitionPackets.h"
#include "Player.h"
#include "SocialMgr.h"
#include "StringConvert.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "playerbot/policy/town/TownErrandPolicy.h"
#include "playerbot/policy/world/PoolRegistryPolicy.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <list>
#include <unordered_map>

namespace tbhost
{
namespace guild
{

namespace
{
bool SetFail(std::string* out, char const* reason)
{
    if (out)
        *out = reason;
    return false;
}

tbhost::guildjoin::PoolAccountCache& PoolVerdicts()
{
    static tbhost::guildjoin::PoolAccountCache verdicts;
    return verdicts;
}

std::uint64_t NowMs()
{
    return std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
} // namespace

uint32_t RequiredPetitionSigns()
{
    return sWorld->getIntConfig(CONFIG_MIN_PETITION_SIGNS);
}

bool BuyPetition(Player* bot, ObjectGuid const& petitionerNpcGuid, std::string const& guildName, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (bot->GetGuildId() != 0)
        return SetFail(failReason, "already-in-guild");
    if (guildName.empty())
        return SetFail(failReason, "empty-name");
    if (!bot->GetNPCIfCanInteractWith(petitionerNpcGuid, UNIT_NPC_FLAG_PETITIONER, UNIT_NPC_FLAG_2_NONE))
        return SetFail(failReason, "cannot-interact-petitioner");

    WorldPackets::Petition::PetitionBuy packet{ WorldPacket(CMSG_PETITION_BUY) };
    packet.Unit = petitionerNpcGuid;
    packet.Title = guildName;
    packet.Muid = 0;
    bot->GetSession()->HandlePetitionBuy(packet);

    if (!sPetitionMgr->GetPetitionByOwner(bot->GetGUID()))
        return SetFail(failReason, "core-refused");

    TC_LOG_INFO("tortoisebots", "[W9] petition-buy bot={} name={}", bot->GetName(), guildName);
    return true;
}

bool SignPetition(Player* signer, ObjectGuid const& petitionItemGuid, std::string* failReason)
{
    if (!signer || !signer->GetSession() || !signer->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (signer->GetGuildId() != 0)
        return SetFail(failReason, "already-in-guild");

    Petition const* before = sPetitionMgr->GetPetition(petitionItemGuid);
    if (!before)
        return SetFail(failReason, "petition-not-found");
    size_t const signsBefore = before->Signatures.size();

    WorldPackets::Petition::SignPetition packet{ WorldPacket(CMSG_SIGN_PETITION) };
    packet.PetitionGUID = petitionItemGuid;
    packet.Choice = 0;
    signer->GetSession()->HandleSignPetition(packet);

    Petition const* after = sPetitionMgr->GetPetition(petitionItemGuid);
    if (!after || after->Signatures.size() <= signsBefore)
        return SetFail(failReason, "core-refused");

    TC_LOG_INFO("tortoisebots", "[W9] petition-sign bot={} signs={}", signer->GetName(), uint32_t(after->Signatures.size()));
    return true;
}

bool TurnInPetition(Player* bot, ObjectGuid const& petitionItemGuid, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (bot->GetGuildId() != 0)
        return SetFail(failReason, "already-in-guild");
    if (!bot->GetItemByGuid(petitionItemGuid))
        return SetFail(failReason, "charter-not-in-bags");

    WorldPackets::Petition::TurnInPetition packet{ WorldPacket(CMSG_TURN_IN_PETITION) };
    packet.Item = petitionItemGuid;
    bot->GetSession()->HandleTurnInPetition(packet);

    if (bot->GetGuildId() == 0)
        return SetFail(failReason, "core-refused");

    TC_LOG_INFO("tortoisebots", "[W9] guild-created bot={} guild={}", bot->GetName(), bot->GetGuildId());
    return true;
}

uint64_t GetGuildId(Player const* player)
{
    return player ? player->GetGuildId() : 0;
}

ObjectGuid GetLeaderGuid(uint64_t guildId)
{
    Guild const* guild = guildId ? sGuildMgr->GetGuildById(guildId) : nullptr;
    return guild ? guild->GetLeaderGUID() : ObjectGuid::Empty;
}

bool GetMemberRankId(uint64_t guildId, ObjectGuid const& memberGuid, uint8_t& outRankId)
{
    Guild const* guild = guildId ? sGuildMgr->GetGuildById(guildId) : nullptr;
    if (!guild)
        return false;
    Guild::Member const* member = guild->GetMember(memberGuid);
    if (!member)
        return false;
    outRankId = static_cast<uint8_t>(member->GetRankId());
    return true;
}

bool HasAnyRankRight(uint64_t guildId, ObjectGuid const& memberGuid, uint32_t rights)
{
    Guild const* guild = guildId ? sGuildMgr->GetGuildById(guildId) : nullptr;
    if (!guild)
        return false;
    Guild::Member const* member = guild->GetMember(memberGuid);
    if (!member)
        return false;
    return guild->HasAnyRankRight(member->GetRankId(), static_cast<GuildRankRights>(rights));
}

bool CanEditOfficerNotes(uint64_t guildId, ObjectGuid const& memberGuid)
{
    return HasAnyRankRight(guildId, memberGuid, GR_RIGHT_EOFFNOTE);
}

bool IsMemberOnline(uint64_t guildId, ObjectGuid const& memberGuid)
{
    Guild const* guild = guildId ? sGuildMgr->GetGuildById(guildId) : nullptr;
    if (!guild)
        return false;
    Guild::Member const* member = guild->GetMember(memberGuid);
    return member && member->IsOnline();
}

// The account test of host/TbHostThievery.cpp without its manager shortcut: the leader's ACCOUNT is the pool's, so an
// owned alt leading a player's guild is not a pool character and its guild is not bot-run (TBF #30).
PoolOwnership ClassifyPoolOwnership(ObjectGuid const& guid)
{
    if (guid.IsEmpty())
        return PoolOwnership::Unknown;
    uint32_t const accountId = sCharacterCache->GetCharacterAccountIdByGuid(guid);
    if (!accountId)
        return PoolOwnership::Unknown;
    if (TortoiseBots::pool::AccountRegistered(accountId))
        return PoolOwnership::Pool;
    bool cached = false;
    if (PoolVerdicts().Find(accountId, cached))
        return cached ? PoolOwnership::Pool : PoolOwnership::Player;
    std::uint64_t const nowMs = NowMs();
    if (PoolVerdicts().FailureKnown(accountId, nowMs))
        return PoolOwnership::Unknown;  // a recent failure is not a verdict either; asked again when its window ends
    std::string accountName;
    if (!AccountMgr::GetName(accountId, accountName))
    {
        PoolVerdicts().StoreFailure(accountId, nowMs);
        return PoolOwnership::Unknown;  // a failed lookup is not a verdict; the next caller retries it
    }
    bool const pool = TortoiseBots::world::IsPoolAccountName(accountName);
    PoolVerdicts().Store(accountId, pool);
    return pool ? PoolOwnership::Pool : PoolOwnership::Player;
}

bool IsPoolCharacter(ObjectGuid const& guid)
{
    return ClassifyPoolOwnership(guid) == PoolOwnership::Pool;
}

InviteOutcome InviteByName(Player* inviter, std::string const& targetName, std::string* failReason)
{
    auto const fail = [failReason](InviteOutcome outcome)
    {
        if (failReason)
            *failReason = InviteOutcomeCode(outcome);
        return outcome;
    };

    if (!inviter || !inviter->GetSession() || !inviter->IsInWorld())
        return fail(InviteOutcome::NotInWorld);
    if (inviter->GetGuildId() == 0)
        return fail(InviteOutcome::NotInGuild);
    std::string name = targetName;
    if (!normalizePlayerName(name))
        return fail(InviteOutcome::EmptyTarget);

    // Guild::HandleInviteMember answers the inviter for each of these and sends nothing at all for an ignore, so the
    // seam checks the same conditions in the same order and returns which one would have fired.
    Player* invitee = ObjectAccessor::FindPlayerByName(name);
    InvitePrecheckFacts precheck;
    precheck.targetFound = invitee != nullptr;
    if (invitee)
    {
        precheck.targetIgnoring = invitee->GetSocial()->HasIgnore(inviter->GetGUID(), inviter->GetSession()->GetAccountGUID());
        precheck.sameTeam = invitee->GetTeam() == inviter->GetTeam();
        precheck.twoSideGuilds = sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GUILD);
        precheck.targetInGuild = invitee->GetGuildId() != 0;
        precheck.targetInvited = invitee->GetGuildIdInvited() != 0;
        precheck.inviterHasRight = HasAnyRankRight(inviter->GetGuildId(), inviter->GetGUID(), GR_RIGHT_INVITE);
    }
    InviteOutcome const precheckOutcome = ClassifyInvitePrecheck(precheck);
    if (precheckOutcome != InviteOutcome::Ok)
        return fail(precheckOutcome);

    WorldPackets::Guild::GuildInviteByName packet{ WorldPacket(CMSG_GUILD_INVITE_BY_NAME) };
    packet.Name = name;
    inviter->GetSession()->HandleGuildInviteByName(packet);

    if (invitee->GetGuildIdInvited() != inviter->GetGuildId())
        return fail(InviteOutcome::CoreRefused);
    return InviteOutcome::Ok;
}

bool AcceptInvite(Player* invitee, uint64_t guildId, std::string* failReason)
{
    if (!invitee || !invitee->GetSession() || !invitee->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (invitee->GetGuildId() != 0)
        return SetFail(failReason, "already-in-guild");
    if (!guildId)
        return SetFail(failReason, "no-guild-id");

    WorldPackets::Guild::AcceptGuildInvite packet{ WorldPacket(CMSG_ACCEPT_GUILD_INVITE) };
    packet.GuildGuid = ObjectGuid::Create<HighGuid::Guild>(guildId);
    invitee->GetSession()->HandleGuildAcceptInvite(packet);

    if (invitee->GetGuildId() != guildId)
        return SetFail(failReason, "core-refused");

    guild_order_access::ApplyBotRankOnJoin(invitee, static_cast<uint32_t>(guildId));
    TC_LOG_INFO("tortoisebots", "[W9] guild-join bot={} guild={}", invitee->GetName(), guildId);
    return true;
}

bool DeclineInvite(Player* invitee, std::string* failReason)
{
    if (!invitee || !invitee->GetSession() || !invitee->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (invitee->GetGuildId() != 0)
        return SetFail(failReason, "already-in-guild");
    if (!invitee->GetGuildIdInvited())
        return SetFail(failReason, "no-invite");

    WorldPackets::Guild::GuildDeclineInvitation packet{ WorldPacket(CMSG_GUILD_DECLINE_INVITATION) };
    invitee->GetSession()->HandleGuildDeclineInvitation(packet);

    if (invitee->GetGuildIdInvited() != 0)
        return SetFail(failReason, "core-refused");
    return true;
}

bool SetMemberRank(Player* setter, ObjectGuid const& targetGuid, uint8_t rankOrder, std::string* failReason)
{
    if (!setter || !setter->GetSession() || !setter->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (setter->GetGuildId() == 0)
        return SetFail(failReason, "not-in-guild");

    WorldPackets::Guild::GuildAssignMemberRank packet{ WorldPacket(CMSG_GUILD_ASSIGN_MEMBER_RANK) };
    packet.Member = targetGuid;
    packet.RankOrder = static_cast<int32>(rankOrder);
    setter->GetSession()->HandleGuildAssignRank(packet);
    return true;
}

bool LeaveGuild(Player* bot, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
        return SetFail(failReason, "not-in-world");
    uint64_t const guildId = bot->GetGuildId();
    if (!guildId)
        return SetFail(failReason, "not-in-guild");
    // A sole leader's leave disbands the guild, and the core's Disband runs itself a second time through
    // DeleteMember on an already freed Guild (worldserver crash).
    if (Guild const* guild = sGuildMgr->GetGuildById(guildId))
        if (guild->GetLeaderGUID() == bot->GetGUID() && guild->GetMembersCount() <= 1)
            return SetFail(failReason, "sole-leader");

    WorldPackets::Guild::GuildLeave packet{ WorldPacket(CMSG_GUILD_LEAVE) };
    bot->GetSession()->HandleGuildLeave(packet);

    if (bot->GetGuildId() == guildId)
        return SetFail(failReason, "core-refused");

    TC_LOG_INFO("tortoisebots", "[W9] guild-leave bot={} guild={}", bot->GetName(), guildId);
    return true;
}

bool PromoteMember(Player* actor, ObjectGuid const& targetGuid, std::string* failReason)
{
    if (!actor || !actor->GetSession() || !actor->IsInWorld())
        return SetFail(failReason, "not-in-world");
    uint64_t const guildId = actor->GetGuildId();
    if (!guildId)
        return SetFail(failReason, "not-in-guild");
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    if (!guild || !guild->GetMember(targetGuid))
        return SetFail(failReason, "not-a-member");
    if (!HasAnyRankRight(guildId, actor->GetGUID(), GR_RIGHT_PROMOTE))
        return SetFail(failReason, "no-rank-right");

    WorldPackets::Guild::GuildPromoteMember packet{ WorldPacket(CMSG_GUILD_PROMOTE_MEMBER) };
    packet.Promotee = targetGuid;
    actor->GetSession()->HandleGuildPromoteMember(packet);
    return true;
}

bool DemoteMember(Player* actor, ObjectGuid const& targetGuid, std::string* failReason)
{
    if (!actor || !actor->GetSession() || !actor->IsInWorld())
        return SetFail(failReason, "not-in-world");
    uint64_t const guildId = actor->GetGuildId();
    if (!guildId)
        return SetFail(failReason, "not-in-guild");
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    if (!guild || !guild->GetMember(targetGuid))
        return SetFail(failReason, "not-a-member");
    if (!HasAnyRankRight(guildId, actor->GetGUID(), GR_RIGHT_DEMOTE))
        return SetFail(failReason, "no-rank-right");

    WorldPackets::Guild::GuildDemoteMember packet{ WorldPacket(CMSG_GUILD_DEMOTE_MEMBER) };
    packet.Demotee = targetGuid;
    actor->GetSession()->HandleGuildDemoteMember(packet);
    return true;
}

bool RemoveMember(Player* actor, ObjectGuid const& targetGuid, std::string* failReason)
{
    if (!actor || !actor->GetSession() || !actor->IsInWorld())
        return SetFail(failReason, "not-in-world");
    uint64_t const guildId = actor->GetGuildId();
    if (!guildId)
        return SetFail(failReason, "not-in-guild");
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    if (!guild || !guild->GetMember(targetGuid))
        return SetFail(failReason, "not-a-member");
    if (!HasAnyRankRight(guildId, actor->GetGUID(), GR_RIGHT_REMOVE))
        return SetFail(failReason, "no-rank-right");

    WorldPackets::Guild::GuildOfficerRemoveMember packet{ WorldPacket(CMSG_GUILD_OFFICER_REMOVE_MEMBER) };
    packet.Removee = targetGuid;
    actor->GetSession()->HandleGuildOfficerRemoveMember(packet);
    return true;
}

bool SetLeader(Player* actor, std::string const& targetName, std::string* failReason)
{
    if (!actor || !actor->GetSession() || !actor->IsInWorld())
        return SetFail(failReason, "not-in-world");
    uint64_t const guildId = actor->GetGuildId();
    if (!guildId)
        return SetFail(failReason, "not-in-guild");
    std::string name = targetName;
    if (!normalizePlayerName(name))
        return SetFail(failReason, "empty-target");
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    if (!guild || guild->GetLeaderGUID() != actor->GetGUID())
        return SetFail(failReason, "not-leader");
    bool member = false;
    for (auto const& [guid, slot] : guild->GetMembers())
        if (slot.GetName() == name)
        {
            member = true;
            break;
        }
    if (!member)
        return SetFail(failReason, "not-a-member");

    WorldPackets::Guild::GuildSetGuildMaster packet{ WorldPacket(CMSG_GUILD_SET_GUILD_MASTER) };
    packet.NewMasterName = name;
    actor->GetSession()->HandleGuildSetGuildMaster(packet);
    return true;
}

uint32_t CharterCost()
{
    return uint32_t(sWorld->getIntConfig(CONFIG_CHARTER_COST_GUILD));
}

bool SayToGuild(Player* bot, std::string const& text, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
        return SetFail(failReason, "not-in-world");
    uint64_t const guildId = bot->GetGuildId();
    if (!guildId)
        return SetFail(failReason, "not-in-guild");
    if (text.empty())
        return SetFail(failReason, "empty-text");

    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    if (!guild)
        return SetFail(failReason, "no-such-guild");
    Guild::Member const* member = guild->GetMember(bot->GetGUID());
    if (!member)
        return SetFail(failReason, "not-a-member");
    if (!guild->HasAnyRankRight(member->GetRankId(), GR_RIGHT_GCHATSPEAK))
        return SetFail(failReason, "no-speak-right");

    guild->BroadcastToGuild(bot->GetSession(), false, text, LANG_UNIVERSAL);
    return true;
}

bool DepositMoney(Player* bot, ObjectGuid const& bankerGuid, uint64_t copper, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (bot->GetGuildId() == 0)
        return SetFail(failReason, "not-in-guild");
    if (!copper)
        return SetFail(failReason, "zero-amount");
    if (!bot->HasEnoughMoney(copper))
        return SetFail(failReason, "not-enough-money");
    if (!bot->GetGameObjectIfCanInteractWith(bankerGuid, GAMEOBJECT_TYPE_GUILD_BANK))
        return SetFail(failReason, "cannot-interact-bank");

    uint64_t const before = bot->GetMoney();
    WorldPackets::Guild::GuildBankDepositMoney packet{ WorldPacket(CMSG_GUILD_BANK_DEPOSIT_MONEY) };
    packet.Banker = bankerGuid;
    packet.Money = copper;
    bot->GetSession()->HandleGuildBankDepositMoney(packet);

    if (bot->GetMoney() >= before)
        return SetFail(failReason, "core-refused");

    TC_LOG_INFO("tortoisebots", "[W9] bank-deposit-money bot={} guild={} copper={}", bot->GetName(), bot->GetGuildId(), before - bot->GetMoney());
    return true;
}

uint32_t WithdrawMoney(Player* bot, ObjectGuid const& bankerGuid, uint64_t copper, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
    {
        SetFail(failReason, "not-in-world");
        return 0;
    }
    if (bot->GetGuildId() == 0)
    {
        SetFail(failReason, "not-in-guild");
        return 0;
    }
    if (!copper)
    {
        SetFail(failReason, "zero-amount");
        return 0;
    }
    if (!bot->GetGameObjectIfCanInteractWith(bankerGuid, GAMEOBJECT_TYPE_GUILD_BANK))
    {
        SetFail(failReason, "cannot-interact-bank");
        return 0;
    }

    // The core owns the rank right and the daily limit; the bot's purse is the
    // truth of what moved, the same reading the deposit uses.
    uint64_t const before = bot->GetMoney();
    WorldPackets::Guild::GuildBankWithdrawMoney packet{ WorldPacket(CMSG_GUILD_BANK_WITHDRAW_MONEY) };
    packet.Banker = bankerGuid;
    packet.Money = copper;
    bot->GetSession()->HandleGuildBankWithdrawMoney(packet);

    uint64_t const after = bot->GetMoney();
    if (after <= before)
    {
        SetFail(failReason, "core-refused");
        return 0;
    }
    uint32_t const moved = uint32_t(std::min<uint64_t>(after - before, UINT32_MAX));
    TC_LOG_INFO("tortoisebots", "[W9] bank-withdraw-money bot={} guild={} copper={}",
        bot->GetName(), bot->GetGuildId(), moved);
    return moved;
}

GameObject* FindGuildBanker(Player* bot, float maxDistYd)
{
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
        return nullptr;
    std::list<GameObject*> objects;
    Trinity::GameObjectInRangeCheck check(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
        maxDistYd, 0);
    Trinity::GameObjectListSearcher<Trinity::GameObjectInRangeCheck> searcher(bot, objects, check);
    Cell::VisitGridObjects(bot, searcher, maxDistYd);

    GameObject* best = nullptr;
    float bestDist = maxDistYd + 1.0f;
    uint32_t const zoneId = bot->GetZoneId();
    for (GameObject* go : objects)
    {
        if (!go || !go->isSpawned() || go->GetGoType() != GAMEOBJECT_TYPE_GUILD_BANK)
            continue;
        if (go->GetZoneId() != zoneId)
            continue;
        float const distance = bot->GetDistance(go);
        if (distance <= maxDistYd && distance < bestDist)
        {
            bestDist = distance;
            best = go;
        }
    }
    return best;
}

bool DepositItem(Player* bot, ObjectGuid const& bankerGuid, uint8_t tabId, Item* item, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (bot->GetGuildId() == 0)
        return SetFail(failReason, "not-in-guild");
    if (!item)
        return SetFail(failReason, "null-item");
    if (!bot->GetGameObjectIfCanInteractWith(bankerGuid, GAMEOBJECT_TYPE_GUILD_BANK))
        return SetFail(failReason, "cannot-interact-bank");

    static_assert(kGuildBankAutoSlot == NULL_SLOT, "kGuildBankAutoSlot must match core NULL_SLOT");

    uint32_t const itemId = item->GetEntry();
    uint32_t const beforeCount = bot->GetItemCount(itemId, false);
    uint8_t const bagSlot = item->GetBagSlot();
    uint8_t const itemSlot = item->GetSlot();

    WorldPackets::Guild::AutoGuildBankItem packet{ WorldPacket(CMSG_AUTO_GUILD_BANK_ITEM) };
    packet.Banker = bankerGuid;
    packet.BankTab = tabId;
    packet.BankSlot = kGuildBankAutoSlot;
    packet.ContainerSlot = bagSlot;
    packet.ContainerItemSlot = itemSlot;
    bot->GetSession()->HandleAutoGuildBankItem(packet);

    uint32_t const afterCount = bot->GetItemCount(itemId, false);
    Item* slotAfter = bot->GetItemByPos(bagSlot, itemSlot);
    uint32_t const slotAfterEntry = slotAfter ? slotAfter->GetEntry() : 0;
    if (!VerifyBankDeposit(beforeCount, afterCount, itemId, slotAfterEntry))
        return SetFail(failReason, "bank-refused");

    TC_LOG_INFO("tortoisebots", "[W9] bank-deposit-item bot={} guild={} tab={} item={} count={}",
        bot->GetName(), bot->GetGuildId(), uint32_t(tabId), itemId, beforeCount - afterCount);
    return true;
}

namespace
{
struct BankStockCacheEntry
{
    std::unordered_map<uint32_t, uint32_t> counts;
    uint32_t readMs = 0;
};

std::unordered_map<uint64_t, BankStockCacheEntry>& BankStockCache()
{
    static std::unordered_map<uint64_t, BankStockCacheEntry> cache;
    return cache;
}

bool BankSchemaAvailable()
{
    struct Schema
    {
        bool checked = false;
        bool available = false;
    };
    static Schema schema;
    if (!schema.checked)
    {
        schema.checked = true;
        schema.available =
            TbCharStore::HasColumns("guild_bank_item", { "guildid", "TabId", "SlotId", "item_guid" }) &&
            TbCharStore::HasColumns("item_instance", { "guid", "itemEntry", "count" });
        if (!schema.available)
            TC_LOG_WARN("tortoisebots", "[W9] guild bank item reads are off: guild_bank_item or item_instance lacks the columns the core uses");
    }
    return schema.available;
}

std::unordered_map<uint32_t, uint32_t> ReadBankStock(uint64_t guildId)
{
    std::unordered_map<uint32_t, uint32_t> stock;
    std::string const sql = "SELECT ii.`itemEntry`, SUM(ii.`count`) FROM `guild_bank_item` gbi "
        "INNER JOIN `item_instance` ii ON ii.`guid` = gbi.`item_guid` "
        "WHERE gbi.`guildid` = " + std::to_string(guildId) + " GROUP BY ii.`itemEntry`";
    QueryResult result = TbCharStore::Query(sql);
    if (!result)
        return stock;
    do
    {
        Field* fields = result->Fetch();
        uint64_t const total = fields[1].GetUInt64();
        stock[fields[0].GetUInt32()] = uint32_t(std::min<uint64_t>(total, UINT32_MAX));
    } while (result->NextRow());
    return stock;
}
} // namespace

std::vector<BankItemStack> BankItemStacks(uint64_t guildId, uint32_t itemId)
{
    std::vector<BankItemStack> out;
    if (!guildId || !itemId || !BankSchemaAvailable())
        return out;
    std::string const sql = "SELECT gbi.`TabId`, gbi.`SlotId`, ii.`count` FROM `guild_bank_item` gbi "
        "INNER JOIN `item_instance` ii ON ii.`guid` = gbi.`item_guid` "
        "WHERE gbi.`guildid` = " + std::to_string(guildId) + " AND ii.`itemEntry` = " + std::to_string(itemId) +
        " ORDER BY gbi.`TabId`, gbi.`SlotId`";
    QueryResult result = TbCharStore::Query(sql);
    if (!result)
        return out;
    uint32_t total = 0;
    do
    {
        Field* fields = result->Fetch();
        BankItemStack stack;
        stack.tabId = fields[0].GetUInt8();
        stack.slotId = fields[1].GetUInt8();
        stack.count = fields[2].GetUInt32();
        if (stack.count)
        {
            total = (stack.count > UINT32_MAX - total) ? UINT32_MAX : total + stack.count;
            out.push_back(stack);
        }
    } while (result->NextRow());
    // The stack read is the fresher truth: correct the cached total so an
    // emptied bank is not re-probed for the rest of the cache window.
    auto const cached = BankStockCache().find(guildId);
    if (cached != BankStockCache().end() && cached->second.readMs != 0)
        cached->second.counts[itemId] = total;
    return out;
}

uint32_t BankItemCount(uint64_t guildId, uint32_t itemId)
{
    if (!guildId || !itemId || !BankSchemaAvailable())
        return 0;
    uint32_t const nowMs = uint32_t(NowMs());
    BankStockCacheEntry& entry = BankStockCache()[guildId];
    if (!TortoiseBots::GuildOrders::BankCountFresh(nowMs, entry.readMs))
    {
        entry.counts = ReadBankStock(guildId);
        entry.readMs = nowMs;
    }
    auto const found = entry.counts.find(itemId);
    return found == entry.counts.end() ? 0 : found->second;
}

uint32_t WithdrawItem(Player* bot, ObjectGuid const& bankerGuid, uint8_t tabId, uint8_t slotId,
    uint32_t itemId, uint32_t count, std::string* failReason)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld())
    {
        SetFail(failReason, "not-in-world");
        return 0;
    }
    if (bot->GetGuildId() == 0)
    {
        SetFail(failReason, "not-in-guild");
        return 0;
    }
    if (!itemId || !count)
    {
        SetFail(failReason, "zero-amount");
        return 0;
    }
    if (!bot->GetGameObjectIfCanInteractWith(bankerGuid, GAMEOBJECT_TYPE_GUILD_BANK))
    {
        SetFail(failReason, "cannot-interact-bank");
        return 0;
    }

    ItemPosCountVec destination;
    if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, destination, itemId, count) != EQUIP_ERR_OK)
    {
        SetFail(failReason, "bags-full");
        return 0;
    }

    // The core's own withdraw-to-inventory handler: the bank movement, the
    // rank's tab right and the daily slot budget all stay its decisions.
    uint32_t const before = bot->GetItemCount(itemId, false);
    WorldPackets::Guild::SplitGuildBankItemToInventory packet{ WorldPacket(CMSG_SPLIT_GUILD_BANK_ITEM_TO_INVENTORY) };
    packet.Banker = bankerGuid;
    packet.BankTab = tabId;
    packet.BankSlot = slotId;
    packet.ContainerSlot = INVENTORY_SLOT_BAG_0;
    packet.ContainerItemSlot = NULL_SLOT;
    packet.StackCount = count;
    bot->GetSession()->HandleSplitGuildBankItemToInventory(packet);

    uint32_t const after = bot->GetItemCount(itemId, false);
    if (after <= before)
    {
        SetFail(failReason, "bank-refused");
        return 0;
    }
    uint32_t const moved = std::min<uint32_t>(after - before, count);

    auto const cached = BankStockCache().find(bot->GetGuildId());
    if (cached != BankStockCache().end())
    {
        auto const item = cached->second.counts.find(itemId);
        if (item != cached->second.counts.end())
            item->second = item->second > moved ? item->second - moved : 0;
    }
    TC_LOG_INFO("tortoisebots", "[W9] bank-withdraw-item bot={} guild={} tab={} slot={} item={} count={}",
        bot->GetName(), bot->GetGuildId(), uint32_t(tabId), uint32_t(slotId), itemId, moved);
    return moved;
}

bool SendMail(Player* sender, ObjectGuid const& mailboxGuid, std::string const& targetName,
    std::string const& subject, std::string const& body, uint64_t copper,
    std::vector<ObjectGuid> const& attachmentGuids, std::string* failReason)
{
    if (!sender || !sender->GetSession() || !sender->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (targetName.empty())
        return SetFail(failReason, "empty-target");
    if (attachmentGuids.size() > MAX_CLIENT_MAIL_ITEMS)
        return SetFail(failReason, "too-many-attachments");

    bool const canInteract = mailboxGuid.IsGameObject()
        ? sender->GetGameObjectIfCanInteractWith(mailboxGuid, GAMEOBJECT_TYPE_MAILBOX) != nullptr
        : (mailboxGuid.IsAnyTypeCreature() && sender->GetNPCIfCanInteractWith(mailboxGuid, UNIT_NPC_FLAG_MAILBOX, UNIT_NPC_FLAG_2_NONE) != nullptr);
    if (!canInteract)
        return SetFail(failReason, "cannot-interact-mailbox");

    uint32_t const postage = attachmentGuids.empty() ? 30u : uint32_t(30u * attachmentGuids.size());
    if (!sender->HasEnoughMoney(copper + postage))
        return SetFail(failReason, "not-enough-money");

    uint64_t const beforeMoney = sender->GetMoney();
    uint32_t trackEntry = 0;
    uint32_t beforeItemCount = 0;
    if (!attachmentGuids.empty())
    {
        if (Item* firstAtt = sender->GetItemByGuid(attachmentGuids[0]))
        {
            trackEntry = firstAtt->GetEntry();
            beforeItemCount = trackEntry ? sender->GetItemCount(trackEntry, false) : 0;
        }
    }

    WorldPackets::Mail::SendMail packet{ WorldPacket(CMSG_SEND_MAIL) };
    packet.Info.Mailbox = mailboxGuid;
    packet.Info.StationeryID = MAIL_STATIONERY_DEFAULT;
    packet.Info.SendMoney = static_cast<int64>(copper);
    packet.Info.Cod = 0;
    packet.Info.Target = targetName;
    packet.Info.Subject = subject;
    packet.Info.Body = body;
    for (size_t i = 0; i < attachmentGuids.size(); ++i)
    {
        WorldPackets::Mail::SendMail::StructSendMail::MailAttachment att;
        att.AttachPosition = static_cast<uint8>(i);
        att.ItemGUID = attachmentGuids[i];
        packet.Info.Attachments.push_back(att);
    }

    sender->GetSession()->HandleSendMail(packet);
    uint32_t const afterItemCount = trackEntry ? sender->GetItemCount(trackEntry, false) : 0;
    if (!ai::MailSendConfirmed(trackEntry, beforeItemCount, afterItemCount, copper + postage, beforeMoney, sender->GetMoney()))
        return SetFail(failReason, "mail-refused");

    TC_LOG_INFO("tortoisebots", "[W9] mail-send bot={} to={} items={} copper={}",
        sender->GetName(), targetName, uint32_t(attachmentGuids.size()), copper);
    return true;
}

bool SendMailNow(Player* sender, std::string const& targetName, std::string const& subject,
    std::string const& body, std::vector<ObjectGuid> const& attachmentGuids, std::string* failReason)
{
    if (!sender || !sender->GetSession() || !sender->IsInWorld())
        return SetFail(failReason, "not-in-world");
    if (targetName.empty())
        return SetFail(failReason, "empty-target");
    if (attachmentGuids.empty())
        return SetFail(failReason, "no-items");
    if (attachmentGuids.size() > MAX_CLIENT_MAIL_ITEMS)
        return SetFail(failReason, "too-many-attachments");

    std::string name = targetName;
    std::string surname;
    if (size_t const space = name.find(' '); space != std::string::npos)
    {
        surname = name.substr(space + 1);
        name.erase(space);
    }
    ObjectGuid receiverGuid;
    if (normalizePlayerName(name))
    {
        if (surname.empty())
            receiverGuid = sCharacterCache->GetCharacterGuidByName(name);
        else if (CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByName(name))
            if (entry->Surname.empty() || StringEqualI(entry->Surname, surname))
                receiverGuid = entry->Guid;
    }
    if (!receiverGuid)
        return SetFail(failReason, "no-recipient");
    if (receiverGuid == sender->GetGUID())
        return SetFail(failReason, "self");

    std::vector<Item*> items;
    uint32_t trackEntry = 0;
    uint32_t beforeCount = 0;
    for (ObjectGuid const& guid : attachmentGuids)
    {
        Item* item = sender->GetItemByGuid(guid);
        if (!item)
            return SetFail(failReason, "no-items");
        if (item->IsNotEmptyBag())
            return SetFail(failReason, "bag-not-empty");
        if (!item->CanBeTraded(true))
            return SetFail(failReason, "bound");
        if (std::find(items.begin(), items.end(), item) != items.end())
            return SetFail(failReason, "duplicate-item");
        if (!trackEntry)
        {
            trackEntry = item->GetEntry();
            beforeCount = trackEntry ? sender->GetItemCount(trackEntry, false) : 0;
        }
        items.push_back(item);
    }

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    MailDraft draft(subject, body);
    for (Item* item : items)
    {
        item->SetNotRefundable(sender);
        sender->MoveItemFromInventory(item->GetBagSlot(), item->GetSlot(), true);
        item->DeleteFromInventoryDB(trans);
        item->SetOwnerGUID(receiverGuid);
        // A moved item is otherwise left UNCHANGED, and SaveToDB then writes
        // nothing; the receiver would keep the bot as its owner.
        if (item->GetState() != ITEM_NEW)
            item->FSetState(ITEM_CHANGED);
        item->SaveToDB(trans);
        draft.AddItem(item);
    }
    // The client send path stamps every item mail with the one-hour delivery
    // delay. An order hand-over is not a player letter: it must reach the
    // giver, the guild master or the parent bot at once.
    draft.SendMailTo(trans,
        MailReceiver(ObjectAccessor::FindConnectedPlayer(receiverGuid), receiverGuid.GetCounter()),
        MailSender(sender), MAIL_CHECK_MASK_NONE, 0);
    sender->SaveInventoryAndGoldToDB(trans);
    CharacterDatabase.CommitTransaction(trans);

    uint32_t const afterCount = trackEntry ? sender->GetItemCount(trackEntry, false) : 0;
    if (beforeCount && afterCount >= beforeCount)
        return SetFail(failReason, "mail-refused");
    TC_LOG_INFO("tortoisebots", "[W9] mail-send-now bot={} to={} items={}",
        sender->GetName(), targetName, uint32_t(attachmentGuids.size()));
    return true;
}

} // namespace guild
} // namespace tbhost
