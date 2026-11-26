#!/usr/bin/env python3
"""Wiring pins for the raid chat calls: forever/src/host/TbRaidChatPure.h, TbHostRaidChat.cpp and their config.

The core calls cannot run without a server, so these pin them in the source:

  1 the pure test builds and passes
  2 every EventKey value is a non-empty enUS row of TbTextCatalog.h, with every other locale cell empty
  3 the eight config keys are read with the section-2 defaults and appear in tortoisebots.conf.dist with the same values
  4 TortoiseBots.RaidChat.Enable = 0 in the template (the feature is off by default)
  5 each script hook's first statement is the switch check
  6 the line is sent as raid or party chat, and the file never whispers, says, yells or opens a channel
  7 the new files include no compat header and no database read
  8 the bomb ids come from ai::kRaidBombSpellIds, never a copied literal
  9 AddScripts() sits under the slice switch in TbScripts.cpp, LoadConfig() runs on the config load and again at
    world start after the spell store is ready, and `.tb raidchat status` is registered
 10 a player's `.bot raidchat off|on|status` opt-out is answered
 11 neither map-thread hook reads a member list: both queue plain values and the world tick resolves the group
 12 a queued crowd-control cast is pinned to the group and instance it was cast in
 13 a line is sent only to the audience: real, in the world, not opted out, in this group
 14 group deduplication keys a bomb by its carrier
 15 a queued event carries the group its actor was in at the time, and the drain resolves that group by its id
 16 the wipe test counts a priest in Spirit of Redemption as lost
 17 a boss callout follows the tap list's credited groups, not the final hit

RAIDCHAT_MUTATE=1 runs the same checks against mutated text and expects each to fail.
"""
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever/src/host"
PURE_H = HOST / "TbRaidChatPure.h"
HOST_H = HOST / "TbHostRaidChat.h"
HOST_CPP = HOST / "TbHostRaidChat.cpp"
CATALOG = HOST / "TbTextCatalog.h"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
PLAYER_CMD = ROOT / "forever/src/host/player/TbPlayerCmd.cpp"
COMMANDS_DOC = ROOT / "docs/play/commands/README.md"
PURE_TEST = ROOT / "forever/tools/test_raid_chat_pure.cpp"

MUTATE = os.environ.get("RAIDCHAT_MUTATE") == "1"

NEW_FILES = (PURE_H, HOST_H, HOST_CPP)

# Section 2 of the spec: key, value in the template, the code fallback as written.
CONFIG_KEYS = (
    ("TortoiseBots.RaidChat.Enable", "0", 'GetBoolDefault("TortoiseBots.RaidChat.Enable", false)'),
    ("TortoiseBots.RaidChat.Bombs", "1", 'GetBoolDefault("TortoiseBots.RaidChat.Bombs", true)'),
    ("TortoiseBots.RaidChat.Charm", "1", 'GetBoolDefault("TortoiseBots.RaidChat.Charm", true)'),
    ("TortoiseBots.RaidChat.CrowdControl", "1", 'GetBoolDefault("TortoiseBots.RaidChat.CrowdControl", true)'),
    ("TortoiseBots.RaidChat.Boss", "1", 'GetBoolDefault("TortoiseBots.RaidChat.Boss", true)'),
    ("TortoiseBots.RaidChat.BotCooldownSeconds", "8", 'GetIntDefault("TortoiseBots.RaidChat.BotCooldownSeconds", 8)'),
    ("TortoiseBots.RaidChat.GroupGapSeconds", "3", 'GetIntDefault("TortoiseBots.RaidChat.GroupGapSeconds", 3)'),
    ("TortoiseBots.RaidChat.GroupPerMinute", "6", 'GetIntDefault("TortoiseBots.RaidChat.GroupPerMinute", 6)'),
)

