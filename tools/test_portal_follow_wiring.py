"""The mage-portal follow is wired: the episode drives the pure rules and the portal read/use path.

A bot whose real-player master steps through a party mage's portal walks to the portal and uses
it, the caster goes last, and a portal that closes first asks for the summon. The rules live in
ai/playerbot/PortalFollowPolicy.h and are tested in tools/test_portal_follow_policy.cpp; this
test pins the call sites, so the empty body cannot come back and the scan cannot stop using a
rule.

Run:
  python3 tools/test_portal_follow_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
PLAYERBOT_AI = (ROOT / "ai/playerbot/PlayerbotAI.cpp").read_text()
UNPORTED_HELPERS = (ROOT / "forever/src/host/TbUnported.h").read_text()
UNPORTED_FEATURES = (ROOT / "ai/playerbot/UnportedFeatures.h").read_text()
UNPORTED_DOC = (ROOT / "forever/docs/UNPORTED.md").read_text()

SIGNATURE = "void PlayerbotAI::UpdatePortalFollow(Player* master, Group* group)"


def block(text, name, opener="{"):
    """The body of the first definition of `name`, matched by braces."""
    start = text.index(name)
    open_at = text.index(opener, start)
    depth = 0
    for i in range(open_at, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[open_at:i + 1]
    raise AssertionError("unbalanced body of " + name)


class PortalFollowWiringTest(unittest.TestCase):
    def setUp(self):
        self.fn = block(PLAYERBOT_AI, SIGNATURE)

    def test_the_episode_uses_the_pure_rules(self):
        for rule in (
            "PortalFollowEligible(",
            "PortalFollowMasterGone(",
            "PortalFollowAtMaster(",
            "PortalFollowMageWaits(",
            "PortalFollowWindowExpired(",
            "PortalFollowReached(",
            "PortalFollowMayUse(",
            "kPortalFollowScanIntervalMs",
            "kPortalFollowMoveIntervalMs",
        ):
            with self.subTest(rule=rule):
                self.assertIn("ai::" + rule, self.fn)

    def test_the_scan_reads_only_a_party_portal(self):
        self.assertIn("Cell::VisitGridObjects(", self.fn)
        self.assertIn("PartyPortalSpellOfObjectCompat(", self.fn)
        self.assertIn("GameObjectNoInteractCompat(", self.fn)
        self.assertIn("candidate->GetGoState() != GO_STATE_READY", self.fn)
        self.assertIn("candidate->getLootState() == GO_ACTIVATED", self.fn)
        # Owner is the bot or a group member, and the nearest eligible object wins.
        self.assertIn("ownerInGroup(candidate)", self.fn)
        self.assertIn("owner == bot->GetGUID()", self.fn)
        self.assertIn("group->IsMember(owner)", self.fn)
        self.assertIn("distance < bestDistance", self.fn)

    def test_the_walk_and_the_use_are_the_checked_ones(self):
        self.assertIn("MovementAction::LaunchLandWalk(", self.fn)
        self.assertIn("GameObjectCanInteractCompat(bot, portal)", self.fn)
        self.assertIn("UsePortalObjectCompat(bot, portal)", self.fn)
        self.assertIn("m_portalFollowUsedMs = nowMs;", self.fn)
        self.assertIn("m_portalFollowMoveMs = nowMs;", self.fn)

    def test_the_caster_goes_last(self):
        self.assertIn("bot->GetClass() == CLASS_MAGE", self.fn)
        self.assertIn("portal->GetOwnerGUID() == bot->GetGUID()", self.fn)
        self.assertIn("LiveGroupMembers(group)", self.fn)
        # The delay starts when the last follower settled with the master, not when the episode started.
        self.assertIn("m_portalFollowMageClearMs = nowMs;", self.fn)
        self.assertIn("ai::PortalFollowMageWaits(othersPending, settledMs)", self.fn)

    def test_a_miss_asks_for_the_summon(self):
        self.assertIn("RequestSummon(master, bot)", self.fn)
        self.assertIn("summonAfterMiss(\"after missing the mage portal\")", self.fn)
        self.assertIn("summonAfterMiss(\"after the mage portal closed\")", self.fn)
        # The service's refusal text goes to the log, so a miss says why.
        self.assertIn("outcome.text.empty() ? outcome.code.c_str() : outcome.text.c_str()", self.fn)
        self.assertIn("PortalFollowWindowExpired(elapsed)", self.fn)
        self.assertIn("m_portalFollowGuid.Clear();", self.fn)

    def test_a_finished_episode_is_quiet(self):
        # Back with the master, or no longer following, ends the episode without a summon request.
        self.assertIn("if (!leading || atMaster || windowExpired)", self.fn)
        self.assertIn("if (leading && windowExpired)", self.fn)

    def test_the_stub_body_is_gone(self):
        self.assertNotIn("nothing to follow", self.fn)
        self.assertNotIn("game-object use path is not ported", PLAYERBOT_AI)
        self.assertGreater(len(self.fn), 3000, "the episode body is the stub again")

    def test_the_compat_helpers_are_real(self):
        for name in (
            "inline bool PortalSpellOfGameObjectCompat(",
            "inline bool UsePortalObjectCompat(",
            "inline bool PartyPortalSpellOfObjectCompat(",
            "inline bool GameObjectNoInteractCompat(",
            "inline bool GameObjectCanInteractCompat(",
            "inline void SendGameObjectUseCompat(",
        ):
            with self.subTest(helper=name):
                body = block(UNPORTED_HELPERS, name)
                self.assertNotIn("tbcompat::Unported", body)
        self.assertIn("sObjectMgr->GetGameObjectTemplate(entry)", block(
            UNPORTED_HELPERS, "inline bool PortalSpellOfGameObjectCompat("))
        self.assertIn("HasEffect(SPELL_EFFECT_TELEPORT_UNITS)", block(
            UNPORTED_HELPERS, "inline bool PartyPortalSpellOfObjectCompat("))
        self.assertIn("GetGameObjectIfCanInteractWith(go->GetGUID())", block(
            UNPORTED_HELPERS, "inline bool GameObjectCanInteractCompat("))
        self.assertIn("tbhost::UseGameObject(bot, object)", block(
            UNPORTED_HELPERS, "inline bool UsePortalObjectCompat("))

    def test_the_unported_list_no_longer_claims_portals(self):
        row = "X(GameObjectUse, \"game object use\","
        start = UNPORTED_FEATURES.index(row)
        feature_row = UNPORTED_FEATURES[start:UNPORTED_FEATURES.index("\n", start)]
        self.assertNotIn("party portal", feature_row)
        self.assertIn("party-portal follow", feature_row)
        doc_row = next(line for line in UNPORTED_DOC.splitlines()
                       if line.startswith("| game object use |"))
        self.assertNotIn("party portal", doc_row)


if __name__ == "__main__":
    unittest.main()
