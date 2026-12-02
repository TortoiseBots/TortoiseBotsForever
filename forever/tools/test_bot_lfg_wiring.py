#!/usr/bin/env python3
"""Wiring pins for the server-formed bot LFG crews.

The core calls cannot run without a server, so these pin the shape of the live side; the decisions themselves are tested
standalone by forever/tools/test_bot_lfg_policy.cpp. The SQL check holds the shipped plan rows to the plans this world
actually has and to sane bands.

The crews are the chat half of the dungeon finder. The Classic Group Finder hooks (TbHostGroupFinder.cpp and the listing
half of TbHostLfgFill.cpp) are the other half; both take free pool bots, and neither writes the core's LFGMgr.

Run:
  python3 -m unittest forever/tools/test_bot_lfg_wiring.py
"""
import os
import pathlib
import re
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "forever/src"
SERVICE = (SRC / "host/TbHostBotLfg.cpp").read_text()
HEADER = (SRC / "host/TbHostBotLfg.h").read_text()
PURE = (SRC / "host/TbBotLfgPure.h").read_text()
FILL = (SRC / "host/TbHostLfgFill.cpp").read_text()
CHAT_IN = (SRC / "host/chat/TbChatIn.cpp").read_text()
OFF = (SRC / "host/TbH3Off.cpp").read_text()
UNIT = ROOT / "forever/tools/test_bot_lfg_policy.cpp"
SQL = (ROOT / "forever/sql/world/2026_12_02_00_tortoisebots_bot_lfg_plans.sql").read_text()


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
        # The crew is the module's: it never reads or writes the core finder, which cannot list dungeons to this client.
        service_code = strip_comments(SERVICE)
        self.assertNotIn("sLFGMgr", service_code)
        self.assertNotIn("LFGMgr::", service_code)

    def test_advertising_and_whisper_claim(self):
        self.assertIn("ChannelMgr::ForTeam(", SERVICE)
        self.assertIn("GetCustomChannel(kChannel)", SERVICE)
        self.assertIn("CreateCustomChannel(kChannel)", SERVICE)
        self.assertIn("JoinChannel(leader)", SERVICE)
        self.assertIn("channel->Say(leader->GetGUID(), text, LANG_UNIVERSAL)", SERVICE)
        self.assertIn('kChannel = "LookingForGroup"', PURE)
        self.assertIn('#include "host/TbHostBotLfg.h"', CHAT_IN)
        self.assertIn("botlfg::HandleWhisper(receiver, sender, line.text)", CHAT_IN)
        # A crew that is not advertising is not a chat entry point: the line stays with the engine.
        self.assertIn("!s.enabled || !s.chat || crew->state != State::Waiting", SERVICE)
        # The claim is before the inbox push, so a crew whisper never reaches the engine's commands.
        self.assertLess(CHAT_IN.index("botlfg::HandleWhisper(receiver, sender, line.text)"),
                        CHAT_IN.index("Consider(receiver, sender, line.kind"))

    def test_the_group_finder_half_still_registers(self):
        # The listing fill, its search hooks and the chat crews share the lfg registration and the free pool; a change to
        # one must not drop the other.
        self.assertIn("new LfgFillWorldScript();", FILL)
        self.assertIn("groupfinder::RegisterScripts();", FILL)
        self.assertIn("botlfg::RegisterScripts();", FILL)
        self.assertTrue((SRC / "host/TbHostGroupFinder.cpp").exists())
        self.assertIn("GroupFinderListings::PostBotListing", (SRC / "host/TbHostGroupFinder.cpp").read_text())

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

    def test_policy_unit_builds_and_passes(self):
        build = tempfile.mkdtemp(prefix="bot-lfg-wiring-")
        binary = os.path.join(build, "test_bot_lfg_policy")
        subprocess.run(
            ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror",
             "-I", str(ROOT), "-I", str(ROOT / "forever/src"), str(UNIT), "-o", binary],
            check=True, cwd=str(ROOT),
        )
        run = subprocess.run([binary], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("test_bot_lfg_policy:", run.stdout)
        self.assertIn("checks OK", run.stdout)


if __name__ == "__main__":
    unittest.main()
