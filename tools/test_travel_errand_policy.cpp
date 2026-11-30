// Standalone test of ai/playerbot/policy/travel/TravelErrandPolicy.h (issue #583): the destination purpose bits the world
// data adds (auctioneer, mailbox, boss, gathering node), the guild-meeting window and the named-purpose gates.
//   g++ -std=c++17 -Wall -Wextra tools/test_travel_errand_policy.cpp -o /tmp/test_travel_errand_policy
//   /tmp/test_travel_errand_policy

#include "../ai/playerbot/policy/travel/TravelErrandPolicy.h"
#include "../ai/playerbot/policy/world/CapitalErrandPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace ai::travel_errand;

namespace
{
int checks = 0;

#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

void TestBossRank()
{
    // A plain elite is a boss only when it spawns once; a camp of elites is a grind spot.
    CHECK(BossRankWorthTrip(true, false, false, false, 1));
    CHECK(!BossRankWorthTrip(true, false, false, false, 2));
    CHECK(!BossRankWorthTrip(true, false, false, false, 0));
    CHECK(BossRankWorthTrip(false, true, false, false, 5));
    CHECK(BossRankWorthTrip(false, false, true, false, 5));
    CHECK(BossRankWorthTrip(false, false, false, true, 9));
    CHECK(!BossRankWorthTrip(false, false, false, false, 1));
}

void TestCreaturePurposeFlags()
{
    // Quest relations pass through; each flag adds its own bit only.
    CHECK(CreaturePurposeFlags(QuestGiver, false, false, false, false, false, false) == QuestGiver);
    CHECK((CreaturePurposeFlags(0, true, false, false, false, false, false) & GenericRpg) != 0);
    CHECK((CreaturePurposeFlags(0, false, true, false, false, false, false) & Trainer) != 0);
    CHECK((CreaturePurposeFlags(0, false, false, true, false, false, false) & Repair) != 0);
    CHECK((CreaturePurposeFlags(0, false, false, false, true, false, false) & Vendor) != 0);
    CHECK((CreaturePurposeFlags(0, false, false, false, false, true, false) & Boss) != 0);
    CHECK((CreaturePurposeFlags(0, false, false, false, false, false, true) & Grind) != 0);
    CHECK(CreaturePurposeFlags(0, false, false, false, false, false, false) == 0);

    // Every reason at once.
    std::uint32_t const all = CreaturePurposeFlags(QuestTaker, true, true, true, true, true, true);
    CHECK((all & QuestTaker) && (all & GenericRpg) && (all & Trainer) && (all & Repair) && (all & Vendor) &&
        (all & Boss) && (all & Grind));
    CHECK((all & Mail) == 0 && (all & AuctionHouse) == 0);
}

void TestGameObjectPurposeFlags()
{
    CHECK(GameObjectPurposeFlags(0, true, false, false, false) == Mail);
    CHECK(GameObjectPurposeFlags(0, false, true, false, false) == SpellFocus);
    CHECK(GameObjectPurposeFlags(0, false, false, true, false) == GatherMining);
    CHECK(GameObjectPurposeFlags(0, false, false, false, true) == GatherHerbalism);
    CHECK(GameObjectPurposeFlags(0, false, false, false, false) == 0);
    // A mailbox that starts a quest keeps both reasons.
    std::uint32_t const both = GameObjectPurposeFlags(QuestGiver, true, false, false, false);
    CHECK((both & QuestGiver) && (both & Mail));
    // Mining and herbalism are separate bits, so a lock cannot be both.
    CHECK(GameObjectPurposeFlags(0, false, false, true, true) == (GatherMining | GatherHerbalism));
}

void TestCityGate()
{
    // Level, overworld and auction business are the standing requirements; the phase window is the first 20 minutes.
    CHECK(CityTripAllowed(6, false, true, false, true, 1));
    CHECK(CityTripAllowed(60, false, true, false, true, 20));
    CHECK(!CityTripAllowed(60, false, true, false, true, 21));
    CHECK(!CityTripAllowed(5, false, true, false, true, 1));
    CHECK(!CityTripAllowed(60, true, true, false, true, 1));
    CHECK(!CityTripAllowed(60, false, false, false, true, 1));
    CHECK(!CityTripAllowed(60, false, true, true, true, 1));
    CHECK(!CityTripAllowed(60, false, true, false, false, 1));
}

void TestMountAndTrainerGates()
{
    CHECK(MountVendorTripAllowed(true, false, false, false, true, true));
    CHECK(!MountVendorTripAllowed(true, false, false, false, true, false));
    CHECK(!MountVendorTripAllowed(true, false, false, false, false, true));
    CHECK(!MountVendorTripAllowed(false, false, false, false, true, true));
    CHECK(!MountVendorTripAllowed(true, true, false, false, true, true));
    CHECK(!MountVendorTripAllowed(true, false, true, false, true, true));
    CHECK(!MountVendorTripAllowed(true, false, false, true, true, true));

    // The class trip is open to an autonomous alt; the other trainer types are not.
    CHECK(TrainerTripAllowed(true, false, false, false, true, true));
    CHECK(TrainerTripAllowed(true, false, false, true, true, true));
    CHECK(!TrainerTripAllowed(false, false, false, false, true, true));
    CHECK(!TrainerTripAllowed(true, true, false, false, true, true));
    CHECK(!TrainerTripAllowed(true, false, true, false, true, true));
    CHECK(!TrainerTripAllowed(true, false, false, false, true, false));
    CHECK(TrainerTripAllowed(true, false, false, false, false, true));
    CHECK(!TrainerTripAllowed(true, false, false, true, false, true));
}

void TestCapitalErrandOwnership()
{
    using TortoiseBots::world::CapitalErrandInput;
    using TortoiseBots::world::CapitalErrandKind;
    using TortoiseBots::world::PickCapitalErrand;

    CapitalErrandInput in;
    in.isFreeBot = true;
    in.isAlive = true;
    in.inCapital = true;
    in.auctionEnabled = true;
    in.unreadMailCount = 1;
    in.ahSellableItemCount = 2;
    in.nowMs = 100000;
    CHECK(PickCapitalErrand(in) == CapitalErrandKind::Mailbox);

    // Once the travel chooser owns a trip, the host scheduler starts nothing of its own (issue #583): no second walk to
    // the same mailbox/banker/auctioneer/trainer/mount vendor.
    in.travelTargetActive = true;
    CHECK(PickCapitalErrand(in) == CapitalErrandKind::None);
    in.travelTargetActive = false;
    in.unreadMailCount = 0;
    CHECK(PickCapitalErrand(in) == CapitalErrandKind::AuctionHouse);
}

void TestGuildMeetingParse()
{
    std::string location;
    std::uint32_t start = 0, end = 0;

    CHECK(ParseGuildMeetingMotd("Meeting: Stormwind 20:00 21:30", location, start, end));
    CHECK(location == "Stormwind");
    CHECK(start == 20 * 60 && end == 21 * 60 + 30);

    // A multi-word location is every word before the two clocks.
    CHECK(ParseGuildMeetingMotd("Guild rules. Meeting: Ironforge Great Hall 8:15PM 10:00pm", location, start, end));
    CHECK(location == "Ironforge Great Hall");
    CHECK(start == 20 * 60 + 15 && end == 22 * 60);

    // Noon and midnight halve right.
    CHECK(ParseGuildMeetingMotd("Meeting: Village 12:00AM 12:30PM", location, start, end));
    CHECK(start == 0 && end == 12 * 60 + 30);

    // Accepts tabs and a lower-case marker suffix.
    CHECK(ParseGuildMeetingMotd("Meeting:\tRatchet\t7:05am\t8:00am", location, start, end));
    CHECK(location == "Ratchet" && start == 7 * 60 + 5 && end == 8 * 60);

    // No meeting, too few tokens, a broken clock.
    CHECK(!ParseGuildMeetingMotd("Welcome to the guild", location, start, end));
    CHECK(!ParseGuildMeetingMotd("Meeting: Stormwind 20:00", location, start, end));
    CHECK(!ParseGuildMeetingMotd("Meeting: Stormwind 25:00 26:00", location, start, end));
    CHECK(!ParseGuildMeetingMotd("Meeting: Stormwind 20:00 13:00PM", location, start, end));
    CHECK(!ParseGuildMeetingMotd("Meeting: 20:00 21:00", location, start, end));
}

void TestMeetingWindow()
{
    // A meeting opens half an hour before it starts.
    CHECK(MeetingWindowOpen(19 * 60 + 40, 20 * 60, 21 * 60));
    CHECK(MeetingWindowOpen(20 * 60, 20 * 60, 21 * 60));
    CHECK(MeetingWindowOpen(21 * 60, 20 * 60, 21 * 60));
    CHECK(!MeetingWindowOpen(19 * 60 + 29, 20 * 60, 21 * 60));
    CHECK(!MeetingWindowOpen(21 * 60 + 1, 20 * 60, 21 * 60));

    // An end before the start runs past midnight.
    CHECK(MeetingWindowOpen(23 * 60, 23 * 60, 1 * 60));
    CHECK(MeetingWindowOpen(30, 23 * 60, 1 * 60));
    CHECK(!MeetingWindowOpen(2 * 60, 23 * 60, 1 * 60));
    CHECK(!MeetingWindowOpen(12 * 60, 23 * 60, 1 * 60));

    // Opens the evening before when the meeting is just after midnight.
    CHECK(MeetingWindowOpen(23 * 60 + 45, 10, 30));
    CHECK(MeetingWindowOpen(10, 10, 30));
    CHECK(!MeetingWindowOpen(60, 10, 30));
}
} // namespace

int main()
{
    TestBossRank();
    TestCreaturePurposeFlags();
    TestGameObjectPurposeFlags();
    TestCityGate();
    TestMountAndTrainerGates();
    TestGuildMeetingParse();
    TestMeetingWindow();
    TestCapitalErrandOwnership();
    std::printf("test_travel_errand_policy: %d checks passed\n", checks);
    return 0;
}
