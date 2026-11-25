#!/usr/bin/env python3
"""Wiring pins for #24 round 1: pool bots leave camps and quest mobs to real players (SPEC-TortoiseBotsForever-24).

The decisions are pure and exercised by forever/tools/test_pool_share_mobs_policy.cpp; these pins read the sources and prove the
places and the cuts stay where the spec puts them:
  * the policy header is core-free and carries every named decision;
  * the two compat sides exist, the Forever one asks the host, the Turtle one answers false (its pick is untouched);
  * the skip is asked from exactly two places in GrindTargetValue: the possible-targets loop and the idle fallback - and never
    from the attackers loop, so a mob fighting the bot or its group is still answered;
  * BotMgr reads and clamps the five keys, defaults the switch to off, and feeds the host tick beside TickQuestGroups (slice only);
  * the conf template documents the five keys with their defaults;
  * the host table holds no database call (the repo's own tools/test_forever_no_direct_queries.py is the authority);
  * slice_gen_context.py --check is still clean (no trigger/action/value/strategy was added, so nothing regenerates);
  * the pure rule test builds with its own g++ line and passes.

Run: python3 -m unittest forever/tools/test_pool_share_mobs_wiring.py
Mutations: SHARE_MOBS_MUTATE=1 python3 -m unittest forever/tools/test_pool_share_mobs_wiring.py   (every pin must then fail)
"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
POLICY = "ai/playerbot/policy/world/PoolShareMobsPolicy.h"
HOST = "forever/src/host/TbHostShareMobs.cpp"
HOST_H = "forever/src/host/TbHostShareMobs.h"
COMPAT_F = "forever/src/compat/TbCompat_W1.h"
COMPAT_T = "ai/cmangos-compat-w1.h"
GRIND = "ai/playerbot/strategy/values/GrindTargetValue.cpp"
MGR = "forever/src/TbBotMgr.cpp"
MGR_H = "forever/src/TbBotMgr.h"
CONF = "forever/conf/tortoisebots.conf.dist"
CMAKE = "CMakeLists.txt"
TRAVEL = "ai/playerbot/TravelMgr.cpp"
CHOOSE = "ai/playerbot/strategy/actions/ChooseTravelTargetAction.cpp"

FILES = (POLICY, HOST, HOST_H, COMPAT_F, COMPAT_T, GRIND, MGR, MGR_H, CONF, CMAKE, TRAVEL, CHOOSE)

# The five keys and the defaults the template documents and LoadConfig falls back to.
KEYS = [
    ("TortoiseBots.World.PoolShareMobs", "0"),
    ("TortoiseBots.World.PoolShareMobs.NearYd", "30"),
    ("TortoiseBots.World.PoolShareMobs.FarYd", "60"),
    ("TortoiseBots.World.PoolShareMobs.QuestSpotCap", "3"),
    ("TortoiseBots.World.PoolShareMobs.GiveUpSeconds", "600"),
]


def sources(overrides=None):
    """Every file these pins read, with the mutation's text swapped in."""
    overrides = overrides or {}
    return {rel: overrides.get(rel, (ROOT / rel).read_text()) for rel in FILES}


def func(text, signature):
    """The text of the function whose definition line contains `signature` (up to its closing brace)."""
    i = text.index(signature)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


def strip_comments(text):
    import re
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


# --- the pins, as plain functions so a mutation can be run against mutated text -----------------------------------------
def check_policy_is_core_free(src):
    policy = src[POLICY]
    assert '#include "' not in policy, "the policy must not include a core header"
    for symbol in (
        "struct ShareMobsConfig", "ClampShareMobsConfig", "struct BotFacts", "ShareMobsApplies", "struct PlayerRow",
        "MobVerdict", "SpotWorkedByPlayer", "struct Worker", "PastQuestSpotCap", "class GiveUpBook", "void GiveUp(",
        "IsGivenUp(", "PlayerCellIndex", "NextSweep", "SpotYieldFacts", "ShouldLeaveGrindSpot", "ShareMobsWorkMinMs",
    ):
        assert symbol in policy, symbol
    # The row must answer its quest lists by binary search (sorted, unique is the host's promise).
    assert "std::binary_search" in policy


