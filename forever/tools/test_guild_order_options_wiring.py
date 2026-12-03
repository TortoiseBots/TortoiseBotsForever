#!/usr/bin/env python3
"""Wiring test for guild order options (TBF #611): the working-time limit, the
keep/stock watch and the bring= ticked materials.

The three rules are pure headers, so this compiles and runs their standalone
tests and then pins the host paths that feed them:

1. The bot manager counts each order's worked time every turn.
2. The timeout delivers what the bot holds and ends cant/timeout.
3. A delivered keep round moves the row to stocked and a due bank look
   re-arms the next round.
4. A ticked craft reagent gets no sub-craft, node or auction leg, and its
   remainder goes through AddNeedItem.

Run:
  python3 -m unittest forever/tools/test_guild_order_options_wiring.py
  python3 forever/tools/test_guild_order_options_wiring.py --mutate   # must FAIL
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False

HOST = "forever/src/host/TbHostGuildOrders.cpp"
HEADER = "forever/src/host/TbHostGuildOrders.h"
BOTMGR = "forever/src/TbBotMgr.cpp"
PURE_TESTS = (
    "tools/test_guild_order_giveup_policy.cpp",
    "tools/test_guild_order_keep_policy.cpp",
    "tools/test_guild_order_bring_policy.cpp",
)


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def compiles_pure_test(rel):
    build = tempfile.mkdtemp(prefix="guild-order-options-")
    out = os.path.join(build, os.path.basename(rel) + ".bin")
    built = subprocess.run(
        ["g++", "-std=c++20", "-O1", "-Wall", "-Wextra",
         os.path.join(ROOT, rel), "-o", out],
        capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed for %s:\n%s" % (rel, built.stdout + built.stderr))
    ran = subprocess.run([out], capture_output=True, text=True, timeout=60)
    shutil.rmtree(build, ignore_errors=True)
    return ran


class GuildOrderOptionsWiring(unittest.TestCase):
    def test_pure_rules_build_and_pass(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        for rel in PURE_TESTS:
            ran = compiles_pure_test(rel)
            self.assertEqual(ran.returncode, 0, rel + ":\n" + ran.stdout + ran.stderr)

    def test_worked_time_is_counted_every_bot_turn(self):
        botmgr = read(BOTMGR)
        if MUTATE:
            botmgr = botmgr.replace("TickOrderWorkClock(me, sinceLastMs);", ";")
        self.assertIn("TickOrderWorkClock(me, sinceLastMs);", botmgr)
        # The clock runs before the idle gate, so walking and casting count too.
        self.assertLess(botmgr.index("TickOrderWorkClock(me, sinceLastMs);"),
                        botmgr.index("TickBotOrder(me);"))

        header = read(HEADER)
        self.assertIn("void TickOrderWorkClock(Player* bot, uint32_t elapsedMs);", header)
        host = read(HOST)
        self.assertIn("void TickOrderWorkClock(Player* bot, uint32_t elapsedMs)", host)
        self.assertIn("state != OrderState::Working", host)
        self.assertIn("kWorkClockFlushMs", host)

    def test_timeout_delivers_held_stock_and_ends_cant(self):
        host = read(HOST)
        if MUTATE:
            host = host.replace("IsOrderTimeout(workedTotal, rec.hours)", "false")
        self.assertIn("IsOrderTimeout(workedTotal, rec.hours)", host)
        self.assertIn("rec.reason = OrderReason::Timeout;", host)
        self.assertIn("rec.state = OrderState::Cant;", host)
        # A staying row hands over every held stack before it ends.
        self.assertIn("uint32_t const missing = stopping", host)
        self.assertIn("rec.state = OrderState::Delivering;", host)

    def test_keep_watch_counts_the_bank_and_rearms_a_round(self):
        host = read(HOST)
        if MUTATE:
            host = host.replace("KeepCheckDue(nowSec, rec.lastBankCheckMs)", "false")
        self.assertIn("KeepCheckDue(nowSec, rec.lastBankCheckMs)", host)
        self.assertIn("tbhost::guild::BankItemCount(rec.guildId, rec.itemId)", host)
        self.assertIn("KeepMissing(rec.stockTarget, bankCount)", host)
        self.assertIn("KeepWatchesBank(rec.keep, rec.stockTarget)", host)
        self.assertIn("void StartKeepWatch(OrderRecord& record, uint32_t nowMs)", host)
        self.assertIn("void RearmKeepRound(OrderRecord& record, uint32_t amount, uint32_t nowMs)", host)
        self.assertIn("record.state = OrderState::Stocked;", host)
        # A stocked row with guild gold held is not turned into a refund stub.
        self.assertIn("IsTerminal(record.state) && record.guildGoldHeld > 0", host)

    def test_ticked_materials_are_never_sourced(self):
        host = read(HOST)
        if MUTATE:
            host = host.replace("AddNeedItem(botGuidLow, rdec.reagentItemId, rdec.missingCount);", ";")
        giver = host.index("bool const giverBrings = order && BringTickedBlocksLeg(order->bringItems, rId);")
        gate = host.index("if (!giverBrings)", giver)
        sub = host.index("r.canCraftSub", gate)
        gather = host.index("r.canGather", gate)
        buy = host.index("r.canBuyAh", gate)
        self.assertGreater(sub, gate)
        self.assertGreater(gather, gate)
        self.assertGreater(buy, gate)
        # Bags and mailbox are still collected and the remainder is recorded.
        self.assertIn("AddNeedItem(botGuidLow, rdec.reagentItemId, rdec.missingCount);", host)
        self.assertIn("void AddNeedItem(uint32_t botGuidLow, uint32_t itemId, uint32_t count, bool bankDenied)", host)
        self.assertIn("MergeNeedItem(merged, itemId, count);", host)

    def test_player_and_developer_pages_state_the_behaviour(self):
        play = read("docs/play/guild-orders.md")
        supply = read("docs/developers/guild-supply.md")
        self.assertNotIn("stored but do not change what the bot does", play)
        self.assertIn("Working time (`hours`)", play)
        self.assertIn("Keep in stock (`keep`)", play)
        self.assertIn("Materials you bring (`bring=`)", play)
        self.assertIn("| `stocked` |", play)
        self.assertIn("`timeout`", play)
        self.assertIn("## Order options", supply)
        self.assertIn("BringTickedBlocksLeg", supply)
        self.assertNotIn("the order time limit, the relist ledger", supply)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
