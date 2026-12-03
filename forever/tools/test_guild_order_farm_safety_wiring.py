"""Wiring pins for the farm spot planner: spots scored by expected items per
minute, dangerous spots skipped, and a farm order nowhere safe refused."""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
FARM = (ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp").read_text()
ADDON = (ROOT / "forever/src/host/TbAddonOrders.cpp").read_text()
ORDERS = (ROOT / "forever/src/host/TbHostGuildOrders.cpp").read_text()
GIVEUP = (ROOT / "runtime/GuildOrderGiveUpPolicy.h").read_text()


class FarmSpotWiring(unittest.TestCase):
    def test_danger_grid_built_with_the_source_index(self):
        self.assertIn("IndexDangerSpawns(index);", FARM)

    def test_hostile_town_spots_are_never_worked(self):
        # The normal travel layer's town rule applies to the order leg too: a
        # spot among the other faction's guards is never planned as safe and
        # never walked to, and a zone with only such spots counts as a failed
        # search so the plan moves on.
        self.assertIn("constexpr float kHostileTownPointYd = 60.0f;", FARM)
        self.assertIn("TortoiseBots::engine::AvoidHostileTowns()", FARM)
        self.assertIn("TortoiseBots::engine::IsGuardedHostileTownFor(bot, mapId, x, y, z, kHostileTownPointYd)", FARM)
        self.assertIn("if (SpotDangerousFor(spot, team, botLevel) ||", FARM)
        self.assertIn("InGuardedHostileTown(bot, spot.mapId, spot.x, spot.y, spot.z))", FARM)
        self.assertIn("if (InGuardedHostileTown(bot, point.mapId, point.x, point.y, point.z))", FARM)
        self.assertIn("// Every spot of this zone sits among guards of the other faction:", FARM)

    def test_zone_ranked_by_best_safe_spot(self):
        self.assertIn("zone.spotScore = spot->second;", FARM)
        self.assertIn("SpotDangerousFor(spot, team, botLevel)", FARM)

    def test_lower_zone_ranks_first_for_the_same_item(self):
        # The plan's first key after safety and reach is the zone level, low
        # first: the item pays the same and the mobs are weaker there.
        self.assertIn("return a.zoneLevel < b.zoneLevel;", (ROOT / "runtime/GuildOrderSourcesPolicy.h").read_text())
        self.assertNotIn(".outgrown", FARM)

    def test_three_deaths_move_the_zone_from_the_farm_step(self):
        # The rule used to live only in StepTravel, which a bot gathering a
        # node never reaches; the farm step must consult it before recovering
        # or gathering, or it walks back into the mobs after every revive.
        start = ORDERS.index("bool StepFarmItem(")
        step = ORDERS[start:ORDERS.index("// No node in reach: walk to the planned farm zone", start)]
        self.assertIn("tbhost::guild_order_farm::DeathMovesFarmZone(bot, botGuidLow, itemId)", step)
        self.assertLess(step.index("DeathMovesFarmZone("), step.index('outReason = "recovering"'))
        self.assertIn("bool DeathMovesFarmZone(Player* bot, uint32_t botGuidLow, uint32_t itemId)", FARM)
        self.assertIn("NoteGatherMiss(botGuidLow, itemId);", FARM)
        # A zone that already yielded the item is not exempt from the deaths.
        self.assertIn("inline ZoneMoveTrigger ClassifyZoneMove(uint32_t workedSinceNewItemSec, uint32_t deathsInZone)", GIVEUP)
        self.assertIn("ClassifyZoneMove(workedSec, row->deathsInZone)", FARM)

    def test_deaths_on_the_road_count_and_a_move_leaves_the_zone(self):
        # Deaths are counted wherever the bot dies on the leg (the store groups
        # them by place), not only inside the planned zone; a one-zone plan
        # changes the route instead of reporting "zone-move from=1 to=1".
        self.assertIn("SameOrderDeathPlace(", ORDERS)
        self.assertIn("std::unordered_map<uint32_t, OrderDeathPlace> farmDeathPlaces;", ORDERS)
        self.assertNotIn("if (row->deathsInZone < kZoneMoveDeaths || BotFarmZoneId(bot) != zoneId)", FARM)
        self.assertIn("if (nextZone == zoneId)", FARM)
        self.assertIn("[W9] route-move", FARM)
        self.assertIn("IsDeathSpotAvoided(point.mapId, point.x, point.y, deathNowMs)", FARM)

    def test_stopped_farm_leg_hands_over_its_partial_stock(self):
        start = ORDERS.index("void GiveUpFarmLeg(")
        body = ORDERS[start:ORDERS.index("\n}\n", start)]
        self.assertIn("record.state = held > 0 ? OrderState::Delivering : OrderState::Cant;", body)
        self.assertIn("tbhost::guild_orders::BagItemCount(bot, itemId)", body)
        # The tick drains a noprogress delivery exactly like a timed-out one.
        self.assertIn(
            "rec.reason == OrderReason::Timeout || rec.reason == OrderReason::NoProgress", ORDERS)

    def test_sub_order_probe_obeys_the_own_continent_rule(self):
        start = FARM.index("bool CanFarmItem(")
        body = FARM[start:FARM.index("\n}\n", start)]
        self.assertIn("DropCrossSeaFarmZones(plan.zones);", body)
        self.assertIn("plan.zones.front().onBotMap", body)

    def test_elite_only_items_read_elite(self):
        self.assertIn("index.eliteItems = tbhost::guild_order_drop::EliteDropItemsSnapshot();", FARM)
        self.assertIn("tbhost::guild_order_skin::EliteSkinItemsSnapshot()", FARM)
        self.assertIn("plan.verdict = index.eliteItems.count(itemId) ? OrderReason::Elite : OrderReason::NoSource;", FARM)
        drop = (ROOT / "forever/src/host/TbHostGuildOrderDrop.cpp").read_text()
        self.assertIn("state.eliteItems = std::move(eliteItems);", drop)
        skin = (ROOT / "forever/src/host/TbHostGuildOrderSkin.cpp").read_text()
        self.assertIn("state.eliteItems = std::move(eliteItems);", skin)

    def test_farm_order_nowhere_safe_is_refused(self):
        self.assertIn("if (type == OrderType::Farm && !spotZones.empty() && safeSpotZones.empty())", FARM)
        self.assertIn("too dangerous for this bot's level", ADDON)
        self.assertIn("plan.verdict = OrderReason::Dangerous;", FARM)

    def test_next_point_by_score_not_distance(self):
        self.assertIn("float const score = FarmSpotScore(yield, std::sqrt(distance));", FARM)
        self.assertIn("if (SpotDangerousFor(spot, bot->GetTeam(), bot->GetLevel()))", FARM)

    def test_zone_team_inherits_its_parent(self):
        # A spawn's area is usually a sub-area that carries no team; reading
        # the row alone planned an enemy home zone (Durotar for an Alliance
        # bot) as contested. The slice team must use the zone fallback the
        # core's enemy-home rule uses.
        self.assertIn("AreaTeamInheritedWL4(area)", FARM)
        self.assertNotIn("uint32_t const team = AreaTeamWL4(area);", FARM)
        helpers = (ROOT / "forever/src/host/TbTravelHelpers.h").read_text()
        self.assertIn("inline uint32 AreaTeamInheritedWL4(AreaTableEntry const* area)", helpers)
        self.assertIn("if (team != AREATEAM_NONE || !area || !area->ParentAreaID)", helpers)
        self.assertIn("AreaTeamWL4(AreaDbEntryWL4(area->ParentAreaID))", helpers)

    def test_giving_up_the_leg_never_holds_the_trip_lock(self):
        # GiveUpFarmLeg clears the trip under TripMutex: calling it with the
        # lock held deadlocked the world thread.
        travel = FARM[FARM.index("std::unique_lock<std::mutex> lock(TripMutex());"):]
        travel = travel[:travel.index("\n}\n")]
        self.assertEqual(travel.count("GiveUpFarmLeg("), travel.count("lock.unlock();\n            GiveUpFarmLeg("))
        self.assertNotIn("std::lock_guard<std::mutex> lock(TripMutex());\n    std::unique_ptr<Trip>& tripPtr", FARM)


if __name__ == "__main__":
    unittest.main()
