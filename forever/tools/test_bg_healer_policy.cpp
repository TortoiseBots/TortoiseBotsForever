// Standalone test of BG1's spirit healer step (ai/playerbot/policy/bg/BgHealerPolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_bg_healer_policy.cpp -o /tmp/test_bg_healer_policy && /tmp/test_bg_healer_policy
//
// The rule is the core's own: a ghost is revived by an area spirit healer's 30 s wave only while its stored GUID names that
// healer and it stands inside the wave's 20 yd. The host queues at a healer of the bot's team, walks it back when it is out of
// range, and completes the wave only after a full interval in that healer's queue. A ghost that never gets a usable healer is
// likewise revived at its graveyard after that interval, never earlier.
#include "ai/playerbot/policy/bg/BgHealerPolicy.h"

#include <cstdio>

namespace bg = TortoiseBots::bg;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bg::BgHealerFacts Facts(bool found, bool friendly, float yd, bool queuedHere, std::uint32_t queuedMs = 0,
    bool waitedFullWave = false)
{
    bg::BgHealerFacts facts;
    facts.healerFound = found;
    facts.healerFriendly = friendly;
    facts.healerYd = yd;
    facts.queuedAtThisHealer = queuedHere;
    facts.queuedForMs = queuedMs;
    facts.waitedFullWave = waitedFullWave;
    return facts;
}

int main()
{
    // No healer in the grid: nothing this second, until a full wave has passed at the graveyard. A healer of the other team is
    // the same: the core's wave never assists it.
    CHECK(bg::BgHealerStepFor(Facts(false, false, 0.0f, false)) == bg::BgHealerStep::None);
    CHECK(bg::BgHealerStepFor(Facts(true, false, 1.0f, false)) == bg::BgHealerStep::None);
    CHECK(bg::BgHealerStepFor(Facts(true, false, 1.0f, true, 60000)) == bg::BgHealerStep::None);
    CHECK(bg::BgHealerStepFor(Facts(false, false, 0.0f, false, 0, true)) == bg::BgHealerStep::ReviveHere);
    CHECK(bg::BgHealerStepFor(Facts(true, false, 1.0f, false, 0, true)) == bg::BgHealerStep::ReviveHere);

    // Outside the core's queue range: walk in. The queue range is the core's 20 yd minus a margin, so 19 yd is inside and
    // 19.01 is not (the wave itself covers 20 yd). A walk that lasts a full wave is finished by the host at the graveyard.
    CHECK(bg::BgHealerStepFor(Facts(true, true, 19.5f, false)) == bg::BgHealerStep::Walk);
    CHECK(bg::BgHealerStepFor(Facts(true, true, 19.0f, false)) == bg::BgHealerStep::Queue);
    CHECK(bg::BgHealerStepFor(Facts(true, true, 19.01f, false)) == bg::BgHealerStep::Walk);
    CHECK(bg::BgHealerStepFor(Facts(true, true, 19.01f, false, 0, true)) == bg::BgHealerStep::ReviveHere);

    // In range but not in THIS healer's queue: ask. A queue at another healer (replaced, despawned) is the same request.
    CHECK(bg::BgHealerStepFor(Facts(true, true, 10.0f, false)) == bg::BgHealerStep::Queue);

    // Queued here: wait for the wave's interval, then the host completes it. One millisecond short is still a wait.
    CHECK(bg::BgHealerStepFor(Facts(true, true, 10.0f, true, 0)) == bg::BgHealerStep::Wait);
    CHECK(bg::BgHealerStepFor(Facts(true, true, 10.0f, true, bg::kSpiritHealerWaveMs - 1)) == bg::BgHealerStep::Wait);
    CHECK(bg::BgHealerStepFor(Facts(true, true, 10.0f, true, bg::kSpiritHealerWaveMs)) == bg::BgHealerStep::Revive);
    CHECK(bg::BgHealerStepFor(Facts(true, true, 10.0f, true, bg::kSpiritHealerWaveMs + 60000)) == bg::BgHealerStep::Revive);

    // A queued bot that drifted out of range must walk back, never be revived where the wave would not reach it.
    CHECK(bg::BgHealerStepFor(Facts(true, true, 25.0f, true, bg::kSpiritHealerWaveMs + 1)) == bg::BgHealerStep::Walk);

    std::printf("test_bg_healer_policy: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
