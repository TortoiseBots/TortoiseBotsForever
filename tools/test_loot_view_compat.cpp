// Unit test for the two-pin loot-view prune guard (forever/src/host/TbLootViewCompat.h).
//
// ForeverCore 0.1.40 has Player::PruneDeadLootViews; 0.1.39.1 does not. The guard must compile and do nothing on a
// type without the member, and call the member exactly once on a type with it. Fake types stand in for both pins, so
// this compiles without any core headers.
//
// Built and run by tools/verify_all.sh.
#include "forever/src/host/TbLootViewCompat.h"

#include <cstdio>

namespace
{
struct WithPrune
{
    int calls = 0;
    void PruneDeadLootViews() { ++calls; }
};

struct WithoutPrune
{
    int calls = 0;
};
} // namespace

int main()
{
    static_assert(tbhost::lootview::detail::HasPruneDeadLootViews<WithPrune>::value,
        "a type with the member must be detected");
    static_assert(!tbhost::lootview::detail::HasPruneDeadLootViews<WithoutPrune>::value,
        "a type without the member must not be detected");

    WithPrune with;
    tbhost::lootview::PruneDeadViews(&with);
    tbhost::lootview::PruneDeadViews<WithPrune>(nullptr);
    if (with.calls != 1)
    {
        std::fprintf(stderr, "expected one prune call, got %d\n", with.calls);
        return 1;
    }

    WithoutPrune without;
    tbhost::lootview::PruneDeadViews(&without);
    tbhost::lootview::PruneDeadViews<WithoutPrune>(nullptr);
    if (without.calls != 0)
    {
        std::fprintf(stderr, "a type without the member must not be touched\n");
        return 1;
    }

    std::puts("PASS: loot-view prune guard");
    return 0;
}
