#!/usr/bin/env python3
"""Wiring pins and mutations for `.tb enter` through a server-side area trigger (#279 R2).

Ruins of Lordaeron (2999) and Hall of Thanes (3065) have no areatrigger_teleport row: the way in is an `areatrigger`
spawn whose template action teleports to a world_safe_locs row on the instance map. The pick rules are core-free in
forever/src/host/TbEnterPure.h and proven by forever/tools/test_enter_pure.cpp, compiled and run from here; these pins
hold the handler and the entry job to the same rules:

  * the destination index is built once at load, never scanned per request;
  * a bot only goes through a spawn the core's own filters (template flags, death state, the trigger's conditions)
    would let the trigger act on, and only from where that spawn's search would find it (its map, its phase, its reach);
  * a queued entry resolves its route again from the live index right before the teleport;
  * the party leader is checked first and the members only follow a leader that was accepted, and only into the instance
    the core would actually select for them (a human member's live copy first) - a member whose party changed is
    cancelled, a selection that is not the leader's copy refuses it, and a landing in another instance is undone.
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
HOST = ROOT / "forever" / "src" / "host"
PURE = HOST / "TbEnterPure.h"
UNIT = ROOT / "forever" / "tools" / "test_enter_pure.cpp"
H4 = HOST / "TbH4.cpp"
H4H = HOST / "TbH4.h"
MGR = ROOT / "forever" / "src" / "TbBotMgr.cpp"
MGRH = ROOT / "forever" / "src" / "TbBotMgr.h"
SCRIPTS = ROOT / "forever" / "src" / "TbScripts.cpp"
CONF = ROOT / "forever" / "conf" / "tortoisebots.conf.dist"
INDEX_DOC = ROOT / "docs" / "server" / "admin-commands.md"
CONFIG_DOC = ROOT / "docs" / "server" / "configuration.md"
TB_DOC = ROOT / "forever" / "docs" / "TB-COMMANDS.md"


def read(path):
    return pathlib.Path(path).read_text(encoding="utf-8")


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end() - 1 if source[m.end() - 1] == "{" else m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


HANDLE_ENTER = r"bool HandleEnter\(ChatHandler\* handler, Trinity::ChatCommands::Tail tail\)\s*\{"
START_ENTRY = r"BotMgr::EntryStart BotMgr::StartEntry\([^)]*\)\s*\{"
START_ENTRY_AT = r"BotMgr::EntryStart BotMgr::StartEntryAt\([^)]*\)\s*\{"
UPDATE_ENTRY = r"void BotMgr::UpdateEntry\(Bot& bot, Player\* me, uint32 diff\)\s*\{"
UNDO_LANDING = r"void BotMgr::UndoEntryLanding\(Bot& bot, Player\* me, std::string text\)\s*\{"
SERVER_AT_GATE = r"AtGateAnswer ServerAtGate\(Player\* bot, uint32 spawnId\)\s*\{"
FIND_SERVER_AT = r"WorldSafeLocsEntry const\* FindServerAtEntry\(uint32 mapId, uint32& spawnId\)\s*\{"
RESOLVE_SERVER_AT = r"bool ResolveServerAtEntry\(uint32 mapId, uint32& spawnId, uint32& safeLocId\)\s*\{"


# ---- the pure pick and gate, compiled against the real or a mutated header ----

def run_unit(pure_text):
    with tempfile.TemporaryDirectory() as tmp:
        holder = pathlib.Path(tmp) / "host"
        holder.mkdir(parents=True)
        (holder / "TbEnterPure.h").write_text(pure_text)
        exe = pathlib.Path(tmp) / "test_enter_pure"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-Wall", "-Wextra", "-I", tmp,
                                "-I", str(ROOT / "forever" / "src"), str(UNIT), "-o", str(exe)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout + ran.stderr


MUTATIONS = {
    # names a reviewer tries
    "any-action": ("candidate.spawnId == 0 || candidate.actionType != kTeleportAction",
                   "candidate.spawnId == 0"),
    "largest-id": ("candidate.spawnId < inserted.first->second.spawnId",
                   "candidate.spawnId > inserted.first->second.spawnId"),
    "caster-only-ignored": ("if (gate.onlyTriggeredByCaster)", "if (false)"),
    "conditions-ignored": ("if (!meetsConditions)", "if (false)"),
    # the source spawn: the trigger would never have found a bot on another map, in another phase or out of reach
    "source-map-ignored": ("if (source.spawnMap != source.botMap)", "if (false)"),
    "phase-ignored": ("if (!source.samePhase)", "if (false)"),
    "range-ignored": ("if (source.distance > source.searchRadius)", "if (false)"),
    # the follower wait: the ordered party and the copy the core selects for the follower
    "group-ignored": ("if (!sameGroup)", "if (false)"),
    "core-copy-ignored": ("leader.leaderInstance == leader.coreInstance", "true"),
}


class Wiring(unittest.TestCase):
    def setUp(self):
        self.h4 = read(H4)
        self.pure = read(PURE)
        self.body = function_body(self.h4, HANDLE_ENTER)

    # ---- the pure pick and gate ----

    def test_pure_unit_test_passes(self):
        ok, out = run_unit(self.pure)
        self.assertTrue(ok, out)

    def test_pure_header_names_no_core_type(self):
        for line in self.pure.splitlines():
            stripped = line.strip()
            if stripped.startswith("#include"):
                self.assertTrue(stripped.startswith("#include <"), f"TbEnterPure.h includes a core header: {stripped}")
        for name in ("struct AtCandidate", "struct AtGate", "struct AtUnit", "struct AtSource", "struct AtLeader",
                     "BuildServerAtIndex(", "IndexedServerAtEntry(", "StaticSpawnRefusal(", "SourceSpawnRefusal(",
                     "FollowState(", "kTeleportAction = 2"):
            self.assertIn(name, self.pure)

    @unittest.skipUnless(os.environ.get("ENTER_MUTATE") == "1", "mutation run only (ENTER_MUTATE=1)")
    def test_mutations_turn_the_pure_test_red(self):
        for name, (old, new) in MUTATIONS.items():
            mutated = self.pure.replace(old, new)
            self.assertNotEqual(mutated, self.pure, f"mutation {name}: text not found")
            ok, out = run_unit(mutated)
            self.assertFalse(ok, f"mutation {name} was not caught: {out}")

    # ---- the index: one pass at load, no per-request scan ----

    def test_the_index_is_built_once_at_load(self):
        self.assertIn("void BuildServerAtIndex();", read(H4H), "the load-time build is not declared")
        self.assertIn("void BuildServerAtIndex()", self.h4)
        self.assertIn("TortoiseBots::h4::BuildServerAtIndex();", read(SCRIPTS),
                      "the world-init hook does not build the destination index")
        # One pass over the spawn store in the whole file: the build. A lookup that scanned would be a second one.
        self.assertEqual(self.h4.count("ForEachAreaTriggerSpawn("), 1,
                         "the spawn store is walked more than once (the lookup must read the index)")
        self.assertIn("IndexedServerAtEntry(", self.h4, "the lookup does not read the destination index")
        self.assertNotIn("PickServerAtEntry(", function_body(self.h4, FIND_SERVER_AT),
                         "the lookup re-picks from a freshly scanned list")

    def test_the_lookup_answers_from_the_index(self):
        # One resolver serves the command's first answer and the entry job's second one; it reads the index, never a scan.
        body = function_body(self.h4, RESOLVE_SERVER_AT)
        self.assertIn("IndexedServerAtEntry(g_serverAtIndex, mapId)", body)
        lookup = function_body(self.h4, FIND_SERVER_AT)
        self.assertIn("ResolveServerAtEntry(", lookup)
        self.assertIn("GetWorldSafeLoc(", lookup)

    # ---- the trigger gate: the core's own filters before any teleport ----

    def test_the_gate_reads_the_core_filters(self):
        body = function_body(self.h4, SERVER_AT_GATE)
        for token in ("OnlyTriggeredByCaster", "CreatorsPartyOnly", "AllowWhileGhost", "AllowWhileDead",
                      "CanAffectUninteractible", "getDeathState()", "IsUninteractible()",
                      "GetConditionsForAreaTrigger(", "IsObjectMeetToConditions(", "StaticSpawnRefusal("):
            self.assertIn(token, body, f"the gate is missing {token}")

    def test_the_entry_job_asks_the_gate_before_the_teleport(self):
        start = function_body(read(MGR), START_ENTRY_AT)
        self.assertIn("h4::ServerAtGate(me, spawnId)", start)
        update = function_body(read(MGR), UPDATE_ENTRY)
        gate = update.index("h4::ServerAtGate(me, e.spawnId)")
        teleport = update.index("me->TeleportTo(destination->Loc")
        self.assertLess(gate, teleport, "the bot is teleported before the trigger gate runs")
        self.assertIn("EntryCheck const check = CheckEntry(me, e.targetMap)", update[gate:teleport],
                      "the entry rule is not asked between the gate and the teleport")

    def test_the_gate_checks_the_source_spawn(self):
        """The final gate, at the queue and again right before the teleport: the bot must stand where the spawn's own
        search would have found it - its map, its phase, inside its shape - not only be one the template likes."""
        body = function_body(self.h4, SERVER_AT_GATE)
        for token in ("spawn->mapId", "bot->GetMapId()", "InDbPhaseShift(", "spawn->phaseUseFlags",
                      "GetMaxSearchRadius()", "GetExactDist(", "SourceSpawnRefusal("):
            self.assertIn(token, body, f"the source-spawn gate is missing {token}")
        # Both server-at call sites are the gate: the queue (StartEntryAt) and the step before the teleport (UpdateEntry).
        self.assertIn("h4::ServerAtGate(me, spawnId)", function_body(read(MGR), START_ENTRY_AT))
        self.assertIn("h4::ServerAtGate(me, e.spawnId)", function_body(read(MGR), UPDATE_ENTRY))

    def test_a_waiting_entry_resolves_the_route_again(self):
        """An areatrigger reload can drop or retarget the action an entry was queued with: right before the teleport the
        route comes from the live index again, and an entrance that no longer reaches the map cancels the entry."""
        update = function_body(read(MGR), UPDATE_ENTRY)
        resolve = update.index("h4::ResolveServerAtEntry(e.targetMap, spawnId, safeLocId)")
        gate = update.index("h4::ServerAtGate(me, e.spawnId)")
        teleport = update.index("me->TeleportTo(destination->Loc")
        self.assertLess(resolve, gate, "the queued spawn is gated before the route is resolved again")
        self.assertLess(gate, teleport)
        self.assertIn('"no-trigger"', update[resolve:gate], "a route the reload removed is not cancelled")
        self.assertIn("e.spawnId = spawnId;", update[resolve:teleport], "the refreshed spawn is not the one used")
        self.assertIn("e.safeLocId = safeLocId;", update[resolve:teleport], "the refreshed destination is not the one used")

    def test_the_follower_wait_checks_the_party_and_the_core_instance(self):
        """The leader's map id is not the copy: the follower must still be in the ordered party, and the instance the CORE
        would select for it (a human member's live copy first, then a lock, then the party's recent instance) must be its
        leader's - not the party's recent id alone. The landing is checked against the same id and a mismatch is undone."""
        update = function_body(read(MGR), UPDATE_ENTRY)
        self.assertIn("enterpure::FollowState(", update, "the follower rule is not the shared one")
        self.assertIn("== e.group", update, "the party the entry was ordered with is not compared")
        core = update.index("FindInstanceIdForPlayer(e.targetMap, me)")
        self.assertGreater(core, update.index("if (!e.leader.IsEmpty())"),
                           "the core's instance selection is read before the follower is even looked at")
        self.assertNotIn("GetRecentInstanceId(e.targetMap)", update,
                         "the admission still trusts the party's recent instance instead of the core's selection")
        self.assertIn('"group-changed"', update, "a follower of another party is not cancelled")
        self.assertIn("e.released = true;", update, "the admitted landing is not marked as the job's own transfer")
        teleport = update.index("me->TeleportTo(destination->Loc")
        self.assertLess(core, teleport, "the core's selection is read after the bot is already sent")
        landing = update[:update.index("e.ageMs += diff")]
        self.assertIn("me->GetInstanceId() != e.instanceId", landing,
                      "the landing is not checked against the instance the follower was released into")
        self.assertIn('UndoEntryLanding(bot, me,', landing,
                      "a landing in another copy is reported but the bot is left there")
        # A follower the core's own trigger takes in before the admission: no released copy exists, so the leader's live copy
        # is the one compared, and a different one is undone the same way.
        self.assertIn("!e.leader.IsEmpty() && !e.released", landing,
                      "an arrival before the admission is accepted without looking at the leader's copy")
        self.assertIn("me->GetInstanceId() != leader->GetInstanceId()", landing)
        undo = function_body(read(MGR), UNDO_LANDING)
        self.assertIn("me->TeleportTo(back)", undo, "the way back out of the wrong copy is never teleported")
        self.assertIn("way back was refused", undo,
                      "a refused return is reported as if the bot had been sent back")
        for signature in (START_ENTRY, START_ENTRY_AT):
            start = function_body(read(MGR), signature)
            self.assertIn("entry.group = me->GetGroup()", start,
                          "the entry does not record the party it was ordered with")
            self.assertIn("entry.sourceMap =", start, "the entry does not record the way back out of a wrong copy")
            self.assertIn("me->GetWorldLocation()", start,
                          "the way back is not the spot the bot was ordered from")

    # ---- leader first ----

    def test_the_handler_checks_the_leader_first(self):
        self.assertIn("std::stable_partition", self.body, "the leader is not put in front of the party")
        refused = self.body.index('"leader-refused"')
        partition = self.body.index("std::stable_partition")
        self.assertLess(partition, refused, "members can be refused for their leader before the leader is ordered")
        self.assertIn("StartEntryAt(", self.body, "the server-at path does not use the entry job")

    def test_followers_wait_for_the_leader(self):
        update = function_body(read(MGR), UPDATE_ENTRY)
        leader = update.index('FailEntry(bot, "leader-refused"')
        server_at = update.index("if (e.serverAt)")
        teleport = update.index("me->TeleportTo(destination->Loc")
        self.assertLess(leader, server_at, "the server-at branch runs before the leader wait")
        self.assertLess(server_at, teleport, "the server-at teleport is outside the entry job")

    def test_the_destination_is_the_one_the_core_action_uses(self):
        update = function_body(read(MGR), UPDATE_ENTRY)
        self.assertIn("GetInstanceEntrance(", update[update.index("if (e.serverAt)"):],
                      "the core's instance-entrance substitution is missing")
        start = function_body(read(MGR), START_ENTRY_AT)
        for token in ("entry.serverAt = true;", "entry.spawnId = spawnId;", "entry.safeLocId = safeLocId;"):
            self.assertIn(token, start, f"a server-at entry does not record {token}")

    def test_the_reply_says_via_server_at_and_names_the_spawn(self):
        self.assertIn('S("via", "server-at")', self.body)
        self.assertIn('N("spawn", serverAtSpawn)', self.body)
        self.assertIn('N("safeloc", serverAt->ID)', self.body)

    # ---- the switch ----

    def test_the_key_defaults_to_off_and_keeps_the_old_answer(self):
        key = 'sConfigMgr->GetBoolDefault("TortoiseBots.Run.EnterServerAreaTriggers", false)'
        self.assertIn(key, self.body, "the key is not read, or not with its shipped default (0)")
        # The key-off path answers exactly as before, before any spawn is read or the index is asked.
        guard = self.body.index('if (!' + key + ')')
        assert_in = self.body.index("no-trigger", guard)
        scan = self.body.index("FindServerAtEntry(")
        self.assertLess(guard, assert_in, "the key-off path lost its no-trigger answer")
        self.assertLess(assert_in, scan, "the spawn lookup runs before the no-trigger answer")
        # The key-on path with no candidate answers the same old no-trigger.
        self.assertIn("no-trigger", self.body[scan:], "a map with no server-at spawn lost its no-trigger answer")

    def test_defaults_and_docs_agree(self):
        conf = read(CONF)
        self.assertIn("TortoiseBots.Run.EnterServerAreaTriggers = 0", conf)
        self.assertIn("TortoiseBots.Run.EnterServerAreaTriggers", read(CONFIG_DOC))
        self.assertIn("server area trigger", read(INDEX_DOC))
        self.assertIn("via=server-at", read(TB_DOC))
        self.assertIn("conditions", read(TB_DOC), "the command doc does not say the trigger's own checks run")

    def test_the_docs_name_the_source_and_party_rules(self):
        doc = read(TB_DOC)
        for code in ("out-of-range", "phase", "group-changed", "other-instance"):
            self.assertIn(code, doc, f"the command doc does not name the {code} refusal")
        self.assertIn("radius", doc, "the command doc does not say the bot must stand inside the trigger")
        self.assertIn("a copy the core would also select for them", doc,
                      "the command doc does not say the member waits for the instance the core selects")


if __name__ == "__main__":
    if os.environ.get("ENTER_MUTATE") == "1":
        for name, (old, new) in MUTATIONS.items():
            text = read(PURE)
            ok, out = run_unit(text.replace(old, new))
            print(f"mutation {name}: {'caught' if not ok else 'NOT CAUGHT'}")
            if ok:
                sys.exit(1)
    unittest.main(verbosity=2)
