#!/usr/bin/env python3
"""Wiring pins for the player Buy and Enchant guild orders (TBF #615).

The core cannot run here, so these pin that the addon verb honours the
server's player-Buy switch, that the enchant create and Meet requests go
through the same `.tb guildorder` handlers as the GM path, and that the
pages no longer list the two flows as unavailable.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"
HOST = SRC / "host"
ADDON_CPP = HOST / "TbAddonOrders.cpp"
ADDON_PURE = HOST / "TbAddonOrdersPure.h"
ROSTER_CPP = HOST / "TbAddonRoster.cpp"
ENCHANT_CPP = HOST / "TbHostGuildOrderEnchant.cpp"
READ_CPP = HOST / "TbHostGuildOrderRead.cpp"
PLAY_DOC = ROOT / "docs" / "play" / "guild-orders.md"
SUPPLY_DOC = ROOT / "docs" / "developers" / "guild-supply.md"
SETTINGS_DOC = ROOT / "docs" / "server" / "settings" / "guild-orders.md"
KEYS_DOC = ROOT / "docs" / "server" / "config-keys.md"
ROSTER_DOC = ROOT / "docs" / "play" / "commands" / "roster-and-hiring.md"


def read(path):
    return Path(path).read_text()


def strip_comments(source):
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


class PlayerOrderWiring(unittest.TestCase):
    def setUp(self):
        self.cpp = strip_comments(read(ADDON_CPP))
        self.pure = strip_comments(read(ADDON_PURE))
        self.enchant = strip_comments(read(ENCHANT_CPP))
        self.roster = strip_comments(read(ROSTER_CPP))

    def test_buy_switch_is_read(self):
        self.assertIn("sPlayerbotAIConfig.guildOrderPlayerBuy", self.cpp)
        # The switch is read after the lazily loaded engine config, so the
        # handshake and the gates share one answer.
        helper = self.cpp[self.cpp.index("bool PlayerBuyOrdersEnabled()"):]
        self.assertIn("engine::ConfigReady()", helper)
        self.assertIn("engine::EnsureConfig()", helper)
        # The gate is shared by the give, preview and search, and the cap
        # token means "refused", so it rides only while the switch is off.
        self.assertGreaterEqual(self.cpp.count("PlayerBuyOrderRefused("), 3)
        for start, end in (("void HandleCreate(", "void HandlePreview("),
                           ("void HandlePreview(", "void HandleSteps("),
                           ("void HandleSearch(", "void HandleOrderVerb(")):
            body = self.cpp[self.cpp.index(start):self.cpp.index(end)]
            self.assertIn("PlayerBuyOrderRefused(", body, start)
        self.assertNotIn("sPlayerbotAIConfig.guildOrderPlayerBuy)",
                         self.cpp[self.cpp.index("void RegisterAddonVerbsOrders()"):
                                  self.cpp.index("bool PlayerBuyOrdersEnabled()")])
        self.assertIn("addonorders::PlayerBuyOrdersEnabled()", self.roster)
        self.assertIn("GuildOrders::PlayerBuyCapToken()", self.roster)

    def test_enchant_create_reuses_the_host_lifecycle(self):
        create = self.cpp[self.cpp.index("void HandleEnchantCreate("):self.cpp.index("void HandleCreate(")]
        self.assertIn('RunGuildOrder(requester, "create " + std::string(tail))', create)
        self.assertIn('addon::Ack(requester, kIntent, "bot:" + words[0], 1, "enchant")', create)
        # The addon dispatch reaches the enchant create before ParseGiveArgs
        # (which needs an amount an enchant order does not have).
        outer = self.cpp[self.cpp.index("void HandleCreate("):self.cpp.index("void HandlePreview(")]
        self.assertIn('addon::pure::Lower(head[1]) == "enchant"', outer)
        self.assertIn("HandleEnchantCreate(requester, tail)", outer)

    def test_meet_reuses_the_host_handshake(self):
        meet = self.cpp[self.cpp.index("void HandleMeet("):self.cpp.index("void HandleSearch(")]
        self.assertIn('RunGuildOrder(requester, "meet " + words[1])', meet)
        self.assertIn("MeetReply(reply)", meet)
        self.assertIn('addon::Ack(requester, kIntent, "bot:" + words[1], 1, "meet " + result.detail)', meet)
        dispatch = self.cpp[self.cpp.index("void HandleOrderVerb("):]
        self.assertIn('verb == "meet"', dispatch)
        self.assertIn('verb == "enchant"', dispatch)

    def test_search_returns_the_enchant_catalogue(self):
        search = self.cpp[self.cpp.index("void HandleSearch("):self.cpp.index("void HandleOrderVerb(")]
        self.assertIn('RunRead(requester, "who " + tailAfterSearch, "who")', search)
        self.assertIn("EnchantLines(reply)", search)
        self.assertIn('RunRead(requester, "search " + tailAfterSearch, "search")', search)
        # The pure translator reads the spell field and keeps slot/skill.
        self.assertIn('Field(rec, row.kind == "enchant" ? "spell" : "item")', self.pure)
        self.assertIn('"TBM:ORDER_ENCHANT|"', self.pure)
        self.assertIn("Try again in", self.pure)
        # The addon asks for a bot's whole enchant list with no search text.
        read_cpp = strip_comments(read(READ_CPP))
        self.assertIn("query.empty() ? std::vector<std::string>() : SplitQueryWords(LowerCopy(query))",
                      read_cpp)

    def test_host_create_accepts_the_player_options(self):
        create = self.enchant[self.enchant.index("bool HandleEnchantCreate("):self.enchant.index("bool HandleEnchantMeet(")]
        for token in ("ParseEnchantHours", "ParseEnchantGoldCap", "ParseBringList", "FilterBringToBaseReagents"):
            self.assertIn(token, create, token)
        for field in ("record.hours = hours", "record.goldCap = goldCap", "record.hasGoldCap = hasGoldCap",
                      "record.bringItems = bring"):
            self.assertIn(field, create, field)

    def test_pages_describe_the_player_flows(self):
        play = read(PLAY_DOC)
        self.assertNotIn("Buy orders (the server refuses them)", play)
        self.assertNotIn("enchant orders (refused)", play)
        self.assertIn("## Enchant orders", play)
        self.assertIn("## Meet", play)
        self.assertIn("AiPlayerbot.GuildOrderPlayerBuy", play)

        supply = read(SUPPLY_DOC)
        self.assertNotIn("A Buy order is refused with `buy-disabled`", supply)
        self.assertNotIn("an enchant order is refused as not available", supply)
        self.assertIn("guild-order-nobuy", supply)

        settings = read(SETTINGS_DOC)
        section = settings[settings.index("### `AiPlayerbot.GuildOrderPlayerBuy`"):]
        section = section[:section.index("### ", 4)]
        self.assertNotIn("Not on ForeverCore yet", section)
        self.assertIn("Restart:", section)

        keys = read(KEYS_DOC)
        row = next(line for line in keys.splitlines() if "`AiPlayerbot.GuildOrderPlayerBuy`" in line)
        self.assertIn("TbAddonOrders.cpp", row)
        self.assertNotIn("not wired", row)

        roster = read(ROSTER_DOC)
        self.assertIn("AiPlayerbot.GuildOrderPlayerBuy", roster)


if __name__ == "__main__":
    unittest.main()
