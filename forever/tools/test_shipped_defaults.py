#!/usr/bin/env python3
"""Pins the switches that decide whether a fresh install has bots.

Owner decision: a fresh install starts populated, as the TortoiseBots baseline does. The shipped
templates and the code fallbacks are two copies of the same default; a fresh install follows the fallback when
an admin deletes a line, so the two must agree or deleting a line silently quiets a service. This gate reads both
sides for the module, pool, online target, battleground and dungeon-finder switches and fails when they disagree.

Run: python3 -m unittest forever/tools/test_shipped_defaults.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TORTOISEBOTS_CONF = ROOT / "forever" / "conf" / "tortoisebots.conf.dist"
AIPLAYERBOT_CONF = ROOT / "forever" / "conf" / "aiplayerbot.conf.dist"
ADDON_INFO = ROOT / "forever" / "src" / "host" / "TbAddonInfo.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def template_values(path):
    """Every uncommented `Key = value` line in a template, keyed by its name."""
    values = {}
    for line in read(path).splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith(("#", ";", "[")):
            continue
        match = re.match(r"([A-Za-z0-9_.]+)\s*=\s*(.*?)\s*$", stripped)
        if match:
            values[match.group(1)] = match.group(2)
    return values


def fallback_value(path, key):
    """The literal default in the code's own config read for `key`, as a bool or an int."""
    text = read(path)
    patterns = (
        re.compile(r'GetBoolDefault\(\s*"%s"\s*,\s*(true|false|0|1)\s*\)' % re.escape(key)),
        re.compile(r'GetIntDefault\(\s*"%s"\s*,\s*(-?[0-9]+)\s*\)' % re.escape(key)),
    )
    found = []
    for pattern in patterns:
        for match in pattern.finditer(text):
            literal = match.group(1)
            found.append(True if literal in ("true", "1") else False if literal in ("false", "0") else int(literal))
    if len(found) != 1:
        raise AssertionError("%s: expected one fallback read of %s, found %d" % (path.relative_to(ROOT), key, len(found)))
    return found[0]


def addon_fallback_value(key):
    """The bool fallback in the add-on Info table (`{ "id", "Key", true, 0, "label" }`)."""
    text = read(ADDON_INFO)
    match = re.search(r'\{\s*"[^"]+"\s*,\s*"%s"\s*,\s*true\s*,\s*(-?[0-9]+)\s*,' % re.escape(key), text)
    if not match:
        raise AssertionError("host/TbAddonInfo.cpp: no bool fallback read of %s" % key)
    return match.group(1) not in ("0", "-0")


def as_bool(template_literal):
    return template_literal.strip().lower() in ("1", "true", "yes", "on")


# (key, template, source file of the fallback)
SWITCHES = (
    ("TortoiseBots.Enable", TORTOISEBOTS_CONF, ROOT / "forever" / "src" / "TbBotMgr.cpp"),
    ("TortoiseBots.Pool.Enable", TORTOISEBOTS_CONF, ROOT / "forever" / "src" / "host" / "pool" / "TbPoolRegistry.cpp"),
    ("TortoiseBots.Bg.Enable", TORTOISEBOTS_CONF, ROOT / "forever" / "src" / "host" / "bg" / "TbBgQueue.cpp"),
    ("AiPlayerbot.RandomBotLftEnabled", AIPLAYERBOT_CONF, ROOT / "ai" / "playerbot" / "PlayerbotAIConfig.cpp"),
)
INT_SWITCHES = (
    ("TortoiseBots.Pool.TargetOnline", TORTOISEBOTS_CONF, ROOT / "forever" / "src" / "host" / "pool" / "TbPoolScheduler.cpp"),
)


class ShippedDefaults(unittest.TestCase):
    def test_a_fresh_install_ships_the_population_services_on(self):
        tortoisebots = template_values(TORTOISEBOTS_CONF)
        aiplayerbot = template_values(AIPLAYERBOT_CONF)
        self.assertTrue(as_bool(tortoisebots["TortoiseBots.Enable"]))
        self.assertTrue(as_bool(tortoisebots["TortoiseBots.Pool.Enable"]))
        self.assertGreater(int(tortoisebots["TortoiseBots.Pool.TargetOnline"]), 0)
        self.assertTrue(as_bool(tortoisebots["TortoiseBots.Bg.Enable"]))
        self.assertTrue(as_bool(aiplayerbot["AiPlayerbot.RandomBotLftEnabled"]))

    def test_each_code_fallback_equals_its_shipped_template(self):
        for key, template, source in SWITCHES:
            with self.subTest(key=key):
                template_literal = template_values(template)[key]
                self.assertEqual(fallback_value(source, key), as_bool(template_literal),
                                 "%s in %s disagrees with %s" % (key, source.relative_to(ROOT), template.name))
        for key, template, source in INT_SWITCHES:
            with self.subTest(key=key):
                template_literal = template_values(template)[key]
                self.assertEqual(fallback_value(source, key), int(template_literal),
                                 "%s in %s disagrees with %s" % (key, source.relative_to(ROOT), template.name))

    def test_the_addon_info_table_agrees_for_the_switches_it_shows(self):
        tortoisebots = template_values(TORTOISEBOTS_CONF)
        for key in ("TortoiseBots.Pool.Enable", "TortoiseBots.Bg.Enable"):
            with self.subTest(key=key):
                self.assertEqual(addon_fallback_value(key), as_bool(tortoisebots[key]),
                                 "%s in host/TbAddonInfo.cpp disagrees with tortoisebots.conf.dist" % key)


if __name__ == "__main__":
    unittest.main()