FORBIDDEN_CHANNELS = ("CHAT_MSG_WHISPER", "->Whisper(", "->Say(", "->Yell(", "CHAT_MSG_SAY",
                      "CHAT_MSG_YELL", "CHAT_MSG_CHANNEL")


def read(path):
    return path.read_text(encoding="utf-8")


def host_text():
    """The host source as the pins see it: mutated when RAIDCHAT_MUTATE=1."""
    text = read(HOST_CPP)
    if MUTATE:
        # A default that would turn the feature on, and a whisper line that must be caught.
        text = text.replace('GetBoolDefault("TortoiseBots.RaidChat.Enable", false)',
                            'GetBoolDefault("TortoiseBots.RaidChat.Enable", true)')
        text += '\nstatic void Mutant(Player* bot) { bot->Whisper("mutant", LANG_UNIVERSAL, nullptr); }\n'
    return text


def hook_body(name):
    """The body of the first `void <name>(...) override` in the host file, up to its closing line."""
    text = read(HOST_CPP)
    match = re.search(r"void\s+" + re.escape(name) + r"\s*\([^)]*\)\s*override\s*", text)
    assert match, f"{name} is not overridden in TbHostRaidChat.cpp"
    start = text.index("{", match.end())
    depth = 0
    for index in range(start, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return text[start + 1:index]
    raise AssertionError(f"unbalanced body of {name}")


def function_body(name):
    """The body of the free function named `name` (defined at column 0 of the host file)."""
    text = read(HOST_CPP)
    match = re.search(r"^[A-Za-z_][^\n;{}]*\b" + re.escape(name) + r"\s*\(", text, re.MULTILINE)
    assert match, f"{name} is not defined in TbHostRaidChat.cpp"
    start = text.index("{", match.end())
    depth = 0
    for index in range(start, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return text[start + 1:index]
    raise AssertionError(f"unbalanced body of {name}")


class TestRaidChatWiring(unittest.TestCase):
    def test_pure_test_builds_and_passes(self):
        work = tempfile.mkdtemp(prefix="raidchat-")
        try:
            binary = os.path.join(work, "test_raid_chat_pure")
            build = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{ROOT}", f"-I{ROOT / 'forever/src'}",
                 str(PURE_TEST), "-o", binary],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, f"the pure test does not build:\n{build.stdout}{build.stderr}")
            run = subprocess.run([binary], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertRegex(run.stdout, r"test_raid_chat_pure: \d+ checks passed")
        finally:
            shutil.rmtree(work, ignore_errors=True)

    def test_event_keys_are_catalog_rows(self):
        pure = read(PURE_H)
        body = pure[pure.index("EventKey"):]
        body = body[:body.index("}") + 1]
        keys = re.findall(r'"(tb_rc_[a-z_]+)"', body)
        self.assertEqual(keys, ["tb_rc_bomb", "tb_rc_charmed", "tb_rc_cc", "tb_rc_cc_broke",
                                "tb_rc_boss_down", "tb_rc_wipe"])
        catalog = read(CATALOG)
        for key in keys:
            row = re.search(r'\{\s*"' + re.escape(key) + r'",\s*\{\s*"([^"]*)"', catalog)
            self.assertIsNotNone(row, f"{key} is not a row of TbTextCatalog.h")
            self.assertTrue(row.group(1), f"{key} has no enUS text")
            self.assertRegex(catalog[catalog.index(row.group(0)):catalog.index(row.group(0)) + 200],
                             r'\{\s*"' + re.escape(key) + r'",\s*\{\s*"[^"]+",\s*""',
                             f"{key} must leave every non-enUS cell empty")

    def test_config_keys_match_template(self):
        conf = read(CONF)
        host = host_text()
        for key, value, fallback in CONFIG_KEYS:
            self.assertIn(f"{key} = {value}", conf, f"{key} is missing from tortoisebots.conf.dist with {value}")
            self.assertIn(fallback, host, f"{key} is not read with its template default ({fallback})")

    def test_switch_is_off_in_template(self):
        conf = read(CONF)
        self.assertIn("TortoiseBots.RaidChat.Enable = 0", conf, "the raid chat switch must be 0 in the template")
        self.assertIn('GetBoolDefault("TortoiseBots.RaidChat.Enable", false)', host_text(),
                      "the code default of the raid chat switch must be off")

    def test_every_hook_checks_the_switch_first(self):
        for hook in ("OnUpdate", "OnSpellCast", "OnUnitDeath"):
            body = hook_body(hook)
            self.assertRegex(body, r"^\s*if \(!s_enabled\)\s*\n?\s*return;",
                             f"{hook}'s first statement must return while the switch is off")

    def test_raid_or_party_only(self):
        host = host_text()
        self.assertIn("CHAT_MSG_RAID", host)
        self.assertIn("CHAT_MSG_PARTY", host)
        self.assertIn("isRaidGroup()", host)
        for forbidden in FORBIDDEN_CHANNELS:
            self.assertNotIn(forbidden, host, f"the raid chat line must never use {forbidden}")

    def test_no_compat_and_no_database(self):
        for path in NEW_FILES:
            text = read(path)
            self.assertNotIn("compat/", text, f"{path.name} must not include a compat header")
            self.assertNotIn("Database", text, f"{path.name} must not read the database")
            self.assertNotIn("QueryResult", text, f"{path.name} must not read the database")

    def test_bomb_ids_come_from_the_shared_list(self):
        host = read(HOST_CPP)
        self.assertIn("kRaidBombSpellIds", host)
        self.assertIn("BombRunoutPolicy.h", host)
        for path in NEW_FILES + (PURE_TEST,):
            self.assertNotIn("20475", read(path), f"{path.name} must not copy a bomb spell id")

    def test_scripts_wire_under_the_slice_switch(self):
        lines = read(SCRIPTS).splitlines()
        loads = [index for index, line in enumerate(lines) if "TortoiseBots::raidchat::LoadConfig();" in line]
        self.assertEqual(len(loads), 2,
                         "LoadConfig() must run on the config load and again at world start")
        added = [index for index, line in enumerate(lines) if "TortoiseBots::raidchat::AddScripts();" in line]
        self.assertEqual(len(added), 1, "AddScripts() must be wired once")
        for index in loads + added:
            guard = ""
            for before in range(index, -1, -1):
                if lines[before].lstrip().startswith("#if"):
                    guard = lines[before]
                    break
            self.assertIn("TORTOISEBOTS_SLICE1", guard, f"line {index + 1} must sit under the slice switch")
        table = read(SCRIPTS)
        self.assertRegex(table, r'\{\s*"raidchat",', "`.tb raidchat status` is not in the command table")

    def test_cold_start_resolves_the_bomb_ids(self):
        lines = read(SCRIPTS).splitlines()
        ready = [index for index, line in enumerate(lines) if "TortoiseBots::spells::MarkStoreReady();" in line]
        self.assertEqual(len(ready), 1, "the spell store's ready marker is missing")
        world = next((index for index, line in enumerate(lines) if "void OnWorldInitialized() override" in line), None)
        self.assertIsNotNone(world, "TbScripts.cpp has no OnWorldInitialized")
        world_loads = [index for index in range(world, len(lines)) if "TortoiseBots::raidchat::LoadConfig();" in lines[index]]
        self.assertEqual(len(world_loads), 1, "the world start must read the raid chat config again")
        self.assertGreater(world_loads[0], ready[0],
                           "the world-start load must follow the spell store's ready marker, or the bomb ids miss")

    def test_map_thread_hooks_read_no_member_list(self):
        for hook in ("OnSpellCast", "OnUnitDeath"):
            body = hook_body(hook)
            for forbidden in ("GetMembers()", "EligibleGroup", "FirstBotOnMap", "AudienceMember",
                              "WipeOnMap", "sGroupMgr"):
                self.assertNotIn(forbidden, body,
                                 f"{hook} runs on a map thread and must not read the group's members or audience")
        cast = hook_body("OnSpellCast")
        self.assertIn("player->GetGroup()", cast, "the cast hook must capture the bot's own group id")
        self.assertIn("s_pendingCc.push_back", cast, "the cast hook must queue the event for the world tick")
        self.assertIn("QueueCall(", hook_body("OnUnitDeath"),
                      "the death hook must queue the event for the world tick")
        drain = function_body("DrainPending")
        self.assertIn("EligibleGroup(group, localeReceiver)", drain, "the world tick resolves the audience")
        self.assertIn("WipeOnMap(", drain, "the wipe count belongs to the world tick")
        self.assertIn("FirstBotOnMap(", drain, "the speaker is picked on the world thread")

    def test_queued_event_carries_its_group(self):
        self.assertIn("OriginOf(group, map)", hook_body("OnSpellCast"),
                      "the queued cast must record the group the bot was in when it cast")
        self.assertIn("QueueCall({ group->GetGUID()", hook_body("OnUnitDeath"),
                      "the death hook must record the group the actor was in at the event")
        drain = function_body("DrainPending")
        self.assertIn("pure::SameOrigin(cast.origin, origin)", drain,
                      "the drained cast must be checked against the group and instance it was cast in")
        self.assertIn("sGroupMgr->GetGroupByGUID(call.group)", drain,
                      "the world tick must resolve the queued group by its id, not the actor's current one")

    def test_cc_cast_stays_in_its_group_and_instance(self):
        body = hook_body("OnSpellCast")
        self.assertIn("OriginOf(group, map)", body, "the queued cast must record its map instance and group")
        self.assertIn("pure::SameOrigin(track.origin, origin)", function_body("WriteCcTracks"),
                      "the track and its announcement must both be checked against their origin")

    def test_wipe_counts_spirit_of_redemption_as_dead(self):
        wipe = function_body("WipeOnMap")
        self.assertIn("SPELL_AURA_SPIRIT_OF_REDEMPTION", wipe,
                      "a priest in Spirit of Redemption must count as lost for the wipe call")
        self.assertIn("pure::CountsDeadForWipe(", wipe)

    def test_boss_call_follows_kill_credit(self):
        death = hook_body("OnUnitDeath")
        self.assertIn("GetTapList()", death, "the boss callout must follow the core's credited tappers")
        self.assertIn("ObjectAccessor::GetPlayer(*victim, tapperGuid)", death)
        self.assertNotIn("GetCharmerOrOwnerPlayerOrPlayerItself", death,
                         "the final hit must not decide which group hears the boss call")

    def test_line_goes_only_to_the_audience(self):
        self.assertIn("player->GetGroup() == group", function_body("AudienceMember"),
                      "a member held in another active group (a battleground raid) is not in the audience")
        say = function_body("Say")
        self.assertIn("AudienceMember(group, member)", say, "the line must go only to the audience")
        self.assertIn("member->SendDirectMessage(data)", say)
        self.assertNotIn("BroadcastPacket", read(HOST_CPP),
                         "a group broadcast would reach the members who opted out")

    def test_bomb_dedup_keys_on_the_carrier(self):
        say = function_body("Say")
        self.assertIn("bot->GetGUID().GetCounter()", say, "a bomb call must carry its carrier")
        self.assertIn("s_limits, carrier)", say, "the limits must see the carrier")

    def test_player_opt_out_is_answered(self):
        cmd = read(PLAYER_CMD)
        self.assertIn('verb == "raidchat"', cmd)
        self.assertIn(".bot raidchat", cmd)
        doc = read(COMMANDS_DOC)
        self.assertIn(".bot raidchat", doc, "the `.bot raidchat` command is missing from docs/play/commands/README.md")


if __name__ == "__main__":
    unittest.main()
