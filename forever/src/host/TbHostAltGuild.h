#pragma once

// Guild offers for bots: an owned alt accepts the owner's guild invite and signs the owner's charter behind its own
// switch, and any other bot answers a charter offer through the security-check service (host/TbHostCharterSign). The
// session copies the packets into one slot per bot and the world tick decides and acts; nothing here runs on the
// sending thread except the copy.
//
// The cover is inline on purpose: forever/src/host/TbHost*.cpp is compiled only with the engine (SLICE1), while
// TbBotSession.cpp is in both builds and must forward the same two opcodes in either. The parser and the two
// slots are therefore header code without engine dependencies; LoadConfig/Tick live in the .cpp.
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

// Any thread: copy the newest guild invite / petition offer for this bot into its slot (newest wins).
void NoteGuildInvite(ObjectGuid bot, WorldPacket const& packet);
void NotePetitionOffer(ObjectGuid bot, WorldPacket const& packet);

// ServerScript::OnPacketReceive (world thread, before the core's handler reads the packet): records which
// session offered a charter to which bot, because the packet the bot receives does not say. For an owned alt, only
// the alt owner's own session records a proof that can sign; a request from anybody else records a proof that can
// only refuse, and never replaces an owner's proof already stored. A new owner offer replaces the stored proof. For
// a bot that is not an owned alt the sender is the authorization itself: the world tick asks the bot's security
// check about that player before signing.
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

struct OfferSlots
{
    std::mutex lock;
    std::unordered_map<std::uint32_t, std::string> invites;
    std::unordered_map<std::uint32_t, PetitionOffer> petitions;
    std::unordered_map<std::uint32_t, OfferProof> proofs;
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
inline bool ParseGuildInvite(WorldPacket const& packet, std::string& inviterName)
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
        (void)guildGuid;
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
} // namespace detail

inline void NoteGuildInvite(ObjectGuid bot, WorldPacket const& packet)
{
    std::string inviterName;
    if (!detail::ParseGuildInvite(packet, inviterName))
        return;

    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    slots.invites[bot.GetCounter()] = std::move(inviterName);
}

inline void NotePetitionOffer(ObjectGuid bot, WorldPacket const& packet)
{
    detail::PetitionOffer offer;
    if (!detail::ParsePetitionOffer(packet, offer.item, offer.owner))
        return;

    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    slots.petitions[bot.GetCounter()] = offer;
}

// World thread: the newest guild invite this bot received, consumed so one invite is answered once.
inline bool TakeGuildInvite(ObjectGuid bot, std::string& inviterName)
{
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    auto it = slots.invites.find(bot.GetCounter());
    if (it == slots.invites.end())
        return false;
    inviterName = std::move(it->second);
    slots.invites.erase(it);
    return true;
}

// World thread: the newest charter offer this bot received and the proof of who sent it, if any. The proof is
// consumed even without an offer: it is an offer event, not a standing permission.
inline bool TakePetitionOffer(ObjectGuid bot, detail::PetitionOffer& offer, detail::OfferProof& proof)
{
    detail::OfferSlots& slots = detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    std::uint32_t const key = bot.GetCounter();
    bool haveOffer = false;
    if (auto it = slots.petitions.find(key); it != slots.petitions.end())
    {
        offer = it->second;
        slots.petitions.erase(it);
        haveOffer = true;
    }
    if (auto it = slots.proofs.find(key); it != slots.proofs.end())
    {
        proof = it->second;
        slots.proofs.erase(it);
    }
    return haveOffer;
}

} // namespace altguild
} // namespace tbhost
