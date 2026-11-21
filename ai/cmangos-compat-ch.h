// The Turtle side of the both-core group-mark helper round S1-R2. Same name and signature as forever/src/compat/TbCompat_CH.h; the body is the
// call the bot made before the move (RtiAction.cpp's MarkRtiAction), not changed: 1.12's SetTargetIcon takes the slot and the unit only.
#pragma once

class Group;
class ObjectGuid;

inline void SetTargetIconCompat(Group* group, int index, ObjectGuid unit, ObjectGuid /*changedBy*/)
{
    group->SetTargetIcon(index, unit);
}
