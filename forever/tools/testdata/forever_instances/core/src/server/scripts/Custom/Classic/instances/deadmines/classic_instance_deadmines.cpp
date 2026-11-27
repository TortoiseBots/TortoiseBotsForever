// Classic 1.60 (Forever): Deadmines (map 36). Test fixture for forever_instances.py: a vanilla map, so it is excluded.
#include "ScriptMgr.h"

namespace
{
constexpr uint32 CLASSIC_DM_MAP_ID = 36;
}

class classic_instance_deadmines : public InstanceMapScript
{
public:
    classic_instance_deadmines() : InstanceMapScript("classic_instance_deadmines", CLASSIC_DM_MAP_ID) { }
};
