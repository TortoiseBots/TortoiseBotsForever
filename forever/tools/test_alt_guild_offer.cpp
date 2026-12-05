// Two fixtures for the alt-bot charter capture (forever/src/host/TbHostAltGuild.h):
//
// 1. The live shape of the player's charter offer at the packet hook (detail::ParseClientOffer). CMSG_OFFER_PETITION
//    is a queued client packet: the socket keeps the four opcode bytes at the front of the buffer and reads them
//    before the session sees the packet (WorldSocket::ReadDataHandler), so the read position sits at the payload.
//    The hook must read the two packed guids from there. Read from byte 0 instead and the opcode's first two bytes
//    are taken as the guid mask — 0x0289 has no type byte, so the guid comes out empty and the owner's offer never
//    reaches the alt (the live failure this fixture reproduces).
//
// 2. The offer slots: every charter offer keeps its own record and proof, keyed by the charter item, so an unrelated
//    offer arriving before the owner's is answered cannot replace it. The single-slot capture lost the owner's
//    charter to the next one (the failure the second fixture reproduces).
//
// The first fixture is the packet forever-agent main wrote on forever-test2 for #359: raw opcode 0x3D0289, the
// charter item guid 0x0C011800000000000000000000000118, then the alt player guid
// 0x0801180000000000000000000000000B.
//
// Build & run:
//   g++ -std=c++17 -Iforever/tools/alt_guild_fakes -Iforever/src -I. forever/tools/test_alt_guild_offer.cpp
//       -o /tmp/test_alt_guild_offer && /tmp/test_alt_guild_offer
#include "ByteBuffer.h"
#include "ObjectGuid.h"
#include "WorldPacket.h"

