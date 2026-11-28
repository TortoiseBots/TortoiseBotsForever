#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"

namespace ai
{
    class LogLevelValue : public ManualSetValue<LogLevel>
	{
	public:
        LogLevelValue(PlayerbotAI* ai, std::string name = "log level") :
            ManualSetValue<LogLevel>(ai, LOG_LEVEL_TRACE, name) {}
	};
}
