// A guid as the uint64 key the bot engine's own tables, memos and commander orders are keyed by: the core's hash of the guid
// (FNV-1a over the raw value, ObjectGuid.h), 0 for the empty guid. Same guid, same key, for the life of the process.
#pragma once

#include "Define.h"
#include "ObjectGuid.h"

#include <functional>

namespace tbhost
{
inline uint64 GuidKey(ObjectGuid const& guid)
{
    return guid.IsEmpty() ? 0 : uint64(std::hash<ObjectGuid>()(guid));
}
}