#include "host/TbHostAltGuild.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace
{
using tbhost::altguild::detail::ParseClientOffer;

// CMSG_OFFER_PETITION 0x3D0289 as the client sends it (little endian), then the two packed guids.
std::vector<uint8> QueuedOffer()
{
    return {
        0x89, 0x02, 0x3D, 0x00,                                  // the client opcode, still the buffer's first bytes
        0x03, 0xE0, 0x18, 0x01, 0x18, 0x01, 0x0C,                // the charter item: mask 0xE003, five bytes
        0x01, 0xE0, 0x0B, 0x18, 0x01, 0x08,                      // the alt player: mask 0xE001, four bytes
    };
}

WorldPacket Queued(std::vector<uint8> buffer)
{
    WorldPacket packet(std::move(buffer));
    assert(packet.read<uint32>() == 0x3D0289u);   // what WorldSocket::ReadDataHandler does with the opcode
    assert(packet.rpos() == 4);
    return packet;
}

ObjectGuid Guid(uint64 low, uint64 high)
{
    ObjectGuid guid;
    guid.data[0] = low;
    guid.data[1] = high;
    return guid;
}

ObjectGuid ItemGuid(uint64 counter) { return Guid(counter, UI64LIT(0x0C01180000000000)); }
ObjectGuid PlayerGuid(uint64 counter) { return Guid(counter, UI64LIT(0x0801180000000000)); }

// ObjectGuid.cpp operator<<: the mask of the guid's present bytes, then those bytes. The type byte's bit (0x8000)
// is set for every guid built here, so the copy decodes back to the same guid.
std::vector<uint8> Packed(ObjectGuid const& guid)
{
    uint16 mask = 0;
    for (std::size_t i = 0; i < ObjectGuid::BytesSize; ++i)
        if ((guid.data[i / 8] >> (8 * (i % 8))) & 0xFF)
            mask = uint16(mask | (1u << i));

    std::vector<uint8> out{ uint8(mask), uint8(mask >> 8) };
    for (std::size_t i = 0; i < ObjectGuid::BytesSize; ++i)
        if (mask & (1u << i))
            out.push_back(uint8(guid.data[i / 8] >> (8 * (i % 8))));
    return out;
}

// ServerPetitionShowSignatures::Write: the item, the owner, the owner's account, the petition id, the signature
// count. Only the first two are read by the capture; the rest is there so the packet is the real shape.
std::vector<uint8> PetitionList(ObjectGuid const& item, ObjectGuid const& owner)
{
    std::vector<uint8> const ownerBytes = Packed(owner);
    std::vector<uint8> const account = Packed(Guid(0x30, UI64LIT(0x0400000000000000)));
    std::vector<uint8> out = Packed(item);
    out.insert(out.end(), ownerBytes.begin(), ownerBytes.end());
    out.insert(out.end(), account.begin(), account.end());
    out.insert(out.end(), 8, uint8(0));
    return out;
}

// GuildInvite::Write: the four string lengths in 6/9/7/7 bits (top bits first, flushed to a byte), the two realm
// addresses, the guild guid, the old realm and old guild guid, five emblem values, the achievement points, then the
// four strings. Only the inviter name and the guild guid are kept by the capture.
std::vector<uint8> GuildInvitePacket(std::string const& inviter, ObjectGuid const& guild)
{
    std::string const guildName = "Guild";
    uint64 bits = 0;
    bits = (bits << 6) | inviter.size();
    bits = (bits << 9) | 0;
    bits = (bits << 7) | guildName.size();
    bits = (bits << 7) | 0;
    bits <<= 3; // 29 bits, flushed to four bytes
    std::vector<uint8> out{ uint8(bits >> 24), uint8(bits >> 16), uint8(bits >> 8), uint8(bits) };
    auto u32 = [&out](uint32 v) { for (int i = 0; i < 4; ++i) out.push_back(uint8(v >> (8 * i))); };
    u32(1);
    u32(1);
    std::vector<uint8> const guildBytes = Packed(guild);
    out.insert(out.end(), guildBytes.begin(), guildBytes.end());
    u32(0);
    std::vector<uint8> const noGuild = Packed(ObjectGuid());
    out.insert(out.end(), noGuild.begin(), noGuild.end());
    for (int i = 0; i < 6; ++i)
        u32(0);
    out.insert(out.end(), inviter.begin(), inviter.end());
    out.insert(out.end(), guildName.begin(), guildName.end());
    return out;
}

ObjectGuid GuildGuid(uint64 counter) { return Guid(counter, UI64LIT(0x1001180000000000)); }

void ResetBot(ObjectGuid bot)
{
    tbhost::altguild::detail::OfferSlots& slots = tbhost::altguild::detail::Slots();
    std::lock_guard<std::mutex> lock(slots.lock);
    slots.invites.erase(bot.GetCounter());
    slots.charters.erase(bot.GetCounter());
}
}

