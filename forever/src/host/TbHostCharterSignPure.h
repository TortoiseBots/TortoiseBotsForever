#pragma once

// The charter-offer answer of a bot that is not a player's own alt: a pool bot, a free bot or a hired companion.
// Every fact is passed in, so the standalone policy test proves each answer without the server.
//
// The inviter is chosen by the bot's existing security check, as TortoiseBots does it: an owner, a group member, or
// a stranger the check allows. The core refuses to relay an offer to a bot that is guilded or holds a guild invite,
// so those two declines re-check the offer that is already in flight. A hired companion never signs: its player paid
// for it, and the charter it would fill is a stranger's.

#include <cstdint>

namespace tbhost
{
namespace charter
{

enum class OfferVerdict
{
    Accept,
    NoCharter,
    NotOffered,
    InGuild,
    AlreadyInvited,
    Hired,
    NoSecurity,
    NotAllowed,
};

struct OfferFacts
{
    bool petition = false;      // the charter the offer names still exists
    bool offered = false;       // the captured sender named this charter moments ago
    bool inGuild = false;       // the bot already belongs to a guild
    bool invited = false;       // the core holds a guild invite for the bot
    bool hired = false;         // a player hired the bot as a companion
    bool securityKnown = false; // the bot runs an engine AI, so its security check can answer
    bool allowed = false;       // that security check allows the sender
};

inline OfferVerdict DecideOffer(OfferFacts const& f)
{
    if (!f.petition)
        return OfferVerdict::NoCharter;
    if (!f.offered)
        return OfferVerdict::NotOffered;
    if (f.inGuild)
        return OfferVerdict::InGuild;
    if (f.invited)
        return OfferVerdict::AlreadyInvited;
    if (f.hired)
        return OfferVerdict::Hired;
    if (!f.securityKnown)
        return OfferVerdict::NoSecurity;
    if (!f.allowed)
        return OfferVerdict::NotAllowed;
    return OfferVerdict::Accept;
}

inline bool Accepted(OfferVerdict verdict)
{
    return verdict == OfferVerdict::Accept;
}

// The log token (`reason=`) of a decision.
inline char const* VerdictCode(OfferVerdict verdict)
{
    switch (verdict)
    {
        case OfferVerdict::Accept: return "accept";
        case OfferVerdict::NoCharter: return "no-charter";
        case OfferVerdict::NotOffered: return "not-offered";
        case OfferVerdict::InGuild: return "in-guild";
        case OfferVerdict::AlreadyInvited: return "already-invited";
        case OfferVerdict::Hired: return "hired";
        case OfferVerdict::NoSecurity: return "no-security";
        case OfferVerdict::NotAllowed: return "not-allowed";
    }
    return "not-allowed";
}

} // namespace charter
} // namespace tbhost