def check_compat_pair(src):
    forever = src[COMPAT_F]
    turtle = src[COMPAT_T]
    assert "inline bool PoolShareMobsSkipCompat(Player* bot, Unit* unit)" in forever
    assert "tbhost::sharemobs::Judge(bot, unit)" in forever
    body = func(turtle, "inline bool PoolShareMobsSkipCompat(")
    assert "return false;" in body, "the Turtle pick is untouched: the compat answers false there"


def grind_regions(src):
    body = func(src[GRIND], "Unit* GrindTargetValue::FindTargetForGrinding(")
    marker = 'std::list<ObjectGuid> targets = *context->GetValue<std::list<ObjectGuid> >("possible targets");'
    split = body.index(marker)
    return body[:split], body[split:]


def check_grind_calls(src):
    attackers, possible = grind_regions(src)
    assert "PoolShareMobsSkipCompat" not in attackers, "the attackers loop must never ask #24 (self-defence stays)"
    assert possible.count("PoolShareMobsSkipCompat(bot, unit)") == 1, "the possible-targets loop asks once"
    fallback = func(src[GRIND], "Unit* GrindTargetValue::FindIdleFallbackTarget(")
    assert fallback.count("PoolShareMobsSkipCompat(bot, unit)") == 1, "the idle fallback asks once"
    assert src[GRIND].count("PoolShareMobsSkipCompat(") == 2, "exactly the two NEW-pull places ask"
    assert "a real player works this area" in src[GRIND], "the grind log names the reason"


def check_bot_mgr(src):
    mgr = src[MGR]
    hdr = src[MGR_H]
    assert '#include "host/TbHostShareMobs.h"' in mgr
    assert "world::ShareMobsConfig GetShareMobsConfig() const" in hdr
    assert "bool IsOwnedBot(ObjectGuid characterGuid) const" in hdr
    load = func(mgr, "void BotMgr::LoadConfig(")
    assert "_shareMobs = world::ClampShareMobsConfig(shareMobs);" in load
    for key, default in KEYS:
        assert '"%s"' % key in load, key
    assert 'GetBoolDefault("TortoiseBots.World.PoolShareMobs", false)' in load, "the switch defaults to off"
    # The tick sits beside TickQuestGroups, in the slice-only block (the host cpp is compiled there only).
    update = func(mgr, "void BotMgr::Update(")
    i = update.index("TickQuestGroups(diff);")
    tail = update[i:]
    assert "tbhost::sharemobs::Tick(diff);" in tail, "the table is rebuilt from BotMgr::Update"
    assert tail.index("#if defined(TORTOISEBOTS_SLICE1)") < tail.index("tbhost::sharemobs::Tick(diff);"), "slice-guarded"
    assert '#include "host/TbHostShareMobs.h"' in src[MGR]


def check_quest_needs_skip_complete(src):
    # The row's lists only hold what the player's open quests still need: the core's own "objective complete" answer
    # reaches the rule, and the rule drops it.
    body = func(src[HOST], "void CollectQuestNeeds(")
    assert "player->IsQuestObjectiveComplete(questId, objective.ID)" in body, \
        "a finished objective must never enter the row"
    assert "AddQuestObjective(" in body, "the host fills the lists through the policy's rule"
    assert "player->IsQuestObjectiveComplete(questId, objective.ID));" in body, "the answer is passed as the rule's argument"
    add = func(src[POLICY], "inline void AddQuestObjective(")
    assert "|| complete ||" in add, "the rule reads the answer"
    assert "return;" in add, "and drops such an objective"


def check_facts_once_per_pass(src):
    # The bot's other facts cost a party walk, a guild-order lookup and an AI lookup: once, and only when a real player is
    # actually within the far ring of this mob.
    body = func(src[HOST], "MobVerdict Judge(")
    assert body.count("Facts(bot, config)") == 1, "read once per pass"
    assert body.index("if (distance > config.farYd)") < body.index("Facts(bot, config)"), \
        "not for a mob no real player is near"
    gate = body.find("if (!haveFacts)")
    assert gate != -1 and gate < body.index("Facts(bot, config)"), "not for every nearby row"


def check_conf(src):
    conf = src[CONF]
    for key, default in KEYS:
        documented = "#    %s\n" % key
        assert documented in conf, key
        assert "\n%s = %s\n" % (key, default) in conf, (key, default)
    assert "\nTortoiseBots.World.PoolShareMobs = 0\n" in conf, "the switch is documented OFF until the live rows prove it"


