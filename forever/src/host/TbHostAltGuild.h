#pragma once

// Guild offers for bots: an owned alt accepts the owner's guild invite and signs the owner's charter behind its own
// switch, and any other bot answers a charter offer through the security-check service (host/TbHostCharterSign). The
// session copies the packets into the bot's slots (one guild invite, and one record per offered charter) and the
// world tick decides and acts; nothing here runs on the sending thread except the copy.
//
// The cover is inline on purpose: forever/src/host/TbHost*.cpp is compiled only with the engine (SLICE1), while
// TbBotSession.cpp is in both builds and must forward the same two opcodes in either. The parsers and the slots
// are therefore header code without engine dependencies; LoadConfig/Tick live in the .cpp.
//
// The offer packets are read on a copy, in the order the core's own Write wrote them, inside a try/catch: a
// malformed packet drops the offer and logs once. The two the bot receives are server packets, whose payload starts
// at byte 0; the offer the player sends is a queued client packet, which still carries its four opcode bytes at the
// front, so it is read at the packet's own read position (ParseClientOffer).
//
// A guild invite names its inviter, so the tick resolves that player and checks the guild and the account. The
// signature-list packet a petition offer becomes names no sender at all, and the core relays an offer for any
// petition item anybody names: so the sender is taken from the offering session itself (OnPacket, the core's
// packet hook) and kept as a short-lived proof next to the slots. Without a proof from the alt owner's own
// session, for that same charter, the tick refuses to sign.

#include "ObjectGuid.h"
#include "host/TbHostAltGuildPure.h"

#include "ByteBuffer.h"
#include "Log.h"
#include "WorldPacket.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

class Player;
class WorldSession;

