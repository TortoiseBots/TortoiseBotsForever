// ObjectGuid as the alt-guild offer packet test needs it: the core's 16-byte guid (ObjectGuid.h: two uint64 halves,
// high word holding the type in its top six bits and the realm below it, low word holding the counter), the four
// methods the host reads, and the raw value the test checks a decoded guid against.
#pragma once

#include "Define.h"

#include <array>
#include <cstddef>

enum class HighGuid : uint32
{
    Null = 0,
    Uniq = 1,
    Player = 2,
    Item = 3,
};

class ObjectGuid
{
public:
    static constexpr std::size_t BytesSize = 16;

    ObjectGuid() = default;

    uint64 GetRawValue(std::size_t index) const { return data[index]; }
    void SetRawValue(uint64 high, uint64 low) { data[0] = low; data[1] = high; }
    void Clear() { data = {}; }

    HighGuid GetHigh() const { return HighGuid((data[1] >> 58) & 0x3F); }
    uint64 GetCounter() const { return data[0] & UI64LIT(0xFFFFFFFFFF); }
    bool IsEmpty() const { return data[0] == 0 && data[1] == 0; }
    bool IsItem() const { return GetHigh() == HighGuid::Item; }
    bool IsPlayer() const { return !IsEmpty() && GetHigh() == HighGuid::Player; }

    bool operator==(ObjectGuid const& right) const { return data == right.data; }
    bool operator!=(ObjectGuid const& right) const { return !(*this == right); }

    std::array<uint64, 2> data{};
};
