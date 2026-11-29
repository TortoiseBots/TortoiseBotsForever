// WorldPacket as the alt-guild offer packet hook receives it: the socket's buffer, whose first four bytes are the
// client opcode the socket has already read (WorldSocket::ReadDataHandler), so rpos() sits at the payload — which
// is where the core's own OfferPetition::Read starts.
#pragma once

#include "ByteBuffer.h"
#include "Define.h"

class WorldPacket : public ByteBuffer
{
public:
    WorldPacket() = default;
    explicit WorldPacket(std::vector<uint8>&& buffer) noexcept : ByteBuffer(std::move(buffer)) { }
    WorldPacket(WorldPacket const& right) = default;
    WorldPacket& operator=(WorldPacket const& right) = default;
};
