#include "host/TbHostAltGuild.h"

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
#include "Opcodes.h"
#include "PetitionMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "World.h"
#include "WorldSession.h"

#include <chrono>

namespace tbhost
{
namespace altguild
{

namespace tbtext = TortoiseBots::tbtext;

namespace
{
bool g_enabled = false;

// The alt's owner: the Battle.net account that owns the bot character's game account. Never the account that added
// the bot to the list: `.bot add` lets a GameMaster add another player's character, and BotMgr records the adder as
// the bot's ownerBnet. 0 means unknown, and no offer is ever accepted for it (fail closed).
uint32_t OwnerBnetFor(Player* bot)
{
    return TortoiseBots::BotMgr::Instance().OwnerBnetOf(bot->GetGUID());
}

std::uint32_t NowMs()
{
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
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

void HandleCharter(Player* bot, detail::PetitionOffer const& offer, detail::OfferProof const& proof, std::uint32_t nowMs)
{
    uint32_t const ownerBnet = OwnerBnetFor(bot);
    Petition const* petition = sPetitionMgr->GetPetition(offer.item);
    Player* owner = ObjectAccessor::FindConnectedPlayer(offer.owner);

    CharterFacts facts;
    facts.hasOwner = ownerBnet != 0;
    facts.petition = petition != nullptr;
    facts.owner = ownerBnet != 0 && petition && offer.owner == petition->OwnerGuid && owner &&
        owner->GetSession() && owner->GetSession()->GetBattlenetAccountId() == ownerBnet;
    // The signature list the alt received carries no sender: only the offer the capture saw come from the owner's
    // own session, for this charter and moments ago, may sign it.
    facts.offered = facts.owner && proof.valid && proof.item == offer.item && proof.sender == offer.owner &&
        CharterProofFresh(nowMs, proof.atMs);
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

// The core keeps its own invite on the alt, and refuses both a new invite and any charter offer while it is set.
// An invite whose offer is no longer queued (it arrived with the capture off, or the queue was dropped when the
// switch went off) can never be acted on, and its sender can no longer be checked: clear it so the owner can
// send a fresh one without the alt relogging.
void ClearStrandedInvite(Player* bot, bool haveInvite)
{
    if (!StrandedInvite(bot->GetGuildId() != 0, bot->GetGuildIdInvited() != 0, haveInvite))
        return;

    uint64_t const guildId = bot->GetGuildIdInvited();
    std::string why;
    if (!guild::DeclineInvite(bot, &why))
    {
        Refused(bot, std::string(), "invite", why.empty() ? "core-refused" : why.c_str());
        return;
    }

    TC_LOG_INFO("tortoisebots", "[W9] alt-guild-stranded bot={} guild={}", bot->GetName(), guildId);
}

} // namespace

void OnPacket(WorldSession* session, WorldPacket const& packet)
{
    if (!g_enabled || !session || packet.GetOpcode() != CMSG_OFFER_PETITION)
        return;

    Player* offerer = session->GetPlayer();
    if (!offerer || !offerer->IsInWorld())
        return;

    ObjectGuid item;
    ObjectGuid target;
    try
    {
        WorldPacket in(packet);
        in.rpos(0);
        in >> item >> target;
    }
    catch (ByteBufferException const&)
    {
        detail::LogMalformedOnce("charter-offer");
        return;
    }

    if (item.IsEmpty() || target.IsEmpty())
        return;

    // Only an owned alt has a slot and a tick; any other target is none of this service's business.
    TortoiseBots::BotMgr& bots = TortoiseBots::BotMgr::Instance();
    if (!bots.IsOwnedBot(target))
        return;

    uint32_t const ownerBnet = bots.OwnerBnetOf(target);
    Petition const* petition = sPetitionMgr->GetPetition(item);
    bool const owner = ownerBnet != 0 && petition && petition->OwnerGuid == offerer->GetGUID() &&
        session->GetBattlenetAccountId() == ownerBnet;

    detail::OfferProof proof;
    proof.item = item;
    proof.sender = offerer->GetGUID();
    proof.atMs = NowMs();
    proof.valid = owner;

    // A request that cannot authorize a signature must not erase the authorization the owner already gave: the
    // core refuses an offer across factions, or to an alt that is already guilded or invited, before it sends the
    // alt any signature list, so overwriting would leave the alt pairing the owner's earlier list with a proof that
    // cannot sign. A new offer from the owner still replaces the stored one.
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    std::uint32_t const key = target.GetCounter();
    auto const stored = slots.proofs.find(key);
    bool const storedAuthorized = stored != slots.proofs.end() && stored->second.valid;
    if (ReplacesProof(owner, storedAuthorized))
        slots.proofs[key] = proof;
}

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
        slots.proofs.clear();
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
    detail::OfferProof proof;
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
        // A proof is an offer event, not a permission: it never outlives the tick that could act on it.
        if (auto it = slots.proofs.find(key); it != slots.proofs.end())
        {
            proof = it->second;
            slots.proofs.erase(it);
        }
    }

    if (haveInvite)
        HandleInvite(bot, inviter);
    ClearStrandedInvite(bot, haveInvite);
    if (haveOffer)
        HandleCharter(bot, offer, proof, NowMs());
}

void Forget(ObjectGuid bot)
{
    std::uint32_t const key = bot.GetCounter();
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    slots.invites.erase(key);
    slots.petitions.erase(key);
    slots.proofs.erase(key);
}

} // namespace altguild
} // namespace tbhost
