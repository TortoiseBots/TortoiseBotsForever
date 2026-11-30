"""Wiring pins for the autonomous (bot-only) battleground seeder (issue #597).

The pure decision is `BgPlanAutonomousSeed` (tools/test_autonomous_bg_seed_policy.cpp). These pins hold the host half:

  1 the seeder runs only with Bg.Autonomous on, non-zero caps and no human waiting in a queue
  2 it reads the same per-side target the human fill uses and queues through JoinBattlegroundQueue on both teams
  3 every candidate goes through BgQueueRefusalOf, so a commanded, grouped, queued, inside, run-bound or capped bot is never
    picked, and the caps are re-read after each bot queued (the pass cannot overspend Bg.MaxBots)
  4 a seeded bot is marked autonomous: its invitation does not wait for a human and its queue entry is not an orphan
  5 the human fill and the group/bound tracking reset the flag, so a reused track is never mistaken for a seed
  6 Bg.Autonomous's code fallback is the template's 0
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / "forever/src/host/bg/TbBgQueue.cpp"
POLICY = ROOT / "ai/playerbot/policy/bg/BgQueuePolicy.h"
JOIN = ROOT / "ai/playerbot/policy/bg/BgJoinLeavePolicy.h"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"


def read(path):
    return path.read_text()


class AutonomousSeederWiring(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.host = read(HOST)
        cls.policy = read(POLICY)
        cls.join = read(JOIN)
        cls.conf = read(CONF)

    def seeder(self):
        text = self.host[self.host.index("void SeedAutonomousQueues("):]
        return text[:text.index("\n// `.tb bg status`")]

    def test_seeder_gate(self):
        seeder = self.seeder()
        self.assertIn("if (!s.autonomous || !s.maxInstances || !s.maxBots)", seeder)
        self.assertIn("if (!HumanBuckets().empty())", seeder)
        update = self.host[self.host.index("bool Update(std::uint32_t diff)"):]
        update = update[:update.index("\n}")]
        self.assertIn("FillHumanQueues(now);", update)
        self.assertIn("SeedAutonomousQueues(now);", update)

    def test_both_teams_target(self):
        seeder = self.seeder()
        self.assertIn("HumanBgSideTarget(minimum, maxPerTeam)", seeder)
        self.assertIn("BgPlanAutonomousSeed(facts)", seeder)
        self.assertIn("HumanBgSideWantsBot(want - queued, queued)", seeder)
        self.assertIn("session->JoinBattlegroundQueue(queueId);", seeder)
        self.assertIn("for (std::uint32_t side = 0; side < 2; ++side)", seeder)
        self.assertIn("facts.held[0] = bucket.held[0];", seeder)
        self.assertIn("facts.held[1] = bucket.held[1];", seeder)

    def test_candidate_refusals(self):
        seeder = self.seeder()
        self.assertIn("player->GetGroup()", seeder, "a grouped bot would pull its members into a bot-only match")
        self.assertIn("BgQueueRefusalOf(qfacts) != BgRefusal::None", seeder)
        self.assertIn("SeedCaps(tracks, listId, bracket, bucket.running)", seeder,
                      "the caps are re-read after each bot queued")
        self.assertLess(seeder.index("BgQueueRefusalOf(qfacts)"), seeder.index("JoinBattlegroundQueue(queueId)"),
                        "the refusal is checked before the queue join")

    def test_seeded_track(self):
        seeder = self.seeder()
        self.assertIn("track.autonomous = true;", seeder)
        self.assertIn('track.weQueued = true;', seeder)
        self.assertIn('track.ours = true;', seeder)
        self.assertIn('LogEventImpl("queue", track, "autonomous"', seeder)

    def test_no_human_accept_and_no_orphan(self):
        self.assertIn("track.autonomous && free", self.host,
                      "a seeded free bot accepts its own bot-only match; a bot that got a master does not")
        self.assertIn("|| track.autonomous", self.host,
                      "a seeded queue entry is its bracket's demand, not an orphan")
        self.assertIn("bool botOnlySeeded = false", self.join)

    def test_flags_reset(self):
        for marker in (
                "track.weQueued = false;\n            track.ours = false;\n            track.autonomous = false;",
                "track.weQueued = true;\n                    track.ours = true;\n                    track.autonomous = false;"):
            self.assertIn(marker, self.host, "a reused track must not keep the seeder's flag")

    def test_policy_and_default(self):
        self.assertIn("if (!facts.autonomous || facts.humanWaiting || !facts.mapPlayed || !facts.minimum)", self.policy)
        self.assertIn("if (facts.held[side] + facts.available[side] < facts.minimum)", self.policy)
        self.assertIn("!facts.caps.ownBucketCounted && !facts.caps.ownBucketRunning", self.policy)
        self.assertIn('GetIntDefault("TortoiseBots.Bg.Autonomous", 0)', self.host)
        self.assertIn("TortoiseBots.Bg.Autonomous = 0", self.conf)


if __name__ == "__main__":
    unittest.main()
