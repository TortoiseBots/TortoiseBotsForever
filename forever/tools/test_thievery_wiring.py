#!/usr/bin/env python3
"""Wiring pins for host thievery (TBF #153): pickpocket, bag lockboxes and
the lockbox-by-mail service.

Run:
  python3 forever/tools/test_thievery_wiring.py
  python3 forever/tools/test_thievery_wiring.py --mutate   # must FAIL
"""
import os
import re
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False

HOST = "forever/src/host/TbHostThievery.cpp"
HOST_H = "forever/src/host/TbHostThievery.h"
POLICY = "ai/playerbot/policy/profession/ThieveryPolicy.h"
BOT_MGR = "forever/src/TbBotMgr.cpp"
MAIL_ACTION = "ai/playerbot/strategy/actions/MailAction.cpp"
CONF = "forever/conf/tortoisebots.conf.dist"
DOCS = "docs/server/configuration.md"
ADDON_INFO = "forever/src/host/TbAddonInfo.cpp"


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def host_text():
    text = read(HOST)
    if MUTATE:
        text = text.replace("HandleOpenItemOpcode", "SkipOpenItem")
    return text


def bot_mgr_text():
    text = read(BOT_MGR)
    if MUTATE:
        text = text.replace("tbhost::thievery::TickThievery(me, diff);", "")
    return text


