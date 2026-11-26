#!/usr/bin/env python3
"""Wiring pins for #42 round 2: the quest-target group offer is called from BotMgr, its keys are off by default and clamped,
and its host service only gathers facts and acts.

The decisions are pure and exercised by forever/tools/test_quest_offer_pure.cpp (round 1 plus the config clamp); these pins
read the sources and prove the live half stays where the spec puts it:
  * the pure header stays core-free and carries the six keys, their defaults, ranges and the clamp;
  * BotMgr reads and clamps the six keys, defaults the switch to off, ticks the service beside the pool-share pass in the
    slice-only block, and forgets a character on logout;
  * the host header exposes the tick and the two forget hooks; the service holds no database call and takes no core change;
  * the service offers with the core's own invite shape (AddLeaderInvite/AddInvite + PartyInvite + SendDirectMessage) and
    the spec's whisper, accepts with ChangeLeader + BindQuestBuddy, releases with RemoveFromGroup + ReturnToFreeKit, and
    only ever considers pool bots;
  * the conf template documents the six keys with their defaults and keeps the switch OFF;
  * the manual names the feature and the key;
  * slice_gen_context.py --check is still clean and the pure rule test builds with its own g++ line and passes.

Run: python3 -m unittest forever/tools/test_quest_offer_wiring.py
Mutations: QUEST_OFFER_MUTATE=1 python3 -m unittest forever/tools/test_quest_offer_wiring.py   (every pin must then fail)
"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE = "forever/src/host/TbQuestOfferPure.h"
HOST = "forever/src/host/TbHostQuestOffer.cpp"
HOST_H = "forever/src/host/TbHostQuestOffer.h"
MGR = "forever/src/TbBotMgr.cpp"
MGR_H = "forever/src/TbBotMgr.h"
CONF = "forever/conf/tortoisebots.conf.dist"
CMAKE = "CMakeLists.txt"
DOC_SETTINGS = "docs/server/settings/world-population.md"
DOC_SOCIAL = "docs/world/social.md"

FILES = (PURE, HOST, HOST_H, MGR, MGR_H, CONF, CMAKE, DOC_SETTINGS, DOC_SOCIAL)

# The six keys, their documented defaults and the ranges the pure rule clamps to.
KEYS = [
    ("TortoiseBots.World.QuestGroupOffer", "0", None),
    ("TortoiseBots.World.QuestGroupOffer.RangeYd", "30", ("kMinRangeYd", "kMaxRangeYd")),
    ("TortoiseBots.World.QuestGroupOffer.PlayerCooldownMin", "30", ("kMinPlayerCooldownMin", "kMaxPlayerCooldownMin")),
    ("TortoiseBots.World.QuestGroupOffer.BotCooldownMin", "10", ("kMinBotCooldownMin", "kMaxBotCooldownMin")),
    ("TortoiseBots.World.QuestGroupOffer.InviteExpireSec", "60", ("kMinInviteExpireSec", "kMaxInviteExpireSec")),
    ("TortoiseBots.World.QuestGroupOffer.MaxMinutes", "30", ("kMinMaxMinutes", "kMaxMaxMinutes")),
]


def sources(overrides=None):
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
def check_pure_is_core_free(src):
    pure = src[PURE]
    assert '#include "' not in pure, "the rule must not include a core header"
    for symbol in (
        "struct QuestOfferConfig", "ClampQuestOfferConfig", "kDefaultRangeYd", "kDefaultPlayerCooldownMin",
        "kDefaultBotCooldownMin", "kDefaultInviteExpireSec", "kDefaultMaxMinutes", "struct PlayerFacts", "struct BotFacts",
        "PlayerEligible", "BotEligible", "PickBot", "CooldownOk", "InviteExpired", "RememberVictim",
        "VictimMemoryValid", "ShouldRelease", "ReleaseReason", "OfferLine", "kReleaseLine", "kScanIntervalMs",
        "kMaxOffersPerScan",
    ):
        assert symbol in pure, symbol
    assert "std::clamp(config.rangeYd" in pure, "the range is clamped"
    assert "std::clamp(config.playerCooldownMin" in pure and "std::clamp(config.maxMinutes" in pure, "the numbers are clamped"


def check_bot_mgr(src):
    mgr = src[MGR]
    hdr = src[MGR_H]
    assert '#include "host/TbHostQuestOffer.h"' in mgr, "the manager ticks the service"
    assert '#include "host/TbQuestOfferPure.h"' in hdr, "the core-free rule is what the manager knows"
    assert "tbhost::quest_offer::QuestOfferConfig GetQuestOfferConfig() const" in hdr
    assert "bool BindQuestBuddy(ObjectGuid botGuid, ObjectGuid playerGuid)" in hdr
    assert "void ReturnToFreeKit(ObjectGuid botGuid)" in hdr
    assert "bool HasBrain(ObjectGuid characterGuid) const" in hdr
    assert "bool questBuddy" in hdr, "the buddy flag is on the bot record"

    load = func(mgr, "void BotMgr::LoadConfig(")
    for key, _default, _range in KEYS:
        assert '"%s"' % key in load, key
    assert 'GetBoolDefault("TortoiseBots.World.QuestGroupOffer", false)' in load, "the switch defaults to off"
    assert "_questOfferConfig = tbhost::quest_offer::ClampQuestOfferConfig(questOffer);" in load, "every number goes through the clamp"

    # The tick sits beside TickQuestGroups, in the slice-only block (the host cpp is compiled there only).
    update = func(mgr, "void BotMgr::Update(")
    tail = update[update.index("TickQuestGroups(diff);"):]
    assert "tbhost::quest_offer::Tick(diff);" in tail, "the service is ticked from BotMgr::Update"
    assert tail.index("#if defined(TORTOISEBOTS_SLICE1)") < tail.index("tbhost::quest_offer::Tick(diff);"), "slice-guarded"

    # The logout hook runs for every character, before the manager's own early return for a real player.
    logout = func(mgr, "void BotMgr::OnPlayerLogout(")
    assert "tbhost::quest_offer::ForgetBot(leaving)" in logout and "tbhost::quest_offer::ForgetPlayer(leaving)" in logout
    assert logout.index("tbhost::quest_offer::ForgetPlayer(leaving)") < logout.index("auto itr = _bots.find(leaving);"), \
        "a real player's forget must run before the bot-only early return"

    bind = func(mgr, "bool BotMgr::BindQuestBuddy(")
    assert "BindMaster(itr->second, playerGuid)" in bind and "questBuddy = true" in bind
    release = func(mgr, "void BotMgr::ReturnToFreeKit(")
    assert "bot.master = ObjectGuid::Empty" in release and "bot.free = true" in release
    assert "bot.questBuddy = false" in release, "the reason for the binding goes with it"
    assert "engine::BindMaster(bot.brain.get(), nullptr)" in release, "the engine's master pointer goes first"
    assert "engine::ReapplyStrategies(bot.brain.get(), true)" in release, "the free kit comes back"


def check_host_header(src):
    hdr = src[HOST_H]
    assert "void Tick(std::uint32_t diff);" in hdr
    assert "void ForgetPlayer(ObjectGuid guid);" in hdr
    assert "void ForgetBot(ObjectGuid guid);" in hdr
    assert "Slice OFF" in hdr, "the absent build is stated"


def check_host_service(src):
    host = src[HOST]
    # Only a pool bot that is still free is ever offered; the pure rule repeats it, the host never skips that filter.
    assert "manager.IsPoolBot(guid)" in host, "the scan is over pool bots"
    assert "manager.FindBot(" in host
    # The offer uses the core's own invite shape and the spec's text, and its guards the pure facts do not cover.
    assert "new Group()" in host and "AddLeaderInvite(bot)" in host and "AddInvite(player)" in host
    assert "WorldPackets::Party::PartyInvite invite;" in host and "invite.Initialize(bot, 0, true);" in host
    assert "player->SendDirectMessage(invite.Write());" in host
    assert '#include "World.h"' in host, "sWorld and the config enums come from World.h"
    assert "CONFIG_ALLOW_GM_GROUP" in host and "player->IsGameMaster()" in host, "the core's GM guard"
    assert "CONFIG_PARTY_LEVEL_REQ" in host and "HasFriend(bot->GetGUID())" in host, "the core's level guard"
    assert "CoreAllowsInvite(player, bot)" in host
    assert "OfferLine(creature->Name)" in host, "the whisper is the policy's line"
    # The world pass is bounded and map-local: never every bot for every player.
    assert "kMaxCandidateChecks" in host
    assert "bots.find(player->GetMapId())" in host, "a player only walks its own map's bots"
    scan = func(host, "void Scan(QuestOfferConfig const& config)")
    assert "checks = kMaxCandidateChecks" in scan, "the pass has a hard budget"
    assert "if (!checks)" in func(host, "bool TryOffer("), "the budget stops the candidate walk"
    assert "g_offerCursor" in scan, "the offer pass rotates so nobody starves"
    # The accept: the player leads, the bot is bound as his buddy.
    assert "group->ChangeLeader(player->GetGUID());" in host
    assert "BindQuestBuddy(botGuid, player->GetGUID())" in host
    # The release: the bot leaves the party, says the line, and goes back to the pool kit.
    assert "bot->RemoveFromGroup(GROUP_REMOVEMETHOD_LEAVE);" in host
    assert "bot->Whisper(kReleaseLine, LANG_UNIVERSAL, player);" in host
    assert "ReturnToFreeKit(botGuid)" in host
    # The invite is taken down through the core, never left to dangle.
    assert "bot->UninviteFromGroup()" in host
    # The decisions are the pure rule's.
    for symbol in ("PlayerEligible(", "BotEligible(", "PickBot(", "CooldownOk(", "InviteExpired(", "ShouldRelease(",
                   "RememberVictim(", "VictimMemoryValid(", "RecordOffer(", "RecordBotOffer(", "kScanIntervalMs"):
        assert symbol in host, symbol
    tick = func(host, "void Tick(std::uint32_t diff)")
    assert "g_elapsedMs < kScanIntervalMs" in tick, "the scan interval is the policy's"
    # Memory only: no database call in the live half (tools/test_forever_no_direct_queries.py is the authority).
    plain = strip_comments(host)
    for word in ("Database.", "Database->", "Query(", "PQuery(", "Execute("):
        assert word not in plain, word


def check_conf(src):
    conf = src[CONF]
    for key, default, _range in KEYS:
        assert "#    %s\n" % key in conf, key
        assert "\n%s = %s\n" % (key, default) in conf, (key, default)
    assert "\nTortoiseBots.World.QuestGroupOffer = 0\n" in conf, "the switch is documented OFF until the live rows prove it"


def check_docs(src):
    settings = src[DOC_SETTINGS]
    for key, default, _range in KEYS:
        assert "`%s`" % key in settings, key
    assert "| `TortoiseBots.World.QuestGroupOffer` | `0` |" in settings, "the manual says it is off"
    social = src[DOC_SOCIAL]
    assert "TortoiseBots.World.QuestGroupOffer" in social
    assert "We're both after" in social, "the player-visible whisper is documented"
    assert "Got what I needed, thanks!" in social, "the release line is documented"


def check_ranges_are_wired(src):
    pure = src[PURE]
    load = func(src[MGR], "void BotMgr::LoadConfig(")
    for _key, _default, ranges in KEYS:
        if not ranges:
            continue
        for name in ranges:
            assert "inline constexpr uint32_t %s" % name in pure, name
            assert "tbhost::quest_offer::%s" % name in load, name


def check_cmake_globs_a_slice_only_host(src):
    cmake = src[CMAKE]
    assert "host/TbHost[^/]*)\\\\.cpp$" in cmake or "host/TbHost[^/]*)\\.cpp$" in cmake, "the host glob the file rides on"
    assert "forever/src/host/TbHost*.cpp" in cmake


def check_generator_is_clean():
    proc = subprocess.run([sys.executable, str(ROOT / "forever/tools/slice_gen_context.py"), "--check"],
                          capture_output=True, text=True, timeout=180)
    assert proc.returncode == 0, proc.stdout + proc.stderr


class QuestOfferWiring(unittest.TestCase):
    def test_the_pure_rule_is_core_free_and_complete(self):
        check_pure_is_core_free(sources())

    def test_bot_mgr_reads_clamps_ticks_and_forgets(self):
        check_bot_mgr(sources())

    def test_the_host_header_names_the_tick_and_the_hooks(self):
        check_host_header(sources())

    def test_the_host_service_offers_binds_and_releases(self):
        check_host_service(sources())

    def test_the_conf_documents_the_six_keys(self):
        check_conf(sources())

    def test_the_manual_names_the_feature(self):
        check_docs(sources())

    def test_every_documented_range_is_the_pure_rule(self):
        check_ranges_are_wired(sources())

    def test_the_host_file_is_built_by_the_slice_only(self):
        check_cmake_globs_a_slice_only_host(sources())

    def test_the_generator_is_still_clean(self):
        check_generator_is_clean()

    def test_the_pure_rule_test_compiles_and_passes(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        exe = pathlib.Path(tempfile.mkdtemp()) / "test_quest_offer_pure"
        build = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), "-I", str(ROOT / "forever/src"),
             str(ROOT / "forever/tools/test_quest_offer_pure.cpp"), "-o", str(exe)],
            capture_output=True, text=True, timeout=300)
        self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("checks passed", run.stdout)


@unittest.skipUnless(os.environ.get("QUEST_OFFER_MUTATE") == "1", "mutations are run on purpose: QUEST_OFFER_MUTATE=1")
class QuestOfferMutations(unittest.TestCase):
    """Each broken tree must fail the pin that guards it."""

    def assertFails(self, check, src):
        with self.assertRaises(AssertionError):
            check(src)

    def test_default_on(self):
        overrides = {
            CONF: (ROOT / CONF).read_text().replace(
                "\nTortoiseBots.World.QuestGroupOffer = 0\n", "\nTortoiseBots.World.QuestGroupOffer = 1\n"),
            MGR: (ROOT / MGR).read_text().replace(
                'GetBoolDefault("TortoiseBots.World.QuestGroupOffer", false)',
                'GetBoolDefault("TortoiseBots.World.QuestGroupOffer", true)'),
        }
        self.assertFails(check_conf, sources(overrides))
        self.assertFails(check_bot_mgr, sources(overrides))

    def test_tick_dropped(self):
        overrides = {MGR: (ROOT / MGR).read_text().replace("    tbhost::quest_offer::Tick(diff);\n", "")}
        self.assertFails(check_bot_mgr, sources(overrides))

    def test_logout_forget_after_early_return(self):
        mgr = (ROOT / MGR).read_text()
        block = ("#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1\n"
                 "    // #42: the offer memory and any quest-buddy binding go with the character. A buddy's player is released here, before the\n"
                 "    // early return below: a real player is not in `_bots`, and the bot must still get back to the pool.\n"
                 "    if (IsKnownBot(leaving))\n"
                 "        tbhost::quest_offer::ForgetBot(leaving);\n"
                 "    else\n"
                 "        tbhost::quest_offer::ForgetPlayer(leaving);\n"
                 "#endif\n\n")
        assert block in mgr
        moved = mgr.replace(block, "")
        early = ("    auto itr = _bots.find(leaving);\n"
                 "    if (itr == _bots.end())\n"
                 "        return;\n")
        assert early in moved
        moved = moved.replace(early, early + "    tbhost::quest_offer::ForgetPlayer(leaving);\n    tbhost::quest_offer::ForgetBot(leaving);\n", 1)
        self.assertFails(check_bot_mgr, sources({MGR: moved}))

    def test_bot_never_leaves_the_party(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace(
            "        bot->RemoveFromGroup(GROUP_REMOVEMETHOD_LEAVE);\n", "")}
        self.assertFails(check_host_service, sources(overrides))

    def test_free_kit_not_restored(self):
        overrides = {MGR: (ROOT / MGR).read_text().replace(
            "    bot.free = true;\n    bot.useEngine = true;\n    if (bot.brain)\n        engine::ReapplyStrategies(bot.brain.get(), true);\n",
            "")}
        self.assertFails(check_bot_mgr, sources(overrides))

    def test_no_clamp(self):
        overrides = {MGR: (ROOT / MGR).read_text().replace(
            "_questOfferConfig = tbhost::quest_offer::ClampQuestOfferConfig(questOffer);",
            "_questOfferConfig = questOffer;")}
        self.assertFails(check_bot_mgr, sources(overrides))

    def test_host_queries_the_database(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace(
            "    std::uint64_t const nowSec = NowSec();\n",
            "    std::uint64_t const nowSec = NowSec();\n    WorldDatabase.Query(\"SELECT 1\");\n")}
        self.assertFails(check_host_service, sources(overrides))

    def test_core_guards_dropped(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace(
            "    if (!CoreAllowsInvite(player, bot))\n        return false;\n", "")}
        self.assertFails(check_host_service, sources(overrides))

    def test_unbounded_scan(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace(
            "std::uint32_t checks = kMaxCandidateChecks;", "std::uint32_t checks = 0xFFFFFFFFu;")}
        self.assertFails(check_host_service, sources(overrides))

    def test_scan_walks_every_map(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace(
            "    auto const found = bots.find(player->GetMapId());\n    if (found == bots.end())\n        return false;\n",
            "")}
        self.assertFails(check_host_service, sources(overrides))

    def test_owned_bots_considered(self):
        overrides = {HOST: (ROOT / HOST).read_text().replace("manager.IsPoolBot(guid)", "manager.IsBot(guid)")}
        self.assertFails(check_host_service, sources(overrides))


if __name__ == "__main__":
    unittest.main()
