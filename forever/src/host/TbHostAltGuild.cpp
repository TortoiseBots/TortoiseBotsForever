#include "host/TbHostAltGuild.h"

#include "host/TbHostAltBots.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildJoinPure.h"
#include "host/TbText.h"
#include "TbBotMgr.h"

#include "CharacterCache.h"
#include "Config.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "PetitionMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "World.h"
#include "WorldSession.h"

namespace tbhost
{
namespace altguild
{

namespace tbtext = TortoiseBots::tbtext;

namespace
{
bool g_enabled = false;

// The alt's owner: an autonomous alt carries the account that started it, a companion alt the account that added
// it. 0 means no owner and no invite is ever accepted for it.
uint32_t OwnerBnetFor(Player* bot)
{
    ObjectGuid const guid = bot->GetGUID();
    if (tbhost::altbots::IsAutonomous(guid))
        return tbhost::altbots::OwnerBnetOf(guid.GetCounter());
    return TortoiseBots::BotMgr::Instance().AddingOwnerBnetOf(guid);
}

void Refused(Player* bot, std::string const& from, char const* kind, char const* reason)
{
    TC_LOG_INFO("tortoisebots", "[W9] alt-guild-refused bot={} from={} kind={} reason={}",
        bot->GetName(), from, kind, reason);
}

void HandleInvite(Player* bot, std::string const& inviterName)
{
    uint32_t const ownerBnet = OwnerBnetFor(bot);
    Player* inviter = ObjectAccessor::FindConnectedPlayerByName(inviterName);
    std::uint64_t const invited = bot->GetGuildIdInvited();
    Guild const* guild = invited ? sGuildMgr->GetGuildById(invited) : nullptr;

    InviteFacts facts;
    facts.inGuild = bot->GetGuildId() != 0;
    facts.hasOwner = ownerBnet != 0;
    facts.owner = ownerBnet != 0 && inviter && inviter->GetSession() &&
        inviter->GetSession()->GetBattlenetAccountId() == ownerBnet;
    facts.invited = invited != 0;
    facts.sameGuild = inviter && guild && inviter->GetGuildId() == invited;
    if (guild)
    {
        Team const leaderTeam = sCharacterCache->GetCharacterTeamByGuid(guild->GetLeaderGUID());
        bool const sameTeam = static_cast<uint32_t>(leaderTeam) == bot->GetTeam();
        bool const twoSideGuilds = sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GUILD);
        facts.acceptable = guildjoin::InviteAcceptable(false, true, sameTeam, twoSideGuilds, guild->GetMembersCount());
    }

    AltGuildVerdict const verdict = DecideInvite(facts);
    if (VerdictAccepted(verdict))
    {
        std::string why;
        if (!guild::AcceptInvite(bot, invited, &why))
        {
            Refused(bot, inviterName, "invite", why.empty() ? "core-refused" : why.c_str());
            return;
        }

        TC_LOG_INFO("tortoisebots", "[W9] alt-guild-accept bot={} from={} guild={}",
            bot->GetName(), inviterName, invited);
        tbtext::Whisper(bot, inviter, "tb_alt_guild_joined",
            { guild ? guild->GetName() : std::string() });
        return;
    }

    // A standing invite is cleared, whoever sent it, so the owner's invite is not refused as "already invited"
    // later. The stranger never hears about it.
    if (!facts.inGuild && facts.invited)
    {
        std::string why;
        guild::DeclineInvite(bot, &why);
    }
    Refused(bot, inviterName, "invite", VerdictCode(verdict));
}

void HandleCharter(Player* bot, detail::PetitionOffer const& offer)
{
    uint32_t const ownerBnet = OwnerBnetFor(bot);
    Petition const* petition = sPetitionMgr->GetPetition(offer.item);
    Player* owner = ObjectAccessor::FindConnectedPlayer(offer.owner);

    CharterFacts facts;
    facts.hasOwner = ownerBnet != 0;
    facts.petition = petition != nullptr;
    facts.owner = ownerBnet != 0 && petition && offer.owner == petition->OwnerGuid && owner &&
        owner->GetSession() && owner->GetSession()->GetBattlenetAccountId() == ownerBnet;
    facts.inGuild = bot->GetGuildId() != 0;
    facts.invited = bot->GetGuildIdInvited() != 0;

    AltGuildVerdict const verdict = DecideCharter(facts);
    if (!VerdictAccepted(verdict))
    {
        Refused(bot, owner ? owner->GetName() : std::string(), "charter", VerdictCode(verdict));
        return;
    }

    std::string why;
    if (!guild::SignPetition(bot, offer.item, &why))
    {
        Refused(bot, owner->GetName(), "charter", why.empty() ? "core-refused" : why.c_str());
        return;
    }

    TC_LOG_INFO("tortoisebots", "[W9] alt-charter-sign bot={} owner={} item={}",
        bot->GetName(), owner->GetName(), offer.item.ToString());
    tbtext::Whisper(bot, owner, "tb_alt_charter_signed");
}

} // namespace

void LoadConfig()
{
    g_enabled = sConfigMgr->GetBoolDefault("TortoiseBots.World.AltGuildAccept", false);
    if (!g_enabled)
    {
        // Off means nothing captured and nothing pending: an offer copied before the switch went off must not be
        // acted on if it is turned back on hours later.
        detail::OfferSlots& slots = detail::Slots();
        std::lock_guard<std::mutex> lock(slots.lock);
        slots.invites.clear();
        slots.petitions.clear();
    }
}

bool Enabled()
{
    return g_enabled;
}

void Tick(Player* bot)
{
    if (!g_enabled || !bot || !bot->IsInWorld())
        return;

    std::uint32_t const key = bot->GetGUID().GetCounter();
    std::string inviter;
    bool haveInvite = false;
    detail::PetitionOffer offer;
    bool haveOffer = false;
    {
        detail::OfferSlots& slots = detail::Slots();
        std::lock_guard<std::mutex> lock(slots.lock);
        if (auto it = slots.invites.find(key); it != slots.invites.end())
        {
            inviter = std::move(it->second);
            slots.invites.erase(it);
            haveInvite = true;
        }
        if (auto it = slots.petitions.find(key); it != slots.petitions.end())
        {
            offer = it->second;
            slots.petitions.erase(it);
            haveOffer = true;
        }
    }

    if (haveInvite)
        HandleInvite(bot, inviter);
    if (haveOffer)
        HandleCharter(bot, offer);
}

void Forget(ObjectGuid bot)
{
    std::uint32_t const key = bot.GetCounter();
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    slots.invites.erase(key);
    slots.petitions.erase(key);
}

} // namespace altguild
} // namespace tbhost
