// Pure tests for the alt-bot guild invite and charter decisions (TbHostAltGuildPure.h).
// Build & run:
//   g++ -std=c++17 -I. -Iforever/src forever/tools/test_alt_guild_pure.cpp -o /tmp/test_alt_guild_pure && /tmp/test_alt_guild_pure
#include "host/TbHostAltGuildPure.h"

#include <cassert>
#include <cstring>

using namespace tbhost::altguild;

namespace
{
InviteFacts OwnerInvite()
{
    InviteFacts f;
    f.inGuild = false;
    f.hasOwner = true;
    f.owner = true;
    f.invited = true;
    f.sameGuild = true;
    f.acceptable = true;
    return f;
}

CharterFacts OwnerCharter()
{
    CharterFacts f;
    f.hasOwner = true;
    f.owner = true;
    f.offered = true;
    f.petition = true;
    f.inGuild = false;
    f.invited = false;
    return f;
}
}

int main()
{
    // The owner's invite to an unguilded alt, from the guild the core left on the alt, is accepted.
    assert(DecideInvite(OwnerInvite()) == AltGuildVerdict::Accept);

    // A stranger's invite is never accepted, even with every other fact right.
    {
        InviteFacts f = OwnerInvite();
        f.owner = false;
        assert(DecideInvite(f) == AltGuildVerdict::NotOwner);
        assert(!VerdictAccepted(DecideInvite(f)));
    }

    // No owner Battle.net account (0) is refused, not treated as "any account".
    {
        InviteFacts f = OwnerInvite();
        f.hasOwner = false;
        f.owner = false;
        assert(DecideInvite(f) == AltGuildVerdict::NoOwner);
    }

    // An invite from a guild other than the id the core recorded is refused (a stale slot must not join the wrong guild).
    {
        InviteFacts f = OwnerInvite();
        f.sameGuild = false;
        assert(DecideInvite(f) == AltGuildVerdict::WrongGuild);
    }

    // An alt already in a guild is never moved by an invite.
    {
        InviteFacts f = OwnerInvite();
        f.inGuild = true;
        assert(DecideInvite(f) == AltGuildVerdict::InGuild);
    }

    // A refused team or a full guild is refused.
    {
        InviteFacts f = OwnerInvite();
        f.acceptable = false;
        assert(DecideInvite(f) == AltGuildVerdict::Rejected);
    }

    // Nothing outstanding: no accept.
    {
        InviteFacts f = OwnerInvite();
        f.invited = false;
        assert(DecideInvite(f) == AltGuildVerdict::Rejected);
    }

    // The owner's charter offered to an unguilded alt with no standing invite is signed.
    assert(DecideCharter(OwnerCharter()) == AltGuildVerdict::Accept);

    // A charter the owner's account owns but did not offer itself is never signed: the relayed signature-list packet
    // names no sender, so without the captured offer the alt cannot tell who sent it.
    {
        CharterFacts f = OwnerCharter();
        f.offered = false;
        assert(DecideCharter(f) == AltGuildVerdict::NotOffered);
        assert(!VerdictAccepted(DecideCharter(f)));
    }

    // A charter whose owner does not match the captured petition is refused.
    {
        CharterFacts f = OwnerCharter();
        f.owner = false;
        assert(DecideCharter(f) == AltGuildVerdict::NotOwner);
    }

    // A charter with no owner account behind it is refused.
    {
        CharterFacts f = OwnerCharter();
        f.hasOwner = false;
        assert(DecideCharter(f) == AltGuildVerdict::NoOwner);
    }

    // A charter that no longer exists is refused.
    {
        CharterFacts f = OwnerCharter();
        f.petition = false;
        assert(DecideCharter(f) == AltGuildVerdict::Rejected);
    }

    // An alt already in a guild cannot sign.
    {
        CharterFacts f = OwnerCharter();
        f.inGuild = true;
        assert(DecideCharter(f) == AltGuildVerdict::InGuild);
    }

    // An alt with a pending guild invite cannot sign (the core would leave it in a guild after the charter).
    {
        CharterFacts f = OwnerCharter();
        f.invited = true;
        assert(DecideCharter(f) == AltGuildVerdict::AlreadyInvited);
    }

    // A core invite with no queue behind it is stranded and cleared; a queued one, or one the alt cannot take, is not.
    {
        assert(StrandedInvite(false, true, false));
        assert(!StrandedInvite(false, true, true));
        assert(!StrandedInvite(false, false, false));
        assert(!StrandedInvite(true, true, false));
    }

    // An offer proof only pairs with a signature list that arrives moments later, and the wraparound of the ms clock
    // is not a reason to refuse (unsigned subtraction).
    {
        assert(CharterProofFresh(1000, 1000));
        assert(CharterProofFresh(1000, 1000 - kCharterProofMaxAgeMs));
        assert(!CharterProofFresh(1000, 1000 - kCharterProofMaxAgeMs - 1));
        assert(CharterProofFresh(16, 0xFFFFFFF0u));
    }

    // A rejected request (a stranger's, or one the core refused) leaves the owner's stored authorization in place;
    // a new offer the owner made replaces it, and a refusal with nothing stored is still recorded as a refusal.
    {
        assert(!ReplacesProof(false, true));
        assert(ReplacesProof(true, true));
        assert(ReplacesProof(true, false));
        assert(ReplacesProof(false, false));
    }

    // Every code is a distinct, non-empty log word.
    {
        assert(std::strcmp(VerdictCode(AltGuildVerdict::Accept), "accept") == 0);
        assert(std::strcmp(VerdictCode(AltGuildVerdict::NotOwner), "not-owner") == 0);
        assert(std::strcmp(VerdictCode(AltGuildVerdict::NoOwner), "no-owner") == 0);
        assert(std::strcmp(VerdictCode(AltGuildVerdict::NotOffered), "not-offered") == 0);
        assert(std::strcmp(VerdictCode(AltGuildVerdict::InGuild), "in-guild") == 0);
        assert(std::strcmp(VerdictCode(AltGuildVerdict::AlreadyInvited), "already-invited") == 0);
        assert(std::strcmp(VerdictCode(AltGuildVerdict::WrongGuild), "wrong-guild") == 0);
        assert(std::strcmp(VerdictCode(AltGuildVerdict::Rejected), "rejected") == 0);
    }

    return 0;
}
