// The owner of runtime/ClaimLifecycle.h on ForeverCore (see host/claim/TbClaim.h).
#include "host/claim/TbClaim.h"

#include "runtime/ClaimLifecycle.h"
#ifdef TORTOISEBOTS_SLICE1
#include "runtime/HireLifecycle.h"
#endif
#include "runtime/policy/hire/ClaimedBotPolicy.h"

#include "TbBotMgr.h"

#include "host/TbCharStore.h"
#include "DatabaseEnv.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "World.h"
#include "WorldSession.h"

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace TortoiseBots
{
namespace
{
char const* const kTable = "tortoise_bots_claimed";
std::set<std::string> const kColumns = { "bot_guid", "owner_account_id", "owner_player_guid", "guild_id" };
// The DDL of forever/sql/characters/2026_11_28_01_tb_guild_bots.sql, so an enabled server works without the migration.
char const* const kCreate =
    "CREATE TABLE IF NOT EXISTS `tortoise_bots_claimed` ("
    "`bot_guid` int unsigned NOT NULL,"
    "`owner_account_id` int unsigned NOT NULL DEFAULT 0,"
    "`owner_player_guid` int unsigned NOT NULL DEFAULT 0,"
    "`guild_id` int unsigned NOT NULL DEFAULT 0,"
    "PRIMARY KEY (`bot_guid`),"
    "KEY `guild_id` (`guild_id`)"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

bool s_storeReady = false;

// The core does not keep who sent a guild invite, only the guild: the invite's guild event names both characters, and the
// accept a moment later reads it here. Only the world thread touches it.
std::unordered_map<std::uint64_t, std::uint64_t>& InviterOf()
{
    static std::unordered_map<std::uint64_t, std::uint64_t> inviters;
    return inviters;
}

bool IsRealPlayer(Player* player)
{
    WorldSession* const session = player ? player->GetSession() : nullptr;
    return session && !session->IsBot();
}

bool RankEditsOfficerNotes(Player* player)
{
    Guild const* guild = player->GetGuildId() ? sGuildMgr->GetGuildById(player->GetGuildId()) : nullptr;
    if (!guild)
        return false;
    Guild::Member const* member = guild->GetMember(player->GetGUID());
    return member && guild->HasAnyRankRight(member->GetRankId(), GR_RIGHT_EOFFNOTE);
}
} // namespace

ClaimLifecycle& ClaimLifecycle::Instance()
{
    static ClaimLifecycle instance;
    return instance;
}

void ClaimLifecycle::Initialize()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_initialized)
        return;
    m_initialized = true;
    m_claimedByBotGuid.clear();
    if (!s_storeReady)
        return;
    if (QueryResult result = TbCharStore::Query(
            "SELECT `bot_guid`, `owner_account_id`, `owner_player_guid`, `guild_id` FROM `tortoise_bots_claimed`"))
    {
        do
        {
            Field* fields = result->Fetch();
            ClaimedBotRecord record;
            record.botGuidLow = fields[0].GetUInt32();
            record.ownerAccountId = fields[1].GetUInt32();
            record.ownerPlayerGuidLow = fields[2].GetUInt32();
            record.guildId = fields[3].GetUInt32();
            if (record.botGuidLow)
                m_claimedByBotGuid[record.botGuidLow] = record;
        } while (result->NextRow());
    }
    TC_LOG_INFO("tortoisebots", "TortoiseBots: loaded {} guild bot(s).", m_claimedByBotGuid.size());
}

bool ClaimLifecycle::Claim(uint32_t botGuidLow, uint32_t ownerAccountId, uint32_t ownerPlayerGuidLow, uint32_t guildId)
{
    if (!s_storeReady || !botGuidLow || !ownerPlayerGuidLow || !guildId)
        return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_claimedByBotGuid.count(botGuidLow))
            return false;
        m_claimedByBotGuid[botGuidLow] = ClaimedBotRecord{ botGuidLow, ownerAccountId, ownerPlayerGuidLow, guildId };
    }
    TbCharStore::Execute(Trinity::StringFormat(
        "REPLACE INTO `tortoise_bots_claimed` (`bot_guid`, `owner_account_id`, `owner_player_guid`, `guild_id`) VALUES ({}, {}, {}, {})",
        botGuidLow, ownerAccountId, ownerPlayerGuidLow, guildId));
    TC_LOG_INFO("tortoisebots", "TortoiseBots: guild bot {} claimed by player {} into guild {}", botGuidLow, ownerPlayerGuidLow, guildId);
    return true;
}

bool ClaimLifecycle::Unclaim(uint32_t botGuidLow)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_claimedByBotGuid.erase(botGuidLow))
            return false;
    }
    if (s_storeReady)
        TbCharStore::Execute(Trinity::StringFormat("DELETE FROM `tortoise_bots_claimed` WHERE `bot_guid` = {}", botGuidLow));
    TC_LOG_INFO("tortoisebots", "TortoiseBots: guild bot {} left its guild and is a pool bot again", botGuidLow);
    return true;
}

bool ClaimLifecycle::IsClaimed(uint32_t botGuidLow) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_claimedByBotGuid.count(botGuidLow) != 0;
}

