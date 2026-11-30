// Host service R6B-3: the tracing, observability and combat monitor services of the legacy engine, switched off for the
// ForeverCore host. Built only with TORTOISEBOTS_SLICE1 (CMakeLists.txt).
//
// The engine calls these hooks from its tick (PlayerbotAI::DoNextAction, Engine::DoNextAction, ...): each one first asks whether
// its service is on, and the answer here is no. Their real owner (runtime/ObservabilityEmitter.cpp) is not part of the slice.
// Every function is listed in forever/docs/SLICE1-R6B-NOTES.md (section 3, choice c); none keeps state, so there is nothing to
// flush at shutdown. The run trace and the why trace are ported (runtime/RunTrace.cpp, runtime/WhyTrace.cpp), so their symbols
// are no longer answered here. runtime/CombatMonitorService.cpp is compiled and fed by package P5 (host/cmd/TbCmdCombat.cpp),
// so its two entry points are not stubbed here.

#include "runtime/ObservabilityEmitter.h"
#include "TbDashboard.h"
#include "host/TbCoreGlue.h"

namespace TortoiseBots
{
// ---- ObservabilityEmitter: disabled. ----
ObservabilityEmitter::ObservabilityEmitter() = default;
ObservabilityEmitter::~ObservabilityEmitter() = default;

ObservabilityEmitter& ObservabilityEmitter::Instance()
{
    static ObservabilityEmitter instance;
    return instance;
}

bool ObservabilityEmitter::IsEnabled() const
{
    return false;
}

void ObservabilityEmitter::EmitAnomaly(std::string const& /*type*/, std::string const& /*severity*/, Player* /*bot*/,
    std::string const& /*details*/, std::string const& /*targetName*/, std::string const& /*strategy*/,
    std::string const& /*lastAction*/, uint32 /*killerLevel*/)
{
}

void ObservabilityEmitter::OnActionFailed(Player* bot, std::string const& actionName, std::string const& targetName,
    std::string const& strategy)
{
    Dashboard::OnActionFailed(bot, actionName, targetName, strategy);
}

void ObservabilityEmitter::EmitBotActivity(std::string const& event, std::string const& info1, std::string const& info2,
    Player* bot, uint32 targetLevel)
{
    Dashboard::OnBotActivity(event, info1, info2, bot, targetLevel);
}
}
