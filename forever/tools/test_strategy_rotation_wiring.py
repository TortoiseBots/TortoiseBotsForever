#!/usr/bin/env python3
"""Wiring pins for the pool's configurable strategy sets and their timed rotation.

The decisions are standalone-tested (tools/test_strategy_reapply_policy.cpp); these pins read the sources and prove the
wiring the player sees: the class kit is followed by the configured list on all four engines, a free pool bot takes the
RandomBot* list, a forced role or a real player's party keeps its kit, the pool scheduler rotates the lists on the
Min..MaxRandomBotChangeStrategyTime clock, and the rotation calls the same hold rule.

Run: python3 -m unittest forever/tools/test_strategy_rotation_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
FACTORY = (ROOT / "forever/src/slice/SliceAiFactory.cpp").read_text(encoding="utf-8")
POOL = (ROOT / "forever/src/host/pool/TbPoolScheduler.cpp").read_text(encoding="utf-8")
POLICY = (ROOT / "runtime/StrategyReapplyPolicy.h").read_text(encoding="utf-8")
FACTS = (ROOT / "forever/src/host/TbStrategyReapply.h").read_text(encoding="utf-8")
CONFIG = (ROOT / "ai/playerbot/PlayerbotAIConfig.cpp").read_text(encoding="utf-8")


def func(text, signature):
    """The text of the function whose definition line contains `signature` (up to its closing brace)."""
    i = text.index(signature)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


class Loop(unittest.TestCase):
    def test_the_interval_keys_are_read_from_the_engine_config(self):
        self.assertIn('"AiPlayerbot.MinRandomBotChangeStrategyTime"', CONFIG)
        self.assertIn('"AiPlayerbot.MaxRandomBotChangeStrategyTime"', CONFIG)

    def test_the_interval_rule_switches_off_at_zero_and_rolls_inside_the_window(self):
        body = func(POLICY, "inline std::uint32_t StrategyReapplyIntervalSeconds(")
        self.assertIn("minSeconds == 0", body)
        self.assertIn("return 0;", body)
        self.assertIn("maxSeconds <= minSeconds", body)
        self.assertIn("roll % (span + 1)", body)


class Factory(unittest.TestCase):
    def test_every_engine_applies_its_configured_list_after_the_class_kit(self):
        for name, helper in (
            ("AddDefaultCombatStrategies", "ApplyConfiguredCombatStrategies"),
            ("AddDefaultNonCombatStrategies", "ApplyConfiguredNonCombatStrategies"),
            ("AddDefaultDeadStrategies", "ApplyConfiguredDeadStrategies"),
            ("AddDefaultReactionStrategies", "ApplyConfiguredReactionStrategies"),
        ):
            body = func(FACTORY, "void AiFactory::%s(" % name)
            self.assertIn(helper + "(", body, name)
            # A scope guard is what runs after the class switch has returned.
            self.assertIn("AtScopeExit", body, name)

    def test_a_free_pool_bot_takes_the_pool_list_and_everyone_else_the_generic_one(self):
        pool = func(FACTORY, "bool UsesPoolStrategyList(")
        self.assertIn("sRandomBotFacade.IsFreeBot(player)", pool)
        self.assertIn("StrategyReapplyHoldsKit(", pool)
        self.assertIn("StrategyReapplyInputsFor(", pool)
        for helper, pool_key, generic_key in (
            ("ApplyConfiguredCombatStrategies", "randomBotCombatStrategies", "combatStrategies"),
            ("ApplyConfiguredNonCombatStrategies", "randomBotNonCombatStrategies", "nonCombatStrategies"),
            ("ApplyConfiguredDeadStrategies", "randomBotDeadStrategies", "deadStrategies"),
            ("ApplyConfiguredReactionStrategies", "randomBotReactStrategies", "reactStrategies"),
        ):
            body = func(FACTORY, "void %s(" % helper)
            self.assertIn("sPlayerbotAIConfig." + pool_key, body, helper)
            self.assertIn("sPlayerbotAIConfig." + generic_key, body, helper)
            # The engine wants the bare key name in the census, so the member itself has to appear.
            self.assertIn(pool_key, body)

    def test_a_player_order_and_a_tanks_assist_survive_the_list(self):
        body = func(FACTORY, "void ChangeCombatStrategyList(")
        self.assertIn('engine->HasStrategy("tank assist")', body)
        self.assertIn('engine->addStrategy("tank assist")', body)
        self.assertIn('engine->HasStrategy("threat")', body)
        self.assertIn("KeepsPartyThreatBackoff(", body)
        self.assertIn('engine->addStrategy("threat")', body)

    def test_the_rotation_applies_all_four_pool_lists_to_the_live_engines(self):
        body = func(FACTORY, "void AiFactory::ReapplyPoolStrategies(")
        for key in ("randomBotCombatStrategies", "randomBotNonCombatStrategies", "randomBotDeadStrategies", "randomBotReactStrategies"):
            self.assertIn(key, body)
        for state in ("BOT_STATE_COMBAT", "BOT_STATE_NON_COMBAT", "BOT_STATE_DEAD", "BOT_STATE_REACTION"):
            self.assertIn(state, body)


class Rotation(unittest.TestCase):
    def test_the_pool_scheduler_rotates_once_a_pass(self):
        self.assertIn("RotateStrategies(s, now);", func(POOL, "bool Pass(State& s)"))

    def test_the_rotation_calls_the_hold_rule_and_the_pool_lists(self):
        body = func(POOL, "void RotateStrategies(")
        self.assertIn("minRandomBotChangeStrategyTime", body)
        self.assertIn("maxRandomBotChangeStrategyTime", body)
        self.assertIn("StrategyReapplyIntervalSeconds(", body)
        self.assertIn("StrategyReapplyHoldsKit(", body)
        self.assertIn("StrategyReapplyInputsFor(", body)
        # The policy asks the host facts, not a second copy of them.
        self.assertIn("StrategyReapplyInputsFor(", FACTS)
        self.assertIn("AiFactory::ReapplyPoolStrategies(", body)
        # A dungeon crew's bot and a bot that took a master stay out.
        self.assertIn("BotActivity::Dungeon", body)
        self.assertIn("IsFreeBot(", body)
        # MinRandomBotChangeStrategyTime = 0 leaves no deadline at all.
        self.assertIn("if (!interval)", body)

    def test_a_bot_that_left_the_world_starts_a_fresh_interval(self):
        body = func(POOL, "void RotateStrategies(")
        self.assertIn("track.nextStrategyMs = 0;", body)


if __name__ == "__main__":
    unittest.main()
