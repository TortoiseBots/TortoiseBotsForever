// The name the engine's own code uses for the per-file ini reader: cmangos's class is `Config`, and the engine keeps
// private `Config config;` members. The reader itself is TbIniConfig (host/TbIniConfig.h).
#pragma once

#include "host/TbIniConfig.h"

using TbLegacyConfig = TbIniConfig;
using Config = TbIniConfig;
