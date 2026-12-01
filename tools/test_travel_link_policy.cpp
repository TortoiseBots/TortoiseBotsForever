// Standalone test of the travel link rules restored for parity (TravelLinkPolicy.h, TravelGraphPolicy.h):
// every known link type is a route candidate, a teleport-spell leg carries only a bot that can cast it and costs a
// minute, the hearthstone costs (10 - deaths) minutes, and an area-trigger leg is skipped while planning unless its
// record, map, conditions and tram rule pass.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -I. tools/test_travel_link_policy.cpp -o /tmp/test_travel_link_policy
//   /tmp/test_travel_link_policy
#include "ai/playerbot/policy/travel/TravelGraphPolicy.h"
#include "ai/playerbot/policy/travel/TravelLinkPolicy.h"

#include <cstdio>

namespace tg = ai::travel_graph;
namespace tl = ai::travel_link;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main()
{
    // ---- Every known link is a route; nothing else is ---------------------------------------------------------------
    for (std::uint8_t type : { tg::kWalk, tg::kAreaTrigger, tg::kTransport, tg::kFlightPath, tg::kTeleportSpell, tg::kStaticPortal })
        CHECK(tg::LinkUsableOnForever(type));
    CHECK(!tg::LinkUsableOnForever(tg::kNone));
    CHECK(!tg::LinkUsableOnForever(7));
    CHECK(!tg::LinkUsableOnForever(255));

    // A cross-map teleport or portal is a map transfer (a real shortcut); an unknown type or same-map link is not.
    CHECK(tg::MapTransferWanted(tg::LinkUsableOnForever(tg::kTeleportSpell), 1, 0));
    CHECK(tg::MapTransferWanted(tg::LinkUsableOnForever(tg::kStaticPortal), 0, 1));
    CHECK(!tg::MapTransferWanted(tg::LinkUsableOnForever(tg::kNone), 0, 1));
    CHECK(!tg::MapTransferWanted(tg::LinkUsableOnForever(tg::kTeleportSpell), 0, 0));

    // ---- Teleport edge cost and usability --------------------------------------------------------------------------
    CHECK(tl::kTeleportSpellSeconds == 60);
    CHECK(tl::HearthstoneSeconds(0) == 600);   // no deaths: ten minutes
    CHECK(tl::HearthstoneSeconds(1) == 540);
    CHECK(tl::HearthstoneSeconds(9) == 60);
    CHECK(tl::HearthstoneSeconds(10) == 2);    // the baseline's floor
    CHECK(tl::HearthstoneSeconds(40) == 2);    // deaths past ten never underflow the cost

    tl::TeleportFacts ready;
    ready.alive = true;
    ready.knowsSpell = true;
    ready.spellReady = true;
    ready.hasDestination = true;
    CHECK(tl::TeleportUsable(ready));

    tl::TeleportFacts dead = ready;
    dead.alive = false;
    CHECK(!tl::TeleportUsable(dead));
    tl::TeleportFacts fighting = ready;
    fighting.inCombat = true;
    CHECK(!tl::TeleportUsable(fighting));
    tl::TeleportFacts unknown = ready;
    unknown.knowsSpell = false;
    CHECK(!tl::TeleportUsable(unknown));
    tl::TeleportFacts cooling = ready;
    cooling.spellReady = false;
    CHECK(!tl::TeleportUsable(cooling));
    tl::TeleportFacts noReagents = ready;
    noReagents.hasReagents = false;
    CHECK(!tl::TeleportUsable(noReagents));
    tl::TeleportFacts noDestination = ready;
    noDestination.hasDestination = false;
    CHECK(!tl::TeleportUsable(noDestination));

    // The class teleports are the baseline's: six mage cities and the druid's Moonglade, all present in ForeverCore's
    // spell_target_position (the mage teleport halves of MagePortalPolicy.h).
    CHECK(sizeof(tl::kTeleportSpells) / sizeof(tl::kTeleportSpells[0]) == 7);
    bool hasStormwind = false, hasMoonglade = false;
    for (std::uint32_t id : tl::kTeleportSpells)
    {
        hasStormwind = hasStormwind || id == 3561;
        hasMoonglade = hasMoonglade || id == 18960;
    }
    CHECK(hasStormwind && hasMoonglade);
    CHECK(tl::kHearthstoneSpell == 8690);
    for (std::uint32_t id : tl::kTeleportSpells)
        CHECK(id != tl::kHearthstoneSpell); // the hearthstone is an item use, not one of the class teleports

    // ---- Area-trigger usability while planning ---------------------------------------------------------------------
    tl::AreaTriggerFacts trigger;
    trigger.recordKnown = true;
    trigger.onRouteMap = true;
    trigger.conditionPasses = true;
    CHECK(tl::AreaTriggerUsable(trigger));
    CHECK(tl::DecideAreaTrigger(trigger) == tl::AreaTriggerVerdict::Usable); // no tram, no master needed

    tl::AreaTriggerFacts noRecord;
    noRecord.onRouteMap = true;
    CHECK(!tl::AreaTriggerUsable(noRecord));
    CHECK(tl::DecideAreaTrigger(noRecord) == tl::AreaTriggerVerdict::NoRecord);

    tl::AreaTriggerFacts wrongMap = trigger;
    wrongMap.onRouteMap = false;
    CHECK(!tl::AreaTriggerUsable(wrongMap));
    CHECK(tl::DecideAreaTrigger(wrongMap) == tl::AreaTriggerVerdict::WrongMap);

    tl::AreaTriggerFacts failedCondition = trigger;
    failedCondition.conditionPasses = false;
    CHECK(!tl::AreaTriggerUsable(failedCondition));
    CHECK(tl::DecideAreaTrigger(failedCondition) == tl::AreaTriggerVerdict::ConditionFailed);

    tl::AreaTriggerFacts refused = trigger;
    refused.refusedEarlier = true;
    CHECK(!tl::AreaTriggerUsable(refused));
    CHECK(tl::DecideAreaTrigger(refused) == tl::AreaTriggerVerdict::RefusedEarlier);

    // Deeprun Tram: masterless bots cannot board the train, a bot with a real player master may.
    tl::AreaTriggerFacts tram = trigger;
    tram.destinationIsTram = true;
    CHECK(!tl::AreaTriggerUsable(tram));
    CHECK(tl::DecideAreaTrigger(tram) == tl::AreaTriggerVerdict::TramWithoutMaster);
    tram.hasRealPlayerMaster = true;
    CHECK(tl::AreaTriggerUsable(tram));

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
