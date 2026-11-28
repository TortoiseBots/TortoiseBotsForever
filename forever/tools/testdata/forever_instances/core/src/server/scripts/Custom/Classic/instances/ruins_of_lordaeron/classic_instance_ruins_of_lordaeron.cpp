// Classic 1.60 (Forever): Ruins of Lordaeron (map 2999). Test fixture for forever_instances.py.
#include "ScriptMgr.h"

namespace
{
constexpr uint32 CLASSIC_ROL_MAP_ID = 2999;

enum ClassicRolBosses : uint32
{
    CROL_ENC_WITHERFANG = 0,
    CROL_ENC_RATHMAEL = 1,
    CROL_ENC_VIKTOR = 2,
    CROL_ENC_MAX
};

constexpr ClassicDungeonBossEntry ClassicRolBossEntries[] =
{
    { CROL_ENC_WITHERFANG, 250483 },  // Witherfang
    { CROL_ENC_RATHMAEL, 250657 },    // Rath'mael
    { CROL_ENC_VIKTOR, 256035 }       // Viktor the Vile (summoned)
};
}

class classic_instance_ruins_of_lordaeron : public InstanceMapScript
{
public:
    classic_instance_ruins_of_lordaeron() : InstanceMapScript("classic_instance_ruins_of_lordaeron", CLASSIC_ROL_MAP_ID) { }

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new InstanceScript(map);
    }
};
