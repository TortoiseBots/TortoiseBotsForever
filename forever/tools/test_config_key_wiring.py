#!/usr/bin/env python3
"""Pins the Forever config-key census behind forever/tools/gen_aiplayerbot_conf.py.

The generator is run by tools/verify_all.sh (section 8c) and refuses to write a template that advertises a key no
compiled file consumes. These tests pin the parts a plausible mistake would break: the compiled file list (read from
CMakeLists.txt, never hand kept), the wired/unread classification that decides what ships and which mentions of a
member are not consumption, and the list of keys that were dead before the rule was tightened.

Run: python3 -m unittest forever/tools/test_config_key_wiring.py
"""
import importlib.util
import pathlib
import re
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
SPEC = importlib.util.spec_from_file_location(
    "gen_aiplayerbot_conf", ROOT / "forever" / "tools" / "gen_aiplayerbot_conf.py")
GEN = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(GEN)


class CompiledFileList(unittest.TestCase):
    def setUp(self):
        self.sources, _ = GEN.compiled_sources()
        self.relative = {GEN._relative(path) for path in self.sources}

    def test_the_legacy_loader_is_compiled(self):
        self.assertIn("ai/playerbot/PlayerbotAIConfig.cpp", self.relative)

    def test_files_the_slice_block_adds_are_compiled(self):
        self.assertIn("forever/src/slice/SliceAiFactory.cpp", self.relative)
        self.assertIn("forever/src/host/TbHostBotManager.cpp", self.relative)
        self.assertIn("runtime/CombatMonitorService.cpp", self.relative)

    def test_files_the_build_definition_excludes_stay_out(self):
        self.assertNotIn("forever/src/host/TbH3Off.cpp", self.relative)   # the option-OFF stub
        self.assertNotIn("ai/playerbot/AiFactory.cpp", self.relative)     # replaced by the slice
        self.assertNotIn("runtime/RandomBotService.cpp", self.relative)   # Turtle-only runtime

    def test_headers_included_by_a_compiled_unit_are_in_the_closure(self):
        _, include_dirs = GEN.compiled_sources()
        closure = set(GEN.include_closure(self.sources, include_dirs))
        self.assertIn("runtime/DungeonRunPolicy.h", closure)


class Classification(unittest.TestCase):
    def test_member_named_by_a_consumer_file_is_wired(self):
        entries = {"AiPlayerbot.On": {}, "AiPlayerbot.AtRead": {}}
        keys_by_member = {"onMember": {"AiPlayerbot.On"}}
        consumers = {"forever/src/host/Consumer.cpp": {"onMember"}}
        wired, readers = GEN.classify(entries, {"AiPlayerbot.On", "AiPlayerbot.AtRead"},
                                      keys_by_member, consumers, [])
        self.assertTrue(wired["AiPlayerbot.On"])
        # Values used at the read itself have no member and are consumed by the read.
        self.assertTrue(wired["AiPlayerbot.AtRead"])
        self.assertEqual(readers["AiPlayerbot.On"], ["forever/src/host/Consumer.cpp"])

    def test_a_key_read_straight_from_the_module_config_is_wired(self):
        wired, readers = GEN.classify({"AiPlayerbot.Direct": {}}, {"AiPlayerbot.Direct"}, {}, {},
                                      [("AiPlayerbot.Direct", "forever/src/host/PlayerCmd.cpp")])
        self.assertTrue(wired["AiPlayerbot.Direct"])
        self.assertEqual(readers["AiPlayerbot.Direct"], ["forever/src/host/PlayerCmd.cpp"])

    def test_a_member_no_consumer_file_names_stays_unwired(self):
        entries = {"AiPlayerbot.Off": {}}
        consumers = {"forever/src/host/Consumer.cpp": {"someOtherMember"}}
        wired, _ = GEN.classify(entries, {"AiPlayerbot.Off"}, {"offMember": {"AiPlayerbot.Off"}},
                                consumers, [])
        self.assertFalse(wired["AiPlayerbot.Off"])

    def test_a_key_no_compiled_file_reads_stays_unwired(self):
        entries = {"AiPlayerbot.Unread": {}}
        wired, _ = GEN.classify(entries, set(), {"member": {"AiPlayerbot.Unread"}}, {}, [])
        self.assertFalse(wired["AiPlayerbot.Unread"])

    def test_an_unread_key_listed_in_the_config_is_caught(self):
        wired = {"AiPlayerbot.On": True, "AiPlayerbot.Off": False}
        text = ("# AiPlayerbot.On  (bool, PlayerbotAIConfig.cpp:1)\n"
                "AiPlayerbot.On = 1\n"
                "AiPlayerbot.Off = 0\n")
        self.assertEqual(GEN.advertised_unread(text, wired), ["AiPlayerbot.Off"])

    def test_a_commented_computed_default_is_still_advertised(self):
        wired = {"AiPlayerbot.Computed": True}
        text = "# AiPlayerbot.Computed =\n#   default is computed in the code: 6 * 3600\n"
        self.assertEqual(GEN.advertised_unread(text, wired), [])


