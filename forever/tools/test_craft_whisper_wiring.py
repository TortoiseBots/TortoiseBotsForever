#!/usr/bin/env python3
"""Wiring pins for the `craft` and `wts` whisper words (TBF #620).

No game build: the pure rules are compiled and run with g++; the world half is checked for the hooks and replies it must carry,
and the whisper page for the two words moving out of the "not yet" list.
"""
from __future__ import annotations

import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever/src/host"
PURE = HOST / "TbCraftWhisperPure.h"
HDR = HOST / "TbHostCraftWhisper.h"
CPP = HOST / "TbHostCraftWhisper.cpp"
CHAT_IN = HOST / "chat/TbChatIn.cpp"
TRADE = HOST / "TbAddonTrade.cpp"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
CATALOG = HOST / "TbTextCatalog.h"
DOC = ROOT / "docs/play/commands/whispers.md"
PURE_TEST = ROOT / "forever/tools/test_craft_whisper_pure.cpp"


def check(mutate: bool = False) -> None:
    pure = PURE.read_text()
    hdr = HDR.read_text()
    cpp = CPP.read_text()
    chat_in = CHAT_IN.read_text()
    trade = TRADE.read_text()
    scripts = SCRIPTS.read_text()
    catalog = CATALOG.read_text()
    doc = DOC.read_text()

    if mutate:
        chat_in = chat_in.replace("tbhost::craftwhisper::HandleChat(receiver, sender, line.text)",
                                  "false /* disabled */")

    for token in ("ParseCommand", "WtsItemId", "CraftFeeCopper", "CheckReagentTrade", "CheckPaymentTrade",
                  "ShouldOfferWts"):
        assert token in pure, f"TbCraftWhisperPure.h missing {token}"

    for token in ("HandleChat", "HandlesTrade", "RegisterScripts"):
        assert token in hdr, f"TbHostCraftWhisper.h missing {token}"

    for token in (
        "FindCraftRecipeForItem",
        "HandleInitiateTradeOpcode",
        "HandleBeginTradeOpcode",
        "HandleBusyTradeOpcode",
        "HandleSetTradeItemOpcode",
        "HandleAcceptTradeOpcode",
        "HandleCancelTradeOpcode",
        "HandleCastSpellOpcode",
        "tbtext::Whisper",
        "IsFreePoolBot",
        "GetBotBuyPrice",
    ):
        assert token in cpp, f"TbHostCraftWhisper.cpp missing {token}"

    assert "tbhost::craftwhisper::HandleChat(receiver, sender, line.text)" in chat_in, \
        "TbChatIn.cpp must claim the craft/wts whisper before the inbox"
    assert "tbhost::craftwhisper::HandlesTrade(bot, trader)" in trade, \
        "TbAddonTrade.cpp must leave a craft window to the craft driver"
    assert "tbhost::craftwhisper::RegisterScripts();" in scripts, "TbScripts.cpp must register the craft tick"

    for key in ("tb_craft_usage", "tb_craft_none", "tb_craft_busy", "tb_craft_bags", "tb_craft_reagents_only",
                "tb_craft_fee_only", "tb_craft_plan", "tb_craft_known", "tb_craft_no_crafts", "tb_craft_reset",
                "tb_craft_ready", "tb_craft_failed", "tb_craft_expired", "tb_wts_offer"):
        assert f'"{key}"' in cpp, f"the world half does not use {key}"
        assert f'{{ "{key}",' in catalog, f"TbTextCatalog.h lacks {key}"

    unavailable = re.search(r"answered once that feature lands:([^\n]*)", doc)
    assert unavailable, "the whisper page lost the not-yet list"
    for word in ("`craft`", "`wts`"):
        assert word not in unavailable.group(1), f"{word} is still listed as not answered"

    assert "## Crafting for hire" in doc, "the whisper page needs its craft section"
    assert "Pool bots buying your item" in doc, "the whisper page needs its wts section"
    assert "Owner or GM" in doc.split("## Crafting for hire", 1)[1], "craft's tier must be documented"

    print("OK test_craft_whisper_wiring")


def run_pure() -> None:
    with tempfile.TemporaryDirectory() as tmp:
        exe = pathlib.Path(tmp) / "test_craft_whisper_pure"
        build = subprocess.run(
            ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I.", "-Iforever/src",
             str(PURE_TEST.relative_to(ROOT)), "-o", str(exe)],
            cwd=ROOT, capture_output=True, text=True)
        assert build.returncode == 0, build.stderr
        ran = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True)
        assert ran.returncode == 0, ran.stderr
        assert "OK test_craft_whisper_pure" in ran.stdout, ran.stdout


if __name__ == "__main__":
    mutate_mode = "--mutate" in sys.argv[1:]
    if mutate_mode:
        try:
            check(mutate=True)
        except AssertionError:
            print("OK mutation failed as expected")
            sys.exit(0)
        print("FAIL mutation did not fail", file=sys.stderr)
        sys.exit(1)
    run_pure()
    check(mutate=False)
