#!/usr/bin/env python3
"""Wiring pins and mutations for `.bot revive` and the summon changes beside it.

The core calls cannot run without a server, so these tests pin where the handler stands, what it calls, which keys it reads and
which files it must not reach into; the pure rule behind it (facts, refusals, the `all` sweep, argument parsing) is tested
standalone by forever/tools/test_player_revive_rule.cpp. Every assertion fails on the pre-revive source (no verb, no handler, no
keys). With PLAYER_CMD_MUTATE=1 (run on the build VM) each mutation of the pure headers is compiled with the real unit test and
must turn it red:
  hirer-branch-dropped                the hirer's extra way in dropped (a hire is nobody's)
  hirer-zero-matches                  two zero guids treated as the same owner
  bnet-zero-matches                   two zero Battle.net ids treated as the same owner
  battleground-gm-exempt              a GameMaster allowed to raise a bot in a battleground
  hardcore-gm-exempt                  a GameMaster allowed to raise a bot on a hardcore realm
  combat-check-dropped                combat not refusing a player's revive
  test-mode-never-lifts               the test mode lifting nothing
  order-swapped-battleground-before-not-dead   an alive bot in a battleground answered before "not dead"
  all-gm-sweeps-the-world             a GM's `revive all` sweeping every bot in the world
  all-ignores-ownership               `all` taking a stranger's bot
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"
PLAYER = SRC / "host" / "player"
TOOLS = ROOT / "forever" / "tools"
TEST_AUTH = TOOLS / "test_player_auth.cpp"
TEST_RULE = TOOLS / "test_player_revive_rule.cpp"


def read(path):
    return Path(path).read_text()


def strip_comments(source):
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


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


class Wiring(unittest.TestCase):
    def setUp(self):
        self.cpp = read(PLAYER / "TbPlayerCmd.cpp")
        self.pure = read(PLAYER / "TbPlayerAuthPure.h")
        self.rule = read(PLAYER / "TbPlayerReviveRulePure.h")
        self.h4 = read(SRC / "host" / "TbH4.cpp")
        self.conf = read(ROOT / "forever" / "conf" / "tortoisebots.conf.dist")

    def test_dispatch_routes_revive(self):
        body = function_body(self.cpp, r"bool Dispatch\(Player\* player, std::string_view rest\)\s*\{")
        self.assertIn('verb == "revive"', body)
        self.assertIn("HandleRevive(player, caller, scope, AfterFirstWord(rest))", body)

    def test_revive_handler_raises_and_marks_practice(self):
        body = function_body(self.cpp, r"bool HandleRevive\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")
        self.assertIn("DecideOwnerOrHirer(caller, facts)", body)        # the hire's hirer may raise, `Decide` itself is unchanged
        self.assertIn("ResurrectPlayer(1.0f, false)", body)             # full health and mana, no resurrection sickness
        self.assertIn("ClearCorpse(bot)", body)
        self.assertIn("MarkPractice(bot->GetGUID())", body)
        self.assertLess(body.index("ResurrectPlayer(1.0f, false)"), body.index("ClearCorpse(bot)"))
        # A core refusal (a realm rule) that leaves the bot dead clears no body: only a raise that happened.
        self.assertLess(body.index("if (!bot->IsAlive())"), body.index("ClearCorpse(bot)"))
        self.assertIn("h4::TeleportBotNextTo(bot, player, false, rec, nullptr, false, false, /*movePet*/ true)",
            body)   # the one teleport path, no revive at the landing point, the pet goes along
        self.assertIn('"PRACTICE: `.bot revive` raised {} for {}"', body)
        self.assertIn("ParseReviveArgs(", body)

    def test_revive_reads_the_facts_it_needs(self):
        facts = function_body(self.cpp, r"ReviveFacts ReviveFactsOf\(Player\* player, Player\* bot\)\s*\{")
        for needle in ("CONFIG_CLASSIC_HARDCORE", "InBattleground()", "IsBattlegroundOrArena()",
                       "IsBeingTeleported()", "IsInCombat()", "IsAlive()"):
            self.assertIn(needle, facts)
        # Where the bot stands is no revive rule (the owner change): no instance or party fact is gathered, and the pure rule
        # has no refusal for one.
        for gone in ("Instanceable()", "GetGroup()", "botInInstance", "botInCallerGroup"):
            self.assertNotIn(gone, facts)
        for gone in ("botInInstance", "botInCallerGroup", "NotInGroup", "not-in-group"):
            self.assertNotIn(gone, self.rule)
        self.assertIn("HireLifecycle::Instance().IsHired(", self.cpp)   # FactsOf fills the hirer

    def test_revive_all_sweeps_owned_and_hired_bots(self):
        # `all` comes from the bot table and the ownership rule, never from the master binding: an owned bot whose binding was
        # cleared is still raised, and a hire is raised for its hirer.
        body = function_body(self.cpp, r"bool HandleRevive\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")
        self.assertIn("BotMgr::Instance().BotGuids()", body)
        self.assertIn("ReviveAllCandidate(caller, facts, boundToCaller)", body)
        # A GM reads no account (an empty scope), and every candidate's facts are read once in the sweep and carried into the
        # raise loop.
        self.assertIn("caller.gm ? FactsOf(player, bot, OwnerScope{}) : FactsOf(player, bot, scope)", body)
        self.assertEqual(body.count("FactsOf(player, bot, scope)"), 2)   # the player sweep and the named form
        self.assertIn("bots.push_back({bot, facts})", body)
        self.assertIn("for (ReviveTarget const& target : bots)", body)
        self.assertIn("BotFacts const& facts = target.facts;", body)
        self.assertIn("MasterOf(guid) == player->GetGUID()", body)      # a GM's sweep stays its own bound bots
        self.assertNotIn("BotsOfMaster", body)
        self.assertLess(body.index("ReviveAllCandidate("), body.index("bots.resize(40)"))
        self.assertIn("args.all", body)
        # The living are dropped before their facts are read: the sweep's work stays with the dead.
        self.assertLess(body.index("bot->IsAlive()"), body.index("FactsOf(player, bot, scope)"))

    def test_corpse_is_cleared_where_it_lies(self):
        # A released ghost can stand on another map than its corpse; SpawnCorpseBones alone would leave that body and its row.
        body = function_body(self.cpp, r"void ClearCorpse\(Player\* bot\)\s*\{")
        for needle in ("HasCorpse()", "GetCorpseLocation()", "DoForAllMapsWithMapId(", "GetCorpseByPlayer(",
                       "ConvertCorpseToBones(", "SpawnCorpseBones(false)", "SaveToDB()"):
            self.assertIn(needle, body)
        self.assertLess(body.index("ConvertCorpseToBones("), body.index("SpawnCorpseBones(false)"))
        # SpawnCorpseBones saves only when it converted on the standing map; a raise with no body there (not yet released, or
        # its map copy gone) must still be saved, so the one save is unconditional and owns the trigger itself.
        self.assertLess(body.index("SpawnCorpseBones(false)"), body.index("SaveToDB()"))
        self.assertNotIn("if (convertedElsewhere)", body)
        # One map id can hold several loaded copies (a split-by-faction pair, every instance of a dungeon) and the stored
        # location has no instance id: the corpse is looked for in all of them, never in one chosen copy. A corpse on the
        # standing map stays SpawnCorpseBones's own, so the ordinary case takes one lookup.
        self.assertIn("!standingMap->GetCorpseByPlayer(guid)", body)
        self.assertNotIn("Instanceable()", body)
        self.assertNotIn("FindMap(", body)
        self.assertNotIn("IsSplitByFaction()", body)
        self.assertNotIn("GetTeamId()", body)

    def test_summon_uses_the_owner_rule_and_the_battleground_refusal(self):
        body = function_body(self.cpp, r"bool HandleSummon\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")
        self.assertIn("DecideSummon(caller, facts, inCallersParty)", body)   # DecideOwnerOrHirer, plus the caller's own party
        self.assertIn('"in-battleground"', body)
        self.assertIn('raise it first with `.bot revive', body)
        # The owner change: ownership (or the recorded hire) is the whole permission; no master binding is asked.
        self.assertNotIn('"not-master"', body)
        self.assertNotIn("facts.master", body)
        self.assertIn("h4::TeleportBotNextTo(bot, player, false, rec, nullptr, false, false, false, /*joinDestParty*/ true)", body)
        here = function_body(self.cpp, r"bool HereDestinationRefused\(Player\* player, Player\* bot, Caller const& caller, ReviveFacts const& live, std::uint64_t nowMs,\s*std::string& code, std::string& text\)\s*\{")
        self.assertNotIn("not-master", here)
        self.assertNotIn("facts.master", here)
        self.assertIn('"in-battleground"', here)
        self.assertIn("SummonCooldownLeft(", here)

    def test_revive_and_summon_ask_no_login_database(self):
        # `revive all` can meet every dead bot in the world, strangers included. Ownership is two ids the module already
        # holds: the caller's from its session and the bot's, cached by the bot manager at its login. Nothing on these three
        # paths may block the world thread on the login DB (a slow one would stall every player's update).
        scope = function_body(self.cpp, r"OwnerScope ScopeOf\(Player const\* player, bool freshLink = true\)\s*\{")
        self.assertIn("if (freshLink && !scope.Owns(session->GetAccountId()))", scope)
        dispatch = function_body(self.cpp, r"bool Dispatch\(Player\* player, std::string_view rest\)\s*\{")
        self.assertIn('verb == "revive" || verb == "summon"', dispatch)
        self.assertIn("ScopeOf(player, !cachedOwnership)", dispatch)
        facts = function_body(self.cpp, r"BotFacts FactsOf\(Player\* requester, Player\* bot, OwnerScope const& scope\)\s*\{")
        self.assertIn("BotMgr::Instance().OwnerBnetOf(guid)", facts)
        for signature in (r"bool HandleRevive\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{",
                          r"bool HandleSummon\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{"):
            body = function_body(self.cpp, signature)
            for lookup in ("GetIdByGameAccount", "LoginDatabase", "sCharacterCache", "scope.Owns(", "OwnsGameAccount("):
                self.assertNotIn(lookup, body)
        for lookup in ("GetIdByGameAccount", "LoginDatabase", "sCharacterCache", "scope.Owns("):
            self.assertNotIn(lookup, facts)

    def test_config_keys_and_the_shipped_defaults(self):
        cfg = function_body(self.cpp, r"void LoadConfig\(\)\s*\{")
        self.assertIn('GetBoolDefault("TortoiseBots.Player.Revive", true)', cfg)
        self.assertIn('GetBoolDefault("TortoiseBots.Player.ReviveTestMode", false)', cfg)
        self.assertIn("TortoiseBots.Player.Revive = 1", self.conf)
        self.assertIn("TortoiseBots.Player.ReviveTestMode = 0", self.conf)
        # The code fallback equals what the template ships: deleting the line changes nothing.
        self.assertRegex(self.conf, r"(?m)^TortoiseBots\.Player\.ReviveTestMode = 0$")
        self.assertRegex(self.conf, r"(?m)^TortoiseBots\.Player\.Revive = 1$")

    def test_no_database_and_no_compat_in_the_new_logic(self):
        for text in (self.rule, function_body(self.cpp, r"bool HandleRevive\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{")):
            for needle in ("CharacterDatabase", "WorldDatabase", "PreparedStatement", "compat/", "TbCompat_"):
                self.assertNotIn(needle, text)
        self.assertNotIn("CharacterDatabase", self.cpp)
        self.assertNotIn("WorldDatabase", self.cpp)

    def test_tb_revive_is_not_edited(self):
        # The GM driver's `.tb revive` stays as it was: one-argument ResurrectPlayer, its own PRACTICE log line, no hirer rule.
        body = function_body(self.h4, r"bool HandleRevive\(ChatHandler\* handler, Trinity::ChatCommands::Tail tail\)\s*\{")
        self.assertIn("ResurrectPlayer(1.0f);", body)
        self.assertNotIn("ResurrectPlayer(1.0f, false)", body)
        self.assertIn('"PRACTICE: `.tb revive` raised {} in place"', body)
        self.assertIn("SpawnCorpseBones()", body)
        self.assertNotIn("DecideOwnerOrHirer", body)
        source = strip_comments(self.h4)
        self.assertNotIn(".bot revive", source)
        self.assertNotIn("revive-off", source)
        # Where the base branch is in the local clone, the function is compared byte for byte with it.
        base = read_of(SRC.parent.parent, "tbf/dev", "forever/src/host/TbH4.cpp") or \
            read_of(SRC.parent.parent, "origin/dev", "forever/src/host/TbH4.cpp")
        if base is not None:
            self.assertEqual(function_body(base, r"bool HandleRevive\(ChatHandler\* handler, Trinity::ChatCommands::Tail tail\)\s*\{"),
                             body)


def read_of(repo, ref, path):
    """`path` as `ref` holds it, or None when git or that ref is unavailable."""
    try:
        done = subprocess.run(["git", "-C", str(repo), "show", f"{ref}:{path}"], capture_output=True, text=True, timeout=30)
    except (OSError, subprocess.SubprocessError):
        return None
    return done.stdout if done.returncode == 0 and done.stdout else None


MUTANTS = [
    ("hirer-branch-dropped", "auth", "    return bot.hirer != 0 && bot.hirer == caller.guid;\n", "    return false;\n"),
    ("hirer-zero-matches", "auth", "bot.hirer != 0 && bot.hirer == caller.guid", "bot.hirer == caller.guid"),
    ("bnet-zero-matches", "auth", "    return callerBnet != 0 && botBnet != 0 && callerBnet == botBnet;\n",
     "    return callerBnet == botBnet;\n"),
    ("battleground-gm-exempt", "rule", "    if (facts.botInBattleground)\n", "    if (facts.botInBattleground && !gm)\n"),
    ("hardcore-gm-exempt", "rule", "    if (facts.hardcoreRealm)\n", "    if (facts.hardcoreRealm && !gm)\n"),
    ("combat-check-dropped", "rule", "if (facts.callerInCombat || facts.botInCombat)",
     "if (false && (facts.callerInCombat || facts.botInCombat))"),
    ("test-mode-never-lifts", "rule", "if (!gm && !settings.testMode)", "if (!gm)"),
    ("order-swapped-battleground-before-not-dead", "rule",
     "    if (facts.botAlive)\n        return ReviveRefusal::NotDead;\n    if (facts.hardcoreRealm)\n        return ReviveRefusal::Hardcore;\n"
     "    if (facts.botInBattleground)\n        return ReviveRefusal::InBattleground;\n",
     "    if (facts.botInBattleground)\n        return ReviveRefusal::InBattleground;\n    if (facts.botAlive)\n        return ReviveRefusal::NotDead;\n"
     "    if (facts.hardcoreRealm)\n        return ReviveRefusal::Hardcore;\n"),
    ("all-gm-sweeps-the-world", "rule", "    if (caller.gm)\n        return boundToCaller;\n", "    if (caller.gm)\n        return true;\n"),
    ("all-ignores-ownership", "rule", "    return OwnsBot(caller, bot);", "    return true;"),
]


def run_unit(header_name, header_text, test_file):
    """Compile the real unit test against the given pure header text; True when every check passes."""
    with tempfile.TemporaryDirectory() as tmp:
        holder = Path(tmp) / "host" / "player"
        holder.mkdir(parents=True)
        (holder / "TbPlayerAuthPure.h").write_text(read(PLAYER / "TbPlayerAuthPure.h"))
        (holder / "TbPlayerReviveRulePure.h").write_text(read(PLAYER / "TbPlayerReviveRulePure.h"))
        (holder / header_name).write_text(header_text)
        exe = Path(tmp) / "unit"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-I", tmp, str(test_file), "-o", str(exe)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout


if __name__ == "__main__":
    if os.environ.get("PLAYER_CMD_MUTATE") == "1":
        for name, header, original, mutant in MUTANTS:
            header_name = "TbPlayerAuthPure.h" if header == "auth" else "TbPlayerReviveRulePure.h"
            test_file = TEST_AUTH if header == "auth" else TEST_RULE
            text = read(PLAYER / header_name)
            if text.count(original) != 1:
                print(f"ERROR: {name}: anchor found {text.count(original)} times, expected 1", file=sys.stderr)
                sys.exit(1)
            passed, out = run_unit(header_name, text.replace(original, mutant, 1), test_file)
            if passed:
                print(f"ERROR: mutation survived: {name}", file=sys.stderr)
                sys.exit(1)
            print(f"MUTATION CAUGHT: {name}")
        sys.exit(0)
    unittest.main()
