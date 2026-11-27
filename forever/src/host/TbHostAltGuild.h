#pragma once

// Alt-bot guild offers (TBF #359): a player's own alt accepts the owner's guild invite and signs the owner's
// charter. The session copies the two packets into one slot per bot and the world tick decides and acts; nothing
// here runs on the sending thread except the copy.
//
// The cover is inline on purpose: forever/src/host/TbHost*.cpp is compiled only with the engine (SLICE1), while
// TbBotSession.cpp is in both builds and must forward the same two opcodes in either. The parser and the two
// slots are therefore header code without engine dependencies; LoadConfig/Tick live in the .cpp.
//
// The offer packets are read on a copy, in the order the core's own Write wrote them, inside a try/catch: a
// malformed packet drops the offer and logs once. No packet is parsed on the world thread.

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

namespace tbhost
{
namespace altguild
{

void LoadConfig();
bool Enabled();

// Any thread: copy the newest guild invite / petition offer for this bot into its slot (newest wins).
void NotePetitionOffer(ObjectGuid bot, WorldPacket const& packet);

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

struct OfferSlots
{
    std::mutex lock;
    std::unordered_map<std::uint32_t, std::string> invites;
    std::unordered_map<std::uint32_t, PetitionOffer> petitions;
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

} // namespace altguild
} // namespace tbhost
