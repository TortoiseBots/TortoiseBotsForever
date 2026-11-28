// ByteBuffer as the alt-guild offer packet test needs it (the core's ByteBuffer.h/ObjectGuid.cpp): a read position
// over a byte vector, little-endian numeric reads, the bit reader the guild-invite parser uses, and the core's packed
// guid form — a uint16 mask whose bit i says byte i of the 16-byte guid is present, written in byte order after the
// mask, and whose top bit (0x8000, the guid's type byte) must be set or the guid is empty and the sent bytes are
// dropped (ObjectGuid.cpp operator>>).
#pragma once

#include "Define.h"
#include "ObjectGuid.h"

#include <cstring>
#include <exception>
#include <string_view>
#include <vector>

class ByteBufferException : public std::exception
{
public:
    char const* what() const noexcept override { return "ByteBuffer: read past the end"; }
};

class ByteBuffer
{
public:
    static constexpr uint8 InitialBitPos = 8;

    ByteBuffer() = default;
    explicit ByteBuffer(std::vector<uint8>&& buffer) noexcept : _storage(std::move(buffer)), _wpos(_storage.size()) { }
    ByteBuffer(ByteBuffer const& right) = default;
    ByteBuffer& operator=(ByteBuffer const& right) = default;

    std::size_t rpos() const { return _rpos; }
    void rpos(std::size_t pos) { _rpos = pos; }
    std::size_t wpos() const { return _wpos; }
    std::size_t size() const { return _storage.size(); }
    uint8* data() { return _storage.data(); }
    uint8 const* data() const { return _storage.data(); }

    void ResetBitPos()
    {
        _bitpos = InitialBitPos;
        _curbitval = 0;
    }

    void append(void const* bytes, std::size_t length)
    {
        uint8 const* first = static_cast<uint8 const*>(bytes);
        _storage.insert(_storage.end(), first, first + length);
        _wpos = _storage.size();
    }

    void read(void* destination, std::size_t length)
    {
        if (_rpos + length > _storage.size())
            throw ByteBufferException{};
        ResetBitPos();
        std::memcpy(destination, _storage.data() + _rpos, length);
        _rpos += length;
    }

    template <typename T>
    T read()
    {
        T value{};
        read(&value, sizeof(value));
        return value;
    }

    uint8 const* ReadBytes(std::size_t length)
    {
        if (_rpos + length > _storage.size())
            throw ByteBufferException{};
        ResetBitPos();
        uint8 const* first = _storage.data() + _rpos;
        _rpos += length;
        return first;
    }

    std::string_view ReadString(std::size_t length)
    {
        uint8 const* bytes = ReadBytes(length);
        return { reinterpret_cast<char const*>(bytes), length };
    }

    // The core's bit reader: the first ReadBits pulls a byte and hands out its top bits.
    uint32 ReadBits(int32 bits)
    {
        uint32 value = 0;
        if (bits > 8 - int32(_bitpos))
        {
            int32 bitsInBuffer = 8 - int32(_bitpos);
            value = (_curbitval & ((UI64LIT(1) << bitsInBuffer) - 1)) << (bits - bitsInBuffer);
            bits -= bitsInBuffer;

            while (bits >= 8)
            {
                bits -= 8;
                value |= read<uint8>() << bits;
            }

            if (bits)
            {
                read(&_curbitval, 1);
                value |= (_curbitval >> (8 - bits)) & ((UI64LIT(1) << bits) - 1);
                _bitpos = bits;
            }
        }
        else
        {
            value = (_curbitval >> (8 - _bitpos - bits)) & ((UI64LIT(1) << bits) - 1);
            _bitpos += bits;
        }

        return value;
    }

    ByteBuffer& operator<<(uint16 value) { append(&value, sizeof(value)); return *this; }
    ByteBuffer& operator<<(uint32 value) { append(&value, sizeof(value)); return *this; }
    ByteBuffer& operator<<(uint64 value) { append(&value, sizeof(value)); return *this; }
    ByteBuffer& operator<<(int32 value) { append(&value, sizeof(value)); return *this; }

    ByteBuffer& operator>>(uint16& value) { value = read<uint16>(); return *this; }
    ByteBuffer& operator>>(uint32& value) { value = read<uint32>(); return *this; }
    ByteBuffer& operator>>(uint64& value) { value = read<uint64>(); return *this; }
    ByteBuffer& operator>>(int32& value) { value = read<int32>(); return *this; }
    ByteBuffer& operator>>(int64& value) { value = read<int64>(); return *this; }
    ByteBuffer& operator>>(int8& value) { value = read<int8>(); return *this; }

private:
    std::vector<uint8> _storage;
    std::size_t _rpos = 0;
    std::size_t _wpos = 0;
    uint8 _bitpos = InitialBitPos;
    uint8 _curbitval = 0;
};

// ObjectGuid.cpp operator<<: a uint16 mask over the guid's sixteen bytes, then every non-zero byte in order.
inline ByteBuffer& operator<<(ByteBuffer& buffer, ObjectGuid const& guid)
{
    uint16 mask = 0;
    uint8 sent[ObjectGuid::BytesSize] = {};
    std::size_t count = 0;
    for (std::size_t index = 0; index < ObjectGuid::BytesSize; ++index)
    {
        uint8 const byte = static_cast<uint8>(guid.data[index / 8] >> (8 * (index % 8)));
        if (!byte)
            continue;
        mask |= uint16(1u << index);
        sent[count++] = byte;
    }
    buffer << mask;
    buffer.append(sent, count);
    return buffer;
}

// ObjectGuid.cpp operator>>: read the mask, read popcount(mask) bytes, and rebuild the guid's sixteen bytes through
// the mask. A mask without bit 15 leaves an empty guid (the guid's type byte was not sent).
inline ByteBuffer& operator>>(ByteBuffer& buffer, ObjectGuid& guid)
{
    uint16 const mask = buffer.read<uint16>();
    std::size_t expected = 0;
    for (uint16 bits = mask; bits; bits >>= 1)
        expected += bits & 1;

    uint8 const* const sent = buffer.ReadBytes(expected);
    if (!(mask & 0x8000))
    {
        guid.Clear();
        return buffer;
    }

    guid.Clear();
    std::size_t read = 0;
    for (std::size_t index = 0; index < ObjectGuid::BytesSize; ++index)
    {
        uint8 byte = 0;
        if (mask & (1u << index))
            byte = sent[read++];
        guid.data[index / 8] |= uint64(byte) << (8 * (index % 8));
    }
    return buffer;
}