class ConsumerExtraction(unittest.TestCase):
    """What the loader, a string and a display-only dashboard function do with a member: none of it is consumption."""

    @classmethod
    def setUpClass(cls):
        cls.usage = GEN.load_usage_checker()

    def loader_tokens(self, text):
        return GEN.loader_tokens(self.usage, self.usage.strip_comments(text))

    def test_a_clamp_does_not_consume(self):
        text = ("void PlayerbotAIConfig::Initialize()\n{\n"
                "    ahBuy = static_cast<uint32>(config.GetIntDefault(\"AiPlayerbot.AhBuy\", 80));\n"
                "    if (ahBuy > 200) ahBuy = 200;\n"
                "}\n")
        self.assertNotIn("ahBuy", self.loader_tokens(text))

    def test_a_read_statement_does_not_consume(self):
        text = ("void PlayerbotAIConfig::Initialize()\n{\n"
                "    xpRate = config.GetFloatDefault(\"AiPlayerbot.XPRate\", 3.0f);\n"
                "}\n")
        self.assertNotIn("xpRate", self.loader_tokens(text))

    def test_the_reflection_getter_does_not_consume(self):
        text = ("std::string PlayerbotAIConfig::GetValue(std::string name)\n{\n"
                "    std::ostringstream out;\n"
                "    if (name == \"GrindDistance\")\n        out << grindDistance;\n"
                "    return out.str();\n}\n")
        self.assertNotIn("grindDistance", self.loader_tokens(text))

    def test_a_value_handed_to_a_call_is_consumed(self):
        text = ("void PlayerbotAIConfig::Initialize()\n{\n"
                "    valueRefresh = config.GetBoolDefault(\"AiPlayerbot.ValueRefresh\", false);\n"
                "    ai::gValueRefresh.store(valueRefresh, std::memory_order_relaxed);\n"
                "}\n")
        self.assertIn("valueRefresh", self.loader_tokens(text))

    def test_a_branch_on_the_value_is_consumed(self):
        text = ("void PlayerbotAIConfig::Initialize()\n{\n"
                "    fixedCounts = config.GetBoolDefault(\"AiPlayerbot.FixedCounts\", false);\n"
                "    if (fixedCounts)\n    {\n        total = 0;\n    }\n}\n")
        self.assertIn("fixedCounts", self.loader_tokens(text))

    def test_a_returned_accessor_value_is_consumed(self):
        text = ("bool PlayerbotAIConfig::IsInQuestItemList(uint32 id) const\n{\n"
                "    return find(questItems.begin(), questItems.end(), id) != questItems.end();\n}\n")
        self.assertIn("questItems", self.loader_tokens(text))

    def test_a_string_literal_does_not_mention_anything(self):
        text = ('TC_LOG_INFO("server.loading", "observability dashboard not found");\n'
                'X(Tracing, "observability services", "note")\n')
        tokens = set(GEN.re.findall(r"\w+", GEN.STRING_LITERAL.sub('""', text)))
        self.assertNotIn("observability", tokens)
        self.assertIn("TC_LOG_INFO", tokens)

    def dashboard_tokens(self, text, names, other_files=None):
        clean = self.usage.strip_comments(text)
        return GEN.dashboard_tokens(GEN.STRING_LITERAL.sub('""', clean), names, other_files or {})

    def test_the_dashboard_snapshot_does_not_consume(self):
        text = ("std::string ServerBotsJson()\n{\n"
                "    std::ostringstream ss;\n"
                "    ss << \",\\\"timed_logout\\\":\\\"\" << flag(sPlayerbotAIConfig.randomBotTimedLogout) << \"\\\"\";\n"
                "    return ss.str();\n}\n"
                "bool EngineReader(Player* bot)\n{\n"
                "    return sPlayerbotAIConfig.randomBotGroupNearby;\n}\n")
        tokens = self.dashboard_tokens(text, ("ServerBotsJson",))
        self.assertNotIn("randomBotTimedLogout", tokens)
        self.assertIn("randomBotGroupNearby", tokens)

    def test_a_snapshot_helper_a_reader_calls_is_consumed(self):
        text = ("float BotXpRate()\n{\n"
                "    return sPlayerbotAIConfig.playerbotsXPrate;\n}\n"
                "void ApplyBotXpRate(Player* bot, uint32& amount)\n{\n"
                "    amount = BoostedKillXp(amount, BotXpRate());\n}\n")
        self.assertIn("playerbotsXPrate", self.dashboard_tokens(text, ("BotXpRate",)))

    def test_a_snapshot_function_only_the_dashboard_calls_is_not(self):
        text = ("float BotXpRate()\n{\n"
                "    return sPlayerbotAIConfig.playerbotsXPrate;\n}\n")
        self.assertNotIn("playerbotsXPrate", self.dashboard_tokens(text, ("BotXpRate",)))
        self.assertNotIn("playerbotsXPrate", self.dashboard_tokens(
            text, ("BotXpRate",), {GEN.DASHBOARD_CALLER: {"BotXpRate"}}))

    def test_a_snapshot_helper_called_from_another_unit_is_consumed(self):
        text = ("float BotXpRate()\n{\n"
                "    return sPlayerbotAIConfig.playerbotsXPrate;\n}\n")
        self.assertIn("playerbotsXPrate", self.dashboard_tokens(
            text, ("BotXpRate",), {"forever/src/TbScripts.cpp": {"BotXpRate"}}))


