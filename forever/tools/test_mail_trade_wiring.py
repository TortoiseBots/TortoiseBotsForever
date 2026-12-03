#!/usr/bin/env python3
"""Wiring pins for bot mail and trade gold.

The rules are forever/src/host/TbHostMailPure.h, exercised by forever/tools/test_mail_trade.cpp,
which this file builds and runs. These pins prove the host half:

  * the `sendmail` and `trade <money>` whispers are claimed in TbChatIn before the engine inbox,
    and `sendmail` is no longer a feature word of the whisper page;
  * the mail goes through the core's own send-mail handler (`HandleSendMail`) with COD for a pool
    bot, refuses soulbound/conjured items and guild-order stock before sending, and reads the
    pool-bot sale price for the COD;
  * the owner/GM chat tier guards both words;
  * `.bot trade <bot> <money>` and the `trade <money>` whisper share trade::PlaceGold, which sets
    the coins through `HandleSetTradeGoldOpcode` and refuses more than the bot carries;
  * the whisper page documents both words and the `.bot` tables show the money argument.

Run: python3 -m unittest forever/tools/test_mail_trade_wiring.py
"""
import os
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever/src/host"


class TheHostHalf(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.pure = (HOST / "TbHostMailPure.h").read_text()
        cls.host = (HOST / "TbHostMail.cpp").read_text()
        cls.trade = (HOST / "TbAddonTrade.cpp").read_text()
        cls.ops = (HOST / "player/TbPlayerOps.cpp").read_text()
        cls.chat = (HOST / "chat/TbChatIn.cpp").read_text()
        cls.unit = (ROOT / "forever/tools/test_mail_trade.cpp").read_text()

    def test_the_pure_rules_cover_both_words(self):
        for token in ("ParseMoney", "ParseSendMailArgs", "JudgeMail", "JudgeTradeGold",
                      "Refusal::Soulbound", "Refusal::Conjured", "Refusal::GuildStock",
                      "Refusal::PoolMoney", "Refusal::NotEnoughMoney"):
            self.assertIn(token, self.pure)

    def test_the_pure_header_is_core_free(self):
        for forbidden in ("#include \"Player.h\"", "#include \"Item.h\"", "WorldSession", "class Player"):
            self.assertNotIn(forbidden, self.pure)

    def test_the_whisper_is_claimed_before_the_inbox(self):
        self.assertIn("tbhost::mail::HandleWhisper(receiver, sender, line.text)", self.chat)
        self.assertIn("#include \"host/TbHostMail.h\"", self.chat)

    def test_the_owner_tier_guards_both_words(self):
        self.assertIn("ChatOwnerOrGm", self.host)
        self.assertIn("chatin::StillAuthorized", self.host)
        self.assertIn("rbac::RBAC_PERM_COMMAND_GM", self.host)
        self.assertIn("player::CallerOwnsBotForChat", self.host)
        self.assertEqual(2, self.host.count('bot->Whisper("Only this bot\'s owner (or a GameMaster) may do that."'))

    def test_mail_goes_through_the_core_send_handler(self):
        for token in ("HandleSendMail", "MailSendConfirmed", "FindNearestMailbox",
                      "GuildOrderConsumesItem", "GetBotSellPrice", "IsPoolBot", "kPostage"):
            self.assertIn(token, self.host)
        self.assertIn("packet.Info.Cod = static_cast<std::int64_t>(cod);", self.host)

    def test_trade_gold_uses_the_core_handler_and_the_purse(self):
        self.assertIn("bool PlaceGold(", self.trade)
        self.assertIn("HandleSetTradeGoldOpcode", self.trade)
        self.assertIn("mail::JudgeTradeGold(copper, bot->GetMoney())", self.trade)
        self.assertIn("trade::PlaceGold(bot, player, copper, code, detail)", self.ops)
        self.assertIn("TortoiseBots::mail::ParseMoney(words[1], copper)", self.ops)
        self.assertIn("trade::PlaceGold(bot, sender, plan.copper, code, detail)", self.host)

    def test_only_a_pool_login_nobody_owns_or_claimed_is_restricted(self):
        # A claimed guild bot and an owner's alt answer to a player: they mail money like one.
        self.assertIn("PoolPurseRestricted", self.pure)
        self.assertIn("PoolPurseRestricted(BotMgr::Instance().IsPoolBot(botGuid)", self.host)
        self.assertIn("IsClaimed(", self.host)
        self.assertIn("IsOwnedBot(", self.host)
        self.assertIn("PoolPurseRestricted(true, false, true)", self.unit)

    def test_the_docs_document_both_words(self):
        whispers = (ROOT / "docs/play/commands/whispers.md").read_text()
        self.assertIn("| `sendmail` | `<name> <item link\\|money>`", whispers)
        self.assertIn("| `trade` | `<money>`", whispers)
        not_ported = whispers.split("## Not on ForeverCore yet", 1)[1]
        self.assertNotIn("`sendmail`", not_ported)
        readme = (ROOT / "docs/play/commands/README.md").read_text()
        self.assertIn(".bot trade [bot] [money]", readme)

    def test_the_pure_test_builds_and_passes(self):
        build = tempfile.mkdtemp(prefix="mailtrade-")
        binary = os.path.join(build, "test_mail_trade")
        subprocess.run(["g++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
                        str(ROOT / "forever/tools/test_mail_trade.cpp"), "-o", binary],
                       check=True, cwd=str(ROOT))
        run = subprocess.run([binary], capture_output=True, text=True, timeout=120)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("test_mail_trade: ", run.stdout)
        self.assertIn("checks passed", run.stdout)

    def test_the_pure_test_names_every_refusal(self):
        for token in ("Soulbound", "Conjured", "GuildStock", "PoolMoney", "not-enough-money",
                      "kPostage", "Hitem:1234"):
            self.assertIn(token, self.unit)


if __name__ == "__main__":
    unittest.main()
