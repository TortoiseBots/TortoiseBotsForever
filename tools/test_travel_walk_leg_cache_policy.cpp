#include "../ai/playerbot/policy/travel/TravelWalkLegCachePolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

int main()
{
    std::cout << "Starting TortoiseBots travel walk-leg cache policy tests...\n";

    // Key quantization: same 1-yd cell matches, adjacent cells and negative coords separate cleanly.
    {
        TravelWalkLegKey const a = MakeTravelWalkLegKey(101, 0, 0, 1570.1f, 230.9f, -62.2f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const b = MakeTravelWalkLegKey(101, 0, 0, 1570.8f, 230.0f, -62.9f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const c = MakeTravelWalkLegKey(101, 0, 0, 1571.0f, 230.0f, -62.9f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const otherNode = MakeTravelWalkLegKey(102, 0, 0, 1570.1f, 230.9f, -62.2f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const otherMap = MakeTravelWalkLegKey(101, 1, 0, 1570.1f, 230.9f, -62.2f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const otherInst = MakeTravelWalkLegKey(101, 0, 7, 1570.1f, 230.9f, -62.2f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const otherDir = MakeTravelWalkLegKey(101, 0, 0, 1570.1f, 230.9f, -62.2f, TravelWalkLegDirection::StartToNode);

        CHECK(a == b);
        CHECK(TravelWalkLegKeyHash{}(a) == TravelWalkLegKeyHash{}(b));
        CHECK(!(a == c));
        CHECK(!(a == otherNode));
        CHECK(!(a == otherMap));
        CHECK(!(a == otherInst));
        CHECK(!(a == otherDir));
        std::cout << "  [PASS] key quantization and identity\n";
    }

    // Positive hit returns path; miss leaves cache untouched; TTL expires at now == expiresAt.
    {
        TravelWalkLegCache<std::vector<int>> cache(300, 100);
        TravelWalkLegKey const key = MakeTravelWalkLegKey(1, 0, 0, 100.2f, 200.4f, 10.6f, TravelWalkLegDirection::NodeToEnd);

        bool reachable = false;
        std::vector<int> out = { 99 };
        CHECK(!cache.Lookup(key, 1000, reachable, out));

        cache.Store(key, true, { 10, 20, 30 }, 1000);
        CHECK(cache.Size() == 1);

        CHECK(cache.Lookup(key, 1000, reachable, out));
        CHECK(reachable);
        CHECK(out == (std::vector<int>{ 10, 20, 30 }));

        CHECK(cache.Lookup(key, 1299, reachable, out));
        CHECK(reachable);

        // Hard expiry at 1000 + 300.
        CHECK(!cache.Lookup(key, 1300, reachable, out));
        CHECK(!cache.Lookup(key, 1500, reachable, out));
        std::cout << "  [PASS] positive hit and TTL expiry\n";
    }

    // Negative entry is cached and clears output path on hit (even if caller passed stale points).
    {
        TravelWalkLegCache<std::vector<int>> cache(300, 100);
        TravelWalkLegKey const key = MakeTravelWalkLegKey(2, 1, 0, 7466.0f, -2122.0f, 15.0f, TravelWalkLegDirection::NodeToEnd);

        cache.Store(key, false, { 1, 2, 3 }, 2000);
        bool reachable = true;
        std::vector<int> out = { 7, 8 };
        CHECK(cache.Lookup(key, 2100, reachable, out));
        CHECK(!reachable);
        CHECK(out.empty());

        CHECK(!cache.Lookup(key, 2300, reachable, out));
        std::cout << "  [PASS] negative entry cached and clears output path\n";
    }

    // Size cap: prunes expired entries first so live entries survive; clears only when all entries are live.
    {
        TravelWalkLegCache<std::vector<int>> cache(100, 3);
        TravelWalkLegKey const k1 = MakeTravelWalkLegKey(1, 0, 0, 1.f, 0.f, 0.f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const k2 = MakeTravelWalkLegKey(2, 0, 0, 2.f, 0.f, 0.f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const k3 = MakeTravelWalkLegKey(3, 0, 0, 3.f, 0.f, 0.f, TravelWalkLegDirection::NodeToEnd);
        TravelWalkLegKey const k4 = MakeTravelWalkLegKey(4, 0, 0, 4.f, 0.f, 0.f, TravelWalkLegDirection::NodeToEnd);

        cache.Store(k1, true, { 1 }, 1000); // expires 1100
        cache.Store(k2, true, { 2 }, 1050); // expires 1150
        cache.Store(k3, false, {}, 1080);   // expires 1180
        CHECK(cache.Size() == 3);

        // At t=1120, k1 is expired, k2 and k3 are live. Storing k4 prunes k1 and keeps k2, k3.
        cache.Store(k4, true, { 4 }, 1120);
        CHECK(cache.Size() == 3);

        bool reachable = false;
        std::vector<int> out;
        CHECK(!cache.Lookup(k1, 1120, reachable, out));
        CHECK(cache.Lookup(k2, 1120, reachable, out) && reachable);
        CHECK(cache.Lookup(k3, 1120, reachable, out) && !reachable);
        CHECK(cache.Lookup(k4, 1120, reachable, out) && reachable);

        // All 3 live at t=1130: inserting a 4th new key clears the full table before storing the new key.
        TravelWalkLegKey const k5 = MakeTravelWalkLegKey(5, 0, 0, 5.f, 0.f, 0.f, TravelWalkLegDirection::NodeToEnd);
        cache.Store(k5, true, { 5 }, 1130);
        CHECK(cache.Size() == 1);
        CHECK(cache.Lookup(k5, 1130, reachable, out) && reachable && out == (std::vector<int>{ 5 }));
        CHECK(!cache.Lookup(k2, 1130, reachable, out));

        // Updating an existing key at capacity does not evict other live entries.
        cache.Store(k2, true, { 2 }, 1130);
        cache.Store(k3, false, {}, 1130);
        CHECK(cache.Size() == 3);
        cache.Store(k3, true, { 33 }, 1135);
        CHECK(cache.Size() == 3);
        CHECK(cache.Lookup(k3, 1135, reachable, out) && reachable && out == (std::vector<int>{ 33 }));

        cache.Clear();
        CHECK(cache.Size() == 0);
        std::cout << "  [PASS] size cap prunes expired first, clears when full of live entries, clear works\n";
    }

    std::cout << "All travel walk-leg cache policy tests passed.\n";
    return 0;
}
