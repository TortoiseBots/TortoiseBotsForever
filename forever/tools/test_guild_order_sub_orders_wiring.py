#!/usr/bin/env python3
"""Wiring test for guild-order sub-orders: the store bookkeeping (queue,
branch rules, failed-child need list, cancel detach) behaves, the craft step
delegates a reagent it cannot source, and the placement/cancel/collect paths
are actually called from the host.

Run:
  python3 -m unittest forever/tools/test_guild_order_sub_orders_wiring.py
"""
import os
import shutil
import subprocess
import tempfile
import unittest


ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ORDERS = "forever/src/host/TbHostGuildOrders.cpp"
SUB_WORLD = "forever/src/host/TbHostGuildOrderSubOrders.cpp"
BOT_MGR = "forever/src/TbBotMgr.cpp"
CRAFT = "forever/src/host/TbHostCraftOrderPure.h"


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def compile_and_run(test_source, extra_sources=(), includes=()):
    gxx = shutil.which("g++")
    if not gxx:
        raise unittest.SkipTest("no g++")
    with tempfile.TemporaryDirectory(prefix="guild-order-sub-orders-") as tmp:
        exe = os.path.join(tmp, "check")
        cmd = [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra"]
        for inc in includes:
            cmd += ["-I", os.path.join(ROOT, inc)]
        cmd += [os.path.join(ROOT, test_source)]
        cmd += [os.path.join(ROOT, src) for src in extra_sources]
        cmd += ["-o", exe]
        built = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
        if built.returncode != 0:
            return built.returncode, built.stdout + built.stderr
        ran = subprocess.run([exe], capture_output=True, text=True, timeout=60)
        return ran.returncode, ran.stdout + ran.stderr


class TestGuildOrderSubOrderWiring(unittest.TestCase):
    def test_store_bookkeeping_behaves(self):
        code, out = compile_and_run(
            "forever/tools/test_guild_order_sub_orders.cpp",
            extra_sources=["forever/src/host/TbHostGuildOrderSubOrderStore.cpp"],
            includes=["forever/tools/guild_order_reassign_fakes", "forever/src", "."],
        )
        self.assertEqual(code, 0, out)
        self.assertIn("test_guild_order_sub_orders ok", out)

    def test_craft_step_delegates_and_waits(self):
        code, out = compile_and_run("forever/tools/test_craft_order.cpp", includes=["."])
        self.assertEqual(code, 0, out)
        self.assertIn("PASS: test_craft_order", out)
        craft = read(CRAFT)
        self.assertIn("CraftReagentAction::Delegate", craft)
        self.assertIn("CraftReagentAction::WaitForSub", craft)
        self.assertIn("coveredBySub", craft)
        self.assertIn("onNeedList", craft)

    def test_placement_and_cancel_are_wired(self):
        bot_mgr = read(BOT_MGR)
        self.assertIn("guild_order_sub::Tick()", bot_mgr)
        world = read(SUB_WORLD)
        self.assertIn("TakeDueQueuedSubOrders", world)
        self.assertIn("BuildSubOrderRecord", world)
        self.assertIn("SetOrderWorking", world)
        self.assertIn("CollectDeliveredSubOrderItems", world)
        self.assertIn("guild::BankItemStacks(", world)
        self.assertIn("guild::WithdrawItem(", world)
        orders = read(ORDERS)
        self.assertIn("guild_order_sub::CancelBranch(botGuidLow)", orders)
        self.assertIn("guild_order_sub::ClearQueuedSubOrders(botGuidLow)", orders)
        self.assertIn("guild_order_sub::RequestSubOrder(", orders)
        self.assertIn("guild_order_sub::CollectDeliveredSubOrderItems", orders)

    def test_parent_row_reaches_the_addon(self):
        orders = read(ORDERS)
        self.assertIn('.N("parent", o.parentBotGuidLow)', orders)
        self.assertIn('.N("parent", ord->parentBotGuidLow)', orders)
        addon = read("forever/src/host/TbAddonOrders.cpp")
        self.assertIn("view.parent = order.parentBotGuidLow", addon)


if __name__ == "__main__":
    unittest.main()
