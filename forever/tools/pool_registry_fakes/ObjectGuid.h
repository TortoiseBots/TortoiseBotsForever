// ObjectGuid for the standalone pool test: the counter is all the pool uses (the character cache's answers and the guid a
// created character is stored under).
#pragma once

#include "Define.h"

class ObjectGuid
{
public:
    ObjectGuid() = default;
    explicit ObjectGuid(uint64 counter) : _counter(counter) {}

    bool IsEmpty() const { return !_counter; }
    uint64 GetCounter() const { return _counter; }

private:
    uint64 _counter = 0;
};
