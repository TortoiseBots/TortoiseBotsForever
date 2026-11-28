#!/usr/bin/env python3
"""Wiring pins for the bot say rows (TBF #335): the Turtle SayStrategy rows ported opt-in with
TortoiseBots.Chat.Say.

The engine cannot run without a server, so these pin the pieces in the source:

  1 the pure rule test builds and passes
  2 SayStrategy creates exactly the four rows, with the four trigger keys the slice already registers
  3 the pure table names the same qualifiers as the strategy, and every row has three catalog keys
  4 the slice build list compiles SayStrategy.cpp and the generated context registers the strategy, the action and
    the `last said` value (the generator is current)
  5 the host switch is off by default in the code and in tortoisebots.conf.dist, and the config is read live
  6 the action refuses while the switch is off, throttles on `last said`, and says through PlayerbotAI::Say only
  7 the slice factory adds the strategy only while the switch is on
  8 every catalog key is enUS text with the other locale cells empty
  9 the player and developer docs name the switch, the feature and the rows that are not ported

    python3 forever/tools/test_bot_say_wiring.py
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
PURE_H = HOST / "TbBotSayPure.h"
HOST_H = HOST / "TbBotSay.h"
HOST_CPP = HOST / "TbBotSay.cpp"
CATALOG = HOST / "TbTextCatalog.h"
STRATEGY = ROOT / "ai/playerbot/strategy/generic/SayStrategy.cpp"
ACTION_H = ROOT / "ai/playerbot/strategy/actions/SayAction.h"
ACTION_CPP = ROOT / "ai/playerbot/strategy/actions/SayAction.cpp"
BASE_ACTION_H = ROOT / "ai/playerbot/strategy/Action.h"
STRATEGY_H = ROOT / "ai/playerbot/strategy/Strategy.h"
ENGINE_CPP = ROOT / "ai/playerbot/strategy/Engine.cpp"
WARRIOR_STRATEGY = ROOT / "ai/playerbot/strategy/warrior/WarriorStrategy.cpp"
POTIONS_STRATEGY = ROOT / "ai/playerbot/strategy/generic/UsePotionsStrategy.cpp"
HUNTER_STRATEGY = ROOT / "ai/playerbot/strategy/hunter/HunterStrategy.cpp"
HUNTER_TRIGGERS = ROOT / "ai/playerbot/strategy/hunter/HunterTriggers.h"
HUNTER_CONTEXT = ROOT / "ai/playerbot/strategy/hunter/HunterAiObjectContext.cpp"
STRATEGY_CONTEXT = ROOT / "ai/playerbot/strategy/StrategyContext.h"
ACTION_CONTEXT = ROOT / "ai/playerbot/strategy/actions/ActionContext.h"
GENERATOR = ROOT / "forever/tools/slice_gen_context.py"
GENERATED = ROOT / "forever/src/slice/SliceAiObjectContext.cpp"
SLICE_LIST = ROOT / "forever/SLICE-W4.txt"
FACTORY = ROOT / "forever/src/slice/SliceAiFactory.cpp"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
PURE_TEST = ROOT / "forever/tools/test_bot_say_pure.cpp"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
DOC_CONFIG = ROOT / "docs/server/configuration.md"
DOC_FEATURES = ROOT / "docs/play/features.md"
DOC_SOCIAL = ROOT / "docs/world/social.md"
DOC_MECHANICS = ROOT / "docs/developers/bot-mechanics.md"

ROWS = (
    ("critical health", "critical health", "ACTION_NORMAL"),
    ("low health", "low health", "ACTION_NORMAL"),
    ("low mana", "low mana", "ACTION_NORMAL"),
    ("ranged medium aoe", "aoe", "ACTION_NORMAL"),
)
CATALOG_KEYS = (
    "tb_say_critical_health_1", "tb_say_critical_health_2", "tb_say_critical_health_3",
    "tb_say_low_health_1", "tb_say_low_health_2", "tb_say_low_health_3",
    "tb_say_low_mana_1", "tb_say_low_mana_2", "tb_say_low_mana_3",
    "tb_say_aoe_1", "tb_say_aoe_2", "tb_say_aoe_3",
    "tb_say_low_ammo_1", "tb_say_low_ammo_2", "tb_say_low_ammo_3",
    "tb_say_no_ammo_1", "tb_say_no_ammo_2", "tb_say_no_ammo_3",
)


def read(path):
    return path.read_text(encoding="utf-8")


def parse_priorities():
    text = read(STRATEGY_H)
    block = text[text.index("enum ActionPriority"):text.index("}", text.index("enum ActionPriority"))]
    return {name: float(val) for name, val in re.findall(r"(ACTION_\w+)\s*=\s*(\d+)", block)}


def resolve_priority(token, priorities):
    token = token.strip()
    if token.endswith("f"):
        token = token[:-1]
    if token in priorities:
        return priorities[token]
    return float(token)


class TestBotSayWiring(unittest.TestCase):
    def test_pure_test_builds_and_passes(self):
        work = tempfile.mkdtemp(prefix="botsay-")
        try:
            binary = os.path.join(work, "test_bot_say_pure")
            build = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{ROOT}", f"-I{ROOT / 'forever/src'}",
                 str(PURE_TEST), "-o", binary],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, f"the pure test does not build:\n{build.stdout}{build.stderr}")
            run = subprocess.run([binary], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertRegex(run.stdout, r"test_bot_say_pure: \d+ checks passed")
        finally:
            shutil.rmtree(work, ignore_errors=True)

    def test_strategy_creates_the_four_rows(self):
        text = read(STRATEGY)
        pattern = re.compile(
            r'"([a-z ]+)"\s*,\s*NextAction::array\(0,\s*new NextAction\("say::([a-z ]+)",\s*([A-Z0-9_.f]+)\),\s*NULL\)\)')
        self.assertEqual(pattern.findall(text), list(ROWS))
        # The triggers must be ones the slice already registers, or the row can never fire.
        generated = read(GENERATED)
        for trigger, _qualifier, _relevance in ROWS:
            self.assertIn(f'creators["{trigger}"]', generated,
                          f"trigger {trigger!r} is not registered in the slice context")

    def test_pure_table_matches_the_strategy(self):
        pure = read(PURE_H)
        table = re.search(r"inline constexpr KindLines kKinds\[\] = \{(.*?)\};", pure, re.S)
        self.assertIsNotNone(table, "the pure header has no kKinds table")
        qualifiers = re.findall(r'\{\s*SayKind::(\w+),\s*"([^"]+)"', table.group(1))
        self.assertEqual([q for _kind, q in qualifiers],
                         ["critical health", "low health", "low mana", "aoe", "low ammo", "no ammo"])
        tested = read(PURE_TEST)
        for _kind, qualifier in qualifiers:
            self.assertIn(f'FindKind("{qualifier}")', tested, f"the pure test does not ask FindKind for {qualifier!r}")
        keys = re.findall(r'"(tb_say_[a-z0-9_]+)"', pure)
        self.assertEqual(keys, list(CATALOG_KEYS))

    def test_hunter_ammo_rows_use_the_same_say_action(self):
        hunter = read(HUNTER_STRATEGY)
        self.assertIn('new NextAction("say::low ammo", ACTION_NORMAL)', hunter)
        self.assertIn('new NextAction("say::no ammo", ACTION_NORMAL)', hunter)
        # The low-ammo trigger was removed with the chatter; the row needs it registered again.
        self.assertIn('creators["low ammo"]', read(HUNTER_CONTEXT))
        self.assertIn("class HunterLowAmmoTrigger", read(HUNTER_TRIGGERS))
        self.assertIn('AI_VALUE2(uint32, "item count", "ammo") < 100', read(HUNTER_TRIGGERS))

    def test_slice_build_and_generated_context(self):
        self.assertIn("ai/playerbot/strategy/generic/SayStrategy.cpp", read(SLICE_LIST).splitlines())
        check = subprocess.run([sys.executable, str(GENERATOR), "--check"], capture_output=True, text=True)
        self.assertEqual(check.returncode, 0, check.stdout + check.stderr)
        generated = read(GENERATED)
        self.assertIn('#include "playerbot/strategy/generic/SayStrategy.h"', generated)
        self.assertIn('#include "playerbot/strategy/actions/SayAction.h"', generated)
        self.assertIn('creators["say"] = [](PlayerbotAI* ai) { return new SayStrategy(ai); };', generated)
        self.assertIn('creators["say"] = [](PlayerbotAI* ai) { return new SayAction(ai); };', generated)
        self.assertIn('creators["last said"] = [](PlayerbotAI* ai) { return new LastSaidValue(ai); };', generated)
        # The full build's contexts are the source the generator copies from.
        self.assertIn('creators["say"] = [](PlayerbotAI* ai) { return new SayStrategy(ai); };', read(STRATEGY_CONTEXT))
        self.assertIn('creators["say"] = [](PlayerbotAI* ai) { return new SayAction(ai); };', read(ACTION_CONTEXT))

    def test_switch_is_shipped_and_read_once(self):
        host = read(HOST_CPP)
        # The key ships in the module template with the default the code has.
        self.assertRegex(host, r'GetBoolDefault\("TortoiseBots\.Chat\.Say", false\)')
        conf = read(CONF)
        self.assertRegex(conf, r"(?m)^TortoiseBots\.Chat\.Say = 0$")
        self.assertRegex(conf, r"TortoiseBots\.Chat\.Say\n#        Description:")
        self.assertIn("TortoiseBots.Chat.Say", read(HOST_H))
        # Every key the say path reads is shipped: one for now, and the list grows with the code.
        keys = set(re.findall(r"(TortoiseBots\.Chat\.[A-Za-z0-9.]+)", host))
        self.assertEqual(keys, {"TortoiseBots.Chat.Say"})
        for key in keys:
            self.assertRegex(conf, r"(?m)^" + re.escape(key) + r" = ")
        # One config read, in LoadConfig; Enabled() serves the cached value, so a per-tick check never reaches the
        # config manager and a key missing from an old live file is reported once at load, not once a second.
        self.assertEqual(host.count('GetBoolDefault("TortoiseBots.Chat.Say"'), 1)
        load = re.search(r"void LoadConfig\(\)\s*\{(.*?)\n\}", host, re.S)
        self.assertIsNotNone(load, "the say switch is not read by a LoadConfig")
        self.assertIn('GetBoolDefault("TortoiseBots.Chat.Say", false)', load.group(1))
        enabled = re.search(r"bool Enabled\(\)\s*\{(.*?)\n\}", host, re.S)
        self.assertIsNotNone(enabled, "the host has no Enabled()")
        self.assertNotIn("sConfigMgr", enabled.group(1))
        self.assertIn("g_enabled.load", enabled.group(1))
        self.assertNotIn("sConfigMgr->GetBoolDefault", read(HOST_H))
        # The read runs when the config loads, so `.reload config` applies it.
        scripts = read(SCRIPTS)
        config_load = scripts[scripts.index("void OnConfigLoad("):scripts.index("void OnAfterReload(")]
        self.assertIn("tbhost::botsay::LoadConfig();", config_load)

    def test_action_obeys_the_switch_and_throttles(self):
        action = read(ACTION_CPP)
        action = action[:action.index("bool SpeakAction::Execute")]
        self.assertGreaterEqual(action.count("tbhost::botsay::Enabled()"), 2,
                                "both Execute and isUseful must ask the switch")
        self.assertIn('SET_AI_VALUE(time_t, "last said", time(nullptr))', action)
        self.assertIn('AI_VALUE(time_t, "last said")', action)
        self.assertNotIn('AI_VALUE2(time_t, "last said"', action)
        self.assertNotIn('SET_AI_VALUE2(time_t, "last said"', action)
        self.assertIn("TortoiseBots::botsay::pure::MaySay(", action)
        self.assertIn("ai->Say(text)", action)
        self.assertIn("isUsefulWhenStunned", read(ACTION_H))
        self.assertIn('HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT)', action)
        for forbidden in ("bot->Say(", "->Whisper(", "->Yell(", "CHAT_MSG_"):
            self.assertNotIn(forbidden, action, f"the say action must not deliver {forbidden}")
        # The text lives in the host, not in the engine action.
        self.assertNotIn("tb_say_", action)

    def test_combat_call_yields_to_interrupt_and_does_not_consume_turn(self):
        priorities = parse_priorities()
        say_src = read(STRATEGY)
        say_rows = re.findall(r'new NextAction\("say::([a-z ]+)",\s*([A-Z0-9_.f]+)\)', say_src)
        self.assertEqual(len(say_rows), 4)
        say_priorities = {name: resolve_priority(tok, priorities) for name, tok in say_rows}

        pummel_match = re.search(r'new NextAction\("pummel",\s*([A-Z0-9_.f]+)\)', read(WARRIOR_STRATEGY))
        self.assertIsNotNone(pummel_match)
        pummel_prio = resolve_priority(pummel_match.group(1), priorities)

        mana_match = re.search(r'new NextAction\("mana potion",\s*([A-Z0-9_.f]+)\)', read(POTIONS_STRATEGY))
        self.assertIsNotNone(mana_match)
        mana_prio = resolve_priority(mana_match.group(1), priorities)

        for cond, prio in say_priorities.items():
            self.assertLess(prio, pummel_prio,
                            f"say::{cond} ({prio}) outranks interrupt pummel ({pummel_prio})")
            self.assertLess(prio, mana_prio,
                            f"say::{cond} ({prio}) outranks emergency mana potion ({mana_prio})")

        self.assertIn("virtual bool ConsumesTurn() const { return true; }", read(BASE_ACTION_H))
        say_h = read(ACTION_H)
        say_class = say_h[:say_h.index("class SpeakAction")]
        self.assertIn("virtual bool ConsumesTurn() const override { return false; }", say_class)

        engine = read(ENGINE_CPP)
        self.assertRegex(engine, r"if\s*\(\s*action->ConsumesTurn\(\)\s*\)\s*break;")
        self.assertRegex(engine, r"if\s*\(\s*action->ConsumesTurn\(\)\s*\)\s*\{\s*ai->SetActionDuration\(action\);")

        # Replay a single combat tick where both say::low mana and usable pummel are queued.
        queue = [("say::low mana", say_priorities["low mana"], False), ("pummel", pummel_prio, True)]
        queue.sort(key=lambda item: item[1], reverse=True)
        ran = []
        for name, _prio, consumes in queue:
            ran.append(name)
            if consumes:
                break
        self.assertEqual(ran[0], "pummel", f"pummel must run first on the tick, got {ran}")

        # Even if a battle call runs ahead of melee/auto shot, it does not consume the turn.
        queue2 = [("say::low mana", say_priorities["low mana"], False), ("melee", priorities["ACTION_IDLE"], True)]
        queue2.sort(key=lambda item: item[1], reverse=True)
        ran2 = []
        for name, _prio, consumes in queue2:
            ran2.append(name)
            if consumes:
                break
        self.assertEqual(ran2, ["say::low mana", "melee"],
                         f"battle call must not consume the turn before melee, got {ran2}")

    def test_a_successful_chat_call_releases_the_node_once(self):
        engine = read(ENGINE_CPP)
        # A say row succeeds without consuming the turn, so the loop keeps going and reaches
        # its common cleanup (`if (actionNode) delete actionNode;`). The success branch frees
        # the popped node before that point, so it must clear the pointer: otherwise the
        # normal, everyday path frees the same node twice.
        branch = engine[engine.index('MultiplyAndPush(actionNode->getContinuers(), 0, false, event, "cont");'):]
        branch = branch[:branch.index('LogAction("A:%s - FAILED')]
        self.assertIn("delete actionNode;", branch, "the true branch no longer frees the popped node")
        after_delete = branch[branch.index("delete actionNode;") + len("delete actionNode;"):]
        self.assertIn("actionNode = nullptr;", after_delete,
                      "a successful non-turn action leaves actionNode dangling for the loop cleanup to free again")
        self.assertRegex(engine, r"if \(actionNode\)\s*\n\s*delete actionNode;")

    def test_one_cooldown_per_bot_across_different_conditions(self):
        action = read(ACTION_CPP)
        action = action[:action.index("bool SpeakAction::Execute")]
        uses_per_qualifier = ('AI_VALUE2(time_t, "last said", qualifier)' in action
                              or 'SET_AI_VALUE2(time_t, "last said", qualifier' in action)
        self.assertFalse(uses_per_qualifier, "SayAction must use one shared per-bot cooldown, not per-qualifier")

        # Simulate two different conditions firing inside the 30s window using the code's key rule.
        stamps = {}
        def key_for(cond):
            return cond if uses_per_qualifier else ""
        def try_say(cond, now):
            k = key_for(cond)
            last = stamps.get(k, -120)
            if now - last < 30:
                return False
            stamps[k] = now
            return True

        self.assertTrue(try_say("critical health", 100))
        self.assertFalse(try_say("low mana", 105), "second condition within 30s must be throttled")
        self.assertFalse(try_say("low mana", 129), "second condition at +29s must still be throttled")
        self.assertTrue(try_say("low mana", 130), "second condition after 30s should be allowed")

    def test_factory_adds_the_strategy_only_when_on(self):
        factory = read(FACTORY)
        start = factory.index("void AiFactory::AddDefaultCombatStrategies")
        end = factory.index("void AiFactory::AddDefaultNonCombatStrategies")
        body = factory[start:end]
        block = re.search(r"if \(tbhost::botsay::Enabled\(\)\)\s*\n\s*combatEngine->addStrategy\(\"say\"\);", body)
        self.assertIsNotNone(block, "the say strategy is not gated by the switch in the combat kit")
        self.assertNotIn('addStrategy("say")', factory.replace(body, ""))

    def test_catalog_rows_are_english(self):
        catalog = read(CATALOG)
        for key in CATALOG_KEYS:
            match = re.search(r'\{\s*"' + re.escape(key) + r'",\s*\{(.*?)\}\s*\}', catalog)
            self.assertIsNotNone(match, f"catalog row {key!r} is missing")
            cells = re.findall(r'"([^"]*)"', match.group(1))
            self.assertEqual(len(cells), 12, f"{key}: expected 12 locale cells, found {len(cells)}")
            self.assertTrue(cells[0], f"{key}: the enUS cell is empty")
            self.assertEqual([cell for cell in cells[1:] if cell], [], f"{key}: non-English cells must stay empty")
        # Every key the pure table can pick has a row.
        self.assertEqual(set(re.findall(r'"(tb_say_[a-z0-9_]+)"', read(PURE_H))), set(CATALOG_KEYS))

    def test_docs_name_the_feature_and_the_parity_answers(self):
        config = read(DOC_CONFIG)
        self.assertIn("TortoiseBots.Chat.Say", config)
        features = read(DOC_FEATURES)
        self.assertIn("TortoiseBots.Chat.Say", features)
        social = read(DOC_SOCIAL)
        self.assertIn("battle-calls", social)
        self.assertIn("TortoiseBots.Chat.Say", social)
        mechanics = read(DOC_MECHANICS)
        for needle in ("Chat rows from the Turtle build", "low ammo", "suggest what to do", "rpg ai chat",
                       "guild order vendor", "TortoiseBots.Chat.Say"):
            self.assertIn(needle, mechanics, f"the parity table does not name {needle!r}")


if __name__ == "__main__":
    unittest.main()
