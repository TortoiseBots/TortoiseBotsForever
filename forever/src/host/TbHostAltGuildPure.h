#pragma once

// Alt-bot guild invite and charter decisions (TBF #359): a player's own alt (a companion `.bot add` alt or an
// autonomous alt) may join the guild its owner invites it to and sign the charter its owner offers. Everything is
// passed in, so forever/tools/test_alt_guild_pure.cpp proves the answers without the server.
//
// Only the owner's Battle.net account is accepted; there is no GameMaster exception (an alt belongs to a real
// player, and a GM can invite with the core's own command). The invited guild id is compared too, so a stale
// offer cannot move the alt into a guild nobody invited it to. A charter needs the petition's owner to be the
// captured owner, and the alt must have neither a guild nor a standing invite (the core would join it to the
// invited guild right after the signature).

namespace tbhost
{
namespace altguild
{

enum class AltGuildVerdict
{
    Accept,
    NotOwner,
    NoOwner,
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
    bool owner = false;      // the petition's owner is that account (and the captured offer agrees)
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
    if (f.inGuild)
        return AltGuildVerdict::InGuild;
    if (f.invited)
        return AltGuildVerdict::AlreadyInvited;
    return AltGuildVerdict::Accept;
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
        case AltGuildVerdict::InGuild: return "in-guild";
        case AltGuildVerdict::AlreadyInvited: return "already-invited";
        case AltGuildVerdict::WrongGuild: return "wrong-guild";
        case AltGuildVerdict::Rejected: return "rejected";
    }
    return "rejected";
}

} // namespace altguild
} // namespace tbhost
