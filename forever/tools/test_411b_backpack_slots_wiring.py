#!/usr/bin/env python3
"""Pins for the character's real backpack size and the bags-full delivery race (#411).

ForeverCore gives a player Player::GetInventorySlotCount() backpack slots from
INVENTORY_SLOT_ITEM_START (16 by default, 20 on a secured account, more with
saddlebags); INVENTORY_SLOT_ITEM_END is only the widest a backpack can ever get.
A scan to it reads the rows the player was never granted as empty, so a full
backpack looked like one with room and a full farm bot never delivered.
Every bag scan now ends at TortoiseBots::BackpackSlotEnd, and the bag-space
counts take their total from the player rather than a hard-coded 16.

Also pinned: full bags, carried stock and no bank/mailbox in reach must leave
the order delivering/bagsfull and still working, not cant/nosource on the
first tick (which dropped Working before the loot stack's bags-full note).

Run: python3 -m unittest forever/tools/test_411b_backpack_slots_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]

HELPER = ROOT / "forever/src/host/TbBackpackSlots.h"
POLICY = ROOT / "runtime/GuildOrderWorkPolicy.h"
ORDERS = ROOT / "forever/src/host/TbHostGuildOrders.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def body(text, signature):
    i = text.index(signature)
    depth = 0
    for k in range(text.index("{", i), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


def scanned_sources():
    for directory in ("ai", "forever/src"):
        for path in (ROOT / directory).rglob("*"):
            if path.suffix in (".cpp", ".h") and path != HELPER:
                yield path


class BackpackScansUseTheRealSize(unittest.TestCase):
    def test_the_helper_asks_the_player(self):
        helper = read(HELPER)
        self.assertIn("GetInventorySlotCount()", helper)
        self.assertIn("INVENTORY_SLOT_ITEM_START", helper)
        self.assertNotIn("INVENTORY_SLOT_ITEM_END", body(helper, "inline uint8 BackpackSlotEnd"))

    def test_no_scan_goes_to_the_wide_end(self):
        offenders = [
            str(path.relative_to(ROOT))
            for path in scanned_sources()
            if "INVENTORY_SLOT_ITEM_END" in read(path)
        ]
        self.assertEqual(offenders, [], "scan to INVENTORY_SLOT_ITEM_END instead of BackpackSlotEnd")

    def test_the_bag_room_checks_use_it(self):
        for path, signature in (
            (ROOT / "ai/playerbot/LootObjectStack.cpp", "static bool HasBagRoomForLoot("),
            (ROOT / "forever/src/host/TbHostGuildOrders.cpp", "bool HasBagRoomForItem("),
            (ROOT / "forever/src/host/TbHostAltBots.cpp", "uint32 FreeBagSlots("),
            (ROOT / "forever/src/host/TbHostCapitalErrands.cpp", "uint32_t CountFreeBagSlots("),
            (ROOT / "forever/src/host/TbResistGear.cpp", "bool FindFreeBagPos("),
        ):
            self.assertIn("TortoiseBots::BackpackSlotEnd(", body(read(path), signature), signature)

    def test_bag_space_totals_follow_the_player(self):
        for path, signature in (
            (ROOT / "ai/playerbot/strategy/values/StatsValues.cpp", "uint8 BagSpaceValue::Calculate()"),
            (ROOT / "ai/playerbot/strategy/actions/StatsAction.cpp", "void StatsAction::ListBagSlots("),
            (ROOT / "ai/playerbot/strategy/actions/MailAction.cpp", "bool CheckBagSpace(Player* bot)"),
            (ROOT / "ai/playerbot/strategy/values/MaintenanceValues.cpp", "static void CountBagSlots("),
        ):
            text = body(read(path), signature)
            self.assertIn("GetInventorySlotCount()", text, signature)
            self.assertNotIn("16", re.sub(r"//[^\n]*", "", text), signature)


class BagsFullDeliveryWaitsInsteadOfEnding(unittest.TestCase):
    def test_policy_holds_carried_stock_for_delivery(self):
        policy = read(POLICY)
        self.assertIn("DeliverBags", body(policy, "enum class OrderStepAction"))
        block = body(policy, "inline OrderStepDecision DecideOrderStep(")
        full = block[block.index("if (in.bagsFull && in.inBags > 0)"):]
        full = full[:full.index("\n    }\n") + len("\n    }")]
        self.assertIn("OrderStepAction::DeliverBags", full)
        self.assertIn('out.reason = "bags-full";', full)
        self.assertLess(full.index("in.canDeliverMail"), full.index("OrderStepAction::DeliverBags"))

    def test_the_tick_keeps_the_delivery_working(self):
        tick = body(read(ORDERS), "void TickBotOrder(Player* bot)")
        block = tick[tick.index("if (dec.action == OrderStepAction::DeliverBags)"):]
        block = block[:block.index("switch (dec.action)")]
        self.assertIn("rec.state = OrderState::Delivering;", block)
        self.assertIn('== "bags-full" ? OrderReason::BagsFull : OrderReason::None', block)
        self.assertIn("rec.reason = walkingReason;", block)
        self.assertIn('recordTick(false, true, "walking")', block)
        # Walking keeps the row delivering; a leg that cannot walk hands the
        # carried stock over from where the bot stands instead of ending it.
        self.assertIn("dec.action = OrderStepAction::DeliverMail;", block)
        self.assertNotIn("OrderState::Cant", block)

    def test_the_room_making_pass_still_owns_no_stock(self):
        # The new waiting case must not swallow the no-stock branch that
        # throws out junk or gives the order up.
        orders = read(ORDERS)
        self.assertIn("if (in.bagsFull && FullBagsWithoutStock(rec.type, inBagsBefore))", orders)


if __name__ == "__main__":
    unittest.main()
