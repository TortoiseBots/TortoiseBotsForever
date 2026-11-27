#!/usr/bin/env python3
"""Pins the one accessor for the bot configuration the engine actually loads.

`PlayerbotAIConfig::instance()` (ai/playerbot/PlayerbotAIConfig.h) returns a function-static object that nothing ever
calls Initialize() on, so every key it reads is the C++ default. A gate that reads it refuses a feature even when
aiplayerbot.conf turns the feature on (`.bot commander bind` answered `disabled` with both switches set). The loaded
configuration is `sPlayerbotAIConfig`, the `MaNGOS::Singleton<PlayerbotAIConfig>` the engine's Initialize fills.

The first test is the rule for every module source; the second pins the commander's Gates() to the loaded one, so a
future edit cannot quietly go back to the dead copy.

Run: python3 -m unittest forever/tools/test_aiplayerbot_config_wiring.py
"""
import os
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
SOURCE_SUFFIXES = {".cpp", ".h", ".hpp", ".inl", ".inc", ".cc"}
SKIP_DIRS = {".git", "build", "build-debug", "build-release", "build-vs", "cmake-build-debug"}
FORBIDDEN = re.compile(r"\bPlayerbotAIConfig\s*::\s*instance\s*\(")
ORDERS = ROOT / "forever" / "src" / "host" / "TbOrders.cpp"


def sources():
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS and not d.startswith("build-"))
        for name in sorted(filenames):
            path = pathlib.Path(dirpath) / name
            if path.suffix in SOURCE_SUFFIXES:
                yield path


def gates_body(source):
    match = re.search(r"RemoteCommander::FeatureGates Gates\(\)\s*\{", source)
    assert match, "player::cmdr::Gates() moved"
    start = source.index("{", match.end() - 1)
    depth = 0
    for index in range(start, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
    raise AssertionError("unbalanced braces in Gates()")


class ConfigAccess(unittest.TestCase):
    def test_no_source_reads_the_never_initialized_singleton(self):
        hits = []
        for path in sources():
            text = path.read_text(encoding="utf-8", errors="replace")
            for match in FORBIDDEN.finditer(text):
                number = text.count("\n", 0, match.start()) + 1
                line = text.splitlines()[number - 1].strip()
                hits.append(f"{path.relative_to(ROOT)}:{number}: {line}")
        self.assertEqual(
            [], hits,
            "read sPlayerbotAIConfig, the loaded config, not PlayerbotAIConfig::instance():\n" + "\n".join(hits))

    def test_the_commander_gates_read_the_loaded_config(self):
        body = gates_body(ORDERS.read_text(encoding="utf-8"))
        self.assertIn("sPlayerbotAIConfig", body)
        self.assertNotIn("PlayerbotAIConfig::instance", body)
        for key in ("remoteCommander", "dungeonSelfClear", "botLfgGroups"):
            self.assertIn(f"config.{key}", body)


if __name__ == "__main__":
    unittest.main()
