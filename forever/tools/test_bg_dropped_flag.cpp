// Behaviour test of the dropped Warsong flag locator (forever/src/host/bg/TbBgDroppedFlag.h), compiled against
// forever/tools/bg_objective_fakes. Build (one line):
//   g++ -std=c++17 -O1 -Wall -Wextra -Iforever/tools/bg_objective_fakes -I. -Iforever/src test_bg_dropped_flag.cpp -o /tmp/test_bg_dropped_flag
//
// Cases: the flag lies 40 yd from where its carrier stood, so the carrier point is only a one-update hint and the live object's
// own point answers; a knockback after the drop moves the point at the next update; an object gone from the map keeps no point
// past one update; a respawned object is found again; an object of the other flag's entry is never taken for it.
#include "host/bg/TbBgDroppedFlag.h"

#include "GameObject.h"
#include "Map.h"
#include "Player.h"

#include <cstdio>
#include <deque>

namespace bg = TortoiseBots::bg;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{

constexpr std::uint32_t kDroppedEntry = 179785;   // the Alliance's dropped flag
constexpr std::uint32_t kOtherDroppedEntry = 179786;

GameObject* AddFlag(Player& sample, Map& map, std::uint32_t guid, std::uint32_t entry, float x, float y, float z)
{
    static std::deque<GameObject> flags;
    flags.emplace_back();
    GameObject& flag = flags.back();
    flag.guidLow = guid;
    flag.entry = entry;
    flag.x = x;
    flag.y = y;
    flag.z = z;
    map.objects[guid] = &flag;
    sample.nearbyGameObjects.push_back(&flag);
    return &flag;
}

void RemoveFlag(Player& sample, Map& map, GameObject* flag)
{
    map.objects.erase(flag->GetGUID().GetCounter());
    for (auto itr = sample.nearbyGameObjects.begin(); itr != sample.nearbyGameObjects.end(); ++itr)
        if (*itr == flag)
        {
            sample.nearbyGameObjects.erase(itr);
            break;
        }
}

} // namespace

int main()
{
    bg::BgPoint const carrierPoint = { 60.0f, 0.0f, 0.0f };

    // ---- no live object: the carrier's last point answers one update only ----
    {
        Player sample;
        Map map;
        bg::DroppedFlagTrack track;
        CHECK(!bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, true, carrierPoint));
        CHECK(track.known);
        CHECK(track.x == 60.0f);
        CHECK(track.guid.IsEmpty());               // a hint, not a confirmed object

        CHECK(!bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, false, carrierPoint));
        CHECK(!track.known);                       // no stale point past that update
    }

    // ---- the flag is 40 yd from the carrier's last point: the live object's point wins ----
    {
        Player sample;
        Map map;
        GameObject* flag = AddFlag(sample, map, 1, kDroppedEntry, 100.0f, 0.0f, 0.0f);
        bg::DroppedFlagTrack track;
        track.known = true;                        // the one-update hint
        track.x = 60.0f;
        CHECK(bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, false, carrierPoint));
        CHECK(track.x == 100.0f);
        CHECK(track.guid.GetCounter() == flag->GetGUID().GetCounter());

        // A knockback after the drop moves the object; the next update follows it.
        flag->x = 140.0f;
        CHECK(bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, false, carrierPoint));
        CHECK(track.x == 140.0f);
    }

    // ---- the object leaves the map: no point survives the update, and a respawn is found again ----
    {
        Player sample;
        Map map;
        GameObject* flag = AddFlag(sample, map, 2, kDroppedEntry, 100.0f, 0.0f, 0.0f);
        bg::DroppedFlagTrack track;
        CHECK(bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, false, carrierPoint));
        CHECK(track.known);

        RemoveFlag(sample, map, flag);             // picked up and deleted by the core
        CHECK(!bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, false, carrierPoint));
        CHECK(!track.known);
        CHECK(track.guid.IsEmpty());

        // The other flag's object is never taken for this one.
        AddFlag(sample, map, 3, kOtherDroppedEntry, 210.0f, 0.0f, 0.0f);
        CHECK(!bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, false, carrierPoint));
        CHECK(!track.known);

        // Dropped again: a new object, found by the grid search without any cached point.
        AddFlag(sample, map, 4, kDroppedEntry, 220.0f, 0.0f, 0.0f);
        CHECK(bg::RefreshDroppedFlag(&sample, &map, kDroppedEntry, track, false, carrierPoint));
        CHECK(track.known);
        CHECK(track.x == 220.0f);
        CHECK(track.guid.GetCounter() == 4);
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
