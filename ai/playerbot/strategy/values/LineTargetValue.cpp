#include "playerbot/playerbot.h"
#include "LineTargetValue.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/policy/group/LineTargetPolicy.h"
#include "Group.h"
#include "ObjectAccessor.h"
using namespace ai;

Unit* LineTargetValue::Calculate()
{
    Player* master = GetMaster();
    std::vector<Player*> members;
    std::vector<LineSlot> roster;
    int botSlot = -1;

    if (master)
    {
        if (Group* group = master->GetGroup())
        {
            Group::MemberSlotList const& slots = group->GetMemberSlots();
            roster.reserve(slots.size());
            members.reserve(slots.size());

            for (Group::MemberSlot const& slot : slots)
            {
                Player* member = ObjectAccessor::FindPlayer(slot.guid);

                LineSlot entry;
                entry.present = member != nullptr;
                entry.alive = member && sServerFacade.IsAlive(member);
                entry.master = member && member == master;

                if (member == bot)
                    botSlot = static_cast<int>(roster.size());

                roster.push_back(entry);
                members.push_back(member);
            }
        }
    }

    LineTargetPick pick = PickLineTarget(master != nullptr, roster, botSlot);
    if (pick.kind == LineTargetKind::Member)
        return members[pick.slot];

    if (pick.kind == LineTargetKind::Master)
        return master;

    return nullptr;
}
