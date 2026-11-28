#pragma once

#include "Item.h"

namespace tbhost
{
inline int32 GetItemResistance(ItemTemplate const* tpl, uint32 school)
{
    if (!tpl)
        return 0;
    switch (school)
    {
        case 1: return tpl->holyRes;
        case 2: return tpl->fireRes;
        case 3: return tpl->natureRes;
        case 4: return tpl->frostRes;
        case 5: return tpl->shadowRes;
        case 6: return tpl->arcaneRes;
        default: return 0;
    }
}
} // namespace tbhost
