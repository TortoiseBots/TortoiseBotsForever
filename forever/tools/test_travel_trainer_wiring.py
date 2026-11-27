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
        host = body.index("tbhost::travel::NamedPurposeNeeded(ai, bot, getQualifier(), activeTrainerProbe)")
        self.assertLess(host, body.index("TravelNamedPurposeCompat("))

    def test_host_reads_this_worlds_trainers(self):
        self.assertIn("UNIT_NPC_FLAG_TRAINER", HOST)
        self.assertIn("ObjectMgr::instance()->GetCreatureDefaultTrainer(", HOST)
        self.assertIn("Trainer::Type::None", HOST)
        self.assertIn("trainer->GetClassMask() & classBit", HOST)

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
        self.assertIn("RankFitsPurse(row.cost, spendable)", HOST)
        self.assertIn("!f.freeBot || f.realPlayerMaster || f.parked || !f.anyLearnable", PLAN)

    def test_chooser_trainer_branch_reads_the_host(self):
        branch = CHOOSER[CHOOSER.index('else if (travelName.find("trainer") == 0)'):]
        branch = branch[:branch.index('else if (travelName == "mount")')]
        self.assertIn("tbhost::travel::AvailableClassTrainers(bot, TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS))", branch)
        self.assertIn("tbhost::travel::LearnableClassSpells(bot)", branch)
        self.assertNotIn('"available trainers"', branch)
        self.assertNotIn('"trainable spells"', branch)

    def test_only_own_class_line_rows_count(self):
        # Live failure (Nov 27): riding and profession trainers have Trainer::Type::None and the all-classes mask on
        # ForeverCore, so only the class skill line keeps their rows out. The test is paid once, in the static table.
        lines = function(HOST, "std::set<uint32_t> const& ClassLineSpells(uint8_t classId)")
        self.assertIn("line->CategoryID != SKILL_CATEGORY_CLASS", lines)
        self.assertIn("sDB2Manager.GetSkillLineAbilitiesBySkill(line->ID)", lines)
        table = function(HOST, "ClassTable const& ClassRows(uint8_t classId)")
        self.assertIn("if (!classSpells.count(spell.SpellId) && !classSpells.count(taught))", table)
        self.assertIn("uint32_t const taught = TaughtSpell(spell.SpellId);", table)
        self.assertIn("return row.ownClassLine && row.learnableNow;", PLAN)

    def test_need_list_and_range_read_the_same_cached_list(self):
        need = HOST[HOST.index("bool NamedPurposeNeeded("):]
        self.assertIn("FoldTrainerRow(facts, ReadRow(bot, row))", need)
        for fn in ("std::vector<int32_t> AvailableClassTrainers(", "uint32_t LearnableClassSpells("):
            self.assertIn("ForEachLearnableClassSpell(bot,", function(HOST, fn))
        loop = function(HOST, "void ForEachLearnableClassSpell(")
        self.assertIn("LearnableRows(bot)", loop)
        branch = CHOOSER[CHOOSER.index('else if (travelName.find("trainer") == 0)'):]
        branch = branch[:branch.index('else if (travelName == "mount")')]
        # the search range (ClassTrainerRequestMaxDistance) is fed the same corrected count
        self.assertRegex(branch, r"ClassTrainerRequestMaxDistance\([^;]*tbhost::travel::LearnableClassSpells\(bot\)")

    def test_per_bot_list_is_cached_on_level_spells_and_skills(self):
        # Review of 1da79fe7b (medium 2): no per-ask scan of every trainer row; the per-bot list is rebuilt only when the
        # TrainerStateKey moves (as the Turtle TrainerStateSignature).
        rows = function(HOST, "std::vector<ClassRow const*> LearnableRows(Player const* bot)")
        self.assertIn("TrainerStateStale(cached,", rows)
        self.assertIn("KeyOf(bot, table)", rows)
        self.assertIn("std::lock_guard<std::mutex> guard(CacheLock());", rows)
        self.assertNotIn("GetTrainer(", rows)
        self.assertNotIn("TaughtSpell(", rows)
        key = function(HOST, "TrainerStateKey KeyOf(")
        self.assertIn("key.level = bot->GetLevel();", key)
        self.assertIn("key.knownSpells = uint32_t(bot->GetSpellMap().size());", key)
        self.assertIn("bot->GetSkillValue(skill)", key)
        self.assertIn("return !cached || !(had == now);", PLAN)

    def test_need_asks_for_an_active_trainer_in_reach(self):
        # Review of 1da79fe7b (medium 1): the Turtle need's activeTrainerProbe: an active trainer of the payable entries
        # inside the window the search uses, behind the value's 30 s probe cache, and only after the cheap checks.
        need = HOST[HOST.index("bool NamedPurposeNeeded("):]
        cheap = need.index("if (!TrainerTripWorthProbing(facts))")
        probe = need.index("facts.trainerInReach = !entries.empty() && reachProbe.Get(")
        self.assertLess(cheap, probe)
        self.assertIn("ai::ClassTrainerRequestMaxDistance(", need)
        self.assertIn("sTravelMgr.GetDestinations(info, kTrainerPurpose,", need)
        self.assertRegex(need, r"GetDestinations\([^;]*true, window\)")
        self.assertIn("trainer->IsActive(bot, info)", need)
        self.assertIn("return TrainerTripNeeded(facts);", need)
        self.assertIn("return TrainerTripWorthProbing(f) && f.trainerInReach;", PLAN)
        body = function(VALUES, "bool ShouldTravelNamedValue::Calculate()")
        self.assertIn("tbhost::travel::NamedPurposeNeeded(ai, bot, getQualifier(), activeTrainerProbe)", body)

if __name__ == "__main__":
    unittest.main()
