// ForeverCore side of the both-core group-mark helper of round S1-R2. Turtle side: ai/cmangos-compat-ch.h (the call the bot always made).
// Found through ai/playerbot/TbCompatCH.h.
//
// ForeverCore's Group::SetTargetIcon takes the guid of whoever changed the mark (Group.h:361: the packet's ChangedBy, so a client can skip its
// own echo, Group.cpp:789-806); 1.12's took only the slot and the unit. A bot has no client, so the honest answer is the bot itself.
#pragma once

#include "ObjectGuid.h"

class Group;

inline void SetTargetIconCompat(Group* group, int index, ObjectGuid unit, ObjectGuid changedBy)
{
    group->SetTargetIcon(uint8(index), unit, changedBy);
}
