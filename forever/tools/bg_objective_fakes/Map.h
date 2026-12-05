#pragma once

// The dropped-flag locator searches the grid around a bot and confirms a tracked object by guid; this is only the map half of
// that lookup.
#include <cstdint>
#include <map>

#include "GameObject.h"
#include "ObjectGuid.h"

class Map
{
public:
    GameObject* GetGameObject(ObjectGuid const& guid) const
    {
        auto const found = objects.find(guid.GetCounter());
        return found == objects.end() ? nullptr : found->second;
    }

    std::map<std::uint32_t, GameObject*> objects;   // by guid counter
};
