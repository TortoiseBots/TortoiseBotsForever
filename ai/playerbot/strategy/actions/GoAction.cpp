#include "playerbot/playerbot.h"
#include "GoAction.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include "ChooseTravelTargetAction.h"
#include "DB2Stores.h"
#include "playerbot/TravelMgr.h"

using namespace ai;

namespace
{
bool NameContains(std::string const& name, std::string const& part)
{
    if (part.empty())
        return false;

    std::string haystack = name;
    std::string needle = part;
    std::transform(haystack.begin(), haystack.end(), haystack.begin(), [](unsigned char c) { return std::tolower(c); });
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return std::tolower(c); });
    return haystack.find(needle) != std::string::npos;
}
} // namespace

void GoAction::TellWhere(Player* requester) const
{
    WorldPosition botPos(bot);

    std::ostringstream out;
    if (!botPos.GetAreaName().empty())
        out << "I am in " << botPos.GetAreaName();
    else
        out << "I am on " << bot->GetMap()->GetMapName();

    float x = bot->GetPositionX();
    float y = bot->GetPositionY();
    sDB2Manager.Map2ZoneCoordinates(bot->GetZoneId(), x, y);
    out << " at " << uint32(x) << "," << uint32(y) << " (" << bot->GetMapId() << ")";
    ai->TellPlayerNoFacing(requester, out.str());

    TravelTarget* travelTarget = AI_VALUE(TravelTarget*, "travel target");
    if (travelTarget && travelTarget->IsActive())
        ChooseTravelTargetAction::ReportTravelTarget(bot, requester, travelTarget, nullptr);
    else
        ai->TellPlayerNoFacing(requester, "I am not travelling anywhere");
}

bool GoAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester)
        return false;

    std::string param = event.GetParam();
    if (param.empty())
        param = getQualifier();

    if (name == "where" || param == "?" || param == "where")
    {
        TellWhere(requester);
        return true;
    }

    if (param.find("how ") == 0 || param.find("travel ") == 0 || param.find("to ") == 0)
    {
        std::string destination = param.substr(param.find(' ') + 1);
        return TravelTo(destination, requester);
    }

    if (MoveToGps(param, requester))
        return true;

    if (MoveToUnit(param, requester))
        return true;

    if (TravelTo(param, requester))
        return true;

    ai->TellPlayerNoFacing(requester, "Whisper 'go x;y', 'go <name>', 'go travel <name>' or 'go where'");
    return false;
}

bool GoAction::TravelTo(const std::string& destination, Player* requester) const
{
    if (destination.empty())
        return false;

    WorldPosition botPos(bot);
    DestinationList dests = ChooseTravelTargetAction::FindDestination(PlayerTravelInfo(bot), destination);
    if (dests.empty())
    {
        ai->TellPlayerNoFacing(requester, "I don't know how to travel to " + destination);
        return false;
    }

    TravelDestination* dest = *std::min_element(dests.begin(), dests.end(),
        [botPos](TravelDestination* i, TravelDestination* j) { return i->DistanceTo(botPos) < j->DistanceTo(botPos); });
    if (!dest)
    {
        ai->TellPlayerNoFacing(requester, "I don't know how to travel to " + destination);
        return false;
    }

    WorldPosition* point = dest->GetClosestPoint(botPos);
    if (!point)
    {
        ai->TellPlayerNoFacing(requester, "I don't know how to travel to " + dest->GetTitle());
        return false;
    }

    TravelTarget* target = AI_VALUE(TravelTarget*, "travel target");
    target->SetTarget(dest, point);
    target->SetForced(true);
    target->SetConditions({ "not::manual bool::is travel refresh" });

    ai->TellPlayerNoFacing(requester, "Traveling to " + dest->GetTitle());

    if (!ai->HasStrategy("travel", BotState::BOT_STATE_NON_COMBAT))
        ai->ChangeStrategy("+travel once", BotState::BOT_STATE_NON_COMBAT);
    return true;
}

bool GoAction::MoveToUnit(const std::string& param, Player* requester)
{
    std::list<ObjectGuid> units;
    std::list<ObjectGuid> npcs = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
    units.insert(units.end(), npcs.begin(), npcs.end());
    std::list<ObjectGuid> players = AI_VALUE(std::list<ObjectGuid>, "nearest friendly players");
    units.insert(units.end(), players.begin(), players.end());
    for (std::list<ObjectGuid>::iterator i = units.begin(); i != units.end(); i++)
    {
        Unit* unit = ai->GetUnit(*i);
        if (unit && NameContains(unit->GetName(), param))
        {
            std::ostringstream out; out << "Moving to " << unit->GetName();
            ai->TellPlayerNoFacing(requester, out.str());
            return MoveNear(bot->GetMapId(), unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ() + 0.5f, ai->GetRange("follow"));
        }
    }

    return false;
}

bool GoAction::MoveToGps(const std::string& param, Player* requester)
{
    if (param.find(";") == std::string::npos)
        return false;

    std::vector<std::string> coords;
    std::istringstream stream(param);
    std::string token;
    while (std::getline(stream, token, ';'))
        coords.push_back(token);

    if (coords.size() < 2)
        return false;

    float x = atof(coords[0].c_str());
    float y = atof(coords[1].c_str());
    float z;

    if (coords.size() > 2)
        z = atof(coords[2].c_str());
    else
    {
        sDB2Manager.Zone2MapCoordinates(bot->GetZoneId(), x, y);
        z = GetHeightCompat(bot->GetMap(), x, y, bot->GetPositionZ() + 0.5f);
    }

    std::ostringstream out; out << "Moving to " << uint32(x) << "," << uint32(y);
    ai->TellPlayerNoFacing(requester, out.str());
    return MoveTo(bot->GetMapId(), x, y, z);
}
