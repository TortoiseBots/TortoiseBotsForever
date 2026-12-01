#!/usr/bin/env python3
"""Wiring pins for the free-bot social kit: the group and guild strategies, their invite/leave gates, the host's
master-left release and the guild tabard.

No build, no server, no core. The pure decisions compile and run here; the source text is pinned for the wiring:

  * FreeWorldKit carries `group` and `guild` in the kit order;
  * the generated context registers both strategies and the invite, management, tabard and leave rows;
  * the group kit keeps TortoiseBots's steps: invite nearby on `often`, invite guild on `random`, leave far away on
    `seldom` and `leader is afk`;
  * both invite rows read their own switch, skip nodes (bots), battlegrounds, claims, a real player master and a
    dungeon crew, and run the bot's own security check before sending the packet;
  * the nearby guild invite needs the invite rank, a guild below both size caps, a real-player target in reach, and
    refuses in a mixed guild whose bots share one rank;
  * the host removes a bot whose own master left the party, with the hire/commanded/dungeon exemptions, and the
    existing far-away leave keeps the same exemptions;
  * the guild kit buys the tabard, wears it through the equipment audit, and the host reads
    AiPlayerbot.GuildMaxBotLimit for the overfull-guild leave;
  * the settings pages name the switches as working and the config ships them.

Run:
  python3 -m unittest forever/tools/test_free_social_wiring.py
  python3 forever/tools/test_free_social_wiring.py
"""
import os
import re
import subprocess
import tempfile
import unittest

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def code_only(text):
    return re.sub(r"//[^\n]*", "", text)


KIT = code_only(read("ai/playerbot/policy/world/FreeKitPolicy.h"))
POLICY = read("ai/playerbot/policy/world/FreeSocialPolicy.h")
PURE_TEST = read("tools/test_free_social_policy.cpp")
GROUP = read("ai/playerbot/strategy/generic/GroupStrategy.cpp")
GUILD = read("ai/playerbot/strategy/generic/GuildStrategy.cpp")
INVITE = code_only(read("ai/playerbot/strategy/actions/InviteToGroupAction.cpp"))
GUILD_MANAGE = code_only(read("ai/playerbot/strategy/actions/GuildManagementActions.cpp"))
TABARD = code_only(read("ai/playerbot/strategy/actions/GuildCreateActions.cpp"))
LEAVE = code_only(read("ai/playerbot/strategy/actions/LeaveGroupAction.cpp"))
HOST = code_only(read("forever/src/host/TbHostSocial.cpp"))
BOTMGR = code_only(read("forever/src/TbBotMgr.cpp"))
HOST_JOIN = code_only(read("forever/src/host/TbHostGuildJoin.cpp"))
CONTEXT = read("forever/src/slice/SliceAiObjectContext.cpp")
GENERATOR = read("forever/tools/slice_gen_context.py")
CONF = read("forever/conf/aiplayerbot.conf.dist")
SOCIAL = read("docs/world/social.md")
SETTINGS = read("docs/server/settings/world-population.md")
FEATURES = read("docs/play/features.md")
CAPABILITIES = read("docs/developers/data/capabilities.tsv")


class PureDecisions(unittest.TestCase):
    def test_the_pure_social_rules_compile_and_pass(self):
        source = os.path.join(ROOT, "tools/test_free_social_policy.cpp")
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, "test_free_social_policy")
            build = subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-I", ROOT, source, "-o", exe],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("RESULT: PASS", run.stdout)

    def test_the_pure_test_names_every_rule_it_proves(self):
        for name in ("TestLeaveExemptions", "TestLeavesWithMaster", "TestGroupInviteSwitch",
                     "TestGroupInviteRefusals", "TestGuildInvite", "TestTabard"):
            self.assertIn(name, PURE_TEST)


