// Classic 1.60 (Forever): The Shaper's Terrace (map 3001). Test fixture for forever_instances.py.
#include "ScriptMgr.h"

namespace
{
constexpr uint32 CLASSIC_ST_MAP_ID = 3001;

enum ClassicShapersBosses : uint32
{
    CST_ENC_TITANOSAUR = 0,
    CST_ENC_NANAYA = 1,
    CST_ENC_MAX
};

enum ClassicShapersCreatures : uint32
{
    NPC_CST_TITANOSAUR = 253201,
    NPC_CST_NANAYA = 261809
};

constexpr ClassicDungeonBossEntry ClassicShapersBossEntries[] =
{
    { CST_ENC_TITANOSAUR, NPC_CST_TITANOSAUR },
    { CST_ENC_NANAYA, NPC_CST_NANAYA }
};
}

class classic_instance_shapers_terrace : public InstanceMapScript
{
public:
    classic_instance_shapers_terrace() : InstanceMapScript("classic_instance_shapers_terrace", CLASSIC_ST_MAP_ID) { }
};
