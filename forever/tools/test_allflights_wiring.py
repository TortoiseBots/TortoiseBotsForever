#!/usr/bin/env python3
"""Wiring pins for the login all-flight-paths unlock.

The rule (which nodes a team may use) is the pure policy
(`ai/playerbot/policy/travel/AllFlightNodesPolicy.h`), tested by
`forever/tools/test_allflights_policy.cpp`. This file pins the chain around it so a pool bot or
a hire logs in knowing its faction's flight paths, while an owned character or alt does not:

  1 the player script's OnLogin unlocks the mask inside the bot block, only when the engine is
    built and only for a bot that is not owned
  2 the host helper reads the switch (default on) and writes the core taxi mask directly
  3 the conf template and the settings page document the key

Run:
  python3 -m unittest forever/tools/test_allflights_wiring.py
  python3 forever/tools/test_allflights_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
HEADER = ROOT / "forever/src/host/TbHostTaxi.h"
SOURCE = ROOT / "forever/src/host/TbHostTaxi.cpp"
PURE = ROOT / "ai/playerbot/policy/travel/AllFlightNodesPolicy.h"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
SETTINGS = ROOT / "docs/server/settings/world-population.md"
ORDERS_DOC = ROOT / "docs/play/guild-orders.md"


def read(path):
    return path.read_text(encoding="utf-8")


def block(text, start, end):
    i = text.find(start)
    if i < 0:
        return ""
    j = text.find(end, i + len(start))
    return text[i:] if j < 0 else text[i:j]


class LoginHook(unittest.TestCase):
    def test_login_unlocks_only_for_a_bot_that_is_not_owned(self):
        hook = block(read(SCRIPTS), "void OnLogin(Player* player", "void OnGiveXP(")
        self.assertIn("tbhost::taxi::LearnAllTeamNodes(player)", hook)
        call = hook.index("tbhost::taxi::LearnAllTeamNodes(player)")
        guard = hook.rfind("if (!BotMgr::Instance().IsOwnedBot(player->GetGUID()))", 0, call)
        self.assertGreater(guard, 0)
        self.assertLess(hook.index('if (BotMgr::Instance().IsBot(player->GetGUID()))'), guard)
        # The host helper is compiled only with the engine, so the call sits inside the slice guard.
        self.assertLess(hook.rfind("#if defined(TORTOISEBOTS_SLICE1)", 0, guard), guard)
        self.assertLess(call, hook.index("TortoiseBots::cmd::NoteLogin(player)"))


class HostHelper(unittest.TestCase):
    def test_the_helper_reads_the_switch_and_writes_the_core_mask(self):
        header = read(HEADER)
        source = read(SOURCE)
        self.assertIn("uint32_t LearnAllTeamNodes(Player* bot);", header)
        self.assertIn("TortoiseBots.World.AllFlightPaths", source)
        self.assertIn('sConfigMgr->GetBoolDefault("TortoiseBots.World.AllFlightPaths", true)', source)
        helper = block(source, "uint32_t LearnAllTeamNodes(Player* bot)", "\nstd::vector<uint32_t> KnownNodes(")
        self.assertIn("ai::TeamMayUseNode(", helper)
        self.assertIn("bot->m_taxi.SetTaximaskNode(", helper)
        self.assertIn("node->MountCreatureID[1]", helper)
        self.assertIn("node->MountCreatureID[0]", helper)

    def test_the_pure_rule_keeps_the_classic_map_rule(self):
        pure = read(PURE)
        self.assertIn("IsClassicContinentMap(mapId)", pure)
        self.assertIn("alliance ? allianceMount : hordeMount", pure)


class ShippedDocs(unittest.TestCase):
    def test_the_conf_template_documents_the_key_on_by_default(self):
        conf = read(CONF)
        self.assertIn("TortoiseBots.World.AllFlightPaths = 1", conf)
        description = block(conf, "#    TortoiseBots.World.AllFlightPaths", "TortoiseBots.World.AllFlightPaths = 1")
        self.assertIn("every flight path its faction can use", description)
        self.assertIn("Default:     1", description)

    def test_the_settings_page_names_the_key(self):
        settings = read(SETTINGS)
        self.assertIn("### `TortoiseBots.World.AllFlightPaths`", settings)
        self.assertIn("keep the paths they learned themselves", settings)

    def test_the_order_page_no_longer_says_the_bot_only_knows_masters_it_visited(self):
        orders = read(ORDERS_DOC)
        self.assertNotIn("flight master it knows nearest", orders)
        self.assertIn("flight master nearest the zone", orders)


if __name__ == "__main__":
    unittest.main()
