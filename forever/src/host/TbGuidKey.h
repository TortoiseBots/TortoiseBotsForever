// The 64-bit key of a guid, for the maps and host records the bot keys by a raw number.
//
// The bot's tables predate ForeverCore's 128-bit guid (Turtle's guid was 64 bits, so the whole guid was the key). The
// key here is the hash the core's own std::hash<ObjectGuid> gives (FNV-1a over the 16 bytes), 0 for the empty guid:
// same guid, same key, in this process only. It is NOT reversible; nothing may rebuild an ObjectGuid from it.
#pragma once

#include "Define.h"
#include "ObjectGuid.h"

#include <cstdint>
#include <functional>

namespace TortoiseBots
{
inline uint64 GuidKey(ObjectGuid const& guid)
{
    return guid.IsEmpty() ? 0 : uint64(std::hash<ObjectGuid>()(guid));
}
}