def check_host_has_no_query(src):
    host = strip_comments(src[HOST] + src[HOST_H])
    for word in ("Database.", "Database->", "Query(", "PQuery(", "Execute("):
        assert word not in host, word


def check_cmake_globs_a_slice_only_host(src):
    cmake = src[CMAKE]
    assert "host/TbHost[^/]*)\\\\.cpp$" in cmake or "host/TbHost[^/]*)\\.cpp$" in cmake, "the host glob the file rides on"
    assert "forever/src/host/TbHost*.cpp" in cmake


def check_generator_is_clean():
    proc = subprocess.run([sys.executable, str(ROOT / "forever/tools/slice_gen_context.py"), "--check"],
                          capture_output=True, text=True, timeout=180)
    assert proc.returncode == 0, proc.stdout + proc.stderr


# --- round 2: the Grind spot drop, the quest spot cap, the give-up book ---------------------------------------------------
def check_spot_and_give_up_compat_pair(src):
    forever = src[COMPAT_F]
    turtle = src[COMPAT_T]

    # Forever asks the host for both; the host owns the table, the bot gate and the book.
    assert "inline void PoolShareMobsDropSpotsCompat(Player* bot, tbhost::sharemobs::ShareMobsTravelPoints& points)" in forever
    drop = func(forever, "inline void PoolShareMobsDropSpotsCompat(")
    assert "tbhost::sharemobs::DropSpots(bot, points);" in drop
    assert "inline bool PoolQuestObjectiveGivenUpCompat(Player* bot, uint32 questId, uint8 objectiveIndex)" in forever
    given = func(forever, "inline bool PoolQuestObjectiveGivenUpCompat(")
    assert "return tbhost::sharemobs::GivenUp(bot, questId, objectiveIndex);" in given

    # Turtle: no table and no book, so a pick drops nothing and no objective is ever given up.
    turtle_drop = func(turtle, "inline void PoolShareMobsDropSpotsCompat(")
    assert "tbhost::" not in turtle_drop and "DropSpots" not in turtle_drop.split("(", 1)[1], \
        "the Turtle pick is untouched: nothing is dropped"
    turtle_given = func(turtle, "inline bool PoolQuestObjectiveGivenUpCompat(")
    assert "return false;" in turtle_given, "no objective is given up on Turtle"


def check_drop_spots_after_crowded(src):
    text = src[CHOOSE]
    assert text.count("PoolShareMobsDropSpotsCompat(") == 1, "the drop happens on the one fresh-pick path"
    crowded = text.index("sTravelMgr.DropCrowdedGrindPoints(scanList);")
    call = text.index("PoolShareMobsDropSpotsCompat(bot, scanList);")
    assert crowded < call, "the #24 drop comes after DropCrowdedGrindPoints"
    assert call - crowded < 400, "on the same fresh pick, right after it"
    assert '#include "playerbot/TbCompatW1.h"' in text


def check_given_up_in_is_active(src):
    text = src[TRAVEL]
    body = func(text, "bool QuestObjectiveTravelDestination::IsActive(Player* bot, const PlayerTravelInfo& info) const {")
    assert "PoolQuestObjectiveGivenUpCompat(bot, GetQuestTemplate()->GetQuestId(), GetObjective())" in body, \
        "the objective a pool bot gave up stays inactive"
    given = body.index("PoolQuestObjectiveGivenUpCompat(")
    assert body.index("if (!IsPossible(info))") < given, "asked only for a destination that is possible at all"
    assert text.count("PoolQuestObjectiveGivenUpCompat(") == 1, "one place asks"
    assert '#include "playerbot/TbCompatW1.h"' in text


