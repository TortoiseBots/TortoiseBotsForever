"""The trainer travel destination on ForeverCore (issue #302).

Free bots travel to a class trainer that teaches them something they can learn now. The decisions are written against
ForeverCore in forever/src/host/TbHostTravelPurposes.cpp. The compat travel functions only forward to it, one line each
(Sagi's rule while the translation layer is being removed). The chooser's trainer branch reads the host list, because
this build registers neither `available trainers` nor `trainable spells` (an unregistered AI_VALUE2 read is a null cast).

Run:
  python3 -m unittest forever/tools/test_travel_trainer_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = (ROOT / "forever/src/host/TbHostTravelPurposes.cpp").read_text()
COMPAT = (ROOT / "forever/src/compat/TbCompat_WL4.cpp").read_text()
CHOOSER = (ROOT / "ai/playerbot/strategy/actions/ChooseTravelTargetAction.cpp").read_text()


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n    }\n") if "\n    }\n" in fn else fn.index("\n}\n")]


class TravelTrainerWiring(unittest.TestCase):
    def test_purpose_map_forwards_to_the_host(self):
        body = function(COMPAT, "EntryTravelPurposeMap const& TravelEntryPurposeMapData()")
        self.assertIn("purpose |= tbhost::travel::CreaturePurposes(info);", body)

    def test_named_need_is_a_forward_only(self):
        body = function(COMPAT, "bool TravelNamedPurposeCompat(")
        lines = [l.strip() for l in body.splitlines()[2:] if l.strip() not in ("", "{", "}")]
        self.assertEqual(lines, ["return tbhost::travel::NamedPurposeNeeded(ai, bot, qualifier);"])

    def test_host_reads_this_worlds_trainers(self):
        self.assertIn("UNIT_NPC_FLAG_TRAINER", HOST)
        self.assertIn("ObjectMgr::instance()->GetCreatureDefaultTrainer(", HOST)
        self.assertIn("Trainer::Type::None", HOST)
        self.assertIn("GetClassMask() & bot->GetClassMask()", HOST)

    def test_host_need_answers_trainer_class_only(self):
        need = HOST[HOST.index("bool NamedPurposeNeeded("):]
        self.assertRegex(need, r'qualifier != "trainer class"')
        self.assertIn('"no travel purpose until::" + qualifier', need)
        self.assertIn("HasRealPlayerMaster()", need)

    def test_chooser_trainer_branch_reads_the_host(self):
        branch = CHOOSER[CHOOSER.index('else if (travelName.find("trainer") == 0)'):]
        branch = branch[:branch.index('else if (travelName == "mount")')]
        self.assertIn("tbhost::travel::AvailableClassTrainers(bot)", branch)
        self.assertIn("tbhost::travel::LearnableClassSpells(bot)", branch)
        self.assertNotIn('"available trainers"', branch)
        self.assertNotIn('"trainable spells"', branch)


if __name__ == "__main__":
    unittest.main()
