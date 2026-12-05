#!/usr/bin/env python3
"""Wiring pins for #411: guild orders hand in what they carry when a blocked
node fills the bags, and an autonomous alt's owner hears about destroyed junk.

Proven by reading the sources (the host order state itself has no pure rule to
compile here):
(1) a blocked gather node or skinnable corpse notes the bot's Working order
    bags-full before it returns without queueing, but only when the bot already
    carries some of the ordered item;
(2) the order store moves such a row to Delivering/bagsfull so the order tick
    stops waiting for the amount;
(3) order room-making on an autonomous alt tells the alt's online owner, while
    every other bot keeps whispering its master (or itself).

Run: python3 -m unittest forever/tools/test_411_order_bags_full_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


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


LOOT_STACK = read("ai/playerbot/LootObjectStack.cpp")
SOURCES_H = read("ai/playerbot/GuildOrderSources.h")
LOOT_ROLL = read("ai/playerbot/strategy/actions/LootRollAction.cpp")
ORDERS_H = read("forever/src/host/TbHostGuildOrders.h")
ORDERS = read("forever/src/host/TbHostGuildOrders.cpp")
ORDER_LOOT = read("forever/src/host/TbHostGuildOrderLoot.cpp")
ALT_H = read("forever/src/host/TbHostAltBots.h")
ALT = read("forever/src/host/TbHostAltBots.cpp")
SERVICE_H = read("runtime/AltBotService.h")


class BlockedNodeNotesBagsFull(unittest.TestCase):
    def test_the_loot_stack_asks_before_it_gives_up(self):
        possible = body(LOOT_STACK, "bool LootObject::IsLootPossible(")
        self.assertIn("HasBagRoomForLoot(ai, bot)", possible)
        self.assertIn("NoteGuildOrderBagsFull(bot);", possible)
        gate = possible.index("HasBagRoomForLoot(ai, bot)")
        note = possible.index("NoteGuildOrderBagsFull(bot);", gate)
        ret = possible.index('return LootRefused(why, "bags-full");', note)   # the refusal names its condition (#874)
        self.assertLess(note, ret)
        self.assertIn("void NoteGuildOrderBagsFull(Player* bot);", SOURCES_H)

    def test_only_a_working_order_holding_the_item_is_noted(self):
        self.assertIn("record->state != TortoiseBots::GuildOrders::OrderState::Working", ORDER_LOOT)
        self.assertIn("!record->itemId", ORDER_LOOT)
        self.assertIn("BotBagItemCount(bot, record->itemId) == 0", ORDER_LOOT)
        self.assertLess(ORDER_LOOT.index("BotBagItemCount(bot, record->itemId) == 0"),
                        ORDER_LOOT.index("tbhost::guild_orders::NoteBagsFull(botGuidLow);"))
        # The order tick's junk-room path still owns the "no stock at all" case.
        self.assertIn("FullBagsWithoutStock", ORDERS)

    def test_the_store_switches_the_row_to_delivery(self):
        self.assertIn("void NoteBagsFull(uint32_t botGuidLow);", ORDERS_H)
        note = body(ORDERS, "void NoteBagsFull(uint32_t botGuidLow)")
        self.assertIn("IsFinished(record->state)", note)
        self.assertIn("record->state == OrderState::Delivering", note)
        self.assertIn("record->state = OrderState::Delivering;", note)
        self.assertIn("record->reason = OrderReason::BagsFull;", note)
        self.assertIn("record->supplyStep = SupplyStep::Deliver;", note)
        self.assertIn("record->supplyItemId = record->itemId;", note)
        self.assertIn("GiveOrder(*record);", note)
        # Stop once the amount is reached in the bags.
        self.assertLess(note.index("IsFinished("), note.index("GiveOrder("))


class AltOwnerHearsRoomMaking(unittest.TestCase):
    def test_an_autonomous_alts_owner_gets_the_note(self):
        make_room = body(LOOT_ROLL, "bool MakeRoomForItem(")
        self.assertIn("bool const ownedAlt = TortoiseBots::AltBotService::Instance().IsAutonomous(bot->GetGUID());",
                      make_room)
        self.assertIn("if (refuseAutonomousAlt && ownedAlt)", make_room)
        self.assertIn("TellOwner(uint32_t(bot->GetGUID().GetCounter()),", make_room)
        self.assertIn('std::string(bot->GetName()) + ": " + note', make_room)
        self.assertIn("TellPlayerNoFacing(", make_room)
        # The owner note replaces the whisper for an owned alt; it does not add a second one.
        self.assertLess(make_room.index("if (ownedAlt)"), make_room.index("TellPlayerNoFacing("))

    def test_the_owner_bridge_reaches_the_session_owner(self):
        self.assertIn("void TellOwner(uint32_t altGuidLow, std::string const& text) const;", SERVICE_H)
        self.assertIn("void TellOwner(uint32_t guidLow, std::string const& text);", ALT_H)
        tell = body(ALT, "void TellOwner(uint32_t guidLow, std::string const& text)")
        self.assertIn("S().sessions.find(guidLow)", tell)
        self.assertIn("it->second.ownerGuid", tell)
        self.assertIn("Tell(OnlineOwner(ownerGuid), text);", tell)
        self.assertIn("void AltBotService::TellOwner(uint32_t altGuidLow, std::string const& text) const", ALT)
        self.assertIn("tbhost::altbots::TellOwner(altGuidLow, text);", ALT)


if __name__ == "__main__":
    unittest.main()
