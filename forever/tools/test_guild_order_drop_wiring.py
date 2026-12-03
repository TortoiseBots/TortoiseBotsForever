#!/usr/bin/env python3
"""Wiring and behaviour checks for creature-drop Farm orders.

The boot index of creature body loot lives in TbHostGuildOrderDrop.cpp; the
farm planner, the read side and the zone dwell must all use it, so a trade
good such as Linen Cloth is accepted at give and the bot walks to a creature
zone, kills and loots there. The pure source rules are compiled and run here.

Run:
  python3 -m unittest forever/tools/test_guild_order_drop_wiring.py
  python3 forever/tools/test_guild_order_drop_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MUTATE = False

DROP_HEADER = ROOT / "forever/src/host/TbHostGuildOrderDrop.h"
DROP_CPP = ROOT / "forever/src/host/TbHostGuildOrderDrop.cpp"
LOOT_HEADER = ROOT / "forever/src/host/TbHostGuildOrderLoot.h"
FARM_CPP = ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp"
READ_CPP = ROOT / "forever/src/host/TbHostGuildOrderRead.cpp"
GRIND_VALUE = ROOT / "ai/playerbot/strategy/values/GrindTargetValue.cpp"
GRIND_HEADER = ROOT / "ai/playerbot/strategy/values/GrindTargetValue.h"
LOOT_STACK = ROOT / "ai/playerbot/LootObjectStack.cpp"
LOOT_ACTION = ROOT / "ai/playerbot/strategy/actions/LootAction.cpp"
SOURCES_POLICY = ROOT / "runtime/GuildOrderSourcesPolicy.h"
READ_POLICY = ROOT / "runtime/GuildOrderReadPolicy.h"
SOURCES_TEST = ROOT / "tools/test_guild_order_sources_policy.cpp"
READ_TEST = ROOT / "forever/tools/test_guild_order_read.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def compile_and_run(source, name):
    if shutil.which("g++") is None:
        raise unittest.SkipTest("no g++")
    build = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-drop-"))
    command = ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT)]
    command += [str(source), "-o", str(build / name)]
    built = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
    ran = subprocess.run([str(build / name)], capture_output=True, text=True, timeout=120)
    if ran.returncode != 0:
        raise AssertionError("the pure test failed:\n" + ran.stdout + ran.stderr)


class TestGuildOrderDrop(unittest.TestCase):
    def test_pure_drop_rules(self):
        compile_and_run(SOURCES_TEST, "test_guild_order_sources_policy")
        compile_and_run(READ_TEST, "test_guild_order_read")
        policy = read(SOURCES_POLICY)
        if MUTATE:
            policy = policy.replace("inline constexpr float kMinCreatureDropChancePct = 3.0f;",
                                    "inline constexpr float kMinCreatureDropChancePct = 1.0f;")
        self.assertIn("kMinCreatureDropChancePct = 3.0f", policy)
        self.assertIn("inline bool DropSourceLevelFits", policy)
        self.assertIn("kDropLevelMargin = 2", policy)
        # Neutral order prey (boars) is attackable; only friendly is refused.
        self.assertIn("inline bool FactionTemplatesAttackable", policy)
        self.assertIn("kOrderDropHuntYd", policy)
        verdict = read(READ_POLICY)
        if MUTATE:
            verdict = verdict.replace("if (dropSource)\n        return OrderReason::NoRange;", "")
        self.assertIn("bool dropSource, uint16_t dropMinLevel, uint32_t botLevel", verdict)
        self.assertIn("if (dropSource)\n        return OrderReason::NoRange;", verdict)

    def test_drop_index_reads_body_loot_once(self):
        source = read(DROP_CPP)
        if MUTATE:
            source = source.replace('LoadLootRows("creature_loot_template", loot);', "")
        self.assertIn('LoadLootRows("creature_loot_template", loot);', source)
        self.assertIn('LoadLootRows("reference_loot_template", references);', source)
        self.assertIn("creature_template_difficulty", source)
        self.assertIn("`LootID`", source)
        self.assertIn("if (state.loaded)", source)
        self.assertIn("CreatureRankExcludedFromSoloFarm", source)
        self.assertIn("GetCreatureClassicLevel", source)
        self.assertIn("ITEM_CLASS_TRADE_GOODS", source)
        self.assertIn("CreatureDropChanceFarmable", source)
        self.assertIn('[W7] drop sources', source)
        self.assertIn("bool GuildOrderDropMobFor(Player* bot, uint32_t creatureEntry)", source)
        header = read(DROP_HEADER)
        for symbol in ("struct DropSource", "LoadDropSources", "DropSourcesSnapshot", "DropMobFor"):
            self.assertIn(symbol, header)
        loot = read(LOOT_HEADER)
        self.assertIn("LoadLootRows", loot)
        self.assertIn("CollectChances", loot)

    def test_farm_planner_plans_drop_zones(self):
        farm = read(FARM_CPP)
        if MUTATE:
            farm = farm.replace("source.flag = uint8_t(SourceDrop);", "source.flag = uint8_t(SourceSkin);")
        self.assertIn('#include "host/TbHostGuildOrderDrop.h"', farm)
        self.assertIn("tbhost::guild_order_drop::LoadDropSources();", farm)
        self.assertIn("tbhost::guild_order_drop::DropSourcesSnapshot()", farm)
        self.assertIn("uint8_t(SourceDrop)", farm)
        # The planner accepts drop sources, gates them by the creature's own
        # level (kill window, not the gather window) and by attackability
        # (neutral order prey such as boars stay farmable).
        self.assertIn("source.flag != SourceDrop", farm)
        self.assertIn("DropSourceLevelFits(sourceLevel, botLevel)", farm)
        self.assertIn("(skin || drop) && !ai::GuildOrderPreyAttackableByBot", farm)
        # The spawn pass indexes the drop creatures like the skin ones, and
        # the trip hunts there with the grind purpose and its own dwell.
        self.assertIn("preyEntries", farm)
        self.assertIn("TravelDestinationPurpose::Grind", farm)
        self.assertIn("LivingDropSourceNear", farm)
        self.assertIn("GuildOrderDropMobFor", farm)
        self.assertIn("trip.drop", farm)
        self.assertIn("bool OrderPreyHuntActive(Player* bot)", farm)
        self.assertIn("kOrderDropHuntYd", farm)

    def test_order_bot_hunts_its_drop_creatures(self):
        # The parked drop order steers the free AI's pick to the order's own
        # creatures (neutral included) instead of the zone's ordinary mobs.
        grind = read(GRIND_VALUE)
        if MUTATE:
            grind = grind.replace("if (Unit* orderPrey = FindOrderPrey())\n        return orderPrey;", "")
        self.assertIn('#include "host/TbHostGuildOrderFarm.h"', grind)
        self.assertIn("tbhost::guild_order_farm::OrderPreyHuntActive(bot)", grind)
        self.assertIn("Unit* GrindTargetValue::FindOrderPrey()", grind)
        self.assertIn("ai::GuildOrderDropMobFor(bot, creature->GetEntry())", grind)
        self.assertIn("if (Unit* orderPrey = FindOrderPrey())", grind)
        self.assertIn("kOrderDropHuntYd", grind)
        header = read(GRIND_HEADER)
        self.assertIn("Unit* FindOrderPrey();", header)

    def test_order_prey_corpses_are_looted(self):
        # Kills of the order's creatures are opened even when the ordered item
        # is the only thing on them the loot filter would not pick.
        for path in (LOOT_STACK, LOOT_ACTION):
            source = read(path)
            if MUTATE:
                source = source.replace("GuildOrderDropMobFor(bot, guid.GetEntry())", "false")
            self.assertIn("GuildOrderDropMobFor(bot, guid.GetEntry())", source)

    def test_read_side_accepts_drop_at_give(self):
        reads = read(READ_CPP)
        if MUTATE:
            reads = reads.replace("row.sources |= SourceDrop;", "")
        self.assertIn('#include "host/TbHostGuildOrderDrop.h"', reads)
        self.assertIn("tbhost::guild_order_drop::DropSourcesSnapshot()", reads)
        self.assertIn("row.sources |= SourceDrop;", reads)
        self.assertIn("row.dropMinLevel = gather->second.dropMinLevel;", reads)
        self.assertIn("(row.sources & SourceDrop) != 0, row.dropMinLevel", reads)
        self.assertIn("PlanGuildOrderSources(bot, itemId, OrderType::Farm, false)", reads)
        self.assertIn('S("zone", ZoneNameFor(plan.zones.front().zoneId))', reads)

    def test_player_doc_names_drops(self):
        doc = read(ROOT / "docs/play/guild-orders.md")
        self.assertIn("trade good", doc)
        self.assertIn("cloth", doc)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
