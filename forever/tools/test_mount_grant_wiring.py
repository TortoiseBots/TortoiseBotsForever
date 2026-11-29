#!/usr/bin/env python3
"""Wiring pins for the login / level-up mount grant (TBF #593).

No build, no network, no core. The decision is the pure policy
(`forever/src/host/TbMountShopPure.h`) and its test
(`tools/test_mount_grant.cpp`, compiled and run by `tools/verify_all.sh`).
This file pins the call chain so a level-40 or 60 free pool bot cannot silently
log in without riding and a tier mount while `AiPlayerbot.LevelUpMounts` is on,
and so a hire or an owned alt cannot start being granted one:

  1 the player script's OnLogin runs the grant after the spawn kit and before
    the non-bot work; OnLevelChanged runs it after the other level syncs
  2 the host grant reads the switch, gates on a free pool bot and the level,
    raises riding once, and learns one mount per tier only when none is owned
  3 the non-engine build keeps a no-op stub, so the script compiles both ways
  4 the pure policy and its test cover the gates, the switch and idempotence
  5 the settings page, the feature table and the living-world page describe the
    grant, the switch and the purchase fallback, and the settings page no
    longer lists the key as one that does nothing

Run:
  python3 -m unittest forever/tools/test_mount_grant_wiring.py
  python3 forever/tools/test_mount_grant_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
HEADER = ROOT / "forever/src/host/TbMountShop.h"
SOURCE = ROOT / "forever/src/host/TbMountShop.cpp"
PURE = ROOT / "forever/src/host/TbMountShopPure.h"
PURE_TEST = ROOT / "tools/test_mount_grant.cpp"
SETTINGS = ROOT / "docs/server/settings/world-population.md"
FEATURES = ROOT / "docs/play/features.md"
GETTING_STARTED = ROOT / "docs/play/getting-started.md"
LIVING_WORLD = ROOT / "docs/world/living-world.md"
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
    def test_login_runs_the_grant_inside_the_bot_block(self):
        hook = block(read(SCRIPTS), "void OnLogin(Player* player", "void OnLevelChanged(")
        self.assertIn('mountshop::SyncMounts(player, "login")', hook)
        # The spawn kit and the other login syncs come first; the non-bot work after.
        self.assertLess(hook.index('poolbags::Sync(player, "login")'),
                        hook.index('mountshop::SyncMounts(player, "login")'))
        self.assertLess(hook.index('mountshop::SyncMounts(player, "login")'),
                        hook.index("TortoiseBots::cmd::NoteLogin(player)"))

    def test_level_change_runs_the_grant_after_the_other_syncs(self):
        hook = block(read(SCRIPTS), "void OnLevelChanged(", "void OnFreeTalentPointsChanged(")
        self.assertIn('mountshop::SyncMounts(player, "level")', hook)
        self.assertLess(hook.index('poolbags::Sync(player, "level")'),
                        hook.index('mountshop::SyncMounts(player, "level")'))

    def test_the_script_does_not_grant_the_mount_itself(self):
        text = read(SCRIPTS)
        self.assertNotIn("SetSkill(SKILL_RIDING", text)
        self.assertNotIn("MountGrantApplies", text)


class HostGrant(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = read(SOURCE)
        cls.body = block(cls.source, "uint32_t SyncMounts(Player* bot", "Plan FindPlan(Player* bot")

    def test_declaration(self):
        self.assertIn("uint32_t SyncMounts(Player* bot, char const* why);", read(HEADER))

    def test_the_switch_and_the_free_pool_gate(self):
        for needle in ("sPlayerbotAIConfig.levelUpMounts",
                       "TortoiseBots::BotMgr::Instance().IsFreePoolBot(",
                       "MountGrantApplies("):
            self.assertIn(needle, self.body)

    def test_riding_is_raised_once_to_the_level_gate(self):
        self.assertIn("ShouldRaiseRiding(", self.body)
        self.assertIn("bot->SetSkill(SKILL_RIDING, 0, target, target);", self.body)

    def test_one_mount_per_tier_and_never_a_second(self):
        self.assertIn("MountShopPolicy::MountTier::Normal, MountShopPolicy::MountTier::Epic", self.body)
        self.assertIn("ShouldLearnTierMount(", self.body)
        self.assertIn("HasMountSpell(bot, spellId)", self.body)
        self.assertIn("bot->LearnSpell(spellId, false);", self.body)
        # The tier check must come before the learn, so an owned mount is left alone.
        self.assertLess(self.body.index("if (!ShouldLearnTierMount("),
                        self.body.index("bot->LearnSpell(spellId, false);"))

    def test_mount_spells_come_from_this_worlds_item_data(self):
        # The tier spell list is the anonymous helper SyncMounts consumes.
        self.assertIn("sObjectMgr->GetItemTemplate(itemId)", self.source)
        self.assertIn("SPELL_AURA_MOUNTED", self.source)
        self.assertIn("MountShopPolicy::GetRacialMounts(", self.source)
        self.assertIn("TierMountSpells(bot->GetRace(), tier)", self.body)

    def test_without_the_engine_the_grant_answers_nothing(self):
        tail = self.source[self.source.find("#else", self.source.find("SyncMounts(Player* bot")):]
        self.assertRegex(tail, r"uint32_t SyncMounts\(Player\*, char const\*\)\s*\{\s*return 0;\s*\}")


class PurePolicy(unittest.TestCase):
    def test_the_rules(self):
        header = read(PURE)
        grant = block(header, "inline bool MountGrantApplies", "inline bool ShouldRaiseRiding")
        self.assertIn("mountGrantEnabled", grant)
        self.assertIn("isFreePoolBot", grant)
        self.assertIn("RidingTargetForLevel(level) != 0", grant)

        riding = block(header, "inline bool ShouldRaiseRiding", "// Per tier:")
        self.assertIn("target > ridingSkill", riding)

        tier = block(header, "inline bool ShouldLearnTierMount", "} // namespace mountshop")
        self.assertIn("epicTier ? kEpicMountLevel : kMountLevel", tier)
        self.assertIn("level >= gate && !ownsTierMount", tier)

    def test_the_pure_test_covers_the_gates_switch_and_idempotence(self):
        test = read(PURE_TEST)
        for needle in ("MountGrantApplies(false, true, 40)",   # the switch off
                       "MountGrantApplies(true, false, 60)",    # a hire or an alt
                       "ShouldLearnTierMount(40, false, false)",  # the 40 gate
                       "!ShouldLearnTierMount(60, true, true)",   # a relog adds nothing
                       "ShouldRaiseRiding(0, 75)"):
            self.assertIn(needle, test)


class Documentation(unittest.TestCase):
    def test_settings_page_has_the_switch_and_no_dead_row(self):
        text = read(SETTINGS)
        self.assertIn("### `AiPlayerbot.LevelUpMounts`", text)
        section = block(text, "### `AiPlayerbot.LevelUpMounts`", "### `AiPlayerbot.RandomBotShopMounts`")
        for needle in ("riding 75", "at 60", "idempotent per tier", "Hires", "falls back"):
            self.assertIn(needle, section)
        self.assertNotIn("| `AiPlayerbot.LevelUpMounts` | Mounts come from", text)

    def test_shop_mount_switch_is_described_the_right_way_round(self):
        text = read(SETTINGS)
        section = block(text, "### `AiPlayerbot.RandomBotShopMounts`", "### `AiPlayerbot.RandomBotNameStyleWeights`")
        self.assertIn("own-race mounts only", section)
        self.assertNotIn("Restricts bots to their own race's vendor mounts", section)

    def test_feature_table_states_grant_and_fallback(self):
        row = next((line for line in read(FEATURES).splitlines()
                    if "AiPlayerbot.LevelUpMounts = 1" in line), "")
        self.assertIn("given riding", row)
        self.assertIn("with the switch off", row)

    def test_getting_started_and_living_world(self):
        self.assertIn("Given riding 75", read(GETTING_STARTED))
        section = block(read(LIVING_WORLD), '<a id="mount-rules"></a>', "## Sustenance & resting")
        for needle in ("given riding and a mount", "idempotent per tier", "AiPlayerbot.LevelUpMounts",
                       "purchase path remains"):
            self.assertIn(needle, section)

    def test_the_key_is_still_shipped(self):
        self.assertRegex(read(CONFIG_KEYS),
                         re.compile(r"\| `AiPlayerbot\.LevelUpMounts` \| `1` \| bool \| yes \| .+TbMountShop\.cpp`"))


if __name__ == "__main__":
    unittest.main()
