#!/usr/bin/env python3
"""Wiring pins for the server-formed bot LFG crews (TBF #550).

The core calls cannot run without a server, so these pin the shape of the live side; the decisions themselves are tested
standalone by forever/tools/test_bot_lfg_policy.cpp. The SQL check holds the shipped plan rows to the plans this world
actually has and to sane bands.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "forever/src"
SERVICE = (SRC / "host/TbHostBotLfg.cpp").read_text()
HEADER = (SRC / "host/TbHostBotLfg.h").read_text()
PURE = (SRC / "host/TbBotLfgPure.h").read_text()
FILL = (SRC / "host/TbHostLfgFill.cpp").read_text()
CHAT_IN = (SRC / "host/chat/TbChatIn.cpp").read_text()
OFF = (SRC / "host/TbH3Off.cpp").read_text()
SQL = (ROOT / "forever/sql/world/2026_11_30_00_tortoisebots_bot_lfg_plans.sql").read_text()


def strip_comments(source):
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


class Wiring(unittest.TestCase):
    def test_service_is_slice_only_and_registered(self):
        # CMake excludes host/TbHost*.cpp from the option-OFF build and adds them with TORTOISEBOTS_SLICE1.
        self.assertEqual((SRC / "host/TbHostBotLfg.cpp").name[:6], "TbHost")
        self.assertIn('#include "host/TbHostBotLfg.h"', FILL)
        self.assertIn("botlfg::RegisterScripts();", FILL)
        self.assertIn("void RegisterScripts()", SERVICE)
        self.assertIn('WorldScript("tortoisebots_bot_lfg")', SERVICE)
        self.assertIn("void RegisterScripts() { }", OFF)   # the OFF build still answers lfg and registers nothing

    def test_header_is_core_free_for_both_builds(self):
        for forbidden in ("Group.h", "Player.h", "ObjectGuid.h", "Define.h", "playerbot/"):
            self.assertNotIn(forbidden, strip_comments(HEADER), forbidden)
        self.assertIn("bool HandleWhisper(Player* leader, Player* sender, std::string const& text);", HEADER)

    def test_config_keys_are_the_engine_members(self):
        for member in ("botLfgGroups", "botLfgFillAfterMinutes", "botLfgGroupsPer100Bots", "botLfgMaxGroups",
                       "botLfgOnlyWithPlayersOnline", "botLfgChat"):
            self.assertIn("sPlayerbotAIConfig." + member, SERVICE, member)
        self.assertIn("sPlayerbotAIConfig.dungeonSelfClear", SERVICE)
        self.assertIn("engine::ConfigReady()", SERVICE)
        self.assertNotRegex(SERVICE, r'sConfigMgr->Get(?:Bool|Int|Float|String)Default\("AiPlayerbot\.BotLfg')

    def test_plans_are_read_through_the_schema_guard(self):
        self.assertIn("WorldQueryCompat(", SERVICE)
        self.assertIn("`plan`, `min_level`, `max_level`, `teams`", SERVICE)
        self.assertIn("`ai_bot_lfg_plan`", SERVICE)
        self.assertIn("ai::GetDungeonPlans()", SERVICE)
        # The table is the module's own, never the plan export's.
        self.assertNotIn("INSERT INTO `ai_dungeon_plan`", SQL)

    def test_group_role_kit_and_release_paths(self):
        self.assertIn("BotMgr::Instance().GroupWith(", SERVICE)
        self.assertIn("h3::SetBotRole(", SERVICE)
        self.assertIn("group->SetLfgRoles(", SERVICE)
        self.assertIn("BotMgr::Instance().Ungroup(", SERVICE)
        self.assertIn("BotMgr::Instance().SetFree(", SERVICE)
        self.assertIn("h3::RestoreBotRole(", SERVICE)
        self.assertIn("lfgfill::CoreRoleLeader", SERVICE)

    def test_advertising_and_whisper_claim(self):
        self.assertIn("ChannelMgr::ForTeam(", SERVICE)
        self.assertIn("GetCustomChannel(kChannel)", SERVICE)
        self.assertIn("CreateCustomChannel(kChannel)", SERVICE)
        self.assertIn("JoinChannel(leader)", SERVICE)
        self.assertIn("channel->Say(leader->GetGUID(), text, LANG_UNIVERSAL)", SERVICE)
        self.assertIn('kChannel = "LookingForGroup"', PURE)
        self.assertIn('#include "host/TbHostBotLfg.h"', CHAT_IN)
        self.assertIn("botlfg::HandleWhisper(receiver, sender, line.text)", CHAT_IN)
        # The claim is before the inbox push, so a crew whisper never reaches the engine's commands.
        self.assertLess(CHAT_IN.index("botlfg::HandleWhisper(receiver, sender, line.text)"),
                        CHAT_IN.index("Consider(receiver, sender, line.kind"))

    def test_the_plan_rows_are_real_and_in_band(self):
        rows = re.findall(r"\('([a-z_]+)', (\d+), (\d+), ([123]), '", SQL)
        self.assertEqual(len(rows), 19)
        names = [row[0] for row in rows]
        self.assertEqual(len(names), len(set(names)))
        plans = set()
        for path in (ROOT / "forever/sql/world").glob("*.sql"):
            for match in re.finditer(r"INSERT INTO `ai_dungeon_plan` \(.*?VALUES\s*\n?\('([a-z_]+)'", path.read_text(), re.S):
                plans.add(match.group(1))
        for name, low, high, teams in rows:
            self.assertIn(name, plans, name)
            self.assertGreaterEqual(int(low), 10, name)
            self.assertLessEqual(int(high), 60, name)
            self.assertLessEqual(int(low), int(high), name)
            self.assertIn(teams, "123", name)
        self.assertNotIn("scarlet_graveyard", names)


if __name__ == "__main__":
    unittest.main()
