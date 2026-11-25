#pragma once

// Pure decision rule for the Destruction talent Bane of Havoc (1225228): a
// curse that copies a share of every hit the warlock lands on other targets
// onto the havoc target. It is worth a global cooldown only when a second
// mob is actually being fought and no Bane is out yet.
//
// The rule also keeps the bot from spending the curse on a target that would
// break it or that already carries one of the warlock's own DoTs (Agony or
// Doom sit in the same curse slot, so a second curse would replace them).
//
// No core includes: the trigger in strategy/ translates game state into these
// plain inputs, so the rule stays testable in tools/test_warlock_havoc_policy.cpp
// without the server.
//
// Donor: mod-playerbots WarlockBaneOfHavocAction (second-target selection),
// adapted to the Classic curse-slot semantics.

namespace ai
{
    struct HavocInputs
    {
        int attackersInRange = 0;          // "possible attack targets" within spell range
        bool havocActiveSomewhere = false; // own aura 1225228 on any attacker
        int primaryHealthPct = 100;        // current target
        bool candidate = false;            // a second target exists
        int candidateHealthPct = 0;
        bool candidateCcBlocked = false;   // CC mark or damage-breakable CC
        bool candidateHasOwnBane = false;  // own Agony or Doom already on it
    };

    // A second mob to fight, above the execute band where a damage-copy curse
    // no longer pays for its cast.
    constexpr int HAVOC_MIN_ATTACKERS = 2;
    constexpr int HAVOC_PRIMARY_MIN_HEALTH_PCT = 30;
    constexpr int HAVOC_CANDIDATE_MIN_HEALTH_PCT = 40;

    inline bool ShouldCastBaneOfHavoc(HavocInputs const& inputs)
    {
        return inputs.attackersInRange >= HAVOC_MIN_ATTACKERS
            && !inputs.havocActiveSomewhere
            && inputs.primaryHealthPct >= HAVOC_PRIMARY_MIN_HEALTH_PCT
            && inputs.candidate
            && inputs.candidateHealthPct >= HAVOC_CANDIDATE_MIN_HEALTH_PCT
            && !inputs.candidateCcBlocked
            && !inputs.candidateHasOwnBane;
    }
}
