#pragma once
#include "ObjectGuid.h"
#include "Player.h"

namespace ObjectAccessor
{
Player* FindPlayer(ObjectGuid const& guid);
}