def check_tick_expires_and_caps(src):
    host = src[HOST]
    expiry = func(host, "void ExpireHeldTarget(")
    assert "ai::TravelStatus::TRAVEL_STATUS_TRAVEL" in expiry and "ai::TravelStatus::TRAVEL_STATUS_WORK" in expiry, \
        "a held TRAVEL or WORK Grind target is the one that expires"
    assert "config.nearYd" in expiry, "the held target leaves a spot only when the player is in the near ring"
    assert "SetStatus(ai::TravelStatus::TRAVEL_STATUS_EXPIRED);" in expiry

    cap = func(host, "void CheckQuestSpotCap(")
    assert "TortoiseBots::world::PastQuestSpotCap(workers, config.questSpotCap" in cap, "the cap's own config"
    assert "GiveUp(questId, objectiveId, NowMs(), config.giveUpSeconds);" in cap, "the objective is booked for the key's time"
    assert "SetStatus(ai::TravelStatus::TRAVEL_STATUS_EXPIRED);" in cap
    assert "found->second.rank" in cap, "the cap uses the rank the pass recorded"
    row = func(host, "void UpdateRow(")
    assert "WorkerRank::RealPlayer" in row and "WorkerRank::Companion" in row and "WorkerRank::PoolBot" in row, \
        "the cap's rank order is the spec's"

    drop = func(host, "void DropSpots(Player* bot, ShareMobsTravelPoints& points)")
    assert "config.farYd" in drop, "a fresh Grind pick drops the far ring, not the near one"
    assert "IsGrindSpotCrowded" not in drop, "the crowding rule stays TravelMgr's"
    assert "!Applies(bot, config)" in drop, "a companion's pick is its own"
    assert "TortoiseBots::world::ShareMobsApplies(Facts(bot, config))" in host, "the gate is the policy's one gate"


def check_bounded_work(src):
    # The once-a-second pass samples at most ShareMobsPlayersPerTick players and asks at most ShareMobsBotsPerTick bots; the
    # cursors carry the rest. A lookup walks the spatial index, never the online player table.
    host = src[HOST]
    sample = func(host, "void SamplePlayers(")
    assert "TortoiseBots::world::NextSweep(" in sample and "ShareMobsPlayersPerTick" in sample
    assert "g_sampleCursor = window.next;" in sample, "the pass continues next tick"
    tick = func(host, "void TickHeldTargets(")
    assert "TortoiseBots::world::NextSweep(" in tick and "ShareMobsBotsPerTick" in tick
    assert "g_botCursor = window.next;" in tick, "the bot slice continues next tick"
    cap = func(host, "void CheckQuestSpotCap(")
    assert "Cells().Collect(" in cap, "the cap reads the index around the point"
    assert "ObjectAccessor::GetPlayers()" not in cap, "never a walk over the online players per bot"
    judge = func(host, "MobVerdict Judge(")
    assert "ObjectAccessor::GetPlayers()" not in judge
    expiry = func(host, "void ExpireHeldTarget(")
    assert "ShareMobsYieldProbesPerTick" in expiry, "the alternative probes are bounded too"
    policy = src[POLICY]
    assert "class PlayerCellIndex" in policy and "struct SweepWindow" in policy and "inline SweepWindow NextSweep(" in policy


def check_work_evidence(src):
    # Proximity is not work: the near ring and the spot drop ask for evidence that lasts the named minimum.
    policy = src[POLICY]
    assert "bool workingCamp() const { return workMs >= ShareMobsWorkMinMs; }" in policy, \
        "the clock keeps the grace; the row asks only the accumulated work time"
    assert "class WorkClock" in policy and "ShareMobsWorkGraceMs" in func(policy, "class WorkClock")
    assert "std::min(nearYd, ShareMobsWorkAnchorYd)" in func(policy, "class WorkClock"), "a fight that moves is not work on the camps it passes"
    assert "_wasInCombat" in func(policy, "class WorkClock"), "the move test is for fighting samples; a drink may walk around the camp"
    spot = func(policy, "inline bool SpotWorked(")
    assert "workingCamp()" in spot, "standing or riding through never moves a bot"
    judge = func(policy, "inline MobVerdict JudgeMob(")
    assert "player.workingCamp()" in judge, "the mob rule asks for the same evidence"
    assert "mob.taggedBy == player.guid" in judge, "a tagged mob is its player's before the clock says so"
    host = src[HOST]
    row = func(host, "void UpdateRow(")
    assert "player->IsInCombat()" in row and "WorkClocks()[guidLow].Sample(" in row, "the host feeds the policy's clock"
    assert "WorkMs(" not in host, "the grace lives in the policy only"
    assert "CreatureIsTappedByCompat(" in host, "the core says who has the mob tagged"