class TestThieveryWiring(unittest.TestCase):
    def test_host_files_are_globbed(self):
        for name in ("TbHostThievery.cpp", "TbHostThievery.h"):
            self.assertTrue(os.path.exists(os.path.join(ROOT, "forever/src/host", name)), name)
        cmake = read("CMakeLists.txt")
        self.assertIn("host/TbHost*.cpp", cmake)

    def test_policy_stays_core_free(self):
        policy = read(POLICY)
        self.assertNotIn('#include "', policy, "the policy must not include core headers")
        for symbol in (
            "EvaluateLockbox",
            "EvaluatePickpocketBot",
            "EvaluatePickpocketTarget",
            "PickLockboxRogue",
            "LockboxReturnCopper",
            "MailPostageCopper",
            "IsLockboxServiceSubject",
            "TradeLockboxUseful",
        ):
            self.assertIn(symbol, policy, symbol)

    def test_host_drives_the_core_handlers(self):
        service = host_text()
        for symbol in (
            "HandleCastSpellOpcode",
            "HandleOpenItemOpcode",
            "HandleAutostoreLootItemOpcode",
            "HandleLootMoneyOpcode",
            "DoLootRelease",
            "tbhost::guild::SendMail",
            "IsLockboxServiceSubject",
            "CanGeneratePickPocketLoot",
            "PickPocketLootID",
            "CanHaveLoot",
            "HasStealthAura",
            "GetSkillValue(SKILL_LOCKPICKING)",
            "IsNonMeleeSpellCast",
        ):
            self.assertIn(symbol, service, f"missing {symbol} in {HOST}")
        # The spell ids come from the pure policy, not from magic numbers here.
        code = "\n".join(line.split("//", 1)[0] for line in service.splitlines())
        for magic in ("1784", "921", "1804"):
            self.assertNotRegex(code, rf"\b{magic}\b", f"{magic} must come from the policy")
        self.assertIn("TARGET_FLAG_ITEM", service)
        self.assertIn("TARGET_FLAG_UNIT", service)
        self.assertIn("CMSG_OPEN_ITEM", service)
        self.assertIn("mail->stationery == MAIL_STATIONERY_AUCTION", service)
        self.assertIn("mail->COD != 0", service)
        self.assertNotRegex(service, r"\b(CharacterDatabase|WorldDatabase)\s*[.>-]", "the service is memory only")
        self.assertNotIn("MailDraft", service)

    def test_bot_mgr_loads_ticks_and_forgets(self):
        mgr = bot_mgr_text()
        self.assertIn('#include "host/TbHostThievery.h"', mgr)
        self.assertIn("tbhost::thievery::LoadConfig();", mgr)
        self.assertIn("tbhost::thievery::TickThievery(me, diff);", mgr)
        self.assertIn("tbhost::thievery::HasActiveErrand(me)", mgr)
        self.assertGreaterEqual(mgr.count("tbhost::thievery::ForgetBot("), 2,
                                "logout and finished-session cleanup both forget the state")
        # Free bots only: the tick sits behind bot.free like the other world services.
        self.assertRegex(mgr, r"if \(bot\.free\)\s*\n\s*tbhost::thievery::TickThievery")

    def test_generic_mail_take_leaves_the_service_mail(self):
        mail_action = read(MAIL_ACTION)
        if MUTATE:
            mail_action = mail_action.replace("IsLockboxServiceMail", "NotTheService")
        self.assertIn('#include "host/TbHostThievery.h"', mail_action)
        self.assertGreaterEqual(mail_action.count("IsLockboxServiceMail(bot, mail)"), 2,
                                "the broad take and the order take both leave service mail alone")

    def test_config_and_docs_carry_the_three_keys(self):
        conf = read(CONF)
        docs = read(DOCS)
        addon = read(ADDON_INFO)
        for key in ("TortoiseBots.World.Pickpocket", "TortoiseBots.World.Lockboxes", "TortoiseBots.World.LockboxMail"):
            self.assertIn(f"{key} = 1", conf, key)
            self.assertIn(f"`{key}` | `1`", docs, key)
            self.assertIn(f'"{key}", true, 1', addon, key)
        # The code fallback equals the template value.
        host = read(HOST)
        for key in ("Pickpocket", "Lockboxes", "LockboxMail"):
            self.assertIn(f'GetBoolDefault("TortoiseBots.World.{key}", true)', host, key)

    def test_guild_rogue_list_keeps_online_and_offline_rogues(self):
        host = host_text()
        body = host.split("std::vector<LockboxRogueCandidate> GuildRogueCandidates(Player* bot)", 1)[1]
        body = body.split("\n}\n", 1)[0]
        if MUTATE:
            body = body.replace("out.push_back(candidate);", "")
        self.assertEqual(body.count("out.push_back(candidate);"), 2,
                         "an online and an offline rogue both reach the pick")

    def test_trade_window_pick_uses_the_lock_gate(self):
        host = host_text()
        host_h = read(HOST_H)
        trade = read("forever/src/host/TbAddonTrade.cpp")
        pure_test = read("forever/tools/test_thievery_policy.cpp")

        for symbol in ("TickTradedLockbox", "TradeLockboxPending", "ConfirmTradedLockbox", "ForgetTradedLockbox"):
            self.assertIn(symbol, host_h, symbol)
            self.assertIn(symbol, host, symbol)

        body = host.split("void TickTradedLockbox(Player* bot)", 1)[1]
        body = body.split("\n}\n", 1)[0]
        # The bag gate classifies the box and the pure rule is the decision.
        self.assertIn("ClassifyBox(bot, traded.box)", body)
        self.assertIn("TradeLockboxUseful(", body)
        self.assertIn("IsBotCharacter(traded.trader->GetGUID())", body)
        self.assertIn("ReadTradedBox(bot, traded)", body)
        self.assertIn("hisTrade->GetItem(TRADE_SLOT_NONTRADED)", host)
        # The pick is recorded on this side's trade data, as TB and the
        # enchant trade do; the core casts it when the window completes. A
        # client cast here is a five-second cast that movement cancels, and a
        # pick that never armed holds the accept below for good.
        self.assertIn("traded.myTrade->SetSpell(kPickLockSpellId)", body)
        for dead in ("TARGET_FLAG_TRADE_ITEM", "ObjectGuid::TradeItem", "HandleCastSpellOpcode",
                     "CastSpellAt", "kTradeRetryMs", "nextTryMs"):
            self.assertNotIn(dead, body, f"{dead} must not be in the trade pick")
        confirm = host.split("bool ConfirmTradedLockbox(Player* bot)", 1)[1]
        confirm = confirm.split("\n}\n", 1)[0]
        self.assertIn("!box->IsLocked()", confirm, "the unlocked flag is read back")
        pending = host.split("bool TradeLockboxPending(Player* bot)", 1)[1]
        pending = pending.split("\n}\n", 1)[0]
        self.assertIn("traded.box->IsLocked()", pending)
        self.assertIn("GetSpell() == 0", pending)
        # No trade packet is sent from the pick: the window's slots never change.
        for packet in ("HandleAcceptTradeOpcode", "HandleSetTradeItemOpcode", "HandleClearTradeItemOpcode"):
            self.assertNotIn(packet, body)
        # The spell id still comes from the pure policy.
        code = "\n".join(line.split("//", 1)[0] for line in body.splitlines())
        self.assertNotRegex(code, r"\b1804\b")

        self.assertIn('#include "host/TbHostThievery.h"', trade)
        self.assertIn("tbhost::thievery::TradeLockboxPending(bot)", trade)
        self.assertIn("tbhost::thievery::ConfirmTradedLockbox(bot)", trade)
        self.assertIn("tbhost::thievery::ForgetTradedLockbox(", trade)
        self.assertIn("TradeLockboxUseful", pure_test)

        # The trade tick holds its accept while the pick is pending.
        pure_trade = read("forever/src/host/TbAddonTradePure.h")
        self.assertIn("awaitingTradePick", pure_trade)
        self.assertRegex(pure_trade, r"hisAccepted\s*&&\s*!in\.myAccepted\s*&&\s*!in\.awaitingTradePick")
        self.assertIn("awaitingTradePick", read("forever/tools/test_addon_trade.cpp"))

    def test_traded_box_pick_is_recorded_before_the_accept(self):
        """The accept may only be held for a pick the same tick can record:
        recording it after the flags are read, or leaving it to a cast, is
        the round-3 stall (the bot never accepted)."""
        trade = read("forever/src/host/TbAddonTrade.cpp")
        if MUTATE:
            trade = trade.replace("tbhost::thievery::TickTradedLockbox(bot);", "")
        self.assertIn("tbhost::thievery::TickTradedLockbox(bot);", trade,
                      "the trade tick must record the pick")
        arm = trade.index("tbhost::thievery::TickTradedLockbox(bot);")
        pending = trade.index("in.awaitingTradePick = tbhost::thievery::TradeLockboxPending(bot);")
        his = trade.index("in.hisAccepted = hisTrade->IsAccepted();")
        self.assertLess(arm, pending, "the pick must be recorded before the hold is decided")
        self.assertLess(arm, his, "recording the pick un-accepts both sides: read the flags after it")
        # A window that is gone is read back, not forgotten: the partner's
        # accept can be the one that completes it.
        self.assertRegex(trade, r"if \(!myTrade\)\s*\n\s*\{\n[^}]*ConfirmTradedLockbox\(bot\);")

    def test_pure_test_exists_and_runs_the_gates(self):
        test = read("forever/tools/test_thievery_policy.cpp")
        for symbol in ("EvaluateLockbox", "EvaluatePickpocketBot", "EvaluatePickpocketTarget",
                       "PickLockboxRogue", "LockboxReturnCopper"):
            self.assertIn(symbol, test, symbol)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
