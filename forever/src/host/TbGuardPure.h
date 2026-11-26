// Ownership guard pure decision: refuses a bot owned by another commander/master or in a party led by another real player.
// No core header and no legacy type; tested standalone by forever/tools/test_guard.cpp.
#pragma once

#include "forever/src/host/cmd/TbTestTargetPure.h"
#include "runtime/DecisionCaptureAccess.h"

#include <string_view>

namespace TortoiseBots
{
namespace h3
{
namespace guard
{
using Guid = target::Guid;

enum class Verdict
{
    Allowed,
    ForeignBot,
    ForeignLead,
};

struct Subject
{
    Guid caller;
    Guid binding;
    Guid master;
    bool masterIsBot = false;
    Guid partyLeader;
    bool partyLeaderIsBot = false;
};

inline Verdict CheckControl(Subject const& s)
{
    if (s.caller.empty())
        return Verdict::Allowed;
    if (!s.binding.empty() && !(s.binding == s.caller))
        return Verdict::ForeignBot;
    if (!s.master.empty() && !s.masterIsBot && !(s.master == s.caller))
        return Verdict::ForeignBot;
    if (!s.partyLeader.empty() && !s.partyLeaderIsBot && !(s.partyLeader == s.caller))
        return Verdict::ForeignLead;
    return Verdict::Allowed;
}

inline char const* CodeOf(Verdict v)
{
    switch (v)
    {
        case Verdict::Allowed:     return "";
        case Verdict::ForeignBot:  return "foreign-bot";
        case Verdict::ForeignLead: return "foreign-lead";
    }
    return "";
}

// proof-1 A: the narrow GM-observer exemption of the `.tb run` verbs start, pause, resume and stop ONLY (no other command asks it). A GM may control a
// run the ownership guard refuses, but never a party a real player owns: then the chain of commander guids ends at a player, not at a bot.
inline bool ObserverMayControlRun(bool optionOn, bool senderIsGm, bool chainEndsAtPlayer)
{
    return optionOn && senderIsGm && !chainEndsAtPlayer;
}

// #318: the `.tb run decisions` boundary for a finished run, over the scope the
// host froze when the run began. The live check derives ownership from the
// leader's current commander and party, which an offline leader no longer has,
// so the read must use this copy or an unrelated player could read them. Same
// rule as CheckControl, then the same narrow observer exemption. A capture
// whose start resolved no owner is readable from the console only.
inline Verdict CheckFrozenAccess(DecisionCapture::AccessScope const& scope, Guid caller, bool callerIsGm,
    bool observerOptionOn)
{
    if (!scope.resolved)
        return caller.empty() ? Verdict::Allowed : Verdict::ForeignBot;
    Subject s;
    s.caller = caller;
    s.binding = Guid{ scope.binding.low, scope.binding.high };
    s.master = Guid{ scope.master.low, scope.master.high };
    s.masterIsBot = scope.masterIsBot;
    s.partyLeader = Guid{ scope.partyLeader.low, scope.partyLeader.high };
    s.partyLeaderIsBot = scope.partyLeaderIsBot;
    Verdict const verdict = CheckControl(s);
    if (verdict == Verdict::Allowed)
        return Verdict::Allowed;
    return ObserverMayControlRun(observerOptionOn, callerIsGm, scope.chainEndsAtPlayer) ? Verdict::Allowed : verdict;
}
}
}
}