def check_yield_gate(src):
    host = src[HOST]
    expiry = func(host, "void ExpireHeldTarget(")
    assert "Yields().WouldLeave(" in expiry, "the cooldown is the first question"
    assert "HasFreeSpot(" in expiry, "nowhere else to go means the bot stays"
    policy = src[POLICY]
    gate = func(policy, "inline bool ShouldLeaveGrindSpot(")
    assert "facts.worked" in gate and "facts.alternative" in gate
    assert "facts.lastYieldMs + ShareMobsYieldCooldownMs" in gate, "one yield per cooldown, whatever the player does"
    assert "void ForgetBot(" in host and "Yields().Forget(guidLow);" in func(host, "void ForgetBot(")
    assert "Yields().Leave(" in expiry, "the stamp that starts the cooldown is written by the ledger"
    ledger = func(policy, "class YieldLedger")
    assert "_last[guidLow] =" in func(ledger, "bool Leave("), "a step aside is stamped (a pure test pins the cooldown)"
    assert "LastYield()" not in host



def check_real_players_have_their_own_index(src):
    # The mob rule and the spot drop read an index of real players only, so a bot-dense camp does not slow them; the full index
    # stays for the quest-spot cap, which ranks bots against players.
    host = src[HOST]
    assert "RealCells()" in host
    assert "RealCells().Collect(" in func(host, "MobVerdict Judge(")
    assert "RealCells().Collect(" in func(host, "bool SpotWorkedAt(")
    assert "Cells().Collect(" in func(host, "void CheckQuestSpotCap("), "the cap ranks bots too"
    assert "RealCells().Add(" in func(host, "void UpdateRow(") and "if (slot.realPlayer)" in func(host, "void UpdateRow(")
    assert "RealCells().Remove(" in func(host, "void Unindex(")
    assert "RealCells().Clear();" in func(host, "void ClearTables(")
    drop = func(host, "void DropSpots(Player* bot, ShareMobsTravelPoints& points)")
    assert "WorkingByMap()" in drop, "no working player on the map: the pick's list is left alone"


def check_drop_spots_is_bounded(src):
    host = src[HOST]
    drop = func(host, "void DropSpots(Player* bot, ShareMobsTravelPoints& points)")
    assert "ShareMobsDropPointsPerPick" in drop, "the spot drop asks a named number of points at most"
    assert "ShareMobsDropPointsPerPick" in src[POLICY]


def check_cap_orders_workers(src):
    body = func(src[POLICY], "inline bool PastQuestSpotCap(")
    assert "SortWorkers(workers);" in body, "the order is the rule's own, never the input's"
    spot = func(src[POLICY], "inline bool SpotWorked(")
    assert "radiusYd" in spot, "the caller names the ring: the pick asks the far one, the held target the near one"


def check_forget_bot(src):
    host = src[HOST]
    assert "void ForgetBot(std::uint64_t guidLow)" in src[HOST_H]
    assert "Books().erase(guidLow);" in func(host, "void ForgetBot(")
    mgr = src[MGR]
    calls = mgr.count("tbhost::sharemobs::ForgetBot(")
    assert calls == 2, "the book is dropped at logout like the other per-bot records"
    first = mgr.index("tbhost::sharemobs::ForgetBot(")
    second = mgr.index("tbhost::sharemobs::ForgetBot(", first + 1)
    for at in (first, second):
        before = mgr.rfind("tbhost::thievery::ForgetBot(", 0, at)
        assert before != -1 and at - before < 200, "beside thievery::ForgetBot, the per-bot records' own place"


def check_no_new_sql_file(src):
    names = [p.name for p in (ROOT / "forever/sql").glob("*") if "share" in p.name.lower() or "pool_mob" in p.name.lower()]
    assert not names, "the rule is memory only: no new forever/sql file"
    host = strip_comments(src[HOST] + src[HOST_H])
    assert "tortoise_bots_share" not in host


