#!/usr/bin/env python3
"""Wiring test for the auction-funded banker leg.

A guild-order buy walks to the guild banker for the guild's gold. The
auctioneer is out of the bot's reach for the whole walk, so the leg has to be
kept between ticks and resumed before the buy step checks the auctioneer;
otherwise the bot is sent back and forth and never withdraws. The leg is also
bounded: a bank that refuses, or a banker the bot cannot path to, ends the
trip and marks the order, instead of walking forever.

Run:
  python3 -m unittest forever/tools/test_guild_order_banker_leg_wiring.py
  python3 forever/tools/test_guild_order_banker_leg_wiring.py --mutate   # must FAIL
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False
ORDERS = "forever/src/host/TbHostGuildOrders.cpp"
LEG = "forever/src/host/TbHostGuildOrderBankerLeg.cpp"
LEG_HEADER = "forever/src/host/TbHostGuildOrderBankerLeg.h"
TEST = "forever/tools/test_guild_order_banker_leg.cpp"
FAKES = "forever/tools/guild_order_banker_leg_fakes"


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def body(text, signature):
    start = text.index(signature)
    end = text.index("\n    }", start)
    return text[start:end]


def leg_text():
    text = read(LEG)
    if MUTATE:
        # A leg that does not survive the tick: the next buy step sends the
        # bot back to the auctioneer.
        text = text.replace("Legs()[botGuidLow] = leg;", "Legs().erase(botGuidLow);")
    return text


class TestGuildOrderBankerLegWiring(unittest.TestCase):
    def test_compiled_leg_behaviour(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="guild-order-banker-leg-") as tmp:
            # The scenario under test mutates the leg, so build it from the
            # (possibly mutated) text beside the real sources.
            leg_copy = os.path.join(tmp, "TbHostGuildOrderBankerLeg.cpp")
            with open(leg_copy, "w", encoding="utf-8") as f:
                f.write(leg_text())
            exe = os.path.join(tmp, "test_guild_order_banker_leg")
            cmd = [
                gxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
                "-I", os.path.join(ROOT, FAKES),
                "-I", os.path.join(ROOT, "forever", "src"),
                os.path.join(ROOT, TEST),
                leg_copy,
                "-o", exe,
            ]
            built = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([exe], capture_output=True, text=True, timeout=60)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("PASS: test_guild_order_banker_leg", ran.stdout)

    def test_buy_resumes_the_leg_before_checking_the_auctioneer(self):
        orders = read(ORDERS)
        buy = body(orders, "bool StepBuyOnAuction(")
        self.assertIn("HasBankerLeg(botGuidLow)", buy)
        self.assertIn("ResumeBankerLeg(", buy)
        # The leg comes first: an out-of-reach auctioneer must not turn the bot
        # back before the banker is reached. The counter search is ReachCounter.
        self.assertLess(buy.index("HasBankerLeg(botGuidLow)"), buy.index("ReachCounter("))
        self.assertLess(buy.index("ResumeBankerLeg("), buy.index("ReachCounter("))
        self.assertIn("FindNearestFactionAuctioneer",
                      body(orders, "static CounterResult ReachCounter("))
        # The top-up starts the leg instead of walking to the banker itself.
        top_up = body(orders, "bool StepGuildGoldTopUp(")
        self.assertIn("StartBankerLeg(", top_up)
        self.assertNotIn("MovePoint", top_up)
        self.assertIn("GiveUpBankerLeg(", top_up)

    def test_giving_up_marks_the_order_once(self):
        orders = read(ORDERS)
        give_up = body(orders, "void GiveUpBankerLeg(")
        self.assertIn("NoteGoldTopUpFailed(botGuidLow, auctionId)", give_up)
        self.assertIn("row->reason = OrderReason::BankDenied;", give_up)
        self.assertIn("GiveOrder(*row)", give_up)
        self.assertEqual(give_up.count("TC_LOG_WARN"), 1)
        # The leg's own trip budget lives in the pure supply rules.
        supply = read("forever/src/host/TbHostGuildOrderSupplyPure.h")
        self.assertIn("kBankerTopUpTrips", supply)
        self.assertIn("BankerTopUpGivesUp", supply)
        self.assertIn("BankerWalkOutOfTime", supply)
        leg = read(LEG)
        self.assertIn("BankerTopUpGivesUp", leg)
        self.assertIn("BankerWalkOutOfTime", leg)
        header = read(LEG_HEADER)
        self.assertIn("HasBankerLeg", header)

    def test_the_order_row_is_not_walked_for_nothing(self):
        # A cancelled order, a lost giver right or a lost gold= cap drops the
        # leg instead of keeping the bot on the road: the buy step forgets it
        # and releases the purse so the refund pass can take the gold back.
        orders = read(ORDERS)
        buy = body(orders, "bool StepBuyOnAuction(")
        self.assertIn("ForgetBankerLeg(botGuidLow)", buy)
        self.assertIn("ReleaseAuctionGold(botGuidLow)", buy)
        self.assertIn("row->cancelled", buy)
        self.assertIn("GiverStillMayDraw(*row)", buy)
        self.assertIn("!row->hasGoldCap", buy)
        # An unrecorded withdrawal is put back or parked, never bought with.
        self.assertIn("NoteGuildGoldWithdrawn(botGuidLow, bot, leg.bankerGuid, leg.copper)", buy)
        self.assertIn("bank-record-failed", buy)

    def test_auction_precheck_keeps_an_active_banker_leg(self):
        # The auctioneer is out of reach for the whole walk to the bank. The
        # precheck must not turn the bot back before StepBuyOnAuction can
        # resume the leg; the leg's own trip budget ends a walk that cannot
        # reach the bank.
        orders = read(ORDERS)
        if MUTATE:
            orders = orders.replace(
                """        if (HasBankerLeg(botGuidLow))
            return true;
""",
                "",
            )
        check = body(orders, "bool CanBuyOnAuction(")
        self.assertIn("HasBankerLeg(botGuidLow)", check)
        self.assertLess(check.index("HasBankerLeg(botGuidLow)"),
                        check.index("FindNearestFactionAuctioneer"))


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
