#!/usr/bin/env python3
"""Wiring checks for order legs that fly.

A farm plan never offers a zone on another map, a far zone counts as reachable
when the multi-hop taxi route to the nearest known node saves enough walking,
and the order trip flies to that known node.

Run:
  python3 -m unittest forever/tools/test_guild_order_flight_wiring.py
  python3 forever/tools/test_guild_order_flight_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MUTATE = False

SOURCES_POLICY = ROOT / "runtime/GuildOrderSourcesPolicy.h"
FARM_CPP = ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


class TestGuildOrderFlight(unittest.TestCase):
    def test_cross_continent_zones_are_not_planned_and_far_reach_is_a_known_flight(self):
        farm = read(FARM_CPP)
        # The farm leg walks the bot's own continent: a zone on another map
        # is never planned, so no order is accepted for a zone it cannot
        # reach (the old plan idled until the order's clock ran out).
        self.assertIn("if (slice.mapId != botPos.GetMapId())", farm)
        # The reach test boards the same multi-hop taxi route the travel
        # layer does; a direct edge is not required.
        sources = read(SOURCES_POLICY)
        if MUTATE:
            sources = sources.replace("return in.walkYd - (in.toMasterYd + in.fromLandingYd) >= kFarmFlightSavedYd;",
                                      "return true;")
        self.assertIn("inline bool FarmZoneTravelReachable(FarmZoneTravelInputs const& in)", sources)
        self.assertIn("if (!in.onBotMap || in.walkYd < 0.0f)", sources)
        self.assertIn("return in.walkYd - (in.toMasterYd + in.fromLandingYd) >= kFarmFlightSavedYd;", sources)
        self.assertIn("tbhost::taxi::NodeRoute(bot, botTaxiNode, zoneNode).size() < 2", farm)
        self.assertIn("FarmZoneTravelReachable(reach)", farm)

        # The flight plan flies to the nearest KNOWN node (the destination's
        # own master may never have been visited) over the complete route,
        # and an order trip may land in a zone the bot has outgrown.
        mover = read(ROOT / "ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp")
        self.assertIn("tbhost::taxi::NearestKnownNode(bot, location.GetMapId()", mover)
        self.assertIn("tbhost::taxi::NodeRoute(bot, fromNode, toNode)", mover)
        self.assertIn('AI_VALUE2(std::string, "manual string", "future travel purpose") == "guild order"', mover)
        self.assertIn("destinationUsable = destZoneLevel &&", mover)
        self.assertIn("orderTrip);", mover)
        # An order trip lands where the rest of the walk avoids the other
        # faction's guarded towns; the plain nearest known node is only the
        # fallback when no such node is known.
        self.assertIn("tbhost::taxi::NearestKnownNodeAvoidingTowns(bot, location.GetMapId()", mover)
        taxi = read(ROOT / "forever/src/host/TbHostTaxi.cpp")
        self.assertIn("uint32_t NearestKnownNodeAvoidingTowns(Player const* bot", taxi)
        self.assertIn("ai::TravelRouteSampleCount(std::sqrt(sq))", taxi)
        self.assertIn("ai::TRAVEL_ROUTE_SAMPLE_RADIUS_YD, false)", taxi)
        self.assertIn("sPlayerbotAIConfig.avoidHostileTowns", taxi)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
