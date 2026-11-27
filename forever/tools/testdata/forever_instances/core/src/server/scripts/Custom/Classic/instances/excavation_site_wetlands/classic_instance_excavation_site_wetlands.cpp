// Classic 1.60 (Forever): Excavation Site: Wetlands (map 2998). Test fixture for forever_instances.py.
#include "ScriptMgr.h"

namespace
{
constexpr uint32 CLASSIC_ESW_MAP_ID = 2998;
}

class classic_instance_excavation_site_wetlands : public InstanceMapScript
{
public:
    classic_instance_excavation_site_wetlands() : InstanceMapScript("classic_instance_excavation_site_wetlands", CLASSIC_ESW_MAP_ID) { }
};
