#!/usr/bin/env python3
"""Wiring pins for alt-bots (TBF #299 part A).

The rules themselves are TB's runtime/AltBotPolicy.h and are exercised by tools/test_alt_bot_policy.cpp; these pins prove the
Forever host keeps the hooks and the protections where the port needs them:

  * a group removal/disband queues the alt and the world tick starts it, with the owner captured before the group changes;
  * an owned alt (never a pool bot or a hire) gets free mode and no master, and ends on `.bot logout`, `.bot add` (take back)
    or the player logging in on it;
  * the owner's logout snapshots the away baseline and honours AiPlayerbot.AltBotsLogoutWithOwner, the login prints the lines;
  * the pool-behaviour extras (auction house, guild mail and joining, capital errands, profession upkeep, world PvP, LFG fill,
    bot quest groups, raid consumables) skip a player's alt, so its gear, gold, guild and PvP flag stay the player's;
  * the talent sync skips it (TB B12) and the two config keys are the ones the generator counts as wired.

Run: python3 -m unittest forever/tools/test_alt_bots_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text()


def body(text, signature):
    i = text.index(signature)
    depth = 0
    for k in range(text.index("{", i), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


SCRIPTS = read("forever/src/TbScripts.cpp")
MGR = read("forever/src/TbBotMgr.cpp")
MGR_H = read("forever/src/TbBotMgr.h")
ALT = read("forever/src/host/TbHostAltBots.cpp")
ALT_H = read("forever/src/host/TbHostAltBots.h")
PLAYER = read("forever/src/host/player/TbPlayerCmd.cpp")
ROSTER = read("forever/src/host/TbAddonRoster.cpp")
WORLDPVP = read("forever/src/host/TbHostWorldPvp.cpp")
AH = read("forever/src/host/TbHostAhMarket.cpp")
AH_BUY = read("forever/src/host/TbHostAhMarketBuy.cpp")
GUILD_JOIN = read("forever/src/host/TbHostGuildJoin.cpp")
LFG = read("forever/src/host/TbHostLfgFill.cpp")
RAIDCONS = read("forever/src/host/TbRaidConsumables.cpp")
POOL = read("forever/src/host/pool/TbPoolScheduler.cpp")
CONF = read("forever/conf/aiplayerbot.conf.dist")
KEYS = read("docs/server/config-keys.md")


class Lifecycle(unittest.TestCase):
    def test_group_hooks_queue_and_the_tick_runs_the_service(self):
        add = body(SCRIPTS, "void OnRemoveMember(Group* group, ObjectGuid guid")
        self.assertIn("tbhost::altbots::QueueGroupLeave(guid);", add)
        disband = body(SCRIPTS, "void OnDisband(Group* group)")
        self.assertIn("tbhost::altbots::QueueGroupDisband(group);", disband)
        tick = body(SCRIPTS, "void OnBeforeMapsUpdate(uint32 diff)")
        self.assertIn("tbhost::altbots::Update();", tick)

    def test_the_owner_is_captured_at_the_group_event(self):
        queue = body(ALT, "void QueueGroupLeave(ObjectGuid guid)")
        self.assertIn("MasterOf(guid)", queue)
        # The queue stores the owner, so `.tb ungroup` clearing the master right after the hook cannot lose it.
        self.assertIn("emplace_back(guid, master)", queue)

    def test_logout_and_login_hooks(self):
        logout = body(SCRIPTS, "void OnLogout(Player* player)")
        self.assertIn("tbhost::altbots::OnBotLogout(player);", logout)
        self.assertIn("tbhost::altbots::OnOwnerLogout(player);", logout)
        login = body(SCRIPTS, "void OnLogin(Player* player")
        self.assertIn("tbhost::altbots::OnOwnerLogin(player);", login)
        takeover = body(MGR, "void BotMgr::Update(uint32 diff)")
        self.assertIn("tbhost::altbots::OnOwnerTakingOver(guid);", takeover)
        self.assertIn("tbhost::altbots::OnMasterBound(me", MGR)
        quest = body(SCRIPTS, "void OnQuestStatusChange(Player* player, uint32 questId)")
        self.assertIn("tbhost::altbots::OnQuestCompleted(player);", quest)
        self.assertIn("tbhost::altbots::OnDeath(", SCRIPTS)


class StartRules(unittest.TestCase):
    def test_an_owned_ungrouped_alt_gets_free_mode_without_a_master(self):
        start = body(ALT, "void TryStart(ObjectGuid guid, ObjectGuid queuedOwner)")
        self.assertIn("IsOwnedBot(guid)", start)
        self.assertIn("IsPoolBot(guid)", start)
        self.assertIn("HireLifecycle::Instance().IsHired(guid)", start)
        self.assertIn("CheckAltBotStart(sPlayerbotAIConfig.altBots", start)
        self.assertLess(start.index("ClearBotMaster(guid)"), start.index("SetFree(guid, true)"))

    def test_the_location_rules_are_the_shared_policy(self):
        self.assertIn("PickAltBotStartExit(DescribeLocation(bot), false)", ALT)
        self.assertIn("ShouldAltBotLeaveInstance(true, bot->IsInWorld()", ALT)
        self.assertIn("AltBotSweepDue(nowMs, S().sweepMs)", ALT)

    def test_take_back_and_player_login_end_the_session(self):
        take = body(ALT, "std::string TakeBack(Player* requester, Player* bot, bool gm)")
        self.assertIn("GroupWith(botGuid, requester->GetGUID())", take)
        self.assertIn("AltBotEnd::PlayerLogin", ALT)
        self.assertIn("AltBotEnd::TakenBack", ALT)
        add = body(PLAYER, "bool HandleAdd(")
        self.assertIn("tbhost::altbots::TakeBack(player, online, caller.gm)", add)

    def test_owner_logout_rule_and_away_lines(self):
        out = body(ALT, "void OnOwnerLogout(Player* owner)")
        self.assertIn("awayBaseline = SnapshotAway", out)
        self.assertIn("altBotsLogoutWithOwner", out)
        self.assertIn("BotMgr::Instance().Logout(", out)
        self.assertIn("FormatAltBotAwayLine(", ALT)
        self.assertIn("AltBotEnd::PlayerLogin", ALT)

    def test_player_commands(self):
        self.assertIn('if (verb == "alts")', PLAYER)
        self.assertIn("tbhost::altbots::AwayLines(", PLAYER)
        self.assertIn("tbhost::altbots::Names(caller.account)", ROSTER)
        self.assertIn("tbhost::altbots::AwayLines(caller.account)", ROSTER)


class Protections(unittest.TestCase):
    def test_pool_behaviour_skips_a_player_alt(self):
        self.assertIn("bool IsFreePoolBot(ObjectGuid characterGuid) const", MGR_H)
        update = body(MGR, "void BotMgr::Update(uint32 diff)")
        self.assertIn("bool const freePool = bot.free && !bot.owned;", update)
        for call in ("tbhost::ah_market::Tick(me, diff);",
                     "tbhost::guild_mail::TickGuildMail(me, diff);",
                     "tbhost::errands::TickCapitalErrands(me, diff);",
                     "tbhost::upkeep::TickProfessionUpkeep(me, diff,",
                     "tbhost::guildjoin::TickFreeBotGuild(me, _guildFormingEnabled);"):
            self.assertIn(call, update)
        self.assertNotIn("if (bot.free)\n            tbhost::ah_market::Tick", update)
        self.assertIn("IsFreePoolBot", WORLDPVP)
        self.assertIn("IsFreePoolBot", AH)
        self.assertIn("IsFreePoolBot", AH_BUY)
        self.assertIn("IsFreePoolBot", LFG)
        self.assertIn("IsFreePoolBot", GUILD_JOIN)

    def test_quest_groups_and_raid_consumables_treat_an_alt_as_owned(self):
        self.assertIn("if (!bot.free || !bot.master.IsEmpty() || bot.owned)", MGR)
        self.assertIn("mgr.IsOwnedBot(guid) || mgr.MasterOf(guid) != ObjectGuid::Empty", RAIDCONS)

    def test_talents_are_left_for_the_player(self):
        self.assertIn("bool TalentsKeptForOwner(Player* player)", SCRIPTS)
        self.assertIn("if (!TalentsKeptForOwner(player))", SCRIPTS)
        self.assertEqual(SCRIPTS.count("TortoiseBots::talents::Sync(player,"), 2)

    def test_each_alt_takes_a_pool_slot(self):
        self.assertIn("PoolTargetWithAlts(s.settings.targetOnline, tbhost::altbots::PoolSlotCount())", POOL)
        start = body(ALT, "void TryStart(ObjectGuid guid, ObjectGuid queuedOwner)")
        self.assertIn("DisplacePoolBot(session, bot);", start)
        self.assertLess(start.index("DisplacePoolBot(session, bot);"), start.index("S().sessions[guid.GetCounter()] = session;"))

    def test_the_displaced_pool_bot_is_chosen_and_restored(self):
        displace = body(ALT, "void DisplacePoolBot(Session& session, Player* alt)")
        self.assertIn("PickPoolBotToDisplace(candidates, urand(0, UINT32_MAX - 1))", displace)
        self.assertIn("manager.IsPoolBot(guid)", displace)
        self.assertIn("manager.Logout(", displace)
        restore = body(ALT, "void RestoreDisplacedPoolBot(Session const& session)")
        self.assertIn("manager.Login(guid, ObjectGuid::Empty, true, true)", restore)
        self.assertIn("sWorld->IsShuttingDown()", restore)
        end = body(ALT, "void End(uint32 guidLow, Player* bot, TortoiseBots::AltBotEnd why)")
        self.assertIn("RestoreDisplacedPoolBot(session);", end)

    def test_the_level_zone_move_runs_only_outside_the_band(self):
        start = body(ALT, "void TryStart(ObjectGuid guid, ObjectGuid queuedOwner)")
        self.assertIn("altlevelzone::TryMove(bot)", start)
        self.assertLess(start.index("PickAltBotStartExit(DescribeLocation(bot), false)"),
                        start.index("target == TortoiseBots::AltBotExitTarget::None"))
        self.assertLess(start.index("target == TortoiseBots::AltBotExitTarget::None"),
                        start.index("altlevelzone::TryMove(bot)"))
        self.assertNotIn("no Forever counterpart", ALT)

    def test_the_away_line_names_the_engine_activity(self):
        activity = body(ALT, "std::string AwayActivity(Player* bot)")
        self.assertIn('GetValue<ai::TravelTarget*>("travel target")', activity)
        self.assertIn("TravelDestinationPurpose::QuestGiver", activity)
        self.assertIn("ai->IsInCapitalCity()", activity)
        self.assertIn("AltBotAwayActivityWord(false, fighting, questTravel, anyTravel, inTown, resting)", activity)


class Config(unittest.TestCase):
    def test_the_two_keys_ship_and_are_wired(self):
        self.assertIn("AiPlayerbot.AltBots = 0", CONF)
        self.assertIn("AiPlayerbot.AltBotsLogoutWithOwner = 0", CONF)
        self.assertIn("| `AiPlayerbot.AltBots` | `0` | bool | yes |", KEYS)
        self.assertIn("| `AiPlayerbot.AltBotsLogoutWithOwner` | `0` | bool | yes |", KEYS)
        self.assertIn("sPlayerbotAIConfig.altBots", ALT)
        self.assertIn("sPlayerbotAIConfig.altBotsLogoutWithOwner", ALT)

    def test_the_info_window_shows_the_switch(self):
        self.assertIn("tbhost::altbots::FeatureLines()", read("forever/src/host/TbAddonInfo.cpp"))
        self.assertIn('FeatureLine("alt-bots"', ALT)


class Header(unittest.TestCase):
    def test_the_service_header_is_core_light(self):
        includes = re.findall(r'^#include "([^"]+)"', ALT_H, re.M)
        self.assertEqual(includes, ["ObjectGuid.h"])


if __name__ == "__main__":
    unittest.main()
