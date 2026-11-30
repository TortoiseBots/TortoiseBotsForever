#!/usr/bin/env python3
"""Wiring pins for the camp spots and the campfire camp (TBF #602).

The camp needs every part at once: the world table migration, the loader source and the camp action on the slice list,
the `rpg camp` rows registered in the generated context, the host stubs and unported rows gone, and the GameMaster
command on the `.bot` surface. This pins each of them, and the config keys the camp reads with the code's defaults.
"""
import os
import re
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_registry_check as chk  # noqa: E402
import slice_gen_context as gen  # noqa: E402

ROOT = chk.ROOT
LIST = "forever/SLICE-W4.txt"
STUBS = "forever/src/host/TbHostTracing.cpp"
UNPORTED = "ai/playerbot/UnportedFeatures.h"
UNPORTED_DOC = "forever/docs/UNPORTED.md"
MIGRATION = "forever/sql/world/2026_11_30_00_tortoisebots_camp_spots.sql"
PLAYER_CMD = "forever/src/host/player/TbPlayerCmd.cpp"
CONF = "forever/conf/aiplayerbot.conf.dist"

SOURCES = (
    "ai/playerbot/CampMgr.cpp",
    "ai/playerbot/strategy/actions/RpgCampAction.cpp",
)

KEYS = [
    ("action", "rpg camp"),
    ("trigger", "rpg camp"),
]

CONFIG_KEYS = {
    "AiPlayerbot.CampEnabled": "1",
    "AiPlayerbot.CampChancePct": "15",
    "AiPlayerbot.CampNightChancePct": "30",
    "AiPlayerbot.CampMinLevel": "10",
    "AiPlayerbot.CampSitDurationSec": "1200",
    "AiPlayerbot.CampKeepRestedXp": "0",
    "AiPlayerbot.CampJoinChancePct": "10",
    "AiPlayerbot.CampJoinMinSec": "60",
    "AiPlayerbot.CampJoinMaxSec": "180",
    "AiPlayerbot.CampGreetChancePct": "15",
    "AiPlayerbot.CampGreetCooldownSec": "120",
}


def read(relative):
    with open(os.path.join(ROOT, relative), encoding="utf-8") as handle:
        return handle.read()


class CampWiring(unittest.TestCase):
    def test_the_loader_and_action_are_on_the_slice_list(self):
        paths = {line.strip() for line in read(LIST).splitlines() if line.strip() and not line.startswith("#")}
        for path in SOURCES:
            self.assertIn(path, paths)

    def test_the_generated_context_registers_the_camp_rows(self):
        registered = chk.slice_registry()
        full = chk.full_registry()
        for kind, key in KEYS:
            self.assertIn(key, gen.KEYS[kind], "%s '%s' is not in slice_gen_context.py" % (kind, key))
            self.assertIn(key, registered[kind], "%s '%s' is not in SliceAiObjectContext.cpp" % (kind, key))
            self.assertEqual(registered[kind][key]["expr"], full[kind][key]["expr"], key)

    def test_the_generated_context_is_current(self):
        proc = subprocess.run([sys.executable, os.path.join(HERE, "slice_gen_context.py"), "--check"],
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)

    def test_the_host_stubs_and_unported_rows_are_gone(self):
        stubs = read(STUBS)
        self.assertNotIn("CampMgr::", stubs)
        self.assertNotIn("CampSpots", stubs)
        self.assertNotIn("CampSpots", read(UNPORTED))
        self.assertNotIn("camp spots table", read(UNPORTED_DOC))

    def test_the_world_table_migration_ships(self):
        text = read(MIGRATION)
        self.assertIn("CREATE TABLE IF NOT EXISTS `ai_playerbot_camp_spot`", text)
        self.assertIn("INSERT INTO `ai_playerbot_camp_spot`", text)
        self.assertGreaterEqual(len(re.findall(r"^\s*\(\d+,", text, re.MULTILINE)), 20)

    def test_the_gamemaster_command_is_on_the_bot_surface(self):
        text = read(PLAYER_CMD)
        self.assertIn('verb == "camp"', text)
        self.assertIn("bool HandleCamp(", text)
        for verb in ('"add"', '"show"', '"remove"'):
            self.assertIn(verb, text)

    def test_the_camp_config_keys_ship_with_the_code_defaults(self):
        conf = read(CONF)
        for key, value in CONFIG_KEYS.items():
            self.assertRegex(conf, r"(?m)^%s = %s$" % (re.escape(key), re.escape(value)))


if __name__ == "__main__":
    unittest.main()
