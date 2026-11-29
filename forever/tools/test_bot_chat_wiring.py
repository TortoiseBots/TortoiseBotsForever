#!/usr/bin/env python3
"""Wiring pins for the idle chat rows (TBF #335): the Turtle suggestion and role-play rows ported opt-in with
TortoiseBots.Chat.Suggest and TortoiseBots.Chat.Rpg.

The engine cannot run without a server, so these pin the pieces in the source:

  1 the pure rule test builds and passes
  2 EmoteStrategy creates exactly the two suggestion rows, inside the quiet guard; RpgStrategy creates the rpg chat row
  3 the suggest trigger is the registered `often`; the rpg chat trigger is registered in the slice context
  4 the actions refuse while their switch is off, say through PlayerbotAI::Say, and throttle on `last said`
  5 the host reads both switches with a false default; tortoisebots.conf.dist ships both at 0
  6 the slice generator is current, the build list carries the new action file, and the registry check is clean
  7 every catalog key the pure tables name is enUS text with the other locale cells empty
  8 the player and developer docs name both switches, both features and the guild-order answer

    python3 forever/tools/test_bot_chat_wiring.py
"""
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever/src/host"
PURE_H = HOST / "TbBotChatPure.h"
HOST_H = HOST / "TbBotChat.h"
HOST_CPP = HOST / "TbBotChat.cpp"
CATALOG = HOST / "TbTextCatalog.h"
PURE_TEST = ROOT / "forever/tools/test_bot_chat_pure.cpp"
SUGGEST_CPP = ROOT / "ai/playerbot/strategy/actions/SuggestAction.cpp"
RPG_ACTIONS = ROOT / "ai/playerbot/strategy/actions/RpgSubActions.cpp"
RPG_TRIGGERS = ROOT / "ai/playerbot/strategy/triggers/RpgTriggers.cpp"
EMOTE_STRATEGY = ROOT / "ai/playerbot/strategy/generic/EmoteStrategy.cpp"
RPG_STRATEGY = ROOT / "ai/playerbot/strategy/generic/RpgStrategy.cpp"
ACTION_CONTEXT = ROOT / "ai/playerbot/strategy/actions/ActionContext.h"
TRIGGER_CONTEXT = ROOT / "ai/playerbot/strategy/triggers/TriggerContext.h"
GENERATOR = ROOT / "forever/tools/slice_gen_context.py"
GENERATED = ROOT / "forever/src/slice/SliceAiObjectContext.cpp"
SLICE_LIST = ROOT / "forever/SLICE-W4.txt"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
DOC_CONFIG = ROOT / "docs/server/configuration.md"
DOC_SOCIAL = ROOT / "docs/world/social.md"
DOC_FEATURES = ROOT / "docs/play/features.md"
DOC_LIMITS = ROOT / "docs/play/known-limitations.md"
DOC_MECHANICS = ROOT / "docs/developers/bot-mechanics.md"

SUGGEST_ROWS = (
    ("often", "suggest what to do", "0.5f"),
    ("often", "suggest trade", "1.0f"),
)


def read(path):
    return path.read_text(encoding="utf-8")


def catalog_keys():
    return set(re.findall(r'"(tb_suggest_[a-z0-9_]+|tb_rpg_chat_[a-z0-9_]+)"', read(PURE_H)))


