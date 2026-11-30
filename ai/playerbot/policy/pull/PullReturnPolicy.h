#pragma once

// Pure policy: does this pull come back to the party?
//
// The return leg is the "return to pull position" row of the tank's "pull
// back" strategy. A pullback order owns its own return even on a bot whose kit
// lacks the strategy; an automatic pull (ShouldPullTrigger, no order) returns
// only when the tank's combat kit carries it. The answer is snapshotted when
// the pull is requested, so the pull end putting the kit's default back cannot
// turn a plain pull into a return leg halfway through.
//
// Core-free, so tools/test_pull_return_policy.cpp includes it directly.

namespace ai
{
    struct PullReturnFacts
    {
        bool commandActive = false;   // a pull/pullback order owns this pull
        bool commandPullback = false; // that order asked for the return leg
        bool hasPullBack = false;     // the tank's combat kit carries "pull back"
    };

    inline bool PullReturnsToParty(PullReturnFacts const& facts)
    {
        return facts.commandActive ? facts.commandPullback : facts.hasPullBack;
    }

    // What a finished command puts back: a pullback that switched "pull back"
    // on takes it off again, unless the tank already carried it (its kit, or an
    // earlier pullback). Then the command leaves the strategy alone; removing
    // it would cost the next automatic pull its return leg and re-adding it
    // would give the same pull a second one.
    struct PullBackRestore
    {
        bool change = false;
        bool enable = false;
    };

    inline PullBackRestore PullBackAfterPull(bool commandActive, bool commandPullback, bool hadPullBack)
    {
        PullBackRestore restore;
        if (commandActive && commandPullback != hadPullBack)
        {
            restore.change = true;
            restore.enable = hadPullBack;
        }
        return restore;
    }
}
