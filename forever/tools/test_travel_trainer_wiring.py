"""The trainer travel destination on ForeverCore (issue #302).

Free bots travel to a class trainer that teaches them something they can learn now. The decisions are written against
ForeverCore in forever/src/host/TbHostTravelPurposes.cpp, the pure trip rule in host/travel/TbTrainerTripPlan.h (run by
test_trainer_trip_plan.cpp). The native paths read it: the travel purpose map TravelMgr::LoadLocations walks
(host/travel/TbTravelCore.cpp), the travel value ShouldTravelNamedValue and the chooser's trainer branch. The old WL4
compat answers (moved by the dev refactor to host/TbTravelHelpers.cpp) are not touched: their purpose map only feeds the AH
map set, and no new compat code is written. The chooser
reads the host list because this build registers neither `available trainers` nor `trainable spells`.

Run:
  python3 -m unittest forever/tools/test_travel_trainer_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = (ROOT / "forever/src/host/TbHostTravelPurposes.cpp").read_text()
COMPAT = (ROOT / "forever/src/host/TbTravelHelpers.cpp").read_text()  # was compat/TbCompat_WL4.cpp
CORE = (ROOT / "forever/src/host/travel/TbTravelCore.cpp").read_text()
MGR = (ROOT / "ai/playerbot/TravelMgr.cpp").read_text()
VALUES = (ROOT / "ai/playerbot/strategy/values/TravelValues.cpp").read_text()
PLAN = (ROOT / "forever/src/host/travel/TbTrainerTripPlan.h").read_text()
CHOOSER = (ROOT / "ai/playerbot/strategy/actions/ChooseTravelTargetAction.cpp").read_text()


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n    }\n") if "\n    }\n" in fn else fn.index("\n}\n")]


class TravelTrainerWiring(unittest.TestCase):
    def test_the_destination_loader_reads_the_native_map_with_the_trainer(self):
        # The map the travel loader builds its destinations from (TravelMgr::LoadQuestTravelTable, "Loading all travel
        # locations.") is the native one; the trainer bit must be in it.
        load = MGR[MGR.index('sLog.outString("Loading all travel locations.");'):]
        self.assertIn("for (auto const& [entry, purpose] : tbhost::travel::PurposeMap())", load[:400])
        body = function(CORE, "EntryTravelPurposeMap const& TravelEntryPurposeMapData()")
        self.assertIn("purpose |= tbhost::travel::CreaturePurposes(info);", body)

    def test_compat_pair_is_untouched(self):
        # No new compat code (NOTICE-361): the trainer answer is native; the compat named answer still does less.
        self.assertNotIn("TbHostTravelPurposes", COMPAT)
        self.assertIn("return false;", function(COMPAT, "bool TravelNamedPurposeCompat("))

    def test_named_value_asks_the_host_first(self):
        body = function(VALUES, "bool ShouldTravelNamedValue::Calculate()")
        host = body.index("tbhost::travel::NamedPurposeNeeded(ai, bot, getQualifier())")
        self.assertLess(host, body.index("TravelNamedPurposeCompat("))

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
        self.assertIn("sRandomBotFacade.IsFreeBot(bot)", need)
        # The trip pays with the visit's money (TrainerAction::Learn), never the whole purse.
        self.assertIn("TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS)", need)
        self.assertNotIn("GetMoney()", HOST)
        self.assertIn("return TrainerTripNeeded(facts);", need)
        self.assertIn("RankFitsPurse(spell.MoneyCost, spendable)", HOST)
        self.assertIn("!f.freeBot || f.realPlayerMaster || f.parked || !f.anyLearnable", PLAN)

    def test_chooser_trainer_branch_reads_the_host(self):
        branch = CHOOSER[CHOOSER.index('else if (travelName.find("trainer") == 0)'):]
        branch = branch[:branch.index('else if (travelName == "mount")')]
        self.assertIn("tbhost::travel::AvailableClassTrainers(bot, TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS))", branch)
        self.assertIn("tbhost::travel::LearnableClassSpells(bot)", branch)
        self.assertNotIn('"available trainers"', branch)
        self.assertNotIn('"trainable spells"', branch)


if __name__ == "__main__":
    unittest.main()
