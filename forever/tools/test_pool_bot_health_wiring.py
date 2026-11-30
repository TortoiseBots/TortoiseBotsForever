"""Wiring pins for pool bot health: the experience-stall watchdog and the unseeded-gear backstop.

The pure rules are runtime/PoolBotHealthPolicy.h (tools/test_pool_bot_health_policy.cpp); these pins prove the live
halves call them and stay attached:
  * the scheduler's pass calls WatchStalls and SeedBackstop before its plan;
  * the watchdog reads AiPlayerbot.RandomBotStallRelogMinutes, keeps the level/experience clock, exempts battlegrounds,
    bound bots, a player's guild bot and unfinished guild orders, and logs out through the pool's own path;
  * the backstop reads AiPlayerbot.Min/MaxRandomBotRandomizeTime, calls poolspawn::BackstopSeedGear, and that function
    keeps the fresh-bot gate (zero played time, no "seeded" mark, not claimed) and marks the bot;
  * the per-bot value store defines the RandomBotFacade answers the compiled consumers use, and the slice stand-ins are
    gone;
  * the settings files describe the keys as live and ship them.

Run:
  python3 -m unittest forever/tools/test_pool_bot_health_wiring.py
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCHEDULER = (ROOT / "forever/src/host/pool/TbPoolScheduler.cpp").read_text()
SPAWN = (ROOT / "forever/src/host/pool/TbPoolSpawn.cpp").read_text()
VALUES = (ROOT / "forever/src/host/pool/TbPoolValues.cpp").read_text()
STUBS = (ROOT / "forever/src/slice/SliceLinkStubs.cpp").read_text()
POLICY = (ROOT / "runtime/PoolBotHealthPolicy.h").read_text()
CONF = (ROOT / "forever/conf/aiplayerbot.conf.dist").read_text()
KEYS = (ROOT / "docs/server/config-keys.md").read_text()
POPULATION = (ROOT / "docs/server/settings/world-population.md").read_text()
BOT_POOL = (ROOT / "docs/server/bot-pool.md").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class PoolBotHealthWiring(unittest.TestCase):
    def test_pass_calls_both_sweeps(self):
        pass_body = body(SCHEDULER, "bool Pass(State& s)", "\n} // namespace")
        self.assertIn("WatchStalls(s, now, elapsedMs);", pass_body)
        self.assertIn("SeedBackstop(s, now);", pass_body)
        self.assertLess(pass_body.index("WatchStalls(s, now, elapsedMs);"), pass_body.index("world::PlanPoolPass(in)"))
        self.assertLess(pass_body.index("SeedBackstop(s, now);"), pass_body.index("world::PlanPoolPass(in)"))

    def test_watchdog_rules_are_live(self):
        fn = body(SCHEDULER, "void WatchStalls(State& s", "\n// The unseeded-gear backstop")
        for needle in (
            "sPlayerbotAIConfig.randomBotStallRelogMinutes",
            "PoolStallWatchStep(track.stallWatch, player->GetLevel(), player->GetXP(), elapsedMs, busy)",
            "PoolStallRelogDue(track.stallWatch, minutes)",
            "player->InBattleground()",
            "tbhost::guild_orders::HasOpenOrder(",
            "BotMgr::Instance().IsFreeBot(id)",
            'BotMgr::Instance().Logout(id, "pool stall")',
            "bot.phase = world::PoolPhase::Leaving;",
            "s.logouts.push_back(now);",
        ):
            self.assertIn(needle, fn)
        # Bound, claimed and walking bots never enter the clock, and a dead bot keeps its corpse run.
        for needle in ("bot.bound", "bot.guild", "bot.departingSinceMs"):
            self.assertIn(needle, fn)
        self.assertIn("kPoolStallLevelCap == 60", (ROOT / "tools/test_pool_bot_health_policy.cpp").read_text())

    def test_backstop_rules_are_live(self):
        fn = body(SCHEDULER, "void SeedBackstop(State& s", "\n// The registry's ready rows")
        self.assertIn("poolspawn::BackstopSeedGear(player)", fn)
        self.assertIn("track.seedBackstopDueMs = now + interval", fn)
        interval = body(SCHEDULER, "std::int64_t SeedBackstopIntervalMs()", "\n// The no-experience stall watchdog")
        self.assertIn("sPlayerbotAIConfig.minRandomBotRandomizeTime", interval)
        self.assertIn("sPlayerbotAIConfig.maxRandomBotRandomizeTime", interval)

        seed = body(SPAWN, "bool BackstopSeedGear(Player* bot)", "\nvoid Forget(")
        for needle in (
            "BotMgr::Instance().IsPoolBot(bot->GetGUID())",
            "SpawnSeedReady(level)",
            "NeedsInitialGearSeeding(bot->GetTotalPlayedTime(), sRandomBotFacade.GetValue(static_cast<uint32>(key), \"seeded\"))",
            "ClaimLifecycle::Instance().IsClaimed(static_cast<uint32>(key))",
            "gear::SeedGearForTarget(bot, level)",
            'sRandomBotFacade.SetValue(static_cast<uint32>(key), "seeded", 1);',
        ):
            self.assertIn(needle, seed)
        # The login seed leaves the same mark, so the backstop cannot overwrite a kit it already gave.
        login = body(SPAWN, "void SeedSpawnKit(Player* bot)", "\nbool BackstopSeedGear(")
        self.assertIn('sRandomBotFacade.SetValue(static_cast<uint32>(key), "seeded", 1);', login)
        # A fresh bot's starter outfit is throwaway on both paths.
        self.assertEqual(seed.count("ThrowawayGearScope throwawayGear(bot, true);"), 1)

    def test_value_store_is_real_and_the_stubs_are_gone(self):
        for signature in (
            "bool RandomBotFacade::IsPinnedBot(uint32 guidLow)",
            "uint32 RandomBotFacade::GetValue(uint32 guid, std::string type)",
            "uint32 RandomBotFacade::GetValue(Player* bot, std::string type)",
            "int32 RandomBotFacade::GetValueValidTime(uint32 guid, std::string event)",
            "std::string RandomBotFacade::GetData(uint32 guid, std::string type)",
            "void RandomBotFacade::SetValue(uint32 guid, std::string type, uint32 value, std::string data, int32 validIn)",
            "void RandomBotFacade::SetValue(Player* bot, std::string type, uint32 value, std::string data, int32 validIn)",
            "double RandomBotFacade::GetBuyMultiplier(Player* bot)",
            "double RandomBotFacade::GetSellMultiplier(Player* bot)",
            "uint32 RandomBotFacade::GetTradeDiscount(Player* bot, Player* master)",
            "void RandomBotFacade::SetTradeDiscount(Player* bot, Player* master, uint32 value)",
            "void RandomBotFacade::AddTradeDiscount(Player* bot, Player* master, int32 value)",
        ):
            self.assertIn(signature, VALUES)
        # The store answers the expiry and multi-tick consumers, and leaves no "not there" counter behind.
        self.assertIn("std::time(nullptr) + validIn", VALUES)
        self.assertIn("sPlayerbotAIConfig.maxRandomBotsPriceChangeInterval", VALUES)
        self.assertNotIn("NotePool()", VALUES)
        # No second definition may stay in the slice stand-ins or the host answers.
        for gone in ("RandomBotFacade::GetBuyMultiplier", "RandomBotFacade::AddTradeDiscount",
                     "RandomBotFacade::GetData", "RandomBotFacade::IsPinnedBot",
                     "RandomBotFacade::SetValue", "RandomBotFacade::GetValueValidTime"):
            self.assertNotIn(gone, STUBS)
        self.assertNotIn("RandomBotFacade::GetValue", (ROOT / "forever/src/host/TbHostBotManager.cpp").read_text())

    def test_policy_truth_table(self):
        self.assertIn("return playedTimeSeconds == 0 && seededMark == 0;", POLICY)
        self.assertIn("kPoolStallLevelCap = 60", POLICY)
        test = (ROOT / "tools/test_pool_bot_health_policy.cpp").read_text()
        for needle in ("NeedsInitialGearSeeding(0, 0)", "PoolStallRelogDue(stalled, 45)", "PoolStallWatchStep("):
            self.assertIn(needle, test)

    def test_settings_ship_and_describe_the_behaviour(self):
        for key in ("AiPlayerbot.RandomBotStallRelogMinutes", "AiPlayerbot.MinRandomBotRandomizeTime",
                    "AiPlayerbot.MaxRandomBotRandomizeTime"):
            self.assertIn(key, CONF)
            self.assertIn("| `%s` |" % key, KEYS)
        self.assertNotIn("There is no unseeded-gear backstop sweep.", POPULATION)
        self.assertNotIn("There is no experience-stall relog.", POPULATION)
        self.assertIn("### Pool health", BOT_POOL)
        self.assertIn("reset with the world process", POPULATION)

    def test_pure_test_compiles_and_passes(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        exe = pathlib.Path(tempfile.mkdtemp()) / "test_pool_bot_health_policy"
        build = subprocess.run(
            [gxx, "-std=c++17", "-Wall", "-Wextra", "-I", str(ROOT),
             str(ROOT / "tools/test_pool_bot_health_policy.cpp"), "-o", str(exe)],
            capture_output=True, text=True, timeout=300)
        self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("PASS:", run.stdout)


if __name__ == "__main__":
    unittest.main()
