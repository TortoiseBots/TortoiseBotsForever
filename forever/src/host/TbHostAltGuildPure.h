#pragma once

// Alt-bot guild invite and charter decisions (TBF #359): a player's own alt (a companion `.bot add` alt or an
// autonomous alt) may join the guild its owner invites it to and sign the charter its owner offers. Everything is
// passed in, so forever/tools/test_alt_guild_pure.cpp proves the answers without the server.
//
// Only the Battle.net account that owns the alt's character is accepted, never the account that added it to the
// bot list (a GameMaster may add another player's character), and there is no GameMaster exception. The invited
// guild id is compared too, so a stale offer cannot move the alt into a guild nobody invited it to. A charter
// needs the petition's owner to be that account, a captured offer the owner itself made, and the alt must have
// neither a guild nor a standing invite (the core would join it to the invited guild right after the signature).

#include <cstdint>

namespace tbhost
{
namespace altguild
{

enum class AltGuildVerdict
{
    Accept,
    NotOwner,
    NoOwner,
    NotOffered,
    InGuild,
    AlreadyInvited,
    WrongGuild,
    Rejected,
};

struct InviteFacts
{
    bool inGuild = false;   // the alt already belongs to a guild
    bool hasOwner = false;  // the alt's owner Battle.net account resolved (0 is no owner)
    bool owner = false;     // the inviter's session is that Battle.net account
    bool invited = false;   // the core holds an invite for the alt
    bool sameGuild = false; // the inviter's guild is the guild the core invited to
    bool acceptable = false; // same side (or two-side guilds) and below the member limit
};

inline AltGuildVerdict DecideInvite(InviteFacts const& f)
{
    if (f.inGuild)
        return AltGuildVerdict::InGuild;
    if (!f.hasOwner)
        return AltGuildVerdict::NoOwner;
    if (!f.owner)
        return AltGuildVerdict::NotOwner;
    if (!f.invited)
        return AltGuildVerdict::Rejected;
    if (!f.sameGuild)
        return AltGuildVerdict::WrongGuild;
    if (!f.acceptable)
        return AltGuildVerdict::Rejected;
    return AltGuildVerdict::Accept;
}

struct CharterFacts
{
    bool hasOwner = false;   // the alt's owner Battle.net account resolved
    bool owner = false;      // the petition's owner character belongs to that account
    bool offered = false;    // the captured offer came from the owner's own session, for this charter
    bool petition = false;   // the petition still exists
    bool inGuild = false;    // the alt already belongs to a guild
    bool invited = false;    // the core holds a guild invite for the alt
};

inline AltGuildVerdict DecideCharter(CharterFacts const& f)
{
    if (!f.petition)
        return AltGuildVerdict::Rejected;
    if (!f.hasOwner)
        return AltGuildVerdict::NoOwner;
    if (!f.owner)
        return AltGuildVerdict::NotOwner;
    if (!f.offered)
        return AltGuildVerdict::NotOffered;
    if (f.inGuild)
        return AltGuildVerdict::InGuild;
    if (f.invited)
        return AltGuildVerdict::AlreadyInvited;
    return AltGuildVerdict::Accept;
}

// The core keeps its own guild invite on the alt and refuses a new invite or any charter offer while it is set.
// An invite with no queued offer behind it (the capture was off when it arrived, or its queue was dropped when
// the switch went off) can no longer be authenticated, so it is cleared rather than left blocking the owner.
inline bool StrandedInvite(bool inGuild, bool invited, bool queued)
{
    return !inGuild && invited && !queued;
}

// A charter offer is a moment, not a standing permission: the proof the capture keeps is the offering session's,
// and it may only pair with the signature list the core sends for that same offer. The signature list packet
// names no sender, so an old proof must not sign a list somebody else caused.
inline constexpr std::uint32_t kCharterProofMaxAgeMs = 30000;

inline bool CharterProofFresh(std::uint32_t nowMs, std::uint32_t offeredMs)
{
    return static_cast<std::uint32_t>(nowMs - offeredMs) <= kCharterProofMaxAgeMs;
}

// Whether a newly seen offer request replaces the proof (the authorization) already stored for the alt. A request
// that cannot authorize a signature must not erase one the owner already gave: the core refuses an offer across
// factions, or to an alt that already has a guild or an invite, without sending the alt a signature list, so
// overwriting it would drop the owner's still-matching offer. A new offer the owner itself made replaces it.
inline bool ReplacesProof(bool offerAuthorized, bool storedAuthorized)
{
    return offerAuthorized || !storedAuthorized;
}

inline bool VerdictAccepted(AltGuildVerdict verdict)
{
    return verdict == AltGuildVerdict::Accept;
}

// The log token (`reason=`) of a decision.
inline char const* VerdictCode(AltGuildVerdict verdict)
{
    switch (verdict)
    {
        case AltGuildVerdict::Accept: return "accept";
        case AltGuildVerdict::NotOwner: return "not-owner";
        case AltGuildVerdict::NoOwner: return "no-owner";
        case AltGuildVerdict::NotOffered: return "not-offered";
        case AltGuildVerdict::InGuild: return "in-guild";
        case AltGuildVerdict::AlreadyInvited: return "already-invited";
        case AltGuildVerdict::WrongGuild: return "wrong-guild";
        case AltGuildVerdict::Rejected: return "rejected";
    }
    return "rejected";
}

} // namespace altguild
} // namespace tbhost
