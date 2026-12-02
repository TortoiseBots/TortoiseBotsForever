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
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = (ROOT / "forever/src/host/TbHostTravelPurposes.cpp").read_text()
COMPAT = (ROOT / "forever/src/host/TbTravelHelpers.cpp").read_text()  # was compat/TbCompat_WL4.cpp
CORE = (ROOT / "forever/src/host/travel/TbTravelCore.cpp").read_text()
MGR = (ROOT / "ai/playerbot/TravelMgr.cpp").read_text()
VALUES = (ROOT / "ai/playerbot/strategy/values/TravelValues.cpp").read_text()
PLAN = (ROOT / "forever/src/host/travel/TbTrainerTripPlan.h").read_text()
CHOOSER = (ROOT / "ai/playerbot/strategy/actions/ChooseTravelTargetAction.cpp").read_text()


def function(text, signature):
    # The body ends at the first closing brace at the class-member or file level, whichever comes first (searching the
    # whole rest of the file for the member-level one cut a free function at an unrelated later block).
    fn = text[text.index(signature):]
    ends = [fn.index(mark) for mark in ("\n    }\n", "\n}\n") if mark in fn]
    return fn[:min(ends)]


class TravelTrainerWiring(unittest.TestCase):
    def test_the_destination_loader_reads_the_native_map_with_the_trainer(self):
        # The map the travel loader builds its destinations from (TravelMgr::LoadQuestTravelTable, "Loading all travel
        # locations.") is the native one; the trainer bit must be in it.
        load = MGR[MGR.index('sLog.outString("Loading all travel locations.");'):]
        self.assertIn("for (auto const& [entry, purpose] : tbhost::travel::PurposeMap())", load[:400])
        body = function(CORE, "EntryTravelPurposeMap const& TravelEntryPurposeMapData()")
        self.assertIn("travel_errand::CreaturePurposeFlags(", body)
        self.assertIn("tbhost::travel::CreaturePurposes(info) != 0", body)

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

    def test_host_need_answers_the_named_trainer_trips(self):
        need = HOST[HOST.index("bool NamedPurposeNeeded("):]
        for named in ('qualifier != "trainer class"', '"trainer mount"', '"trainer trade"', '"trainer pet"'):
            self.assertIn(named, need)
        self.assertIn('"no travel purpose until::" + qualifier', need)
        self.assertIn("HasRealPlayerMaster()", need)
        self.assertIn("sRandomBotFacade.IsFreeBot(bot)", need)
        # The class trip pays with the visit's money (TrainerAction::Learn), never the whole purse.
        self.assertIn("TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS)", need)
        self.assertIn("TrainerTripSpendable(ai, trainerType)", need)
        self.assertNotIn("GetMoney()", HOST)
        self.assertIn("return TrainerTripNeeded(facts);", need)
        self.assertIn("AvailableTrainerEntries(bot, trainerType,", need)
        self.assertIn("AnyActiveTrainerInReach(bot, entries, TrainerTripWindow(bot, ai, trainerType), reachProbe)", need)
        self.assertIn("RankFitsPurse(ReadRow(bot, row).cost, spendable)", HOST)
        self.assertIn("!f.freeBot || f.realPlayerMaster || f.parked || !f.anyLearnable", PLAN)

    def test_chooser_trainer_branch_reads_the_host(self):
        branch = CHOOSER[CHOOSER.index('else if (travelName.find("trainer") == 0)'):]
        branch = branch[:branch.index('else if (travelName == "mount")')]
        self.assertIn("tbhost::travel::AvailableClassTrainers(bot, TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS))", branch)
        self.assertIn("tbhost::travel::AvailableTrainerEntries(bot, type, tbhost::travel::TrainerTripSpendable(ai, type))", branch)
        self.assertIn("tbhost::travel::LearnableClassSpells(bot)", branch)
        self.assertIn("(uint32)TravelDestinationPurpose::Trainer", branch)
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
        self.assertIn("TrainerSpellKnowledge(table.relevantSpells,", key)
        self.assertIn("bot->HasSpell(id)", key)
        self.assertNotIn("GetSpellMap().size()", key)
        self.assertIn("bot->GetSkillValue(skill)", key)
        self.assertIn("return !cached || !(had == now);", PLAN)

    def test_discount_is_native_and_used_by_both_affordability_checks(self):
        row = function(HOST, "TrainerRowFacts ReadRow(")
        self.assertIn("TrainerTripPrice(spell.cost,", row)
        self.assertIn("bot->GetReputationPriceDiscount(sFactionTemplateStore.LookupEntry(spell.faction))", row)
        self.assertIn("row.faction = tmpl->faction;", HOST)
        self.assertIn("RankFitsPurse(ReadRow(bot, row).cost, spendable)", HOST)
        self.assertIn("FoldTrainerRow(facts, ReadRow(bot, row))", HOST)
        self.assertIn("relevant.insert(row.spellId)", HOST)
        self.assertIn("relevant.insert(row.taught)", HOST)
        self.assertIn("relevant.insert(row.reqAbility[i])", HOST)

    def test_probe_and_pick_share_the_remaining_point_gates(self):
        need = HOST[HOST.index("bool NamedPurposeNeeded("):]
        # PR #723 review: the probe reads route verdicts from the cache only and hands cold ones to the chooser.
        self.assertIn("return TrainerReachProbe(ordered,", need)
        self.assertIn("ClassTrainerPointRejection(ai, bot, std::get<0>(*point), std::get<1>(*point), true)", need)
        self.assertIn("reason == kTrainerRouteCold ? TrainerPointVerdict::Cold : TrainerPointVerdict::Reject", need)
        self.assertNotIn("SharedRouteIsSurvivable", need)
        self.assertIn("constexpr int kTrainerProbeGateBudget = 4;", PLAN)
        self.assertIn("inline constexpr char kTrainerRouteCold[]", PLAN)
        self.assertIn("std::floor(float(listPrice) * discount)", PLAN)
        pick = CHOOSER[CHOOSER.index("ai::TravelPickOutcome ChooseTravelTargetAction::SetBestTargetSliced("):]
        self.assertIn("tbhost::travel::ClassTrainerPointRejection(ai, bot, destination, position)", pick)
        self.assertIn("destination->GetPurpose() == TravelDestinationPurpose::Trainer", pick)
        gate = CHOOSER[CHOOSER.index("char const* tbhost::travel::ClassTrainerPointRejection("):]
        gate = gate[:gate.index("\n}\n")]
        cache_only = gate[gate.index("if (routeCacheOnly)"):gate.index("else if (!SharedRouteIsSurvivable(")]
        self.assertIn("ai::SharedRouteVerdictCached(bot, position, blocker)", cache_only)
        self.assertIn("return kTrainerRouteCold;", cache_only)
        self.assertNotIn("SharedRouteIsSurvivable", cache_only)
        peek = CHOOSER[CHOOSER.index("int ai::SharedRouteVerdictCached("):]
        peek = peek[:peek.index("\n}\n")]
        self.assertNotIn("RouteIsSurvivableUncached", peek)  # a peek never searches
        self.assertIn("CachedRouteVerdict(", peek)
        for required in ("IsErrandParked", "IsEnemyHomeZoneFor", "IsGuardedHostileTownFor",
                         "IsIsolatedCustomZone", "GetAreaLevel", "SharedRouteIsSurvivable", "DestinationPointOnMesh"):
            self.assertIn(required, gate)
        # A point without a position keeps skipping the gates, as the chooser did before the shared helper.
        self.assertIn("if (!position)\n        return nullptr;", gate)
        self.assertIn('"Skipping " + destination->GetTitle() + " - trainer gate " + reason', pick)

    def test_trip_price_and_spell_state_regressions(self):
        with tempfile.TemporaryDirectory() as tmp:
            binary = pathlib.Path(tmp) / "trainer-trip"
            subprocess.run(["g++", "-std=c++17", "-I.", "-Iforever/src",
                            "forever/tools/test_trainer_trip_plan.cpp", "-o", str(binary)], cwd=ROOT, check=True,
                           capture_output=True, text=True)
            subprocess.run([str(binary)], check=True, capture_output=True, text=True)

    def test_need_asks_for_an_active_trainer_in_reach(self):
        # Review of 1da79fe7b (medium 1): the Turtle need's activeTrainerProbe: an active trainer of the payable entries
        # inside the window the search uses, behind the value's 30 s probe cache, and only after the cheap checks.
        need = HOST[HOST.index("bool NamedPurposeNeeded("):]
        cheap = need.index("if (!TrainerTripWorthProbing(facts))")
        probe = need.index("facts.trainerInReach = !entries.empty() && reachProbe.Get(")
        self.assertLess(cheap, probe)
        self.assertIn("ai::ClassTrainerRequestMaxDistance(", need)
        self.assertIn("trainer->IsActive(bot, info)", need)
        self.assertIn("return TrainerTripNeeded(facts);", need)
        self.assertIn("return TrainerTripWorthProbing(f) && f.trainerInReach;", PLAN)
        body = function(VALUES, "bool ShouldTravelNamedValue::Calculate()")
        self.assertIn("tbhost::travel::NamedPurposeNeeded(ai, bot, getQualifier(), activeTrainerProbe)", body)

    def test_need_and_chooser_run_the_same_trainer_search(self):
        # Review of 52f8f6b34 (high): the probe used GetDestinations(onlyPossible=true) (IsPossible: area <= level + 5)
        # while the chooser's GetPartitions applies IsLocationLevelValid (area <= level for a trainer). Both must now
        # call the one ClassTrainerSearch, and it must be the chooser's GetPartitions with onlyPossible=false.
        need = HOST[HOST.index("bool NamedPurposeNeeded("):]
        probe = need[need.index("reachProbe.Get("):need.index("return TrainerTripNeeded(facts);")]
        self.assertIn("ClassTrainerSearch(ai::WorldPosition(bot), info,", probe)
        self.assertNotIn("GetDestinations(", need)
        self.assertNotIn("GetPartitions(", need)
        search = function(HOST, "ai::PartitionedTravelList ClassTrainerSearch(")
        self.assertIn("sTravelMgr.GetPartitions(center, ai::travelPartitions, info, kTrainerPurpose, entries, false, window)",
            search)
        branch = CHOOSER[CHOOSER.index('else if (travelName.find("trainer") == 0)'):]
        branch = branch[:branch.index('else if (travelName == "mount")')]
        self.assertIn("return tbhost::travel::ClassTrainerSearch(center, travelInfo, entries, trainerMaxDistance);", branch)
        # The mount/trade/pet entries go through the same GetPartitions call for the Trainer purpose.
        self.assertIn("return sTravelMgr.GetPartitions(center, travelPartitions, travelInfo,", branch)
        self.assertIn("(uint32)TravelDestinationPurpose::Trainer, entries, false, trainerMaxDistance);", branch)
        # The chooser's center for a free bot (no event owner, no master) is the bot itself, as in the probe.
        execute = CHOOSER[CHOOSER.index("bool RequestNamedTravelTargetAction::Execute(Event& event)"):]
        self.assertIn("WorldPosition center = event.GetOwner() ? event.GetOwner() : (GetMaster() ? GetMaster() : bot);",
            execute[:execute.index('else if (travelName.find("trainer") == 0)')])

    def test_level_5_to_9_near_capital_or_starter_trainer_is_the_case_that_split(self):
        # The data the high was about: capitals rated 10, starter zones 6-8. For a level 5-9 bot each of them passes the
        # old probe's rule (area <= level + 5) and fails the chooser's trainer ceiling (area <= level) somewhere in 5-9,
        # so the two rules really split there; and the chooser's trainer ceiling is still the plain bot level.
        sql = (ROOT / "forever/sql/world/2026_11_24_00_tortoisebots_zonelevels.sql").read_text()
        levels = {int(a): int(b) for a, b in re.findall(r"\(\s*(\d+),\s*(-?\d+)\)", sql)}
        capitals = {1519: "Stormwind", 1537: "Ironforge", 1657: "Darnassus", 1637: "Orgrimmar", 1638: "Thunder Bluff",
                    1497: "Undercity"}
        starters = {12: "Elwynn Forest", 1: "Dun Morogh", 141: "Teldrassil", 14: "Durotar", 215: "Mulgore",
                    85: "Tirisfal Glades"}
        for zone, name in capitals.items():
            self.assertEqual(levels[zone], 10, name)
        for zone, name in starters.items():
            self.assertTrue(6 <= levels[zone] <= 8, name)
        for zone, name in {**capitals, **starters}.items():
            area = levels[zone]
            split = [lvl for lvl in range(5, 10) if area <= lvl + 5 and area > lvl]
            self.assertTrue(split, name)
        valid = MGR[MGR.index("bool TravelMgr::IsLocationLevelValid("):]
        valid = valid[:valid.index("\n}\n")]
        self.assertIn("int32 areaCeiling = botLevel;", valid)
        self.assertIn("if (!areaLevel || (uint32)areaCeiling < areaLevel)", valid)


if __name__ == "__main__":
    unittest.main()
