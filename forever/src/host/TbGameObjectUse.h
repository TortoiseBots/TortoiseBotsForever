// Use a game object (a lightwell, a chest, a door) through the core's typed handler, once the interaction check passed.
#pragma once

#include "GameObject.h"
#include "Player.h"

#include "host/run/TbRunTasks.h"

namespace tbhost
{

inline bool UseGameObject(Player* bot, GameObject* object)
{
    if (!bot || !object)
        return false;
    if (!bot->GetGameObjectIfCanInteractWith(object->GetGUID()))
        return false;
    return TortoiseBots::run::tasks::SendGameObjectUse(bot, object);
}

}
