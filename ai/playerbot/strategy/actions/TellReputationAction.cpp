
#include "playerbot/playerbot.h"
#include "TellReputationAction.h"
#include "playerbot/ServerFacade.h"
#include "runtime/CommandedGroupQuery.h"

using namespace ai;

bool TellReputationAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester)
        return false;

    ObjectGuid selection = requester->GetTarget();
    if (selection.IsEmpty())
        return false;

    Map* map = requester->GetMap();
    Unit* unit = nullptr;
    if (selection.IsPlayer())
        unit = map->GetPlayer(selection);
    else if (selection.IsPet())
        unit = map->GetPet(selection);
    else
        unit = map->GetCreature(selection);
    if (!unit)
        return false;

    const FactionTemplateEntry *factionTemplate = sServerFacade.GetFactionTemplateEntry(unit);
    if (!factionTemplate)
        return false;

    uint32 faction = (factionTemplate)->Faction;
    const FactionEntry* entry = sFactionStore.LookupEntry(faction);
    if (!entry)
        return false;

    int32 reputation = bot->GetReputationMgr().GetReputation(faction);

    std::ostringstream out;
    out << (entry)->Name[LocaleConstant(LOCALE_enUS)] << ": ";
    out << "|cff";
    ReputationRank rank = bot->GetReputationMgr().GetRank(entry);
    switch (rank) {
        case REP_HATED:
            out << "cc2222hated";
            break;
        case REP_HOSTILE:
            out << "ff0000hostile";
            break;
        case REP_UNFRIENDLY:
            out << "ee6622unfriendly";
            break;
        case REP_NEUTRAL:
            out << "ffff00neutral";
            break;
        case REP_FRIENDLY:
            out << "00ff00friendly";
            break;
        case REP_HONORED:
            out << "00ff88honored";
            break;
        case REP_REVERED:
            out << "00ffccrevered";
            break;
        case REP_EXALTED:
            out << "00ffffexalted";
            break;
        default:
            out << "808080unknown";
            break;
    }

    out << "|cffffffff";

    int32 base = 0;
    int32 points = 0;
    static int32 const kPointsInRank[MAX_REPUTATION_RANK] = { 36000, 3000, 3000, 3000, 6000, 12000, 21000, 1000 };
    int const rankIndex = rank < 0 ? 0 : (rank >= MAX_REPUTATION_RANK ? MAX_REPUTATION_RANK - 1 : int(rank));
    base = ReputationMgr::Reputation_Bottom;
    for (int i = 0; i < rankIndex; ++i)
        base += kPointsInRank[i];
    points = kPointsInRank[rankIndex];

    out << " (" << (reputation - base) << "/" << points << ")";
    ai->TellPlayer(requester, out);

    return true;
}
