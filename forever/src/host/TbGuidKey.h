// A 64-bit key for an ObjectGuid, for the engine's in-memory maps and log lines (strategy/values, strategy/triggers).
//
// A guid is 128 bits, so the key is the hash std::hash<ObjectGuid> gives (FNV-1a over the 16 bytes), 0 for the empty guid.
// Same guid, same key, in this process only. NOT reversible: nothing may rebuild an ObjectGuid from it.
#pragma once

#include "Define.h"
#include "ObjectGuid.h"

#include <functional>

namespace TortoiseBots
{
namespace guid
{
inline uint64 Key(ObjectGuid const& guid)
{
    return guid.IsEmpty() ? 0 : uint64(std::hash<ObjectGuid>()(guid));
}

// A guid for "this kind of thing, this template entry, this number", as GuidPosition builds it to ask about a template
// (faction, name). A world object guid carries the entry and the counter with map id 0; a player or item guid carries the
// counter alone. It is a guid-shaped record of the three numbers: it names no live object.
inline ObjectGuid FromNumbers(HighGuid hi, uint32 entry, uint32 counter)
{
    if (!counter)
        return ObjectGuid::Empty;
    switch (hi)
    {
        case HighGuid::Player:
            return ObjectGuid::Create<HighGuid::Player>(counter);
        case HighGuid::Item:
            return ObjectGuid::Create<HighGuid::Item>(counter);
        default:
            return ObjectGuidFactory::CreateWorldObject(hi, 0, 0, 0, 0, entry, counter);
    }
}
}
}

namespace tbhost
{
inline uint64 GuidKey(ObjectGuid const& guid)
{
    return TortoiseBots::guid::Key(guid);
}
}
