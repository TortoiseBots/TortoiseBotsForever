#!/usr/bin/env python3
"""Wiring pins for the travel chooser and walker (TBF #146, round W4-A3).

The travel manager and its values were compiled by W4-A2; this round compiles the actions and the strategy that
pick a destination and walk to it, registers their keys through forever/tools/slice_gen_context.py, adds `travel` and its
`explore` marker to a free bot's kit and ships the config keys the files read. The pins:

  * the five sources stay on the slice list the Forever build reads;
  * every travel key stays in the generator and the generated SliceAiObjectContext.cpp registers it with the full
    build's own creator; slice_registry_check.py (a) is empty and none of the keys is left in (b);
  * the link stand-ins the travel files need answer "nothing exists" (no order, no bank, no trainer), the
    maintenance stand-ins that MaintenanceValues.cpp supersedes are gone, and the pinned-bot and per-bot value
    answers come from the host's pool store (host/pool/TbPoolValues.cpp) instead of a stand-in;
  * a free bot's kit carries `travel` (free kit policy and its test) and the eight config keys ship.

Run: python3 -m unittest forever/tools/test_w4_travel_wiring.py
"""
import os
import re
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_registry_check as chk  # noqa: E402
import slice_gen_context as gen  # noqa: E402

ROOT = chk.ROOT
LIST = "forever/SLICE-W4.txt"
STUBS = "forever/src/slice/SliceLinkStubs.cpp"
POOL_STORE = "forever/src/host/pool/TbPoolValues.cpp"
KIT = "ai/playerbot/policy/world/FreeKitPolicy.h"
KIT_TEST = "forever/tools/test_free_kit_policy.cpp"
CONF = "forever/conf/aiplayerbot.conf.dist"
WL4_F = "forever/src/host/TbTravelHelpers.h"
WL4_T = "ai/cmangos-compat-wl4.h"

SOURCES = (
    "ai/playerbot/strategy/generic/TravelStrategy.cpp",
    "ai/playerbot/strategy/actions/ChooseTravelTargetAction.cpp",
    "ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp",
    "ai/playerbot/strategy/actions/TravelAction.cpp",
    "ai/playerbot/strategy/values/MaintenanceValues.cpp",
)

# (kind, key): every key the travel rows need, in the full build's kind.
KEYS = [
    ("strategy", "travel"),
    ("strategy", "travel once"),
    ("strategy", "explore"),
    ("action", "travel"),
    ("action", "choose travel target"),
    ("action", "choose group travel target"),
    ("action", "refresh travel target"),
    ("action", "request travel target"),
    ("action", "request named travel target"),
    ("action", "request quest travel target"),
    ("action", "reset travel target"),
    ("action", "move to travel target"),
    ("value", "travel target active"),
    ("value", "travel target ready"),
    ("value", "no active travel destinations"),
    ("value", "need travel purpose"),
    ("value", "should travel named"),
    ("value", "should leave outgrown zone"),
    ("value", "vendor trip needed"),
]

# The definitions that now come from MaintenanceValues.cpp, which is on the slice list.
SUPERSEDED = (
    "bool ShouldSellValue::GroupMemberLeavingForVendor",
    "bool ShouldSellValue::CantAffordNextSpell",
    "void ParkVendorErrand(",
)

# Each stand-in returns the real feature's "nothing exists" answer.
STAND_INS = (
    "void SetState(uint32_t, OrderState, OrderReason) { NotePool(); }",
    "void SetSupply(uint32_t, SupplyStep, uint32_t, uint32_t, SupplyStep, OrderReason, uint32_t) { NotePool(); }",
    "void CommitAuctionZone(uint32_t, uint32_t) { NotePool(); }",
    "uint32_t GuildBankTabCount(uint32_t) { NotePool(); return 0; }",
    "void NoteBankEmpty(uint32_t, uint32_t) { NotePool(); }",
    "void NoteMailEmpty(uint32_t, uint32_t) { NotePool(); }",
    "uint32_t NoteSupplySearchFailed(uint32_t, SupplyStep, uint32_t) { NotePool(); return 0; }",
    "uint32_t NoteArrivedAuctionVisit(uint32_t, bool) { NotePool(); return 0; }",
    "bool AuctionReentryAllowed(uint32_t, uint32_t) { NotePool(); return true; }",
    "uint32 OrderMailboxItems(Player*, uint32) { NotePool(); return 0; }",
    "bool IsFishingSpotGuarded(Player*, WorldPosition const&, float) { NoteMisc(); return true; }",
    "Unit* GuildOrderAuctioneerNear(PlayerbotAI*, Player*) { NotePool(); return nullptr; }",
    "bool BuyPetitionAction::canBuyPetition(Player*) { NoteMisc(); return false; }",
    "bool IsOrderFishing(PlayerbotAI*) { NoteMisc(); return false; }",
)