class Render(unittest.TestCase):
    def test_unread_keys_are_not_shipped(self):
        entries = {
            "AiPlayerbot.On": {"kind": "Bool", "lit": "1", "expr": "true", "line": 1, "notes": []},
            "AiPlayerbot.Off": {"kind": "Bool", "lit": "0", "expr": "false", "line": 2, "notes": []},
        }
        out = GEN.render(entries, ["AiPlayerbot.On", "AiPlayerbot.Off"], 0,
                         {"AiPlayerbot.On": True, "AiPlayerbot.Off": False})
        self.assertIn("AiPlayerbot.On = 1", out)
        self.assertNotIn("AiPlayerbot.Off = 0", out)
        self.assertIn("1 key(s) the loader reads are consumed by no compiled file", out)

    def test_docs_mark_both_states(self):
        entries = {
            "AiPlayerbot.On": {"kind": "Bool", "lit": "1", "expr": "true", "line": 1, "notes": []},
            "AiPlayerbot.Off": {"kind": "Bool", "lit": "0", "expr": "false", "line": 2, "notes": []},
        }
        docs = GEN.render_docs(entries, ["AiPlayerbot.On", "AiPlayerbot.Off"],
                               {"AiPlayerbot.On": True, "AiPlayerbot.Off": False},
                               {"AiPlayerbot.On": ["forever/src/host/Consumer.cpp"], "AiPlayerbot.Off": []})
        self.assertIn("| `AiPlayerbot.On` | `1` | bool | yes |", docs)
        self.assertIn("| `AiPlayerbot.Off` | `0` | bool | no |", docs)
        self.assertIn("**not wired**", docs)


class LiveRepository(unittest.TestCase):
    # Keys whose only mentions were the config loader (a clamp or the reflection getter), the dashboard snapshot or
    # a string literal, so no compiled file consumes them. A real consumer takes one off this list by naming the
    # PlayerbotAIConfig member in engine code, or by reading the key straight from the module config.
    UNCONSUMED = (
        "AiPlayerbot.AhMarketBuyValue",
        "AiPlayerbot.AhMarketVariance",
        "AiPlayerbot.AmmoStacksNonHunter",
        "AiPlayerbot.GrindDistance",
        "AiPlayerbot.Observability",
        "AiPlayerbot.RandomBotTimedLogout",
        "AiPlayerbot.TurtleMountAtLevel",
        "AiPlayerbot.AutoLearnQuestSpells",
        "AiPlayerbot.AutoLearnQuestSpellsAlts",
        "AiPlayerbot.AuctionPriceRefreshInterval",
        "AiPlayerbot.BotLootRateRare",
        "AiPlayerbot.BotLootRateUncommon",
        "AiPlayerbot.DungeonRunAggroRingYd",
        "AiPlayerbot.DungeonRunAutoCcAbove",
        "AiPlayerbot.DungeonRunGuardLeavesAssignedTank",
        "AiPlayerbot.DungeonRunPackFocusSparesTacticUnits",
        "AiPlayerbot.HireGearOptionalMaps",
        "AiPlayerbot.PatchwerkOpeningDelay",
        "AiPlayerbot.RandomBotBgEnabled",
        "AiPlayerbot.RandomBotInvitePlayer",
    )

    def test_a_dead_key_cannot_return_to_wired_without_a_consumer(self):
        rows = {m.group(1): m.group(2) for m in re.finditer(
            r"^\| `(AiPlayerbot\.[^`]+)` \|[^|]*\|[^|]*\| (yes|no) \|",
            (ROOT / "docs" / "server" / "config-keys.md").read_text(encoding="utf-8"), re.M)}
        for key in self.UNCONSUMED:
            self.assertEqual(rows.get(key), "no",
                             "%s is shipped again; name the compiled file that consumes it here" % key)

    def test_the_generator_check_passes_on_the_shipped_files(self):
        old_argv = sys.argv
        sys.argv = ["gen_aiplayerbot_conf.py", "--check"]
        try:
            self.assertEqual(GEN.main(), 0)
        finally:
            sys.argv = old_argv
        self.assertTrue((ROOT / "forever" / "conf" / "aiplayerbot.conf.dist").is_file())
        self.assertTrue((ROOT / "docs" / "server" / "config-keys.md").is_file())


if __name__ == "__main__":
    unittest.main()
