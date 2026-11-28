#!/usr/bin/env python3
"""Wiring test for the guild-order bank-gold record.

A guild-bank withdrawal is committed by the core's handler; the order row that
records the debt is a separate write. When that write fails the copper must not
stay in the bot's purse uncounted: it goes back at the same banker, and only a
failed deposit parks it in the refund ledger.

Run:
  python3 -m unittest forever/tools/test_guild_order_gold_wiring.py
  python3 forever/tools/test_guild_order_gold_wiring.py --mutate   # must FAIL
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False
GOLD = "forever/src/host/TbHostGuildOrderGold.cpp"
ORDERS = "forever/src/host/TbHostGuildOrders.cpp"
TEST = "forever/tools/test_guild_order_gold.cpp"
FAKES = "forever/tools/guild_order_gold_fakes"


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


class TestGuildOrderGoldWiring(unittest.TestCase):
    def test_record_failure_is_compensated(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        gold = read(GOLD)
        if MUTATE:
            # The transfer is left uncounted: nothing is put back or parked.
            gold = gold.replace(
                "if (bot && tbhost::guild::DepositMoney(bot, bankerGuid, copper, &reason))",
                "if (false)",
            )
        with tempfile.TemporaryDirectory(prefix="guild-order-gold-") as tmp:
            gold_copy = os.path.join(tmp, "TbHostGuildOrderGold.cpp")
            with open(gold_copy, "w", encoding="utf-8") as f:
                f.write(gold)
            exe = os.path.join(tmp, "test_guild_order_gold")
            cmd = [
                gxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
                "-I", os.path.join(ROOT, FAKES),
                "-I", os.path.join(ROOT, "forever", "src"),
                "-I", ROOT,
                os.path.join(ROOT, TEST),
                gold_copy,
                "-o", exe,
            ]
            built = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([exe], capture_output=True, text=True, timeout=60)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("PASS: test_guild_order_gold", ran.stdout)

    def test_the_column_is_self_applied(self):
        orders = read(ORDERS)
        if MUTATE:
            orders = orders.replace(
                "        TbCharStore::Execute(\n"
                "            \"ALTER TABLE `tortoise_bots_guild_order` ADD COLUMN `giver_can_withdraw` \"",
                "        (void)0; //",
            )
        schema = orders[orders.index("bool EnsureSchema(StoreState& s)"):]
        schema = schema[:schema.index("\n}")]
        # Missing only the 2026_11_27_02 column: the module adds it itself
        # instead of disabling every order (and every held-gold refund).
        self.assertIn('HasColumns(kOrderTable, { "giver_can_withdraw" })', schema)
        self.assertIn("ADD COLUMN `giver_can_withdraw`", schema)
        self.assertIn("tinyint unsigned NOT NULL DEFAULT '0' AFTER `given`", schema)

    def test_a_draw_needs_a_live_right_and_a_cap(self):
        supply = read("forever/src/host/TbHostGuildOrderSupplyPure.h")
        self.assertIn("giverStillMayWithdraw", supply)
        self.assertIn("hasGoldCap", supply)
        orders = read(ORDERS)
        drawable = orders[orders.index("uint64_t GuildGoldDrawable(uint32_t botGuidLow, Player* bot) const"):]
        drawable = drawable[:drawable.index("\n    }")]
        self.assertIn("GiverStillMayDraw(*row)", drawable)
        self.assertIn("!row->hasGoldCap", drawable)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
