#!/usr/bin/env python3
"""Behaviour and wiring checks for the guild-order need list (#610).

The store helpers AddNeedItem/SetNeedItems/ReplaceNeedItems/ClearNeedItems and
the tick's shrink/resume pass are host code, but their rules live in
runtime/GuildOrderNeedPolicy.h: merge a missing material, whisper the giver
once per new fact, shrink as bags/mail/bank deliveries arrive, resume when the
list empties. This compiles and runs forever/tools/test_guild_order_need_policy.cpp
and then pins the wiring the pure test cannot see.

Run:
  python3 -m unittest forever/tools/test_guild_order_need_wiring.py
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE_TEST = ROOT / "forever/tools/test_guild_order_need_policy.cpp"
HOST_HEADER = ROOT / "forever/src/host/TbHostGuildOrders.h"
HOST_CPP = ROOT / "forever/src/host/TbHostGuildOrders.cpp"
FARM_CPP = ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp"
WORK_POLICY = ROOT / "runtime/GuildOrderWorkPolicy.h"
ENCHANT_CPP = ROOT / "forever/src/host/TbHostGuildOrderEnchant.cpp"
CATALOG = ROOT / "forever/src/host/TbTextCatalog.h"
ADDON = ROOT / "forever/src/host/TbAddonOrders.cpp"
PLAY_DOC = ROOT / "docs/play/guild-orders.md"
DEV_DOC = ROOT / "docs/developers/guild-supply.md"


def read(path):
    return path.read_text(encoding="utf-8")


def run_pure_test():
    if shutil.which("g++") is None:
        raise unittest.SkipTest("no g++")
    build = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-need-"))
    command = ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT)]
    command += [str(PURE_TEST), "-o", str(build / "test_guild_order_need_policy")]
    built = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
    ran = subprocess.run([str(build / "test_guild_order_need_policy")],
                         capture_output=True, text=True, timeout=120)
    if ran.returncode != 0 or "PASS: test_guild_order_need_policy" not in ran.stdout:
        raise AssertionError("the need policy test failed:\n" + ran.stdout + ran.stderr)


class TestGuildOrderNeedList(unittest.TestCase):
    def test_pure_policy(self):
        run_pure_test()

    def test_store_helpers_declared_and_defined(self):
        header = read(HOST_HEADER)
        source = read(HOST_CPP)
        for declaration in (
            "void AddNeedItem(",
            "void SetNeedItems(",
            "bool ReplaceNeedItems(",
            "void ClearNeedItems(",
            "void FlushNeedWhisper(",
        ):
            self.assertIn(declaration, header, declaration)
        for definition in (
            "void AddNeedItem(uint32_t botGuidLow, uint32_t itemId, uint32_t count, bool bankDenied)",
            "void SetNeedItems(uint32_t botGuidLow, std::vector<NeedItem> const& items, bool bankDenied)",
            "bool ReplaceNeedItems(uint32_t botGuidLow, std::vector<NeedItem> const& expected,",
            "void ClearNeedItems(uint32_t botGuidLow)",
            "void FlushNeedWhisper(uint32_t botGuidLow)",
        ):
            self.assertIn(definition, source, definition)

    def test_unsourceable_reagent_joins_list_without_parking(self):
        source = read(HOST_CPP)
        self.assertIn("SetNeedItems(botGuidLow, list, bankDenied);", source)
        self.assertIn("AddNeedItem(botGuidLow, need.itemId, need.count, bankDenied);", source)
        self.assertIn('outReason = "needitems";', source)
        self.assertIn("MergeNeedItem(list, need.itemId, need.count);", source)
        # A no-source step parks the row instead of ending it cant.
        self.assertIn("MergeNeedItem(list, rec.itemId, dec.remaining);", source)
        self.assertIn('"[W9] need id=', source)

    def test_tick_shrinks_and_resumes(self):
        source = read(HOST_CPP)
        self.assertIn("CollectNeedHeld(bot, record, held);", source)
        self.assertIn("ShrinkNeedItems(record.needItems, held);", source)
        self.assertIn("NeedListResumes(parked, record.needItems)", source)
        self.assertIn("NeedLadderCheckDue(nowMs, record.lastBankCheckMs)", source)
        self.assertIn("!MaintainNeedItems(bot, rec, uint32_t(nowMs))", source)
        self.assertIn("town::GetMailItem(bot, itemGuid)", source)
        self.assertIn("guild::BankItemCount(record.guildId, need.itemId)", source)

    def test_whisper_once_per_change(self):
        source = read(HOST_CPP)
        self.assertIn("NeedWhisperDue(record->state, record->reason", source)
        self.assertIn("NeedListNeedsWhisper(record->lastNeedWhisper", source)
        self.assertIn("NeedWhisperTokenUnion(record->lastNeedWhisper, record->needItems)", source)
        self.assertIn('"tb_guildorder_need"', source)
        self.assertIn("tb_guildorder_need", read(CATALOG))
        # The enchant leg shares the same list and the same whisper gate.
        enchant = read(ENCHANT_CPP)
        self.assertIn("record.needWhispered = !TortoiseBots::GuildOrders::NeedListNeedsWhisper(", enchant)
        self.assertIn("FlushNeedWhisper(botGuidLow);", enchant)

    def test_farm_order_never_needs_its_own_item(self):
        source = read(HOST_CPP)
        policy = read(WORK_POLICY)
        # The no-source decision is the pure policy; a farm order refuses
        # instead of parking on the need list.
        self.assertIn("DecideSourceFailure(OrderType type, uint32_t remaining, bool engineWaiting)", policy)
        self.assertIn("SourceFailureAction::Refuse", policy)
        self.assertIn("DecideSourceFailure(rec.type, dec.remaining, engineWaiting)", source)
        self.assertIn("case SourceFailureAction::Retry:", source)
        self.assertIn("MergeNeedItem(list, rec.itemId, dec.remaining);", source)
        # A login's first ticks retry until the engine attaches.
        self.assertIn("NoteLoginSourceWait(botGuidLow);", source)
        self.assertIn("LoginSourceWaitActive(botGuidLow", source)
        self.assertIn("s.sourceWaitFromMs.erase(botGuidLow);", source)
        # A row an older park left holding its own item drops it and resumes.
        self.assertIn("record.type == OrderType::Farm && !record.needItems.empty()", source)

    def test_farm_trip_walks_grouped_bots(self):
        farm = read(FARM_CPP)
        # The trip plans a zone for any engine it can drive; the leisure travel
        # strategy is no longer the gate.
        plan = farm.split("bool HasFarmPlan(Player* bot, uint32_t itemId)")[1].split("\n}")[0]
        self.assertNotIn('HasStrategy("travel"', plan)
        self.assertIn("CanDriveFarmTrip(PlayerbotAIStorage::Instance().GetAI(bot))", plan)
        # A kit without travel (a companion) is lent "travel once" and its
        # follow row is lifted for the trip, or the leash row outranks the walk.
        step = farm.split("bool StepTravel(Player* bot, uint32_t botGuidLow")[1]
        self.assertIn("LendTripMovementLocked(bot, ai)", step)
        lend = farm.split("bool LendTripMovementLocked(Player* bot, PlayerbotAI* ai)")[1].split("\n}")[0]
        self.assertIn('ChangeStrategy("+travel once", BotState::BOT_STATE_NON_COMBAT)', lend)
        self.assertIn('ChangeStrategy("-follow", BotState::BOT_STATE_NON_COMBAT)', lend)
        self.assertIn("bool lentTravelOnce = false;", farm)
        # The delivery walk lends the same movement, so a companion holding the
        # items hands them in instead of refusing.
        deliver = read(ROOT / "forever/src/host/TbHostGuildOrderDeliver.cpp")
        self.assertIn("tbhost::guild_order_farm::CanDriveFarmTrip(ai)", deliver)
        self.assertIn("tbhost::guild_order_farm::LendTripMovement(bot, ai)", deliver)
        # The lifted follow row outlives the trip (a delivery still owns the
        # walk) and comes back once the row is over.
        self.assertIn("LiftedFollow().insert(bot->GetGUID().GetCounter());", farm)
        self.assertIn("void RestoreLiftedFollow(Player* bot)", farm)
        self.assertIn('ChangeStrategy("+follow", BotState::BOT_STATE_NON_COMBAT)', farm)
        self.assertIn('ChangeStrategy("-travel once", BotState::BOT_STATE_NON_COMBAT)', farm)
        self.assertIn("RestoreLiftedFollow(bot);", read(HOST_CPP))
        # A stay or guard is the player's own movement order: the leg does
        # not fight it, and the order refuses instead of stalling.
        self.assertIn('HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT)', farm)

    def test_rows_and_docs(self):
        self.assertIn("NeedItemsToken(order.needItems)", read(ADDON))
        play = read(PLAY_DOC)
        self.assertIn("need list", play.lower())
        self.assertIn("needitems", play)
        dev = read(DEV_DOC)
        self.assertIn("need list", dev.lower())
        self.assertIn("AddNeedItem", dev)


if __name__ == "__main__":
    unittest.main()
