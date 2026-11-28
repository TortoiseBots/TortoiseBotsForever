// Standalone test of BG1's spirit-healer queue rule (ai/playerbot/policy/bg/BgSpiritHealerPolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_bg_spirit_healer_policy.cpp -o /tmp/test_bg_spirit_healer_policy && /tmp/test_bg_spirit_healer_policy
//
// The Alterac Valley case: a bot queued at a graveyard's spirit guide, then the graveyard changes hands, the guide despawns and a
// new one spawns. The core keeps the old GUID (Waiting to Resurrect never expires), so the queue entry must be recognised as
// stale and replaced by the live guide; a queued healer that is merely out of reach is walked back to instead of replaced.
#include "ai/playerbot/policy/bg/BgSpiritHealerPolicy.h"

#include <cstdio>

namespace bg = TortoiseBots::bg;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bg::SpiritHealerFacts Facts(bool queued, bool queuedAlive, bool queuedInRange, bool nearestAlive,
                                   bool nearestInRange)
{
    bg::SpiritHealerFacts facts;
    facts.queued = queued;
    facts.queuedHealerAlive = queuedAlive;
    facts.queuedInRange = queuedInRange;
    facts.nearestAlive = nearestAlive;
    facts.nearestInRange = nearestInRange;
    return facts;
}

int main()
{
    using bg::SpiritHealerStep;

    // A queued live healer in reach is the good case: wait for the wave, nothing is stale and nothing is walked.
    bg::SpiritHealerFacts waiting = Facts(true, true, true, true, true);
    CHECK(bg::SpiritHealerStepFor(waiting) == SpiritHealerStep::Wait);
    CHECK(!bg::SpiritHealerQueueStale(waiting));

    // The AV case: the guide despawned, the GUID stayed. Stale, and the live guide at the same graveyard is queued next.
    bg::SpiritHealerFacts despawned = Facts(true, false, false, true, true);
    CHECK(bg::SpiritHealerQueueStale(despawned));
    CHECK(bg::SpiritHealerStepFor(despawned) == SpiritHealerStep::Queue);
    CHECK(!bg::SpiritHealerWalksToQueued(despawned));

    // The guide is gone and no live guide is in the search grid (a contested graveyard): wait for one to spawn, never keep the
    // stale entry as an excuse not to search.
    bg::SpiritHealerFacts goneNoNearest = Facts(true, false, false, false, false);
    CHECK(bg::SpiritHealerQueueStale(goneNoNearest));
    CHECK(bg::SpiritHealerStepFor(goneNoNearest) == SpiritHealerStep::None);
    CHECK(!bg::SpiritHealerWalksToQueued(goneNoNearest));

    // A live queued healer out of the wave's reach: walk back to it and keep the entry (a second request would not help).
    bg::SpiritHealerFacts drifted = Facts(true, true, false, true, true);
    CHECK(!bg::SpiritHealerQueueStale(drifted));
    CHECK(bg::SpiritHealerStepFor(drifted) == SpiritHealerStep::Walk);
    CHECK(bg::SpiritHealerWalksToQueued(drifted));

    // A live queued healer out of reach with nothing nearer is still walked back to, not dropped.
    bg::SpiritHealerFacts driftedNoNearest = Facts(true, true, false, false, false);
    CHECK(!bg::SpiritHealerQueueStale(driftedNoNearest));
    CHECK(bg::SpiritHealerStepFor(driftedNoNearest) == SpiritHealerStep::Walk);
    CHECK(bg::SpiritHealerWalksToQueued(driftedNoNearest));

    // Not queued: the nearest live guide is queued from inside the range and walked to from outside it.
    bg::SpiritHealerFacts fresh = Facts(false, false, false, true, true);
    CHECK(!bg::SpiritHealerQueueStale(fresh));
    CHECK(bg::SpiritHealerStepFor(fresh) == SpiritHealerStep::Queue);
    CHECK(!bg::SpiritHealerWalksToQueued(fresh));
    bg::SpiritHealerFacts far = Facts(false, false, false, true, false);
    CHECK(bg::SpiritHealerStepFor(far) == SpiritHealerStep::Walk);
    CHECK(!bg::SpiritHealerWalksToQueued(far));
    bg::SpiritHealerFacts alone = Facts(false, false, false, false, false);
    CHECK(bg::SpiritHealerStepFor(alone) == SpiritHealerStep::None);

    // The queue flag alone never makes a step stale; only the healer being gone does.
    CHECK(!bg::SpiritHealerQueueStale(Facts(false, false, false, false, false)));

    // The nearest facts never override a live queued healer in reach: no second request and no walk while the wave can come.
    CHECK(bg::SpiritHealerStepFor(Facts(true, true, true, false, false)) == SpiritHealerStep::Wait);
    CHECK(bg::SpiritHealerStepFor(Facts(true, true, true, true, false)) == SpiritHealerStep::Wait);

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
