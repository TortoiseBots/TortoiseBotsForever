#!/usr/bin/env python3
"""Wiring test for W9 (guilds, rank rights, bank items both ways, mail send, guarded order store, .tb guildorder).
Run:
  python3 -m unittest forever/tools/test_w9_guild_wiring.py
  python3 forever/tools/test_w9_guild_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import re
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


class TestW9GuildWiring(unittest.TestCase):
    def test_slice_w9_lists_pure_header_census(self):
        slice_w9 = read("forever/SLICE-W9.txt")
        self.assertIn("forever/src/slice/SliceGuildOrderHeaders.cpp", slice_w9)

    def test_sql_matches_store_columns(self):
        sql = read("forever/sql/characters/2026_11_20_01_tb_guild_orders.sql")
        self.assertIn("CREATE TABLE IF NOT EXISTS `tortoise_bots_guild_order`", sql)
        # Columns a later migration adds live beside the table in the same
        # folder; the base CREATE stays as it was applied.
        migrations = read("forever/sql/characters/2026_11_27_02_tb_guild_order_giver_withdraw.sql")
        cols_h = read("runtime/GuildOrderStoreColumns.h")
        m = re.search(r"kSelect\[\]\s*=\s*\{(.*?)\};", cols_h, re.S)
        self.assertIsNotNone(m)
        cols = re.findall(r'"([a-z0-9_]+)"', m.group(1))
        self.assertEqual(len(cols), 45)
        for col in cols:
            self.assertTrue(f"`{col}`" in sql or f"`{col}`" in migrations,
                            f"missing column `{col}` in the guild order schema")

    def test_host_guild_uses_core_handlers_items_both_ways(self):
        guild_cpp = read("forever/src/host/TbHostGuild.cpp")
        for sym in (
            "HandlePetitionBuy",
            "HandleSignPetition",
            "HandleTurnInPetition",
            "HasAnyRankRight",
            "HandleGuildInviteByName",
            "HandleGuildAcceptInvite",
            "HandleGuildAssignRank",
            "HandleGuildBankDepositMoney",
            "HandleAutoGuildBankItem",
            "HandleSplitGuildBankItemToInventory",
            "HandleGuildBankWithdrawMoney",
            "HandleSendMail",
            "MailSendConfirmed",
        ):
            self.assertIn(sym, guild_cpp, f"missing {sym} in TbHostGuild.cpp")
        # The client send path stays the player-mail seam; the order
        # hand-over helper beside it writes MailDraft directly so the
        # receiver gets the stock at once (client mail delays an hour).
        self.assertIn("bool SendMailNow", guild_cpp)
        self.assertIn("MailDraft draft(subject, body)", guild_cpp)
        self.assertIn("MAIL_CHECK_MASK_NONE, 0);", guild_cpp)
        # Items move both ways (deposit through the auto-store handler,
        # withdraw through the split-to-inventory one); gold too. The
        # explicit store handler is still not the seam used here.
        self.assertNotIn("HandleStoreGuildBankItem", guild_cpp)

    def test_order_store_guarded_and_rank_checked(self):
        orders_cpp = read("forever/src/host/TbHostGuildOrders.cpp")
        access_cpp = read("forever/src/host/TbHostGuildOrderAccess.cpp")
        if MUTATE:
            orders_cpp = orders_cpp.replace("guild_order_access::MayGiveOrders", "AlwaysAllowRank")
        self.assertIn("TbCharStore::HasColumns", orders_cpp)
        self.assertIn("TbCharStore::Query", orders_cpp)
        self.assertNotIn("CharacterDatabase.Query", orders_cpp)
        self.assertIn("guild_order_access::MayGiveOrders", orders_cpp)
        self.assertIn("CanEditOfficerNotes", access_cpp)

    def test_command_and_state_wired(self):
        scripts = read("forever/src/TbScripts.cpp")
        self.assertIn('"guildorder"', scripts)
        off = read("forever/src/host/TbH3Off.cpp")
        self.assertIn("HandleGuildOrder", off)
        state = read("forever/src/host/TbPartyState.cpp")
        self.assertIn('"order"', state)

    def test_order_providers_and_w8_reserve_wired(self):
        orders_cpp = read("forever/src/host/TbHostGuildOrders.cpp")
        if MUTATE:
            orders_cpp = orders_cpp.replace("HostGatherCraftProvider", "NullGatherCraftProvider")
        self.assertIn("HostGatherCraftProvider", orders_cpp)
        self.assertIn("HostAuctionBuyProvider", orders_cpp)
        self.assertIn("HostDeliveryProvider", orders_cpp)
        self.assertIn("FindNearestMailbox", orders_cpp)
        self.assertIn("TickBotOrder", orders_cpp)
        self.assertIn('"work"', orders_cpp)

        bot_mgr = read("forever/src/TbBotMgr.cpp")
        self.assertIn("TickBotOrder", bot_mgr)

        ah_policy = read("ai/playerbot/policy/ah/AhSellPolicy.h")
        self.assertIn("ShouldReserveTradeGood", ah_policy)
        self.assertNotIn("AhReserveTradeGoodsForW7", ah_policy)

        wl8 = read("forever/src/host/TbAhActionHelpers.h")
        self.assertIn("AhIsTradeGoodReservedCompat", wl8)
        self.assertIn("IsReagentForBotProfessions", wl8)
        self.assertIn("IsItemNeededByGuildOrder", wl8)

    def test_craft_order_reagent_mail_budget_and_node_pins(self):
        orders_cpp = read("forever/src/host/TbHostGuildOrders.cpp")
        if MUTATE:
            orders_cpp = orders_cpp.replace("TryCollectPendingAhMail", "SkipMail")
        self.assertIn("TryCollectPendingAhMail", orders_cpp)
        self.assertIn("ResolveCraftAhBudget", orders_cpp)
        self.assertIn("EvaluatePendingStep", orders_cpp)
        self.assertIn("HasGatherableNodeInSight(bot, 150.0f, rId)", orders_cpp)

    def test_craft_leg_uses_the_recipe_not_a_ready_cast(self):
        """A missing reagent must not hide the recipe.

        `CanCraft` decides whether a craft order's leg runs at all; asking for
        a cast that could start now made the leg (and its bank withdrawal)
        unreachable for every reagent that was not yet in the bags."""
        orders_cpp = read("forever/src/host/TbHostGuildOrders.cpp")
        prof_h = read("forever/src/host/TbHostProfession.h")
        prof_cpp = read("forever/src/host/TbHostProfession.cpp")
        if MUTATE:
            orders_cpp = orders_cpp.replace("FindCraftRecipeForItem(bot, itemId)",
                                            "FindCraftSpellForItem(bot, itemId)")
        can_craft = orders_cpp.split("bool CanCraft(uint32_t botGuidLow, uint32_t itemId) const override")[1].split("}")[0]
        self.assertIn("FindCraftRecipeForItem(bot, itemId)", can_craft)
        craft_leg = orders_cpp.split("bool StepGatherOrCraft(")[1].split("bool CanFarm(")[0]
        self.assertIn("FindCraftRecipeForItem(bot, itemId)", craft_leg)
        self.assertNotIn("FindCraftSpellForItem(bot, itemId)", craft_leg)
        self.assertIn("FindCraftRecipeForItem", prof_h)
        self.assertIn("EvaluateCraftRecipe", prof_cpp)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