class KitAndContext(unittest.TestCase):
    def test_the_free_kit_has_the_group_and_guild_strategies(self):
        match = re.search(r"static char const\* const kit\[\] = \{([^}]*)\}", KIT)
        self.assertIsNotNone(match)
        names = re.findall(r'"([^"]+)"', match.group(1))
        self.assertIn("group", names)
        self.assertIn("guild", names)
        self.assertLess(names.index("group"), names.index("travel"))

    def test_the_context_registers_every_row(self):
        for key in ('"group"', '"guild"'):
            self.assertIn("creators[%s]" % key, CONTEXT)
        for key in ('"invite nearby"', '"invite guild"', '"guild manage nearby"', '"buy tabard"',
                    '"leave far away"', '"seldom"', '"leader is afk"'):
            self.assertIn("creators[%s]" % key, CONTEXT)
        # The generator owns the regenerated registry, so both copies carry the block.
        self.assertIn("FREE_SOCIAL_KEYS", GENERATOR)
        for block in ('"group, guild"', '"invite nearby, invite guild, guild manage nearby, buy tabard, leave far away"',
                      '"seldom, leader is afk, buy tabard"'):
            self.assertIn(block, GENERATOR)

    def test_the_group_kit_keeps_its_steps(self):
        for trigger, action in (("often", "invite nearby"), ("random", "invite guild"),
                                ("seldom", "leave far away"), ("leader is afk", "leave far away")):
            self.assertRegex(GROUP, r'"%s",\s*\n\s*NextAction::array\(0, new NextAction\("%s"' %
                             (re.escape(trigger), re.escape(action)))

    def test_the_guild_kit_recruits_and_buys_the_tabard(self):
        self.assertIn('"guild manage nearby"', GUILD)
        self.assertIn('"buy tabard"', GUILD)


class InviteGates(unittest.TestCase):
    def test_the_nearby_row_reads_its_switch_and_skips_a_bot(self):
        self.assertIn("sPlayerbotAIConfig.randomBotInvitePlayer", INVITE)
        self.assertIn("sPlayerbotAIConfig.randomBotGuildNearby", INVITE)
        self.assertIn("PlayerbotAIStorage::Instance().GetAI(player)", INVITE)

    def test_the_invite_skips_leased_and_battleground_bots(self):
        for bit in ("InBattleground()", "InBattlegroundQueue()", "IsClaimedBot", "IsDungeonCrew",
                    "HasActivePlayerMaster", "GrouperType::SOLO", "GrouperType::MEMBER", "group->IsFull()"):
            self.assertIn(bit, INVITE)

    def test_the_invite_runs_the_bot_security_check(self):
        self.assertIn("CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_INVITE", INVITE)
        self.assertIn("HandlePartyInviteOpcode", INVITE)
        self.assertIn("PartyInviteClient", INVITE)

    def test_the_nearby_and_guildmate_rows_use_their_own_reach(self):
        self.assertIn("sPlayerbotAIConfig.spellDistance", INVITE)
        self.assertIn("sPlayerbotAIConfig.sightDistance", INVITE)
        self.assertIn("CandidateFits(player, sPlayerbotAIConfig.spellDistance, 2", INVITE)
        self.assertIn("CandidateFits(player, sPlayerbotAIConfig.sightDistance, 5", INVITE)


class GuildInviteGates(unittest.TestCase):
    def test_the_guild_row_needs_the_rank_and_a_size_cap(self):
        for bit in ("randomBotGuildNearby", "GR_RIGHT_INVITE", "guildMaxBotLimit", "GetMaxPreferedGuildSize",
                    "BotRankBlocksManagement", "ClaimLifecycle"):
            self.assertIn(bit, GUILD_MANAGE)

    def test_the_guild_row_invites_a_real_player_in_reach(self):
        self.assertIn("PlayerbotAIStorage::Instance().GetAI(player)", GUILD_MANAGE)
        self.assertIn("sPlayerbotAIConfig.spellDistance", GUILD_MANAGE)
        self.assertIn("InviteByName", GUILD_MANAGE)

    def test_a_claimed_bot_never_fills_its_players_guild(self):
        self.assertIn("claimedGuildBot", GUILD_MANAGE)
        self.assertIn("claimedGuildBot", POLICY)
        self.assertIn("BotRankBlocksManagement", GUILD_MANAGE)


