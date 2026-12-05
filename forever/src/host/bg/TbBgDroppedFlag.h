// Where a dropped Warsong flag lies. The flag's world state only says "on the ground"; the live game object is the truth about
// where, and a knockback or a fall can put it tens of yards from where its carrier last stood. The carrier's last point is a
// hint for the one update a drop is first seen, never a cached answer.
#pragma once

#include <cstdint>
#include <vector>

#include "host/bg/TbBgMapData.h"

#include "ai/playerbot/policy/bg/BgLimits.h"

#include "GameObject.h"
#include "Map.h"
#include "Player.h"

namespace TortoiseBots
{
namespace bg
{

// The dropped flag of one side as this match last confirmed it. `guid` names the live object; an empty guid means the point is
// the carrier's last position, which answers this update only.
struct DroppedFlagTrack
{
    bool known = false;
    float x = 0;
    float y = 0;
    float z = 0;
    ObjectGuid guid;

    void Set(GameObject* flag)
    {
        guid = flag->GetGUID();
        x = flag->GetPositionX();
        y = flag->GetPositionY();
        z = flag->GetPositionZ();
        known = true;
    }

    void Clear()
    {
        known = false;
        guid = ObjectGuid();
    }
};

// Confirms the tracked drop against its live object, or searches the whole map for the flag of `entry` and updates the track to
// where it really lies. The search radius covers the gulch from any bot in it, so a flag carried by a knockback or a fall away
// from its carrier's last point is still found. When no object exists, the track is cleared, and only a drop first seen this
// update answers with the carrier's last point: the next update either confirms the object or keeps no point at all. True when a
// live object answered.
inline bool RefreshDroppedFlag(Player* sample, Map* map, std::uint32_t entry, DroppedFlagTrack& track, bool dropJustSeen,
    BgPoint const& carrierPoint)
{
    GameObject* flag = track.guid.IsEmpty() ? nullptr : map->GetGameObject(track.guid);
    if (flag && flag->GetEntry() != entry)
        flag = nullptr;
    if (!flag)
    {
        std::vector<GameObject*> found;
        sample->GetGameObjectListWithEntryInGrid(found, entry, kWsgDroppedSearchYd);
        for (GameObject* candidate : found)
            if (candidate && candidate->GetEntry() == entry)
            {
                flag = candidate;
                break;
            }
    }
    if (flag)
    {
        track.Set(flag);
        return true;
    }

    track.Clear();
    if (dropJustSeen)
    {
        track.known = true;
        track.x = carrierPoint.x;
        track.y = carrierPoint.y;
        track.z = carrierPoint.z;
    }
    return false;
}

} // namespace bg
} // namespace TortoiseBots