# The config keys the newly compiled files consume (the generator's literal fallbacks set the shipped values).
CONFIG_KEYS = (
    "AiPlayerbot.AsyncTravelPartitions",
    "AiPlayerbot.StuckTravelTeleport",
    "AiPlayerbot.TravelPickBudgetUs",
    "AiPlayerbot.VendorBatchMinCount",
    "AiPlayerbot.VendorBatchMinBagSpace",
    "AiPlayerbot.LowLevelVendorBatchMinCount",
    "AiPlayerbot.LowLevelVendorBatchMinBagSpace",
    "AiPlayerbot.GuildOrderAuctionVisits",
)


def read(relative):
    with open(os.path.join(ROOT, relative), encoding="utf-8") as f:
        return f.read()


class SliceMembership(unittest.TestCase):
    def test_the_five_sources_are_on_the_slice_list(self):
        paths = {line.strip() for line in read(LIST).splitlines() if line.strip() and not line.startswith("#")}
        for path in SOURCES:
            self.assertIn(path, paths)


class Registered(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.full = chk.full_registry()

    def test_generator_lists_every_key(self):
        for kind, key in KEYS:
            self.assertIn(key, gen.KEYS[kind], "%s '%s' is not in slice_gen_context.py" % (kind, key))

    def test_generated_context_registers_every_key_with_the_full_builds_creator(self):
        registered = chk.slice_registry()
        for kind, key in KEYS:
            self.assertIn(key, registered[kind], "%s '%s' is not in SliceAiObjectContext.cpp" % (kind, key))
            self.assertEqual(registered[kind][key]["expr"], self.full[kind][key]["expr"], key)

    def test_generated_context_is_up_to_date(self):
        proc = subprocess.run([sys.executable, os.path.join(HERE, "slice_gen_context.py"), "--check"],
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)

    def test_registry_check_no_longer_lists_them(self):
        proc = subprocess.run([sys.executable, os.path.join(HERE, "slice_registry_check.py"), "--list"],
                              capture_output=True, text=True, timeout=300)
        self.assertEqual(proc.returncode, 0, proc.stdout[-2000:] + proc.stderr)
        self.assertIn("(a) slice keys that are not in the full build, or map elsewhere: 0", proc.stdout)
        for kind, key in KEYS:
            self.assertIsNone(re.search(r"(?m)^    %s  " % re.escape(key), proc.stdout),
                              "%s '%s' is still on the missing list" % (kind, key))


class StandIns(unittest.TestCase):
    def test_the_superseded_maintenance_stand_ins_are_gone(self):
        stubs = read(STUBS)
        for gone in SUPERSEDED:
            self.assertNotIn(gone, stubs)

    def test_the_new_stand_ins_answer_nothing_exists(self):
        stubs = read(STUBS)
        for line in STAND_INS:
            self.assertIn(line, stubs)

    def test_the_farm_zone_plan_is_real(self):
        stubs = read(STUBS)
        farm = read("forever/src/host/TbHostGuildOrderFarm.cpp")
        self.assertNotIn("TortoiseBots::GuildOrders::SourcePlan PlanGuildOrderSources(", stubs)
        # The engine's travel pick reads the real index too: the old stand-ins
        # answered "no sources", so every planned zone counted as a failed
        # search and the plan rotated within three picks.
        self.assertNotIn("GuildOrderSourcesFor(", stubs)
        self.assertNotIn("GuildOrderZonesFor(", stubs)
        self.assertIn("std::vector<GuildOrderEntrySource> GuildOrderSourcesFor(uint32_t itemId)", farm)
        self.assertIn("std::vector<GuildOrderZoneSlice> GuildOrderZonesFor(int32_t entry)", farm)
        for symbol in ("void SetFarmZone(uint32_t, uint32_t, uint8_t, uint32_t, uint32_t)",
                       "void NoteSearchFailed(uint32_t, uint32_t)",
                       "void NoteSearchLanded(uint32_t)",
                       "void NoteFarmZoneTargetFailed(uint32_t, uint32_t, uint32_t, float, float, float)"):
            self.assertNotIn(symbol, stubs)
        self.assertIn("SourcePlan PlanGuildOrderSources(", farm)
        self.assertIn("bool HasFarmPlan(Player* bot, uint32_t itemId)", farm)
        orders = read("forever/src/host/TbHostGuildOrders.cpp")
        self.assertIn("void FarmStoreSetZone(", orders)
        self.assertIn("void FarmStoreNoteSearchFailed(", orders)
        self.assertIn("void FarmStoreNoteSearchLanded(", orders)
        self.assertIn("void FarmStoreNoteTargetFailed(", orders)

    def test_the_farm_trip_is_a_real_order_trip(self):
        # A far farm point is flown like any long trip, and the engine's own
        # order bookkeeping keeps the target: an empty condition let the trip
        # idle out as a leisure stay and let another purpose pre-empt it.
        farm = read("forever/src/host/TbHostGuildOrderFarm.cpp")
        self.assertIn('target->SetConditions({ "has guild travel order" })', farm)
        self.assertIn("ai::DecideFlightPlanForTarget(ai, bot, target)", farm)
        # The zone is held while the bot travels to it; a path failure counts
        # only once the bot stands in the zone it farms, while deaths count
        # wherever the leg killed the bot (grouped by the place).
        self.assertIn("bool RecordsPointFailure(Player* bot, uint32_t pointZoneId)", farm)
        self.assertIn("FarmPlanGraceActive", farm)
        self.assertIn("GiveUpFarmLeg(bot, botGuidLow, itemId)", farm)
        mover = read("ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp")
        self.assertIn("tbhost::guild_order_farm::RecordsPointFailure(bot, zoneId)", mover)
        # The counters' "an npc is in reach, arrived" shortcut is not for a
        # farm point: its own radius decides, or the bot idles in a city.
        self.assertIn("ServiceTripArrivalApplies(ServiceTripIsServicePurpose(purpose),", mover)
        orders = read("forever/src/host/TbHostGuildOrders.cpp")
        self.assertIn("void GiveUpFarmLeg(Player* bot, uint32_t botGuidLow, uint32_t itemId)", orders)
        self.assertIn("tbhost::guild_order_farm::BotFarmZoneId(bot)", orders)
        self.assertIn("SameOrderDeathPlace(place.mapId, place.x, place.y, place.atMs, mapId, x, y, nowMs)", orders)
        self.assertIn("tbhost::guild_order_farm::LocalGatherBlocked(", orders)
        self.assertIn("tbhost::guild_order_farm::NoteGatherLanded(", orders)

    def test_the_pinned_bot_and_value_answers_come_from_the_pool_store(self):
        stubs = read(STUBS)
        store = read(POOL_STORE)
        for definition in ("RandomBotFacade::GetData(", "RandomBotFacade::IsPinnedBot("):
            self.assertNotIn(definition, stubs, "%s is still a link stand-in" % definition)
            self.assertIn(definition, store, "%s is not in the pool store" % definition)


class Pair(unittest.TestCase):
    def test_the_new_helpers_exist(self):
        core = read(WL4_F)
        for name in ("GuildBankerGossipWL4", "SpellFocusIdWL4", "QuestStatusRewardedWL4",
                     "QuestStatusIncompleteWL4", "QuestStatusCompleteWL4", "QuestObjectiveSlotCountWL4",
                     "QuestReqCreatureOrGOIdWL4", "QuestReqCreatureOrGOCountWL4", "QuestObjectiveCountersWL4",
                     "TaxiNodeLookupWL4", "TaxiNodeNameWL4", "MoveSplineOriginWL4",
                     "MoveSplineTimeElapsedWL4", "LiftSetTransportWL4", "LiftTransportGuidWL4",
                     "LiftClearTransportWL4"):
            self.assertIn(name, core, "ForeverCore side lacks " + name)


class FreeKitAndConfig(unittest.TestCase):
    def test_a_free_bot_has_the_travel_strategy(self):
        self.assertIn('"grind", "group", "guild", "travel", "explore", "food"', read(KIT))
        self.assertIn('"grind", "group", "guild", "travel", "explore", "food"', read(KIT_TEST))
        self.assertNotIn('"travel", "tfish"', read(KIT_TEST))

    def test_a_free_bot_can_request_an_explore_trip(self):
        # The explore request trigger reads "need travel purpose::262144"; the answer is the explore marker strategy, and
        # the free kit must carry that marker or the purpose never enters the leisure roll.
        self.assertIn('"travel", "explore", "food"', read(KIT))
        self.assertIn('"travel", "explore", "food"', read(KIT_TEST))
        helper = read("forever/src/host/TbTravelHelpers.cpp")
        self.assertIn("case TravelDestinationPurpose::Explore:\n            return ai->HasStrategy(\"explore\", BotState::BOT_STATE_NON_COMBAT);", helper)

    def test_the_new_config_keys_ship(self):
        conf = read(CONF)
        for key in CONFIG_KEYS:
            self.assertRegex(conf, r"(?m)^%s = " % re.escape(key))


if __name__ == "__main__":
    unittest.main()
