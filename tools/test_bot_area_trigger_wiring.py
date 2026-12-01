"""Bots fire the scripted area trigger they walk into, and a run hears that it fired.

A headless bot never sends CMSG_AREATRIGGER, so Zul'Farrak's Zum'rah event never
starts for an all-bot party. ai/playerbot/BotAreaTriggers.cpp walks the bot's map
index and calls the core's own script entry for an allowed trigger. The decision
machine (BotAreaTriggerPolicy.h) is covered by tools/test_bot_area_trigger_policy.cpp;
this test pins the wiring a standalone build cannot link: the allowlist gate in the
bot update, the script call itself, the run's armed list, and the run feedback.
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
AI = ROOT / "ai/playerbot"
BOT = (AI / "BotAreaTriggers.cpp").read_text()
UPDATE = (AI / "PlayerbotAI.cpp").read_text()
STUBS = (ROOT / "forever/src/slice/SliceLinkStubs.cpp").read_text()


class BotAreaTriggerWiringTest(unittest.TestCase):
    def test_the_bot_update_calls_the_pass_only_with_a_trigger_to_fire(self):
        self.assertIn("std::vector<uint32_t> const* runArmed = TortoiseBots::BotCommands::RunArmedAreaTriggers(bot);", UPDATE)
        self.assertIn("if (!sPlayerbotAIConfig.botAreaTriggerIds.empty() || runArmed)", UPDATE)
        self.assertIn("ai::UpdateBotAreaTriggers(bot, areaTriggerState, runArmed);", UPDATE)

    def test_a_configured_trigger_reaches_the_core_script_entry(self):
        self.assertIn("IsListedAreaTrigger(sPlayerbotAIConfig.botAreaTriggerIds, at->ID)", BOT)
        self.assertIn("IsBotAreaTriggerArmed(shape.listed, shape.id, runArmed)", BOT)
        # The core entry takes the entered flag; the bot always arrives, never leaves.
        self.assertIn("bool const ran = sScriptMgr->OnAreaTrigger(bot, at, true);", BOT)
        self.assertIn("AreaTriggerEntry const* at = sAreaTriggerStore.LookupEntry(id);", BOT)

    def test_the_index_is_built_from_the_cores_own_triggers(self):
        self.assertIn("for (AreaTriggerEntry const* at : sAreaTriggerStore)", BOT)
        self.assertIn("sObjectMgr->GetAreaTriggerScriptId(at->ID) != 0", BOT)
        self.assertIn("map && map->IsNonRaidDungeon()", BOT)
        self.assertIn("sObjectMgr->GetAreaTrigger(at->ID) != nullptr", BOT)
        self.assertIn("sObjectMgr->IsTavernAreaTrigger(at->ID)", BOT)
        self.assertIn("index[at->ContinentID].push_back(shape);", BOT)

    def test_the_player_gates_run_before_the_script(self):
        self.assertIn("NoteBotAreaTriggerHit(shape, at && bot->IsInAreaTrigger(at), x, y, z, insideNow, nearNow);", BOT)
        self.assertIn("CONDITION_SOURCE_TYPE_AREATRIGGER_CLIENT_TRIGGERED", BOT)
        self.assertIn("IsObjectMeetingNotGroupedConditions", BOT)
        self.assertIn("DecideBotAreaTriggerDispatch(coreInside, conditionsMet, instanceDone)", BOT)
        self.assertIn("!= BotAreaTriggerDispatch::Run", BOT)

    def test_one_dispatch_per_instance(self):
        self.assertIn("InstanceScript* instance = bot->GetInstanceScript();", BOT)
        self.assertIn("instance && instance->IsAreaTriggerDone(id)", BOT)
        self.assertIn("instance->MarkAreaTriggerDone(id);", BOT)

    def test_each_dispatch_is_logged_at_the_visible_level(self):
        # One line per dispatch at INFO, so the server log always shows it (detail is
        # hidden at the shipped logger level); nothing is printed per check.
        self.assertIn('sLog.outInfo("TortoiseBots: %s fires area trigger %u (map %u, instance %u).",', BOT)
        self.assertIn("bot->GetName().c_str(), id, bot->GetMapId(), bot->GetInstanceId());", BOT)
        self.assertNotIn('sLog.outDetail("TortoiseBots: %s fires area trigger', BOT)

    def test_the_script_entry_replaces_the_link_stand_in(self):
        self.assertNotIn("UpdateBotAreaTriggers", STUBS)
        self.assertNotIn("area trigger run", (AI / "UnportedFeatures.h").read_text())
        build = (ROOT / "forever/SLICE-W4.txt").read_text().splitlines()
        self.assertIn("ai/playerbot/BotAreaTriggers.cpp", build)

    def test_a_run_armed_trigger_is_disarmed_only_when_its_script_ran(self):
        self.assertIn("bool const armedByRun = std::find(armedIds.begin(), armedIds.end(), id) != armedIds.end();", BOT)
        self.assertIn("if (ran)\n                TortoiseBots::BotCommands::NoteRunAreaTriggerFired(bot, id);", BOT)
        self.assertIn("else\n                state.Refused(id);", BOT)
        host = (ROOT / "forever/src/host/TbHostOwnership.cpp").read_text()
        self.assertIn("void NoteRunAreaTriggerFired(Player* bot, uint32_t id)", host)
        self.assertIn("run::BotRunNoteTriggerFired(bot, id);", host)
        run = (ROOT / "forever/src/host/run/TbRun.cpp").read_text()
        self.assertIn("void BotRunNoteTriggerFired(Player* bot, uint32_t id)", run)
        self.assertIn("DungeonRun::NoteTriggerFired(rec->run, id);", run)