class ShareMobsWiring(unittest.TestCase):
    def test_policy_is_core_free_and_complete(self):
        check_policy_is_core_free(sources())

    def test_the_compat_pair_hands_the_rule_to_the_host_and_leaves_turtle_alone(self):
        check_compat_pair(sources())

    def test_the_skip_is_asked_from_the_two_new_pull_places_only(self):
        check_grind_calls(sources())

    def test_bot_mgr_reads_clamps_and_ticks(self):
        check_bot_mgr(sources())

    def test_the_conf_documents_the_five_keys(self):
        check_conf(sources())

    def test_the_row_skips_objectives_the_player_already_finished(self):
        check_quest_needs_skip_complete(sources())

    def test_the_bot_facts_are_read_once_per_pass(self):
        check_facts_once_per_pass(sources())

    def test_the_host_makes_no_database_call(self):
        check_host_has_no_query(sources())

    def test_the_host_file_is_built_by_the_slice_only(self):
        check_cmake_globs_a_slice_only_host(sources())

    def test_the_spot_drop_and_give_up_compat_pair(self):
        check_spot_and_give_up_compat_pair(sources())

    def test_a_fresh_grind_pick_drops_the_worked_spots(self):
        check_drop_spots_after_crowded(sources())

    def test_a_given_up_objective_is_inactive(self):
        check_given_up_in_is_active(sources())

    def test_the_tick_expires_and_caps(self):
        check_tick_expires_and_caps(sources())

    def test_the_cap_sorts_its_own_workers(self):
        check_cap_orders_workers(sources())

    def test_the_give_up_book_goes_with_the_bot_at_logout(self):
        check_forget_bot(sources())

    def test_players_and_bots_are_swept_in_bounded_slices(self):
        check_bounded_work(sources())

    def test_only_working_players_move_bots(self):
        check_work_evidence(sources())

    def test_a_yield_costs_a_cooldown_and_needs_another_spot(self):
        check_yield_gate(sources())

    def test_real_players_have_their_own_index(self):
        check_real_players_have_their_own_index(sources())

    def test_the_spot_drop_is_bounded(self):
        check_drop_spots_is_bounded(sources())

    def test_no_new_sql_file(self):
        check_no_new_sql_file(sources())

    def test_the_generator_is_still_clean(self):
        check_generator_is_clean()

    def test_the_pure_rule_test_compiles_and_passes(self):
        # The rule itself is a standalone g++ test (as test_free_grind_policy.cpp is): build and run it here so the
        # tools runner covers it too.
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        exe = pathlib.Path(tempfile.mkdtemp()) / "test_pool_share_mobs_policy"
        build = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
             str(ROOT / "forever/tools/test_pool_share_mobs_policy.cpp"), "-o", str(exe)],
            capture_output=True, text=True, timeout=300)
        self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("RESULT: PASS", run.stdout)


