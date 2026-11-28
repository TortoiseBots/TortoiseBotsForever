// WorldPacket as the alt-guild offer packet hook receives it: the core's buffer with the opcode beside it. The
// buffer freed by the socket still begins with the four opcode bytes, and the socket has already read them
// (WorldSocket::ReadDataHandler), so rpos() sits at the payload — which is where the core's own
// OfferPetition::Read starts.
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

    uint32 GetOpcode() const { return _opcode; }
    void SetOpcode(uint32 opcode) { _opcode = opcode; }

private:
    uint32 _opcode = 0;
};
