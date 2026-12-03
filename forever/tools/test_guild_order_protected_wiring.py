#!/usr/bin/env python3
"""Wiring for the guild-order keep set: order stock never leaves the bot.

The rule lives in host/TbHostGuildOrders.cpp (row keep set + one shared
IsItemReservedForOrder) and is used by every path that sells, lists,
destroys, disenchants or personally banks bag items. The pure tree walk is
covered by tools/test_guild_order_protected_items.cpp; this pins the wiring
that test cannot see, including that the old "not ported" stands-ins are gone.

Run:
  python3 -m unittest forever/tools/test_guild_order_protected_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST_H = ROOT / "forever/src/host/TbHostGuildOrders.h"
HOST_CPP = ROOT / "forever/src/host/TbHostGuildOrders.cpp"
OWNERSHIP = ROOT / "forever/src/host/TbHostOwnership.cpp"
SLICE_STUBS = ROOT / "forever/src/slice/SliceLinkStubs.cpp"
ITEM_VISITORS = ROOT / "ai/playerbot/strategy/ItemVisitors.h"
ITEM_USAGE = ROOT / "ai/playerbot/strategy/values/ItemUsageValue.cpp"
SELL = ROOT / "ai/playerbot/strategy/actions/SellAction.cpp"
AH = ROOT / "ai/playerbot/strategy/actions/AhAction.cpp"
BANK = ROOT / "forever/src/host/TbHostBank.cpp"
UPKEEP = ROOT / "forever/src/host/TbHostProfessionUpkeep.cpp"
PLAY_DOC = ROOT / "docs/play/guild-orders.md"


def read(path):
    return path.read_text(encoding="utf-8")


class GuildOrderProtectedWiringTest(unittest.TestCase):
    def test_one_shared_check_reaches_the_item_gates(self):
        visitors = read(ITEM_VISITORS)
        self.assertIn("IsItemReservedForOrder(bot, itemId)", visitors)
        # The legacy store lookup that answered false in the slice is gone.
        self.assertNotIn("TortoiseBots::GuildOrders::IsOrderProtectedItem", visitors)
        usage = read(ITEM_USAGE)
        self.assertIn("IsItemReservedForOrder(bot, itemId)", usage)
        self.assertIn("ITEM_USAGE_GUILD_TASK", usage)

    def test_sell_and_auction_refuse_order_stock(self):
        sell = read(SELL)
        start = sell.index("bool SellAction::Sell(Player* requester, Item* item, Creature* vendor)")
        guard = sell[start:sell.index("if (!vendor)", start)]
        self.assertIn("GuildOrderConsumesItem(ai->GetBot(), item->GetEntry())", guard)
        ah = read(AH)
        start = ah.index("for (Item* item : items)")
        guard = ah[start:ah.index("RESET_AI_VALUE2", start)]
        self.assertIn("IsItemReservedForOrder(bot, proto->GetId())", guard)
        self.assertIn("order-stock", guard)

    def test_personal_bank_and_disenchant_keep_stock(self):
        bank = read(BANK)
        start = bank.index("void DepositItems(")
        body = bank[start:bank.index("\n}\n", start)]
        self.assertIn("IsItemReservedForOrder(bot, item->GetEntry())", body)
        self.assertIn("kept the guild order items in my bags", body)
        upkeep = read(UPKEEP)
        start = upkeep.index("bool ProtectedItem(")
        body = upkeep[start:upkeep.index("\n}\n", start)]
        self.assertIn("IsItemReservedForOrder(bot, itemId)", body)

    def test_host_keep_set_covers_every_order_input(self):
        header = read(HOST_H)
        self.assertIn("bool IsItemReservedForOrder(Player const* bot, uint32_t itemId);", header)
        self.assertIn("bool IsItemNeededByGuildOrder(uint64_t guildId, uint32_t itemId);", header)
        host = read(HOST_CPP)
        self.assertIn("bool ProtectedItemForBot(Player const* bot, uint32_t itemId)", host)
        self.assertIn("EnsureProtectedSetLocked", host)
        for fragment in ("record.itemId", "record.supplyItemId", "record.needItems",
                         "record.bringItems", "EnchantReagentsFor", "parentBotGuidLow",
                         "RecipeReagentsFor", "IsUnlimitedShopItem", "fingerprint"):
            self.assertIn(fragment, host)
        # The keep set must not be rebuilt on every item lookup: the
        # fingerprint keeps it until an input changes.
        self.assertIn("kept.fingerprint = fingerprint", host)

    def test_a_stopped_farm_row_keeps_its_leftover_stock(self):
        host = read(HOST_CPP)
        start = host.index("bool ProtectedItemForBot(Player const* bot, uint32_t itemId)")
        body = host[start:host.index("\n}\n", start)]
        self.assertIn("record.type == OrderType::Farm && record.state == OrderState::Cant", body)
        self.assertIn("itemId == record.itemId", body)
        self.assertIn("BagItemCount(const_cast<Player*>(bot), itemId) > 0", body)

    def test_stubs_are_gone(self):
        ownership = read(OWNERSHIP)
        self.assertNotIn("bool IsOrderProtectedItem(Player*", ownership)
        stubs = read(SLICE_STUBS)
        self.assertNotIn("RefreshOrderProtectedSet", stubs)

    def test_play_doc_states_the_rule(self):
        doc = read(PLAY_DOC)
        self.assertIn("its stock stays with it", doc)
        for word in ("auction house", "disenchant", "destroy", "personal bank deposit"):
            self.assertIn(word, doc)


if __name__ == "__main__":
    unittest.main()