class TestBotChatWiring(unittest.TestCase):
    def test_pure_test_builds_and_passes(self):
        work = tempfile.mkdtemp(prefix="botchat-")
        try:
            binary = os.path.join(work, "test_bot_chat_pure")
            build = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{ROOT}", f"-I{ROOT / 'forever/src'}",
                 str(PURE_TEST), "-o", binary],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, f"the pure test does not build:\n{build.stdout}{build.stderr}")
            run = subprocess.run([binary], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertRegex(run.stdout, r"test_bot_chat_pure: \d+ checks passed")
        finally:
            shutil.rmtree(work, ignore_errors=True)

    def test_emote_strategy_has_the_two_suggestion_rows_in_the_quiet_guard(self):
        lines = read(EMOTE_STRATEGY).splitlines()
        bodies = []
        index = 0
        while index < len(lines):
            if lines[index].strip() == "if (!quiet)":
                body = []
                index += 1
                while index < len(lines) and lines[index].strip() != "}":
                    body.append(lines[index])
                    index += 1
                bodies.append("\n".join(body))
            index += 1

        suggest_body = next((body for body in bodies if "suggest trade" in body), None)
        self.assertIsNotNone(suggest_body, "the suggestion rows are not inside the !quiet guard")
        pattern = re.compile(
            r'"([a-z ]+)"\s*,\s*NextAction::array\(0,\s*new NextAction\("(suggest [a-z ]+)",\s*([0-9.]+f)\),\s*NULL\)\)')
        self.assertEqual(pattern.findall(suggest_body), list(SUGGEST_ROWS))

    def test_rpg_strategy_has_the_chat_row(self):
        text = read(RPG_STRATEGY)
        pattern = re.compile(
            r'"rpg ai chat"\s*,\s*NextAction::array\(0,\s*new NextAction\("rpg ai chat",\s*([0-9.]+f)\),\s*NULL\)\)')
        self.assertEqual(pattern.findall(text), ["1.003f"])

    def test_the_keys_are_registered(self):
        generated = read(GENERATED)
        for key in ("suggest what to do", "suggest trade", "rpg ai chat"):
            self.assertIn(f'creators["{key}"]', generated, f"action {key!r} is not in the slice context")
        self.assertIn('creators["rpg ai chat"] = [](PlayerbotAI* ai) { return new RpgAIChatTrigger(ai); };', generated)
        self.assertIn('creators["often"]', generated, "the suggestion trigger is not registered")

    def test_switch_off_refuses_and_text_goes_through_say(self):
        suggest = read(SUGGEST_CPP)
        self.assertIn("if (!tbhost::botchat::SuggestEnabled())", suggest)
        self.assertIn('tbhost::botchat::SuggestLine("instance"', suggest)
        self.assertIn('tbhost::botchat::SuggestLine("quest"', suggest)
        self.assertIn('tbhost::botchat::SuggestLine("something"', suggest)
        self.assertIn('tbhost::botchat::SuggestLine("sell"', suggest)
        self.assertIn('SET_AI_VALUE2(time_t, "last said", "suggest"', suggest)
        self.assertIn("ai->Say(text)", suggest)
        self.assertIn("pure::MaySay", suggest)
        self.assertNotIn("BroadcastHelper", suggest)
        self.assertNotIn("SayToTrade", suggest)
        self.assertNotIn("SayToGeneral", suggest)

        rpg = read(RPG_ACTIONS)
        self.assertIn("if (!tbhost::botchat::RpgEnabled())", rpg)
        self.assertIn("tbhost::botchat::RpgLine", rpg)
        self.assertIn('SET_AI_VALUE2(time_t, "last said", "rpg ai chat"', rpg)
        self.assertIn("ai->Say(text)", rpg)
        self.assertNotIn("PlayerbotLLMInterface", rpg)

        trigger = read(RPG_TRIGGERS)
        self.assertIn("if (!tbhost::botchat::RpgEnabled())", trigger)
        self.assertIn("RpgTrigger::IsActive()", trigger)
        self.assertIn("CONFIG_LISTEN_RANGE_SAY", trigger)

    def test_switches_default_off_and_are_read_once(self):
        host = read(HOST_CPP)
        host_h = read(HOST_H)
        # One config read per key, in LoadConfig; the per-trigger checks serve the cached value, so a key missing from
        # an old live file is reported once at load instead of on every check.
        for key, cache in (("TortoiseBots.Chat.Suggest", "g_suggestEnabled"), ("TortoiseBots.Chat.Rpg", "g_rpgEnabled")):
            self.assertEqual(host.count(f'GetBoolDefault("{key}"'), 1, f"{key} is read outside LoadConfig")
        load = re.search(r"void LoadConfig\(\)\s*\{(.*?)\n\}", host, re.S)
        self.assertIsNotNone(load, "the chat switches are not read by a LoadConfig")
        self.assertIn('GetBoolDefault("TortoiseBots.Chat.Suggest", false)', load.group(1))
        self.assertIn('GetBoolDefault("TortoiseBots.Chat.Rpg", false)', load.group(1))
        for fn, cache in (("SuggestEnabled", "g_suggestEnabled"), ("RpgEnabled", "g_rpgEnabled")):
            body = re.search(fn + r"\(\)\s*\{(.*?)\n\}", host, re.S)
            self.assertIsNotNone(body, f"the host has no {fn}()")
            self.assertNotIn("sConfigMgr", body.group(1), f"{fn}() still reads the config manager")
            self.assertIn(f"{cache}.load", body.group(1))
        self.assertIn("void LoadConfig();", host_h)
        self.assertNotIn("sConfigMgr", host_h)
        # The read runs when the config loads, so `.reload config` applies it.
        scripts = read(SCRIPTS)
        config_load = scripts[scripts.index("void OnConfigLoad("):scripts.index("void OnAfterReload(")]
        self.assertIn("tbhost::botchat::LoadConfig();", config_load)
        conf = read(CONF)
        self.assertRegex(conf, r"(?m)^TortoiseBots\.Chat\.Suggest = 0$")
        self.assertRegex(conf, r"(?m)^TortoiseBots\.Chat\.Rpg = 0$")
        self.assertNotRegex(conf, r"(?m)^TortoiseBots\.Chat\.Suggest = [1-9]")
        self.assertNotRegex(conf, r"(?m)^TortoiseBots\.Chat\.Rpg = [1-9]")

    def test_generator_and_build_list(self):
        check = subprocess.run([sys.executable, str(GENERATOR), "--check"], capture_output=True, text=True)
        self.assertEqual(check.returncode, 0, check.stdout + check.stderr)
        self.assertIn("ai/playerbot/strategy/actions/SuggestAction.cpp", read(SLICE_LIST))
        registry = subprocess.run(
            [sys.executable, str(ROOT / "forever/tools/slice_registry_check.py"), "--quiet"],
            capture_output=True, text=True)
        self.assertEqual(registry.returncode, 0, registry.stdout + registry.stderr)

    def test_catalog_rows_are_english(self):
        catalog = read(CATALOG)
        keys = catalog_keys()
        self.assertTrue(keys)
        for key in sorted(keys):
            match = re.search(r'\{\s*"' + re.escape(key) + r'",\s*\{(.*?)\}\s*\}', catalog)
            self.assertIsNotNone(match, f"catalog row {key!r} is missing")
            cells = re.findall(r'"([^"]*)"', match.group(1))
            self.assertEqual(len(cells), 12, f"{key}: expected 12 locale cells, found {len(cells)}")
            self.assertTrue(cells[0], f"{key}: the enUS cell is empty")
            self.assertEqual([cell for cell in cells[1:] if cell], [], f"{key}: non-English cells must stay empty")

    def test_docs_name_the_switches_and_the_parity_answers(self):
        config = read(DOC_CONFIG)
        for key in ("TortoiseBots.Chat.Suggest", "TortoiseBots.Chat.Rpg"):
            self.assertIn(key, config)
        social = read(DOC_SOCIAL)
        for anchor in ("idle-suggestions", "role-play-chatter", "TortoiseBots.Chat.Suggest", "TortoiseBots.Chat.Rpg"):
            self.assertIn(anchor, social)
        features = read(DOC_FEATURES)
        self.assertIn("TortoiseBots.Chat.Suggest", features)
        self.assertIn("TortoiseBots.Chat.Rpg", features)
        self.assertIn("TortoiseBots.Chat.Suggest", read(DOC_LIMITS))
        mechanics = read(DOC_MECHANICS)
        for needle in ("Ported as the two `EmoteStrategy` rows", "Ported as the `rpg ai chat` row",
                       "not ported as rows", "TortoiseBots.Chat.Suggest", "TortoiseBots.Chat.Rpg"):
            self.assertIn(needle, mechanics, f"the parity table does not name {needle!r}")


if __name__ == "__main__":
    unittest.main()
