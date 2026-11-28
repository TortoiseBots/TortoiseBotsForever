#pragma once
#include <cstdint>

class ObjectGuid
{
public:
    ObjectGuid() = default;
    explicit ObjectGuid(uint32_t low) : _low(low) {}
    uint32_t GetCounter() const { return _low; }
    bool IsEmpty() const { return _low == 0; }
    bool operator==(ObjectGuid const& other) const { return _low == other._low; }
    bool operator!=(ObjectGuid const& other) const { return _low != other._low; }
private:
    uint32_t _low = 0;
};