@unittest.skipUnless(os.environ.get("SHARE_MOBS_MUTATE") == "1", "mutations are run on purpose: SHARE_MOBS_MUTATE=1")
class ShareMobsMutations(unittest.TestCase):
    """Each broken tree must fail the pin that guards it."""

    def assertFails(self, check, src):
        with self.assertRaises(AssertionError):
            check(src)

    def test_skip_in_attackers_loop(self):
        overrides = {GRIND: (ROOT / GRIND).read_text().replace(
            '    std::list<ObjectGuid> attackers = context->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();',
            '    std::list<ObjectGuid> attackers = context->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();\n'
            '    if (PoolShareMobsSkipCompat(bot, unit)) continue;')}
        self.assertFails(check_grind_calls, sources(overrides))

    def test_turtle_compat_true(self):
        overrides = {COMPAT_T: (ROOT / COMPAT_T).read_text().replace(
            "inline bool PoolShareMobsSkipCompat(Player* /*bot*/, Unit* /*unit*/)\n{\n    return false;",
            "inline bool PoolShareMobsSkipCompat(Player* /*bot*/, Unit* /*unit*/)\n{\n    return true;")}
        self.assertFails(check_compat_pair, sources(overrides))

    def test_completed_objective_kept(self):
        # The host stops asking the core and passes `false`: a finished objective stays in the row and bots step aside.
        overrides = {HOST: (ROOT / HOST).read_text().replace(
            "player->IsQuestObjectiveComplete(questId, objective.ID)", "false")}
        self.assertFails(check_quest_needs_skip_complete, sources(overrides))

    def test_policy_keeps_completed_objectives(self):
        overrides = {POLICY: (ROOT / POLICY).read_text().replace(
            "if (kind == QuestNeedKind::None || complete || amount <= 0 || objectId == 0)",
            "if (kind == QuestNeedKind::None || amount <= 0 || objectId == 0)")}
        self.assertFails(check_quest_needs_skip_complete, sources(overrides))

    def test_facts_per_nearby_row(self):
        # The gate dropped: every nearby player's row recomputes the bot's party walk and guild lookup.
        lazy = ("        if (!haveFacts)\n"
                "        {\n"
                "            facts = Facts(bot, config);\n"
                "            haveFacts = true;\n"
                "            if (!TortoiseBots::world::ShareMobsApplies(facts))\n"
                "                return MobVerdict::None;\n"
                "        }\n")
        eager = ("        facts = Facts(bot, config);\n"
                 "        if (!TortoiseBots::world::ShareMobsApplies(facts))\n"
                 "            return MobVerdict::None;\n")
        overrides = {HOST: (ROOT / HOST).read_text().replace(lazy, eager)}
        self.assertFails(check_facts_once_per_pass, sources(overrides))

    def test_default_on(self):
        overrides = {
            CONF: (ROOT / CONF).read_text().replace(
                "\nTortoiseBots.World.PoolShareMobs = 0\n", "\nTortoiseBots.World.PoolShareMobs = 1\n"),
            MGR: (ROOT / MGR).read_text().replace(
                'GetBoolDefault("TortoiseBots.World.PoolShareMobs", false)',
                'GetBoolDefault("TortoiseBots.World.PoolShareMobs", true)'),
        }
        self.assertFails(check_conf, sources(overrides))
        self.assertFails(check_bot_mgr, sources(overrides))

    def test_no_forget(self):
        # A book that outlives its bot: the per-bot record is not dropped at logout.
        overrides = {MGR: (ROOT / MGR).read_text().replace(
            "        tbhost::thievery::ForgetBot(guid.GetCounter());\n        tbhost::sharemobs::ForgetBot(guid.GetCounter());\n",
            "        tbhost::thievery::ForgetBot(guid.GetCounter());\n")}
        self.assertFails(check_forget_bot, sources(overrides))

    def test_cap_unsorted(self):
        # The cap trusts the input order: the same site answers differently in another process.
        overrides = {POLICY: (ROOT / POLICY).read_text().replace(
            "    SortWorkers(workers);\n    for (std::size_t index = 0; index < workers.size(); ++index)",
            "    for (std::size_t index = 0; index < workers.size(); ++index)")}
        self.assertFails(check_cap_orders_workers, sources(overrides))

    def test_ledger_never_stamps(self):
        # The yield cooldown stamp deleted: a player can bounce a bot every second.
        overrides = {POLICY: (ROOT / POLICY).read_text().replace(
            "        _last[guidLow] = std::max<std::uint64_t>(nowMs, 1);\n", "")}
        self.assertFails(check_yield_gate, sources(overrides))

    def test_host_skips_the_ledger(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace("Yields().Leave(", "Yields().WouldLeave(")}
        self.assertFails(check_yield_gate, sources(overrides))

    def test_work_needs_only_combat_now(self):
        overrides = {POLICY: (ROOT / POLICY).read_text().replace(
            "bool workingCamp() const { return workMs >= ShareMobsWorkMinMs; }",
            "bool workingCamp() const { return inCombat && workMs >= ShareMobsWorkMinMs; }")}
        self.assertFails(check_work_evidence, sources(overrides))

    def test_clock_without_anchor(self):
        overrides = {POLICY: (ROOT / POLICY).read_text().replace("ShareMobsWorkAnchorYd, nearYd", "nearYd, nearYd").replace(
            "std::min(nearYd, ShareMobsWorkAnchorYd)", "nearYd")}
        self.assertFails(check_work_evidence, sources(overrides))

    def test_judge_reads_the_full_index(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace(
            "    RealCells().Collect(mob.mapId", "    Cells().Collect(mob.mapId")}
        self.assertFails(check_real_players_have_their_own_index, sources(overrides))

    def test_drop_unbounded(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace("ShareMobsDropPointsPerPick", "0xffffffffu")}
        self.assertFails(check_drop_spots_is_bounded, sources(overrides))


if __name__ == "__main__":
    unittest.main()
