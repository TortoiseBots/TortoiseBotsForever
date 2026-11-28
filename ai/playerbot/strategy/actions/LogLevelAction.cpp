
#include "playerbot/playerbot.h"
#include "LogLevelAction.h"

using namespace ai;

bool LogLevelAction::Execute(Event& event)
{
    std::string param = event.GetParam();
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    Value<LogLevel> *value = ai->GetAiObjectContext()->GetValue<LogLevel>("log level");

    std::ostringstream out;
    if (param != "?")
    {
        value->Set(string2logLevel(param));
        out << "My log level set to " << logLevel2string(value->Get());
    }
    else
    {
        out << "My log level is " << logLevel2string(value->Get());
    }
    ai->TellPlayer(requester, out);
    return true;
}

std::string LogLevelAction::logLevel2string(LogLevel level)
{
    switch (level)
    {
    case LOG_LEVEL_INFO:
        return "basic";
    case LOG_LEVEL_DISABLED:
        return "minimal";
    case LOG_LEVEL_DEBUG:
        return "detail";
    default:
        return "debug";
    }
}
LogLevel LogLevelAction::string2logLevel(std::string level)
{
    if (level == "debug")
        return LOG_LEVEL_TRACE;
    else if (level == "minimal")
        return LOG_LEVEL_DISABLED;
    else if (level == "detail")
        return LOG_LEVEL_DEBUG;
    else
        return LOG_LEVEL_INFO;
}
