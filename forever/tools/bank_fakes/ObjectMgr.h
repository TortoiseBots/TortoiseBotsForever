#pragma once
#include "ItemTemplate.h"

#include <map>

class ObjectMgr
{
public:
    std::map<uint32_t, ItemTemplate> items;

    ItemTemplate const* GetItemTemplate(uint32_t entry) const
    {
        auto const it = items.find(entry);
        return it == items.end() ? nullptr : &it->second;
    }
};

inline ObjectMgr* sObjectMgr = nullptr;
