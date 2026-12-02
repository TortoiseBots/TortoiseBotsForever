#!/usr/bin/env python3
"""Wiring pins for the pool bot's kill-experience multiplier and the level/depth hooks (TBF #589).

No build, no network, no core. The decision itself is the pure policy (`runtime/PoolBotIdentityPolicy.h`) and its test
(`tools/test_pool_bot_identity_policy.cpp`, compiled and run by `tools/verify_all.sh`). This file pins the call chain so
the multiplier cannot silently stop being applied to a free pool bot, or start being applied to a hire or an alt:

  1 the player script's OnGiveXP clears the death count for a kill the living bot made and calls the rate hook
  2 OnLevelChanged expires the travel target through the engine seam
  3 the engine seam implements the rate hook from the host's flags, the hire ledger and the policy, and answers
    nothing without the engine config
  4 the policy asks for a free masterless pool bot at a rate above 1, and the pure test covers pool, alt, hire and rate 1
  5 the settings page and the generated key census say what the key does

Run:
  python3 -m unittest forever/tools/test_pool_xp_hook_wiring.py
  python3 forever/tools/test_pool_xp_hook_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
ENGINE_H = ROOT / "forever/src/host/TbEngineBrain.h"
ENGINE_CPP = ROOT / "forever/src/host/TbEngineBrain.cpp"
POLICY = ROOT / "runtime/PoolBotIdentityPolicy.h"
POLICY_TEST = ROOT / "tools/test_pool_bot_identity_policy.cpp"
SETTINGS = ROOT / "docs/server/settings/world-population.md"
CONFIG_KEYS = ROOT / "docs/server/config-keys.md"


def read(path):
    return path.read_text(encoding="utf-8")


def block(text, start, end):
    i = text.find(start)
    if i < 0:
        return ""
    j = text.find(end, i + len(start))
    return text[i:] if j < 0 else text[i:j]


class PlayerScript(unittest.TestCase):
    def test_kill_clears_the_death_count_and_applies_the_rate(self):
        text = read(SCRIPTS)
        hook = block(text, "void OnGiveXP(", "void OnLevelChanged(")
        self.assertIn("BotMgr::Instance().IsBot(player->GetGUID())", hook)
        self.assertIn("if (!victim || !player->IsAlive())", hook)
        self.assertIn("engine::NoteBotSelfKill(player)", hook)
        self.assertIn("engine::ApplyBotXpRate(player, amount)", hook)
        self.assertLess(hook.index("if (!victim || !player->IsAlive())"),
                        hook.index("engine::ApplyBotXpRate(player, amount)"))

    def test_a_level_change_expires_the_travel_target(self):
        text = read(SCRIPTS)
        hook = block(text, "void OnLevelChanged(", "void OnFreeTalentPointsChanged(")
        self.assertIn("BotMgr::Instance().IsBot(player->GetGUID())", hook)
        self.assertIn('poolbags::Sync(player, "level");', hook)
        self.assertIn("engine::NoteBotLevelChanged(player)", hook)
        self.assertLess(hook.index('poolbags::Sync(player, "level");'),
                        hook.index("engine::NoteBotLevelChanged(player)"))

    def test_the_player_script_does_not_apply_the_rate_itself(self):
        text = read(SCRIPTS)
        self.assertNotIn("BoostedKillXp", text)
        self.assertNotIn("PoolXpMultiplierApplies", text)


class EngineSeam(unittest.TestCase):
    def test_declarations(self):
        header = read(ENGINE_H)
        self.assertIn("void NoteBotSelfKill(Player* bot);", header)
        self.assertIn("void ApplyBotXpRate(Player* bot, uint32& amount);", header)
        self.assertIn("void NoteBotLevelChanged(Player* bot);", header)

    def test_rate_hook_reads_the_host_flags_and_the_policy(self):
        source = read(ENGINE_CPP)
        hook = block(source, "void ApplyBotXpRate(Player* bot, uint32& amount)", "void NoteBotLevelChanged(")
        for flag in ("IsBot", "IsPoolBot", "IsOwnedBot", "IsFreeBot", "MasterOf"):
            self.assertIn("manager." + flag + "(", hook)
        self.assertIn("HireLifecycle::Instance().IsHired(", hook)
        self.assertIn("BotXpRate()", hook)
        self.assertIn("PoolXpMultiplierApplies(flags, rate)", hook)
        self.assertIn("BoostedKillXp(amount, rate)", hook)

    def test_death_and_level_hooks_use_the_bot_ai(self):
        source = read(ENGINE_CPP)
        death = block(source, "void NoteBotSelfKill(Player* bot)", "void ApplyBotXpRate(")
        self.assertIn('GetValue<uint32>("death count")->Set(0)', death)
        level = block(source, "void NoteBotLevelChanged(Player* bot)", "uint32 DuelMinimumLevel(")
        self.assertIn('GetValue<TravelTarget*>("travel target")', level)
        self.assertIn("TRAVEL_STATUS_EXPIRED", level)
        self.assertIn("SetExpireIn(1000)", level)

    def test_without_the_engine_the_hooks_answer_nothing(self):
        source = read(ENGINE_CPP)
        tail = source[source.rfind("float BotXpRate() { return 1.0f; }"):]
        self.assertIn("void NoteBotSelfKill(Player*) {}", tail)
        self.assertIn("void ApplyBotXpRate(Player*, uint32&) {}", tail)
        self.assertIn("void NoteBotLevelChanged(Player*) {}", tail)


class Policy(unittest.TestCase):
    def test_the_rule_is_a_free_masterless_pool_bot_above_one(self):
        header = read(POLICY)
        identity = block(header, "inline bool MasterlessPoolBot", "inline bool PoolXpMultiplierApplies")
        for token in ("EngineAnswersPoolBot(flags)", "flags.free", "!flags.owned", "!flags.master", "!flags.hired"):
            self.assertIn(token, identity)
        rule = block(header, "inline bool PoolXpMultiplierApplies", "inline std::uint32_t BoostedKillXp")
        self.assertIn("MasterlessPoolBot(flags)", rule)
        self.assertIn("rate > 1.0f", rule)

    def test_the_pure_test_covers_pool_alt_hire_and_the_default_rate(self):
        test = read(POLICY_TEST)
        self.assertIn("PoolXpMultiplierApplies", test)
        self.assertIn("BoostedKillXp", test)
        for case in ("// a hire", "// alt playing on its own", "// the default changes nothing"):
            self.assertIn(case, test)


class Documentation(unittest.TestCase):
    def test_settings_page_has_the_key_and_no_stale_row(self):
        text = read(SETTINGS)
        self.assertIn("### `AiPlayerbot.XPRate`", text)
        section = block(text, "### `AiPlayerbot.XPRate`", "## Gear")
        self.assertIn("free pool bot", section)
        self.assertIn("hired companion", section)
        self.assertNotIn("Nothing acts on it: the experience bonus action", text)
        self.assertNotIn("| `AiPlayerbot.XPRate` |", text)

    def test_generated_census_names_the_behaviour(self):
        text = read(CONFIG_KEYS)
        self.assertRegex(text, r"\*\*Notable keys\.\*\* `AiPlayerbot\.XPRate`: .*free pool bot")
        self.assertRegex(text, re.compile(r"\| `AiPlayerbot\.XPRate` \| `3\.0` \| float \| yes \| .*`forever/src/host/TbEngineBrain\.cpp`"))


if __name__ == "__main__":
    unittest.main()
