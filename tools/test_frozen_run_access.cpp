// #318: `.tb run decisions` must keep a finished run's boundary after its
// leader left the world. The live ownership check (TbGuardPure.h,
// CheckControl/CheckRunObserverAccess) reads the leader's current commander and
// party; an offline leader has none, so the command authorizes a kept window
// against the scope the host froze when the run started. This drives that rule
// with no game: the scope is plain guid words.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. tools/test_frozen_run_access.cpp -o /tmp/t && /tmp/t
#include "../forever/src/host/TbGuardPure.h"

#include <cstdio>
#include <string_view>

namespace g = TortoiseBots::h3::guard;
namespace dc = TortoiseBots::DecisionCapture;

namespace
{
int checks = 0, failed = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failed; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

constexpr g::Guid Owner{101, 1}, OtherPlayer{202, 1}, BotLead{303, 1}, Console{};

dc::AccessGuid Frozen(g::Guid guid)
{
    return { guid.low, guid.high };
}

// The bot was in the world when its run started, so the scope carries the
// owner; at read time the leader is gone and only this copy is left.
dc::AccessScope OwnedBy(g::Guid guid, bool chainEndsAtPlayer = true)
{
    dc::AccessScope scope;
    scope.resolved = true;
    scope.master = Frozen(guid);
    scope.chainEndsAtPlayer = chainEndsAtPlayer;
    return scope;
}
} // namespace

int main()
{
    // 1. The run's owner and the console keep reading after the leader is gone.
    {
        dc::AccessScope scope = OwnedBy(Owner);
        CHECK(g::CheckFrozenAccess(scope, Owner, false, true) == g::Verdict::Allowed);
        CHECK(g::CheckFrozenAccess(scope, Console, false, true) == g::Verdict::Allowed);
    }

    // 2. An unrelated player is refused, and the refusal carries the code the
    // command answers (`foreign-bot`), whatever name or run id found the window.
    {
        dc::AccessScope scope = OwnedBy(Owner);
        CHECK(g::CheckFrozenAccess(scope, OtherPlayer, false, true) == g::Verdict::ForeignBot);
        CHECK(std::string_view(g::CodeOf(g::CheckFrozenAccess(scope, OtherPlayer, false, true))) == "foreign-bot");
    }

    // 3. A GM is refused too when the run belongs to a real player: the chain
    // ends at that player, exactly as the live observer check decides.
    {
        dc::AccessScope scope = OwnedBy(Owner, true);
        CHECK(g::CheckFrozenAccess(scope, OtherPlayer, true, true) == g::Verdict::ForeignBot);
        CHECK(g::CheckFrozenAccess(scope, OtherPlayer, true, false) == g::Verdict::ForeignBot);
    }

    // 4. A bot-commanded run (no real player in the chain) keeps the same rule
    // the live check applies: CheckControl allows any caller for a bot master.
    {
        dc::AccessScope scope = OwnedBy(BotLead, false);
        scope.masterIsBot = true;
        CHECK(g::CheckFrozenAccess(scope, OtherPlayer, false, true) == g::Verdict::Allowed);
    }

    // 5. A party a real player leads stays refused to another player; a GM gets
    // the narrow observer exemption the live `.tb run` check gives.
    {
        dc::AccessScope scope;
        scope.resolved = true;
        scope.partyLeader = Frozen(OtherPlayer);
        CHECK(g::CheckFrozenAccess(scope, Owner, false, true) == g::Verdict::ForeignLead);
        CHECK(g::CheckFrozenAccess(scope, Owner, true, true) == g::Verdict::Allowed);
    }

    // 6. A capture whose start resolved no owner is readable from the console
    // only, never by a player who guessed its name or id.
    {
        dc::AccessScope none;
        CHECK(g::CheckFrozenAccess(none, OtherPlayer, true, true) == g::Verdict::ForeignBot);
        CHECK(g::CheckFrozenAccess(none, Console, true, true) == g::Verdict::Allowed);
    }

    std::printf("frozen run access: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
