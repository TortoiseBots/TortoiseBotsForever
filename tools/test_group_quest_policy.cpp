// A masterless free bot takes a group or dungeon quest only when its party can
// fight one: four or more members, every member able to fight an equal-level
// mob and following, and nobody leaving for a vendor. Alone or in a party of
// three it turns the quest down. The accept path reads the two answers from
// "can fight boss" (MaintenanceValues.h) and QuestAcceptSoloCapable
// (AcceptQuestAction.cpp).
#include "../ai/playerbot/policy/group/GroupFightReadinessPolicy.h"
#include "../ai/playerbot/policy/quest/QuestLogPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::GroupCanFight;
using ai::QuestAcceptSoloCapable;

namespace
{
    // The accept gate of a free bot with no real master on a non-solo quest
    // (type 1: elite/dungeon/raid) of the bot's own level.
    bool FreeBotTakesGroupQuest(std::uint32_t members, bool canFightEqual, bool followingParty,
        bool memberLeavingForVendor)
    {
        bool const canFightBoss = GroupCanFight(members, 4, canFightEqual, followingParty, memberLeavingForVendor);
        return QuestAcceptSoloCapable(20, 20, 1, 0, canFightBoss);
    }
}

int main()
{
    std::cout << "Starting masterless group quest acceptance tests...\n";

    // (1) The boss answer needs four or more members; three is not a boss party.
    {
        CHECK(!GroupCanFight(0, 4, true, true, false));
        CHECK(!GroupCanFight(3, 4, true, true, false));
        CHECK(GroupCanFight(4, 4, true, true, false));
        CHECK(GroupCanFight(5, 4, true, true, false));
        std::cout << "  [PASS] can fight boss needs four or more members\n";
    }

    // (2) Every member must be able and following, and nobody may be leaving
    // for a vendor ("group and" answers over the whole party).
    {
        CHECK(!GroupCanFight(4, 4, false, true, false));
        CHECK(!GroupCanFight(4, 4, true, false, false));
        CHECK(!GroupCanFight(4, 4, true, true, true));
        std::cout << "  [PASS] able, following, nobody leaving for a vendor\n";
    }

    // (3) Can fight elite asks for any group; a bot with no group is not one.
    {
        CHECK(!GroupCanFight(0, 1, true, true, false));
        CHECK(GroupCanFight(1, 1, true, true, false));
        CHECK(!GroupCanFight(1, 1, false, true, false));
        CHECK(!GroupCanFight(1, 1, true, true, true));
        std::cout << "  [PASS] can fight elite needs a group, not four members\n";
    }

    // (4) The accept gate: a party of four able, following bots takes the
    // group quest a solo bot or a party of three refuses.
    {
        CHECK(!FreeBotTakesGroupQuest(0, true, true, false));
        CHECK(!FreeBotTakesGroupQuest(1, true, true, false));
        CHECK(!FreeBotTakesGroupQuest(3, true, true, false));
        CHECK(FreeBotTakesGroupQuest(4, true, true, false));
        CHECK(FreeBotTakesGroupQuest(5, true, true, false));
        std::cout << "  [PASS] four able, following bots accept, three do not\n";
    }

    // (5) The party still has to be able: a four-member party with an unable
    // member, one that stopped following, or one with a member at a vendor
    // turns the group quest down.
    {
        CHECK(!FreeBotTakesGroupQuest(4, false, true, false));
        CHECK(!FreeBotTakesGroupQuest(4, true, false, false));
        CHECK(!FreeBotTakesGroupQuest(4, true, true, true));
        std::cout << "  [PASS] an unable or leaving party turns it down\n";
    }

    // (6) The boss answer never lifts the level gate: a quest more than three
    // levels over is refused even by a ready party; a solo quest needs none.
    {
        CHECK(!QuestAcceptSoloCapable(24, 20, 1, 0, GroupCanFight(4, 4, true, true, false)));
        CHECK(QuestAcceptSoloCapable(20, 20, 0, 0, false));
        CHECK(QuestAcceptSoloCapable(20, 20, 0, 3, true));
        std::cout << "  [PASS] level gate unchanged, suggested-group needs the party\n";
    }

    std::cout << "All masterless group quest acceptance tests passed.\n";
    return 0;
}