class HostRelease(unittest.TestCase):
    def test_the_host_releases_a_bot_whose_master_left(self):
        self.assertRegex(BOTMGR, r"if \(!bot\.master\.IsEmpty\(\)\)\s*\n\s*tbhost::social::Tick\(me\);")
        for bit in ("LeavesWithMaster", "HireLifecycle::Instance().IsHired", "BotCommands::IsInCommandedGroup",
                    "BotActivity::Dungeon", "HandleLeaveGroupOpcode", "ClearBotMaster"):
            self.assertIn(bit, HOST)

    def test_the_state_goes_with_the_bot_on_both_exit_paths(self):
        self.assertIn("tbhost::social::ForgetBot(leaving);", BOTMGR)
        self.assertIn("tbhost::social::ForgetBot(guid);", BOTMGR)

    def test_the_host_service_is_slice_only(self):
        cmake = read("CMakeLists.txt")
        self.assertIn(r"TbHostSocial)\\.cpp$", cmake)

    def test_the_far_away_leave_keeps_the_exemptions(self):
        self.assertIn("FarAwayLeaveAllowed(", LEAVE)
        self.assertIn("HireLifecycle::Instance().IsHired", LEAVE)
        self.assertIn("BotCommands::IsInCommandedGroup", LEAVE)
        self.assertIn("BotActivity::Dungeon", LEAVE)


class TabardAndSize(unittest.TestCase):
    def test_the_tabard_action_buys_and_wears(self):
        self.assertIn('ai->DoSpecificAction("buy"', TABARD)
        self.assertIn("EquipUpgradesAction", TABARD)
        self.assertIn("UNIT_NPC_FLAG_TABARDDESIGNER", TABARD)
        self.assertIn("kGuildTabardItem", TABARD)
        self.assertIn("WantsGuildTabard", TABARD)

    def test_the_overfull_guild_leave_reads_the_config(self):
        self.assertIn("ShouldLeaveOversized(guild->GetMembersCount(), memberLimit)", HOST_JOIN)
        self.assertIn("memberLimit = sPlayerbotAIConfig.guildMaxBotLimit;", HOST_JOIN)
        # The non-slice build has no config object: the 1000-member constant stands in.
        self.assertIn("memberLimit = GuildMemberLimit;", HOST_JOIN)


class SettingsAndDocs(unittest.TestCase):
    def test_the_config_ships_the_invite_switches(self):
        self.assertRegex(CONF, r"(?m)^AiPlayerbot\.RandomBotInvitePlayer = 0$")
        self.assertRegex(CONF, r"(?m)^AiPlayerbot\.RandomBotGuildNearby = 1$")
        self.assertRegex(CONF, r"(?m)^AiPlayerbot\.GuildMaxBotLimit = 1000$")

    def test_the_settings_page_describes_working_switches(self):
        for bit in ("Free-bot party and guild switches", "AiPlayerbot.RandomBotInvitePlayer",
                    "AiPlayerbot.RandomBotGuildNearby", "guild tabard"):
            self.assertIn(bit, SETTINGS)
        # The old "not wired" note is gone.
        self.assertNotIn("The engine's own invite row is not part of the build", SETTINGS)

    def test_the_social_page_names_the_leave_and_invite_rules(self):
        for bit in ("Inviting a nearby player", "Inviting a guildmate", "Leaving a dead party",
                    "A master leaving", "The guild tabard", "AiPlayerbot.GuildMaxBotLimit"):
            self.assertIn(bit, SOCIAL)

    def test_the_feature_list_and_capability_table_name_the_kit(self):
        for bit in ("A free bot invites a nearby real player into its party",
                    "A player leaving the party takes his own bots with him",
                    "buys and wears the guild tabard"):
            self.assertIn(bit, FEATURES)
        self.assertIn("PARTY-SOCIAL", CAPABILITIES)


if __name__ == "__main__":
    unittest.main()
