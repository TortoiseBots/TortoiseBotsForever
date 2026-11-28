#!/usr/bin/env python3
"""Behavioural check for the guild-order supply rules (host/TbHostGuildOrderSupplyPure.h).

The rules decide the three things a guild order must get right before it
travels or spends: a farm order is refused for an item only shops supply, the
order's cap counts both purses, and guild gold funds a purchase before the
bot's own gold. They are pure, so this compiles and runs forever/tools/
test_guild_order_supply.cpp, and --mutate compiles a broken copy of the header
from a scratch include root and proves the check can fail.

Run:
  python3 -m unittest forever/tools/test_guild_order_supply_wiring.py
  python3 forever/tools/test_guild_order_supply_wiring.py --mutate
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER_REL = "forever/src/host/TbHostGuildOrderSupplyPure.h"
PURE_TEST = ROOT / "forever/tools/test_guild_order_supply.cpp"
MUTATE = False


def run_pure_test(build, include_root):
    command = ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(include_root)]
    command += [str(PURE_TEST), "-o", str(build / "test_guild_order_supply")]
    built = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
    return subprocess.run([str(build / "test_guild_order_supply")],
                          capture_output=True, text=True, timeout=120)


class TestGuildOrderSupply(unittest.TestCase):
    def test_pure_rules(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        include_root = ROOT
        if MUTATE:
            # The mutation the check exists for: let a farm order through for a
            # shop item, which is exactly what issue #410 refuses. The broken
            # header lives in a scratch include root; the repo file is read-only.
            scratch = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-supply-mut-"))
            target = scratch / HEADER_REL
            target.parent.mkdir(parents=True, exist_ok=True)
            text = (ROOT / HEADER_REL).read_text(encoding="utf-8")
            text = text.replace("return soldByShop && !limitedStock;", "return false;")
            # And the other rule the check exists for: an unbounded banker leg
            # walks banker -> auctioneer forever.
            text = text.replace("return failedTrips >= kBankerTopUpTrips;", "return false;")
            target.write_text(text, encoding="utf-8")
            include_root = scratch
        build = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-supply-"))
        ran = run_pure_test(build, include_root)
        if ran.returncode != 0 or "PASS: test_guild_order_supply" not in ran.stdout:
            raise AssertionError("the supply rule test failed:\n" + ran.stdout + ran.stderr)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