namespace tbhost
{
namespace altguild
{

void LoadConfig();
bool Enabled();

// Any thread: copy the newest guild invite / petition offer for this bot into its slot (the newest invite wins; a
// charter offer is kept beside the other pending ones, one per charter item).
void NoteGuildInvite(ObjectGuid bot, WorldPacket const& packet);
void NotePetitionOffer(ObjectGuid bot, WorldPacket const& packet);

// ServerScript::OnPacketReceive (world thread, before the core's handler reads the packet): records which
// session offered a charter to which bot, because the packet the bot receives does not say. Proofs are kept per
// charter item, so an unrelated offer cannot replace a pending one or take over its proof. For an owned alt, only
// the alt owner's own session records a proof that can sign; a request from anybody else records a proof that can
// only refuse, and never replaces an owner's proof already stored. A new owner offer replaces the stored proof for
// that charter. For a bot that is not an owned alt the sender is the authorization itself: the world tick asks the
// bot's security check about that player before signing.
void OnPacket(WorldSession* session, WorldPacket const& packet);

// World thread: consume the bot's slots, decide and act through the guild seams. Bounded to one offer of each
// kind per tick, and only when the switch is on.
void Tick(Player* bot);
void Forget(ObjectGuid bot);

namespace detail
{
struct PetitionOffer
{
    ObjectGuid item;
    ObjectGuid owner;
};

// The offering session's answer to "who sent this signature list": the charter it named, the character whose
// session sent the offer, and when. An offer from anybody but the owner is stored with valid=false, so it can
// only refuse, never sign; it does not replace a valid proof already stored.
struct OfferProof
{
    ObjectGuid item;
    ObjectGuid sender;
    std::uint32_t atMs = 0;
    bool valid = false;
};

// One bot's charter offers, keyed by the charter item, each with the proof of the offer that caused it. A later
// offer for another charter therefore never replaces a pending one or takes over its proof, and every list pairs
// with the proof of its own charter.
struct CharterOffers
{
    std::unordered_map<std::uint64_t, PetitionOffer> offers;
    std::unordered_map<std::uint64_t, OfferProof> proofs;
};

// One captured guild invite: who sent it (the core keeps only the guild id) and the guild it invites to, so the
// sender is only ever paired with the core's standing invite to that same guild.
struct InviteCapture
{
    std::string inviter;
    std::uint64_t guildId = 0;
};

struct OfferSlots
{
    std::mutex lock;
    std::unordered_map<std::uint32_t, InviteCapture> invites;
    std::unordered_map<std::uint32_t, CharterOffers> charters;
};

inline OfferSlots& Slots()
{
    static OfferSlots slots;
    return slots;
}

inline void LogMalformedOnce(char const* kind)
{
    static std::atomic<bool> logged{ false };
    if (!logged.exchange(true, std::memory_order_relaxed))
        TC_LOG_WARN("tortoisebots", "[W9] alt-guild malformed-packet kind={}", kind);
}

// CMSG_OFFER_PETITION's payload (PetitionPackets.cpp OfferPetition::Read): the charter item's guid, then the target
// player's. The hook is handed the packet as the socket queued it: its four opcode bytes are still the buffer's
// first bytes and the read position already sits past them (WorldSocket::ReadDataHandler reads the opcode there),
// which is where the core's own Read() begins. The copy is therefore read from that position and never rewound to
// byte 0: at byte 0 the opcode's first two bytes read as a guid mask whose top byte bit is clear, so the guid comes
// out empty and the offer is dropped without a trace. `data()` and `size()` include the opcode for the same reason.
inline bool ParseClientOffer(WorldPacket const& packet, ObjectGuid& item, ObjectGuid& target)
{
    try
    {
        WorldPacket in(packet);
        if (in.rpos() == 0 || in.rpos() >= in.size())
            return false;
        in >> item >> target;
        return !item.IsEmpty() && !target.IsEmpty();
    }
    catch (ByteBufferException const&)
    {
        LogMalformedOnce("charter-offer");
        return false;
    }
}

// GuildInvite::Write (Server/Packets/GuildPackets.cpp): name bits (6), surname bits (9), guild bits (7), old guild
// bits (7), flush, then the two realm addresses, the guild guid, the old realm and old guild guid, five uint32
// emblem/border values, the achievement points, then the four strings in that order.
inline bool ParseGuildInvite(WorldPacket const& packet, std::string& inviterName, std::uint64_t* invitedGuild = nullptr)
{
    try
    {
        WorldPacket in(packet);
        in.rpos(0);
        in.ResetBitPos();
        std::uint32_t inviterNameLen = in.ReadBits(6);
        std::uint32_t inviterSurnameLen = in.ReadBits(9);
        std::uint32_t guildNameLen = in.ReadBits(7);
        std::uint32_t oldGuildNameLen = in.ReadBits(7);

        std::uint32_t inviterRealm = 0;
        std::uint32_t guildRealm = 0;
        ObjectGuid guildGuid;
        std::uint32_t oldGuildRealm = 0;
        ObjectGuid oldGuildGuid;
        std::uint32_t emblemStyle = 0;
        std::uint32_t emblemColor = 0;
        std::uint32_t borderStyle = 0;
        std::uint32_t borderColor = 0;
        std::uint32_t background = 0;
        std::int32_t achievementPoints = 0;
        in >> inviterRealm >> guildRealm >> guildGuid >> oldGuildRealm >> oldGuildGuid
           >> emblemStyle >> emblemColor >> borderStyle >> borderColor >> background >> achievementPoints;

        std::string_view const inviter = in.ReadString(inviterNameLen);
        std::string_view const inviterSurname = in.ReadString(inviterSurnameLen);
        std::string_view const guildName = in.ReadString(guildNameLen);
        std::string_view const oldGuildName = in.ReadString(oldGuildNameLen);

        (void)inviterRealm;
        (void)guildRealm;
        (void)oldGuildRealm;
        (void)oldGuildGuid;
        (void)emblemStyle;
        (void)emblemColor;
        (void)borderStyle;
        (void)borderColor;
        (void)background;
        (void)achievementPoints;
        (void)inviterSurname;
        (void)guildName;
        (void)oldGuildName;

        if (inviter.empty())
            return false;
        inviterName.assign(inviter);
        if (invitedGuild)
            *invitedGuild = guildGuid.GetCounter();
        return true;
    }
    catch (ByteBufferException const&)
    {
        LogMalformedOnce("guild-invite");
        return false;
    }
}

// ServerPetitionShowSignatures::Write (Server/Packets/PetitionPackets.cpp): the item guid, the owner guid, the
// owner's account guid, the petition id, then the signature count and its entries. Only the first two are needed;
// the rest is read so a short packet is a parse failure, not a silently accepted offer.
inline bool ParsePetitionOffer(WorldPacket const& packet, ObjectGuid& item, ObjectGuid& owner)
{
    try
    {
        WorldPacket in(packet);
        in.rpos(0);

        ObjectGuid ownerAccountId;
        std::int32_t petitionId = 0;
        std::uint32_t signatures = 0;
        in >> item >> owner >> ownerAccountId >> petitionId >> signatures;
        (void)ownerAccountId;
        (void)petitionId;
        (void)signatures;
        return !item.IsEmpty() && !owner.IsEmpty();
    }
    catch (ByteBufferException const&)
    {
        LogMalformedOnce("petition-offer");
        return false;
    }
}

// World thread (the offering player's), under the slot lock: record the session behind one charter offer. The proof
// pairs only with its own charter's list; a request that cannot authorize a signature never replaces one that can.
// A bot holds at most kMaxPendingCharterOffers offers, so a burst from unrelated players cannot grow the capture
// without limit: at the cap only an offer that can sign makes room, and it drops one that cannot, else the oldest
// request that never got a signature list, so neither an unrelated offer nor a run of requests the core refused
// keeps the owner's own offer out. An offer whose proof expired or was dropped goes with it: without its proof it
// could only refuse, so it must not hold up a later tick either.
inline void RecordProof(CharterOffers& pending, ObjectGuid item, ObjectGuid sender, bool authorized,
    std::uint32_t nowMs)
{
    for (auto it = pending.proofs.begin(); it != pending.proofs.end();)
    {
        if (CharterProofFresh(nowMs, it->second.atMs))
        {
            ++it;
            continue;
        }
        pending.offers.erase(it->first);
        it = pending.proofs.erase(it);
    }

    std::uint64_t const key = item.GetRawValue(0);
    auto const stored = pending.proofs.find(key);
    bool const storedAuthorized = stored != pending.proofs.end() && stored->second.valid;
    if (!ReplacesProof(authorized, storedAuthorized))
        return;

    if (stored == pending.proofs.end() && pending.proofs.size() >= kMaxPendingCharterOffers)
    {
        if (!authorized)
            return;
        auto victim = pending.proofs.end();
        for (auto it = pending.proofs.begin(); it != pending.proofs.end(); ++it)
        {
            if (!it->second.valid)
            {
                victim = it;
                break;
            }
        }
        // Every stored proof can sign: a request whose signature list never came (the core refused it) is the next
        // to give way, since dropping it costs only that answer while refusing this offer can lose the one that signs.
        if (victim == pending.proofs.end())
            for (auto it = pending.proofs.begin(); it != pending.proofs.end(); ++it)
                if (pending.offers.find(it->first) == pending.offers.end())
                {
                    victim = it;
                    break;
                }
        if (victim == pending.proofs.end())
            return;
        pending.offers.erase(victim->first);
        pending.proofs.erase(victim);
    }

    OfferProof proof;
    proof.item = item;
    proof.sender = sender;
    proof.atMs = nowMs;
    proof.valid = authorized;
    pending.proofs[key] = proof;
}

} // namespace detail

inline void NoteGuildInvite(ObjectGuid bot, WorldPacket const& packet)
{
    detail::InviteCapture capture;
    bool const parsed = detail::ParseGuildInvite(packet, capture.inviter, &capture.guildId);

    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    // Every invite the bot receives replaces the slot: one that cannot be read clears it, so the sender of an
    // earlier invite is never left to be paired with this one.
    if (!parsed)
    {
        slots.invites.erase(bot.GetCounter());
        return;
    }
    slots.invites[bot.GetCounter()] = std::move(capture);
}

// Any thread: drop the bot's captured invite sender (its capture was switched off, or a leg that does not read the
// sender answered the invite), so a later invite is never judged by it.
inline void ForgetGuildInvite(ObjectGuid bot)
{
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    slots.invites.erase(bot.GetCounter());
}

inline void NotePetitionOffer(ObjectGuid bot, WorldPacket const& packet)
{
    detail::PetitionOffer offer;
    if (!detail::ParsePetitionOffer(packet, offer.item, offer.owner))
        return;

    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    auto pending = slots.charters.find(bot.GetCounter());
    if (pending == slots.charters.end())
        return;

    // The hook sees every offer before the core answers it, so a list without a recorded proof for its charter has
    // no sender to check and could never be signed: it is not kept.
    std::uint64_t const key = offer.item.GetRawValue(0);
    if (pending->second.proofs.find(key) == pending->second.proofs.end())
        return;
    pending->second.offers[key] = offer;
}

// World thread: the newest guild invite this bot received, consumed so one invite is answered once.
// The guild id the invite named comes back too when asked for, so the caller can pair the sender with the core's
// standing invite to that guild only.
inline bool TakeGuildInvite(ObjectGuid bot, std::string& inviterName, std::uint64_t* invitedGuild = nullptr)
{
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    auto it = slots.invites.find(bot.GetCounter());
    if (it == slots.invites.end())
        return false;
    inviterName = std::move(it->second.inviter);
    if (invitedGuild)
        *invitedGuild = it->second.guildId;
    slots.invites.erase(it);
    return true;
}

// World thread: one charter offer this bot received, with the proof of that same charter, consumed so one list is
// answered once. Several offers can wait at once; the tick still answers one per tick.
inline bool TakePetitionOffer(ObjectGuid bot, detail::PetitionOffer& offer, detail::OfferProof& proof)
{
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    auto pending = slots.charters.find(bot.GetCounter());
    if (pending == slots.charters.end() || pending->second.offers.empty())
        return false;

    auto const it = pending->second.offers.begin();
    std::uint64_t const key = it->first;
    offer = it->second;
    proof = detail::OfferProof{};
    if (auto p = pending->second.proofs.find(key); p != pending->second.proofs.end())
    {
        proof = p->second;
        pending->second.proofs.erase(p);
    }
    pending->second.offers.erase(it);
    return true;
}

} // namespace altguild
} // namespace tbhost
