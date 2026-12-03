#!/usr/bin/env python3
"""Behavioural check for the guild-order auction travel pick (runtime/GuildOrderAuctionTravelPolicy.h).

The pick decides which auctioneer a craft order's auction leg travels to when
no counter stands in reach: a bot only ever goes to a counter of the house it
buys from, on its own map first. The rule is pure, so this compiles and runs
forever/tools/test_guild_order_auction_travel.cpp, and --mutate compiles a
broken copy of the header from a scratch include root and proves the check
can fail.

Run:
  python3 -m unittest forever/tools/test_guild_order_auction_travel_wiring.py
  python3 forever/tools/test_guild_order_auction_travel_wiring.py --mutate
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER_REL = "runtime/GuildOrderAuctionTravelPolicy.h"
PURE_TEST = ROOT / "forever/tools/test_guild_order_auction_travel.cpp"
MUTATE = False


def run_pure_test(build, include_root):
    command = ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(include_root)]
    command += [str(PURE_TEST), "-o", str(build / "test_guild_order_auction_travel")]
    built = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
    return subprocess.run([str(build / "test_guild_order_auction_travel")],
                          capture_output=True, text=True, timeout=120)


class TestGuildOrderAuctionTravel(unittest.TestCase):
    def test_pure_rules(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        include_root = ROOT
        if MUTATE:
            # The mutations the check exists for: lose the house filter (a
            # bot walks to a goblin counter it cannot use) and lose the
            # same-map preference (a bot crosses the sea for nothing).
            scratch = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-auction-travel-mut-"))
            target = scratch / HEADER_REL
            target.parent.mkdir(parents=True, exist_ok=True)
            text = (ROOT / HEADER_REL).read_text(encoding="utf-8")
            text = text.replace("if (!houseId || spawn.houseId != houseId)", "if (false)")
            text = text.replace("if (best && bestSameMap && !sameMap)", "if (false)")
            target.write_text(text, encoding="utf-8")
            include_root = scratch
        build = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-auction-travel-"))
        ran = run_pure_test(build, include_root)
        if ran.returncode != 0 or "PASS: test_guild_order_auction_travel" not in ran.stdout:
            raise AssertionError("the auction travel pick test failed:\n" + ran.stdout + ran.stderr)


if __name__ == "__main__":
    MUTATE = "--mutate" in sys.argv
    unittest.main(argv=[sys.argv[0]])
