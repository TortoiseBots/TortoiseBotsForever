#pragma once
#include <cstdint>

enum class HighGuid : uint32_t { Player = 0 };

class ObjectGuid
{
public:
    ObjectGuid() = default;
    explicit ObjectGuid(uint32_t low) : _low(low) {}

    template <HighGuid>
    static ObjectGuid Create(uint32_t low) { return ObjectGuid(low); }

    uint32_t GetCounter() const { return _low; }
    bool IsEmpty() const { return _low == 0; }
    bool operator==(ObjectGuid const& other) const { return _low == other._low; }
    bool operator!=(ObjectGuid const& other) const { return _low != other._low; }

private:
    uint32_t _low = 0;
};