int main()
{
    // The live packet: the offer is read at the queued packet's read position, not at the buffer's first byte.
    {
        WorldPacket packet = Queued(QueuedOffer());
        ObjectGuid item;
        ObjectGuid target;
        assert(ParseClientOffer(packet, item, target));
        assert(item.IsItem());
        assert(item.GetCounter() == 0x118);
        assert(item.GetRawValue(1) == UI64LIT(0x0C01180000000000));
        assert(target.IsPlayer());
        assert(target.GetCounter() == 0x0B);
        assert(target.GetRawValue(1) == UI64LIT(0x0801180000000000));
    }

    // The same buffer read from byte 0 — the bug — takes the opcode as the guid mask and yields nothing at all: no
    // type byte, so the guid is empty and the offer is dropped silently.
    {
        WorldPacket packet = Queued(QueuedOffer());
        packet.rpos(0);
        ObjectGuid item;
        ObjectGuid target;
        packet >> item >> target;
        assert(item.IsEmpty());
        assert(target.IsEmpty());
    }

    // A packet whose read position is still 0 was not read by the core: its payload position is unknown, so it is
    // refused rather than guessed.
    {
        WorldPacket packet(QueuedOffer());
        ObjectGuid item;
        ObjectGuid target;
        assert(!ParseClientOffer(packet, item, target));
    }

    // A mask that promises more bytes than the packet holds is a parse failure, not an exception out of the hook.
    {
        std::vector<uint8> truncated = { 0x89, 0x02, 0x3D, 0x00, 0x03, 0xE0, 0x18 };
        WorldPacket packet(std::move(truncated));
        assert(packet.read<uint32>() == 0x3D0289u);
        ObjectGuid item;
        ObjectGuid target;
        assert(!ParseClientOffer(packet, item, target));
    }

    // An empty item guid (mask 0) is not an offer.
    {
        std::vector<uint8> noItem = {
            0x89, 0x02, 0x3D, 0x00,
            0x00, 0x00,                                            // the item: no bytes at all
            0x01, 0xE0, 0x0B, 0x18, 0x01, 0x08,                    // the alt player
        };
        WorldPacket packet(std::move(noItem));
        assert(packet.read<uint32>() == 0x3D0289u);
        ObjectGuid item;
        ObjectGuid target;
        assert(!ParseClientOffer(packet, item, target));
    }

    // An empty target is not an offer either.
    {
        std::vector<uint8> noTarget = {
            0x89, 0x02, 0x3D, 0x00,
            0x03, 0xE0, 0x18, 0x01, 0x18, 0x01, 0x0C,              // the charter item
            0x00, 0x00,                                            // the target: no bytes at all
        };
        WorldPacket packet(std::move(noTarget));
        assert(packet.read<uint32>() == 0x3D0289u);
        ObjectGuid item;
        ObjectGuid target;
        assert(!ParseClientOffer(packet, item, target));
    }

    // An unrelated charter offer arriving before the owner's is answered must not discard it: both lists wait, and
    // each pairs with the proof of its own charter (the single-slot capture kept only the last one).
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x0B);
        ObjectGuid const owner = PlayerGuid(0x0B);
        ObjectGuid const stranger = PlayerGuid(0x0C);
        ObjectGuid const ownerCharter = ItemGuid(0x118);
        ObjectGuid const strangerCharter = ItemGuid(0x119);
        ResetBot(bot);

        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            RecordProof(detail::Slots().charters[bot.GetCounter()], ownerCharter, owner, true, 1000);
        }
        WorldPacket ownerList(PetitionList(ownerCharter, owner));
        NotePetitionOffer(bot, ownerList);

        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            RecordProof(detail::Slots().charters[bot.GetCounter()], strangerCharter, stranger, false, 1001);
        }
        WorldPacket strangerList(PetitionList(strangerCharter, stranger));
        NotePetitionOffer(bot, strangerList);

        int seen = 0;
        bool ownerKept = false;
        bool strangerKept = false;
        bool strangerRefused = false;
        detail::PetitionOffer offer;
        detail::OfferProof proof;
        while (TakePetitionOffer(bot, offer, proof))
        {
            ++seen;
            if (offer.item == ownerCharter)
                ownerKept = proof.valid && proof.item == ownerCharter && proof.sender == owner;
            else if (offer.item == strangerCharter)
            {
                strangerKept = true;
                strangerRefused = !proof.valid && proof.sender == stranger;
            }
        }
        assert(seen == 2);
        assert(ownerKept);
        assert(strangerKept && strangerRefused);
        ResetBot(bot);
    }

    // A later request that cannot sign does not take over the owner's proof for the same charter.
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x0B);
        ObjectGuid const charter = ItemGuid(0x118);
        ResetBot(bot);
        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            detail::CharterOffers& pending = detail::Slots().charters[bot.GetCounter()];
            RecordProof(pending, charter, PlayerGuid(0x0B), true, 1000);
            RecordProof(pending, charter, PlayerGuid(0x0C), false, 1001);
            assert(pending.proofs.size() == 1);
            assert(pending.proofs.at(charter.GetRawValue(0)).valid);
            assert(pending.proofs.at(charter.GetRawValue(0)).sender == PlayerGuid(0x0B));
        }
        ResetBot(bot);
    }

    // A signature list the capture has no proof for could never be signed, so it is not kept.
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x0B);
        ResetBot(bot);
        WorldPacket orphanList(PetitionList(ItemGuid(0x200), PlayerGuid(0x0D)));
        NotePetitionOffer(bot, orphanList);
        detail::PetitionOffer offer;
        detail::OfferProof proof;
        assert(!TakePetitionOffer(bot, offer, proof));
        ResetBot(bot);
    }

    // A burst is bounded: at the cap an offer that can sign makes room by dropping one that cannot, and an offer
    // that cannot sign waits only while there is room. A stranger's burst therefore never keeps the owner's out.
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x0B);
        ResetBot(bot);
        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            detail::CharterOffers& pending = detail::Slots().charters[bot.GetCounter()];
            for (std::size_t i = 0; i < kMaxPendingCharterOffers; ++i)
                RecordProof(pending, ItemGuid(0x300 + i), PlayerGuid(0x10 + i), false, 1000);
            assert(pending.proofs.size() == kMaxPendingCharterOffers);

            RecordProof(pending, ItemGuid(0x400), PlayerGuid(0x0B), true, 1001);
            assert(pending.proofs.size() == kMaxPendingCharterOffers);
            assert(pending.proofs.count(ItemGuid(0x400).GetRawValue(0)) == 1);

            RecordProof(pending, ItemGuid(0x401), PlayerGuid(0x20), false, 1002);
            assert(pending.proofs.count(ItemGuid(0x401).GetRawValue(0)) == 0);
            assert(pending.proofs.size() == kMaxPendingCharterOffers);
        }
        ResetBot(bot);
    }

    // A bot every sender may authorize (a pool bot) can fill the capture with requests the core refused: their
    // proofs arrive at the offer, but no signature list follows, so the tick never drains them. At the cap those
    // requests give way to a newer offer, which still pairs with its own list.
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x0B);
        ObjectGuid const newcomer = PlayerGuid(0x30);
        ObjectGuid const newcomerCharter = ItemGuid(0x700);
        ResetBot(bot);
        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            detail::CharterOffers& pending = detail::Slots().charters[bot.GetCounter()];
            for (std::size_t i = 0; i < kMaxPendingCharterOffers; ++i)
                RecordProof(pending, ItemGuid(0x600 + i), PlayerGuid(0x10 + i), true, 1000);
            assert(pending.proofs.size() == kMaxPendingCharterOffers);

            RecordProof(pending, newcomerCharter, newcomer, true, 1001);
            assert(pending.proofs.size() == kMaxPendingCharterOffers);
            assert(pending.proofs.count(newcomerCharter.GetRawValue(0)) == 1);
        }

        WorldPacket newcomerList(PetitionList(newcomerCharter, newcomer));
        NotePetitionOffer(bot, newcomerList);
        detail::PetitionOffer offer;
        detail::OfferProof proof;
        assert(TakePetitionOffer(bot, offer, proof));
        assert(offer.item == newcomerCharter);
        assert(proof.valid && proof.sender == newcomer);
        ResetBot(bot);
    }

    // The cap still bounds real work: offers already waiting for the tick keep their proofs, and one more waits for
    // the next tick instead of pushing a waiting offer out.
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x0B);
        ResetBot(bot);
        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            detail::CharterOffers& pending = detail::Slots().charters[bot.GetCounter()];
            for (std::size_t i = 0; i < kMaxPendingCharterOffers; ++i)
                RecordProof(pending, ItemGuid(0x800 + i), PlayerGuid(0x40 + i), true, 1000);
        }
        for (std::size_t i = 0; i < kMaxPendingCharterOffers; ++i)
        {
            WorldPacket list(PetitionList(ItemGuid(0x800 + i), PlayerGuid(0x40 + i)));
            NotePetitionOffer(bot, list);
        }
        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            detail::CharterOffers& pending = detail::Slots().charters[bot.GetCounter()];
            assert(pending.offers.size() == kMaxPendingCharterOffers);
            RecordProof(pending, ItemGuid(0x900), PlayerGuid(0x50), true, 1001);
            assert(pending.proofs.size() == kMaxPendingCharterOffers);
            assert(pending.proofs.count(ItemGuid(0x900).GetRawValue(0)) == 0);
        }
        ResetBot(bot);
    }

    // An offer whose proof expired is no longer pending: it could only refuse, so it must not take the tick's one
    // charter answer or leave a fresh offer waiting behind it.
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x0B);
        ObjectGuid const owner = PlayerGuid(0x0B);
        ObjectGuid const expiredCharter = ItemGuid(0x500);
        ObjectGuid const freshCharter = ItemGuid(0x501);
        ResetBot(bot);

        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            RecordProof(detail::Slots().charters[bot.GetCounter()], expiredCharter, owner, true, 1000);
        }
        WorldPacket expiredList(PetitionList(expiredCharter, owner));
        NotePetitionOffer(bot, expiredList);

        {
            std::lock_guard<std::mutex> lock(detail::Slots().lock);
            RecordProof(detail::Slots().charters[bot.GetCounter()], freshCharter, owner, true,
                1000 + kCharterProofMaxAgeMs + 1);
        }
        WorldPacket freshList(PetitionList(freshCharter, owner));
        NotePetitionOffer(bot, freshList);

        detail::PetitionOffer offer;
        detail::OfferProof proof;
        assert(TakePetitionOffer(bot, offer, proof));
        assert(offer.item == freshCharter);
        assert(proof.valid && proof.sender == owner);
        assert(!TakePetitionOffer(bot, offer, proof));
        ResetBot(bot);
    }

    // The guild invite capture: the sender is kept with the guild its invite named, consumed once, replaced by every
    // later invite (one that cannot be read clears it), and dropped by ForgetGuildInvite (a sink turned off, the free
    // leg's answer). A stale sender is therefore never left to be paired with a later invite.
    {
        using namespace tbhost::altguild;
        ObjectGuid const bot = PlayerGuid(0x51);
        ResetBot(bot);

        WorldPacket pally(GuildInvitePacket("Pally", GuildGuid(77)));
        NoteGuildInvite(bot, pally);
        std::string name;
        std::uint64_t guild = 0;
        assert(TakeGuildInvite(bot, name, &guild));
        assert(name == "Pally" && guild == 77);
        assert(!TakeGuildInvite(bot, name, &guild)); // consumed: one invite is answered once

        // Newest wins, with its own guild.
        NoteGuildInvite(bot, pally);
        WorldPacket quinn(GuildInvitePacket("Quinn", GuildGuid(78)));
        NoteGuildInvite(bot, quinn);
        assert(TakeGuildInvite(bot, name, &guild));
        assert(name == "Quinn" && guild == 78);

        // A later invite that cannot be read clears the earlier sender instead of leaving it for the next tick.
        NoteGuildInvite(bot, pally);
        std::vector<uint8> broken = GuildInvitePacket("Quinn", GuildGuid(77));
        broken.resize(10);
        WorldPacket truncated(std::move(broken));
        NoteGuildInvite(bot, truncated);
        assert(!TakeGuildInvite(bot, name, &guild));

        // ForgetGuildInvite drops it (the sink going off, the free leg answering by guild alone).
        NoteGuildInvite(bot, pally);
        ForgetGuildInvite(bot);
        assert(!TakeGuildInvite(bot, name, &guild));

        // The owned-alt leg's reader still gets the name alone.
        NoteGuildInvite(bot, pally);
        assert(TakeGuildInvite(bot, name));
        assert(name == "Pally");
        ResetBot(bot);
    }

    std::puts("offer packet: PASS (the offer is read at the queued packet's read position)");
    std::puts("guild invite capture: PASS (sender kept with its guild, consumed once, cleared by a bad packet and by ForgetGuildInvite)");
    std::puts("charter offers: PASS (one record per charter; an unrelated offer never discards the owner's)");
    return 0;
}
