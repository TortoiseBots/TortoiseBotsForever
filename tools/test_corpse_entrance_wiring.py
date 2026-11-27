"""The corpse run's door (Scarlet Monastery r20-19z39 slot 7, CorpseEntrancePolicy.h).

The ghosts of a Library wipe walked to the door nearest the GHOST (the
Graveyard wing's) and were raised in a wing with no way back. The pure rule
(the destination nearest the corpse wins) is tested in
tools/test_corpse_entrance_policy.cpp, now its only coverage: the module no
longer picks the door.

BEHAVIOUR GONE, PR #364 (commit b60b3321d): the native refactor dropped the
corpse-run teleport and the cross-map walk as Turtle legs and reduced
ai::PickRepopEntrance to the no-answer stub the core's repop hook takes, so the
core keeps GetMapEntranceTrigger. FindEntranceTriggerByRules and
FindInstanceEntranceTrigger went with it. The four pins that proved the pick are
kept, skipped, naming where the behaviour went; test_the_repop_pick_answers_no_door
pins what answers today.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
ACTION = (ROOT / "ai/playerbot/strategy/actions/ReviveFromCorpseAction.cpp").read_text()
COMPAT_F = (ROOT / "forever/src/host/TbPoolHelpers.h").read_text()
GONE = "PR #364 (commit b60b3321d) dropped the entrance pick with the corpse-run teleport legs"


def body(text, start, end):
    i = text.index(start)
    j = text.index(end, i + len(start))
    return text[i:j]


class CorpseEntranceWiringTest(unittest.TestCase):
    def test_the_policy_header_is_included(self):
        self.assertIn('#include "playerbot/CorpseEntrancePolicy.h"', ACTION)

    def test_the_repop_pick_answers_no_door(self):
        # The core's repop hook takes no answer from the module, so the core picks the entrance itself.
        repop = body(ACTION, "uint32 ai::PickRepopEntrance(", "\n}\n")
        self.assertIn("return 0;", repop)
        self.assertNotIn("PickCorpseEntrance(", ACTION)

    @unittest.skip(GONE)
    def test_the_pick_is_by_the_corpse(self):
        find = body(ACTION, "static bool FindEntranceTriggerByRules(", "uint32 ai::PickRepopEntrance(")
        self.assertIn("PickCorpseEntrance(candidates, corpsePos.getX(), corpsePos.getY(), corpsePos.getZ(), rules)",
                      find)
        # The candidates carry the trigger's destination, the ghost's distance to the trigger only on its own map. The fields are read
        # through the compat helper.
        for field in ("c.destX = destX;", "c.destY = destY;", "c.destZ = destZ;"):
            self.assertIn(field, find)
        self.assertIn("AreaTeleportPosCompat(at, destX, destY, destZ);", find)
        self.assertIn("x = at ? at->Loc.GetPositionX() : 0.0f;", COMPAT_F)
        self.assertRegex(find, r"c\.ghostSqYd = onGhostMap \? botPos\.sqDistance2d\(")
        self.assertIn("bool const onGhostMap = atMap == rules.ghostMap;", find)
        # No nearest-to-the-ghost pick of its own any more.
        self.assertNotIn("bestDist", find)

    @unittest.skip(GONE)
    def test_only_doors_into_the_corpse_map_and_the_rules(self):
        find = body(ACTION, "static bool FindEntranceTriggerByRules(", "uint32 ai::PickRepopEntrance(")
        self.assertIn("if (destMap != corpseMapId)", find)
        self.assertIn("destMap = AreaTeleportMapIdCompat(at);", find)
        self.assertIn("return at ? at->Loc.GetMapId() : 0;", COMPAT_F)
        self.assertIn("c.sourceMap = atMap;", find)
        self.assertIn("MapEntry const* sourceMap = MapEntryCompat(atMap);", find)
        self.assertIn("c.sourceInstanceable = !sourceMap || sourceMap->Instanceable();", find)
        self.assertIn("rules.destMap = corpseMapId;", find)
        self.assertIn("rules.ghostMap = botMapId;", find)
        self.assertIn("rules.timeout = timeout;", find)
        self.assertIn("rules.entranceMap = MapGhostEntranceMapCompat(corpseMapId);", find)
        self.assertIn("return entry && entry->CorpseMapID >= 0 ? uint32(entry->CorpseMapID) : 0;", COMPAT_F)
        # No filter of its own that could let a door past the policy's rules.
        self.assertNotIn("anyMap", find)

    @unittest.skip(GONE)
    def test_the_walk_uses_the_ghost_map_doors(self):
        corpse = body(ACTION, "bool FindCorpseAction::Execute(", "bool FindCorpseAction::isUseful()")
        self.assertIn(
            "FindInstanceEntranceTrigger(corpsePos.GetMapId(), botPos.GetMapId(), botPos, corpsePos, false, "
            "entranceTrigger, entranceTeleport)", corpse)

    @unittest.skip(GONE)
    def test_the_timeout_uses_its_rules_and_falls_back(self):
        corpse = body(ACTION, "bool FindCorpseAction::Execute(", "bool FindCorpseAction::isUseful()")
        # The timeout is a teleport, so W1's ForeverCore side cuts it.
        self.assertIn("inline bool CorpseRunTeleportsEnabledCompat()\n{\n    return false;\n}", COMPAT_F)
        timeout = body(corpse, "if (CorpseRunTeleportsEnabledCompat() && corpseInDungeon && deadTime >= 5 * MINUTE)",
                       "if (botPos.GetMapId() != corpsePos.GetMapId())")
        pick = timeout.index("FindInstanceEntranceTrigger(dungeonMapId, botPos.GetMapId(), botPos, corpsePos, true,")
        fallback = timeout.index("entranceTeleport = sObjectMgr.GetMapEntranceTrigger(dungeonMapId);")
        self.assertLess(pick, fallback)
        self.assertRegex(timeout, r"if \(!FindInstanceEntranceTrigger\([^;]*\)\)\s*entranceTeleport = sObjectMgr\.GetMapEntranceTrigger")
        # The teleport goes to the picked destination, orientation included.
        self.assertIn("bot->TeleportTo(AreaTeleportMapIdCompat(entranceTeleport)", timeout)
        self.assertIn("AreaTeleportOrientationCompat(entranceTeleport));", timeout)
        self.assertIn("return at ? at->Loc.GetOrientation() : 0.0f;", COMPAT_F)
        self.assertEqual(len(re.findall(r"sObjectMgr\.GetMapEntranceTrigger\(", ACTION)), 1)


if __name__ == "__main__":
    unittest.main()
