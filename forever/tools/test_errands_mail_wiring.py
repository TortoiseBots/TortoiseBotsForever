#!/usr/bin/env python3
"""Wiring test for capital errands (#39) and bot guild mail (#41).

Run:
  python3 -m unittest forever/tools/test_errands_mail_wiring.py
  python3 forever/tools/test_errands_mail_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def check_wiring(bot_mgr, conf_dist, errands_cpp, guild_mail_cpp):
    if "TortoiseBots.World.CapitalErrands" not in bot_mgr or "TickCapitalErrands" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp missing CapitalErrands tick wiring")
    if "TortoiseBots.World.GuildMail" not in bot_mgr or "TickGuildMail" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp missing GuildMail tick wiring")
    if "_capitalErrandsEnabled" not in bot_mgr or "_guildMailEnabled" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp missing cached config flags in LoadConfig")
    if "TortoiseBots.World.CapitalErrands = 1" not in conf_dist or "TortoiseBots.World.GuildMail = 1" not in conf_dist:
        raise AssertionError("tortoisebots.conf.dist missing CapitalErrands/GuildMail defaults")
    if "PickCapitalErrand" not in errands_cpp or "CanInitiateBotDuel" not in errands_cpp:
        raise AssertionError("TbHostCapitalErrands.cpp missing policy calls")
    if "GameTime::GetGameTimeMS" not in errands_cpp or "Cell::VisitWorldObjects" not in errands_cpp:
        raise AssertionError("TbHostCapitalErrands.cpp missing shared clock or localized duel scan")
    if "bot->duel != nullptr" not in errands_cpp or "tbhost::town::TeachTrainerSpell" not in errands_cpp:
        raise AssertionError("TbHostCapitalErrands.cpp missing duel cast check or direct trainer teach")
    if "PlanGuildGoldGift" not in guild_mail_cpp or "CanMailGuildMaterial" not in guild_mail_cpp:
        raise AssertionError("TbHostGuildMail.cpp missing policy calls")
    if "HasRealGuildPlayers" not in guild_mail_cpp or "IsPoolAccountName" not in guild_mail_cpp:
        raise AssertionError("TbHostGuildMail.cpp missing offline guild member classification")
    if "PrepareGuildMailPlan" not in guild_mail_cpp:
        raise AssertionError("TbHostGuildMail.cpp missing pre-walk guild mail plan check")
    if "IsCapitalAreaOrZone" not in errands_cpp or "HasActiveErrand" not in errands_cpp:
        raise AssertionError("TbHostCapitalErrands.cpp missing capital zone fallback or HasActiveErrand")
    if "HasActiveErrand" not in guild_mail_cpp:
        raise AssertionError("TbHostGuildMail.cpp missing HasActiveErrand")
    if "pauseEngineForErrand" not in bot_mgr or "tbhost::errands::HasActiveErrand" not in bot_mgr or "tbhost::guild_mail::HasActiveErrand" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp missing engine pause during active errand/guild-mail walk")
    # A live guild order owns the bot: free-will errands must not start, keep
    # walking or pause its engine while the order leg drives it.
    if "tbhost::guild_orders::OrderLegDrivesBot(guid.GetCounter())" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp missing the guild-order leg errand gate")
    if "bot.free && _fishingEnabled && !orderOwnsBot" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp still starts idle fishing during an order")
    for gated in ("if (bot.free && !orderOwnsBot)\n            tbhost::thievery::TickThievery(me, diff);",
                  "if (freePool && _capitalErrandsEnabled && !orderOwnsBot)",
                  "if (freePool && !orderOwnsBot)\n            tbhost::ah_market::Tick(me, diff);",
                  "if (freePool && _guildMailEnabled && !orderOwnsBot)",
                  "(_disenchantUpkeepEnabled || _enchantGearEnabled) && !orderOwnsBot)"):
        if gated not in bot_mgr:
            raise AssertionError("TbBotMgr.cpp does not gate this errand on the order: " + gated)
    if "ClearBotCapitalErrands(guid)" not in bot_mgr or "ClearBotAhMarket(guid)" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp missing active-errand cleanup when an order takes the bot")
    if "ClearBotGuildMail(guid)" not in bot_mgr or "ForgetProfessionUpkeep(guid.GetCounter())" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp missing mail/upkeep errand cleanup under an order")
    if "DisenchantForgetBot(guid.GetCounter())" not in bot_mgr or "TickDisenchantService(me, diff);" not in bot_mgr:
        raise AssertionError("TbBotMgr.cpp keeps the disenchant service on an ordered bot")
    # A bot ordered mid-duel stops taking challenges (its own master aside).
    if "(!orderOwnsBot || challengerIsMaster)" not in errands_cpp:
        raise AssertionError("TbHostCapitalErrands.cpp still accepts a duel during a guild order")
    travel_cpp = read("ai/playerbot/strategy/actions/ChooseTravelTargetAction.cpp")
    if "!IsGuildOrderTravelName(getQualifier()) &&\n        (AI_VALUE(bool, \"has guild travel order\") || AI_VALUE(bool, \"has guild order delivery\"))" not in travel_cpp:
        raise AssertionError("travel chooser still picks a leisure trip while an order leg owns the bot")


class TestErrandsMailWiring(unittest.TestCase):
    def test_wiring(self):
        bot_mgr = read("forever/src/TbBotMgr.cpp")
        conf_dist = read("forever/conf/tortoisebots.conf.dist")
        errands_cpp = read("forever/src/host/TbHostCapitalErrands.cpp")
        guild_mail_cpp = read("forever/src/host/TbHostGuildMail.cpp")
        if MUTATE:
            bot_mgr = bot_mgr.replace("TickCapitalErrands", "DisabledErrands")
        check_wiring(bot_mgr, conf_dist, errands_cpp, guild_mail_cpp)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
