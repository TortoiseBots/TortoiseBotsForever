// The charter answer of a bot that is not a player's own alt: a pool bot, a free bot or a hired companion. The
// decision is in host/TbHostCharterSignPure.h (core-free, tested); this file fills the facts from the core, asks the
// bot's own security check about the inviter, and signs through the guild host seams (host/TbHostGuild.h).
#include "host/TbHostCharterSign.h"
#include "host/TbHostAltGuild.h"
#include "host/TbHostAltGuildPure.h"
#include "host/TbHostCharterSignPure.h"
#include "host/TbHostGuild.h"
#include "runtime/HireLifecycle.h"

#include "playerbot/PlayerbotAI.h"
#include "PlayerbotAIStorage.h"

#include "Log.h"
#include "ObjectAccessor.h"
#include "PetitionMgr.h"
#include "Player.h"

#include <chrono>
#include <cstdint>
#include <string>

namespace tbhost
{
namespace charter
{
namespace
{
std::uint32_t NowMs()
{
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
} // namespace

void Tick(Player* bot)
{
    if (!bot || !bot->IsInWorld())
        return;

    altguild::detail::PetitionOffer offer;
    altguild::detail::OfferProof proof;
    if (!altguild::TakePetitionOffer(bot->GetGUID(), offer, proof))
        return;

    Petition const* petition = sPetitionMgr->GetPetition(offer.item);
    Player* inviter = proof.sender.IsEmpty() ? nullptr : ObjectAccessor::FindConnectedPlayer(proof.sender);
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);

    OfferFacts facts;
    facts.petition = petition != nullptr;
    facts.offered = proof.valid && proof.item == offer.item && !proof.sender.IsEmpty() &&
        altguild::CharterProofFresh(NowMs(), proof.atMs);
    facts.inGuild = bot->GetGuildId() != 0;
    facts.invited = bot->GetGuildIdInvited() != 0;
    facts.hired = TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID());
    facts.securityKnown = ai != nullptr && ai->GetSecurity() != nullptr;
    facts.allowed = facts.securityKnown && inviter && inviter != bot && inviter->GetSession() &&
        ai->GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_GUILD, true, inviter, true);

    OfferVerdict const verdict = DecideOffer(facts);
    std::string const inviterName = inviter ? inviter->GetName() : std::string();
    if (!Accepted(verdict))
    {
        TC_LOG_INFO("tortoisebots", "[W9] charter-declined bot={} from={} reason={}",
            bot->GetName(), inviterName, VerdictCode(verdict));
        return;
    }

    std::string why;
    if (!guild::SignPetition(bot, offer.item, &why))
    {
        TC_LOG_INFO("tortoisebots", "[W9] charter-sign-refused bot={} from={} reason={}",
            bot->GetName(), inviterName, why.empty() ? "core-refused" : why.c_str());
        return;
    }

    TC_LOG_INFO("tortoisebots", "[W9] charter-sign bot={} from={} item={}",
        bot->GetName(), inviterName, offer.item.ToString());
}

} // namespace charter
} // namespace tbhost
