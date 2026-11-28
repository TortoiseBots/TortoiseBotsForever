// The live shape of the player's charter offer at the packet hook (forever/src/host/TbHostAltGuild.h,
// detail::ParseClientOffer). CMSG_OFFER_PETITION is a queued client packet: the socket keeps the four opcode bytes at
// the front of the buffer and reads them before the session sees the packet (WorldSocket::ReadDataHandler), so the
// read position sits at the payload. The hook must read the two packed guids from there. Read from byte 0 instead and
// the opcode's first two bytes are taken as the guid mask — 0x0289 has no type byte, so the guid comes out empty and
// the owner's offer never reaches the alt (the live failure this fixture reproduces).
//
// The fixture is the packet forever-agent main wrote on forever-test2 for #359: raw opcode 0x3D0289, the charter item
// guid 0x0C011800000000000000000000000118, then the alt player guid 0x0801180000000000000000000000000B.
//
// Build & run:
//   g++ -std=c++17 -Iforever/tools/alt_guild_fakes -Iforever/src -I. forever/tools/test_alt_guild_offer.cpp
//       -o /tmp/test_alt_guild_offer && /tmp/test_alt_guild_offer
#include "ByteBuffer.h"
#include "ObjectGuid.h"
#include "WorldPacket.h"

#include "host/TbHostAltGuild.h"

#include <cassert>
#include <cstdio>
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

    std::puts("offer packet: PASS (the offer is read at the queued packet's read position)");
    return 0;
}
