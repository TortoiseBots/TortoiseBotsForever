// Classic 1.60 (Forever): Krol'dok Stronghold (map 3039). Test fixture for forever_instances.py.
#include "ScriptMgr.h"

namespace
{
constexpr uint32 CLASSIC_KDS_MAP_ID = 3039;

constexpr ClassicDungeonBossEntry ClassicKroldokBossEntries[] =
{
    { 0, 255001 }  // Grox
};
}

class classic_instance_kroldok_stronghold : public InstanceMapScript
{
public:
    classic_instance_kroldok_stronghold() : InstanceMapScript("classic_instance_kroldok_stronghold", CLASSIC_KDS_MAP_ID) { }
};