bool ClaimLifecycle::MayControl(uint32_t botGuidLow, Player* requester) const
{
    if (!requester)
        return false;
    ClaimedBotRecord record;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto const it = m_claimedByBotGuid.find(botGuidLow);
        if (it == m_claimedByBotGuid.end())
            return false;
        record = it->second;
    }
    bool const isClaimer = record.ownerPlayerGuidLow == requester->GetGUID().GetCounter();
    return MayControlClaimedBot(isClaimer, record.guildId, uint32_t(requester->GetGuildId()),
        isClaimer || IsRealPlayer(requester), isClaimer || RankEditsOfficerNotes(requester));
}

std::vector<uint32_t> ClaimLifecycle::GetControlledBots(Player* requester) const
{
    std::vector<uint32_t> result;
    if (!requester)
        return result;
    uint32_t const playerGuidLow = uint32_t(requester->GetGUID().GetCounter());
    uint32_t const guildId = uint32_t(requester->GetGuildId());
    bool const officer = guildId && IsRealPlayer(requester) && RankEditsOfficerNotes(requester);
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto const& [botGuid, record] : m_claimedByBotGuid)
        if (MayControlClaimedBot(record.ownerPlayerGuidLow == playerGuidLow, record.guildId, guildId, officer, officer))
            result.push_back(botGuid);
    return result;
}

uint32_t ClaimLifecycle::GetGuildId(uint32_t botGuidLow) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto const it = m_claimedByBotGuid.find(botGuidLow);
    return it != m_claimedByBotGuid.end() ? it->second.guildId : 0;
}

std::vector<uint32_t> ClaimLifecycle::GetAllClaimedBots() const
{
    std::vector<uint32_t> result;
    std::lock_guard<std::mutex> lock(m_mutex);
    result.reserve(m_claimedByBotGuid.size());
    for (auto const& [botGuid, record] : m_claimedByBotGuid)
        result.push_back(botGuid);
    return result;
}

void ClaimLifecycle::OnGuildDelMember(uint32_t botGuidLow)
{
    Unclaim(botGuidLow);
}

void ClaimLifecycle::OnGuildDisband(uint32_t guildId)
{
    std::vector<uint32_t> bots;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto const& [botGuid, record] : m_claimedByBotGuid)
            if (record.guildId == guildId)
                bots.push_back(botGuid);
    }
    for (uint32_t botGuid : bots)
        Unclaim(botGuid);
}

namespace claim
{
void LoadAtStartup()
{
    s_storeReady = TbCharStore::HasColumns(kTable, kColumns);
    if (!s_storeReady)
    {
        TbCharStore::Execute(kCreate);
        s_storeReady = TbCharStore::HasColumns(kTable, kColumns);
    }
    if (!s_storeReady)
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: `{}` is missing or lacks a column: guild bots are off. Apply forever/sql/characters/2026_11_28_01_tb_guild_bots.sql.", kTable);
    ClaimLifecycle::Instance().Initialize();
}

void NoteGuildJoined(Player* bot, std::uint64_t guildId)
{
#ifdef TORTOISEBOTS_SLICE1
    if (!bot || !guildId)
        return;
    std::uint64_t const botGuid = bot->GetGUID().GetCounter();
    auto const it = InviterOf().find(botGuid);
    if (it == InviterOf().end())
        return;
    std::uint64_t const inviterGuid = it->second;
    InviterOf().erase(it);

    Player* inviter = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(inviterGuid));
    if (!inviter || !IsRealPlayer(inviter) || inviter->GetGuildId() != guildId)
        return;
    BotMgr const& mgr = BotMgr::Instance();
    bool const poolBot = mgr.IsPoolBot(bot->GetGUID()) && !mgr.IsOwnedBot(bot->GetGUID());
    bool const opposing = bot->GetTeam() != inviter->GetTeam();
    if (!MayClaimBot(true, poolBot, ClaimLifecycle::Instance().IsClaimed(uint32_t(botGuid)), opposing,
            HireLifecycle::Instance().IsHired(bot->GetGUID()), sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GUILD)))
        return;
    WorldSession* const session = inviter->GetSession();
    ClaimLifecycle::Instance().Claim(uint32_t(botGuid), session->GetAccountId(), uint32_t(inviterGuid), uint32_t(guildId));
#else
    (void)bot;
    (void)guildId;
#endif
}

namespace
{
class tortoisebots_claim_guild : public GuildScript
{
public:
    tortoisebots_claim_guild() : GuildScript("tortoisebots_claim_guild") { }

    void OnEvent(Guild* /*guild*/, uint8 eventType, ObjectGuid::LowType playerGuid1, ObjectGuid::LowType playerGuid2, uint8 /*newRank*/) override
    {
        if (eventType != GUILD_EVENT_LOG_INVITE_PLAYER || !playerGuid1 || !playerGuid2)
            return;
        BotMgr const& mgr = BotMgr::Instance();
        if (mgr.IsBot(ObjectGuid::Create<HighGuid::Player>(playerGuid2)) && !mgr.IsBot(ObjectGuid::Create<HighGuid::Player>(playerGuid1)))
            InviterOf()[playerGuid2] = playerGuid1;
    }

    void OnRemoveMember(Guild* /*guild*/, ObjectGuid guid, bool /*isDisbanding*/, bool /*isKicked*/) override
    {
        ClaimLifecycle::Instance().OnGuildDelMember(uint32_t(guid.GetCounter()));
    }

    void OnDisband(Guild* guild) override
    {
        if (guild)
            ClaimLifecycle::Instance().OnGuildDisband(uint32_t(guild->GetId()));
    }
};
} // namespace

void AddScripts()
{
    new tortoisebots_claim_guild();
}
} // namespace claim
} // namespace TortoiseBots
