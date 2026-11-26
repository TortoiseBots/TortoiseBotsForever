// The name check the pool's name service asks for (`runtime/BotNameService.cpp`, through the dispatcher
// ai/playerbot/TbCompatWL0.h). The reader lives in host/pool/TbPoolDb.h.
#pragma once

#include "host/pool/TbPoolDb.h"

#include <string>

inline bool CheckPlayerNameCompat(std::string const& name)
{
    return TbPoolDb::CheckPlayerName(name);
}
