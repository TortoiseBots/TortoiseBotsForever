#!/usr/bin/env python3
"""Wiring test for the join-by-whisper guild request round 2 (TBF #30).
No build tree, no network, no core.

Run:
  python3 -m unittest forever/tools/test_guild_request_r2_wiring.py
  python3 forever/tools/test_guild_request_r2_wiring.py

The pure policy test is compiled and run by test_guild_request_wiring.py.
"""
import os
import re
import unittest

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def code_only(text):
    return re.sub(r"//[^\n]*", "", text)


BOTMGR = read("forever/src/TbBotMgr.cpp")
BOTMGR_H = read("forever/src/TbBotMgr.h")
JOIN = read("forever/src/host/TbHostGuildJoin.cpp")
HOST_GUILD = read("forever/src/host/TbHostGuild.cpp")
REQUEST_PURE_H = read("forever/src/host/TbHostGuildRequestPure.h")
INVITE_PURE_H = read("forever/src/host/TbHostGuildInvitePure.h")
CONF = read("forever/conf/tortoisebots.conf.dist")
TB_DOCS = read("forever/docs/TB-COMMANDS.md")
WHISPERS_DOCS = read("docs/play/commands/whispers.md")
WORLD_POP_DOCS = read("docs/server/settings/world-population.md")
CATALOG = read("forever/src/host/TbTextCatalog.h")


def handle_body(text):
    body = code_only(text).split("bool HandleJoinRequest(Player* bot, Player* asker, std::string const& text)", 1)
    if len(body) != 2:
        raise AssertionError("TbHostGuildJoin.cpp lost HandleJoinRequest")
    return body[1].split("\n} // namespace guildjoin", 1)[0]


def invite_by_name_body(text):
    body = code_only(text).split("InviteOutcome InviteByName(", 1)
    if len(body) != 2:
        raise AssertionError("TbHostGuild.cpp lost InviteByName")
    return body[1].split("\nbool AcceptInvite(", 1)[0]


def classify_pool_ownership_body(text):
    body = code_only(text).split("PoolOwnership ClassifyPoolOwnership(", 1)
    if len(body) != 2:
        raise AssertionError("TbHostGuild.cpp lost ClassifyPoolOwnership")
    return body[1].split("\nbool IsPoolCharacter(", 1)[0]


def check(botmgr, botmgr_h, join, host_guild, request_pure_h, invite_pure_h, conf, tb_docs, whispers_docs, world_pop_docs, catalog):
    hook = handle_body(join)

    # ---- Ledger wiring and order ----
    for call in ("Ledger().Resolve(", "Ledger().DeclinedRecently(", "Ledger().GuildBusy(", "Ledger().RecordInvite("):
        if call not in hook:
            raise AssertionError("HandleJoinRequest must call %s" % call)

    if hook.index("Ledger().Resolve(") < hook.index("RequestTimes().Admit("):
        raise AssertionError("Ledger().Resolve must run after RequestTimes().Admit")

    if "if (!tbhost::guild::InviteSucceeded(outcome))" not in hook:
        raise AssertionError("HandleJoinRequest must check InviteSucceeded(outcome)")
    after_ok = hook.split("if (!tbhost::guild::InviteSucceeded(outcome))", 1)[1]
    if "Ledger().RecordInvite(" not in after_ok:
        raise AssertionError("Ledger().RecordInvite must sit after the InviteSucceeded(outcome) refusal branch")
    if "Ledger().RecordInvite(" in hook.split("if (!tbhost::guild::InviteSucceeded(outcome))", 1)[0]:
        raise AssertionError("Ledger().RecordInvite must not run before the refusal check")

    # ---- Level & ledger facts ----
    if "facts.askerLevel = asker->GetLevel();" not in hook:
        raise AssertionError("HandleJoinRequest must set facts.askerLevel = asker->GetLevel()")
    if "facts.minLevel = mgr.GuildAcceptPlayersMinLevel();" not in hook:
        raise AssertionError("HandleJoinRequest must set facts.minLevel = mgr.GuildAcceptPlayersMinLevel()")
    if "Ledger().DeclinedRecently(askerKey, guildId, nowMs)" not in hook:
        raise AssertionError("HandleJoinRequest must pass Ledger().DeclinedRecently(askerKey, guildId, nowMs)")
    if "Ledger().GuildBusy(guildId, nowMs)" not in hook:
        raise AssertionError("HandleJoinRequest must pass Ledger().GuildBusy(guildId, nowMs)")

    # ---- Silent repeats are not logged ----
    if "if (facts.rateLimited)" not in hook:
        raise AssertionError("HandleJoinRequest must keep the rateLimited branch")
    rate_block = hook.split("if (facts.rateLimited)", 1)[1].split("return true;", 1)[0]
    if "TC_LOG" in rate_block:
        raise AssertionError("the rate-limited silent branch must not call TC_LOG")

    # ---- InviteByName precheck & IsPoolCharacter cache ----
    if "ClassifyInvitePrecheck(" not in invite_by_name_body(host_guild):
        raise AssertionError("InviteByName must call ClassifyInvitePrecheck(")
    pool_body = classify_pool_ownership_body(host_guild)
    if "PoolVerdicts().Find(" not in pool_body or "PoolVerdicts().Store(" not in pool_body:
        raise AssertionError("ClassifyPoolOwnership must check and populate PoolVerdicts()")
    # A failed login-database lookup is not a verdict, but it is remembered for a short window so a database that is
    # down is not asked about the same account on every caller.
    if "AccountMgr::GetName(" not in pool_body:
        raise AssertionError("ClassifyPoolOwnership must resolve the account name through AccountMgr::GetName")
    if pool_body.find("FailureKnown(") > pool_body.find("AccountMgr::GetName("):
        raise AssertionError("ClassifyPoolOwnership must consult the failure window before the account lookup")
    for pin in ("PoolVerdicts().FailureKnown(accountId, nowMs)", "PoolVerdicts().StoreFailure(accountId, nowMs)"):
        if pin not in pool_body:
            raise AssertionError("ClassifyPoolOwnership must remember a failed lookup and honour its window (%s)" % pin)
    failed_lookup = pool_body.split("if (!AccountMgr::GetName(accountId, accountName))", 1)
    if len(failed_lookup) != 2 or "PoolOwnership::Unknown" not in failed_lookup[1].split("}", 1)[0]:
        raise AssertionError("a failed account lookup must stay Unknown, never become a player verdict")

    # ---- MinLevel config, accessor, template and docs ----
    code_botmgr = code_only(botmgr)
    if not re.search(
        r'std::clamp<int32>\(\s*sConfigMgr->GetIntDefault\(\s*"TortoiseBots\.World\.GuildAcceptPlayers\.MinLevel"\s*,\s*10\s*\)\s*,\s*1\s*,\s*255\s*\)',
        code_botmgr,
    ):
        raise AssertionError("BotMgr::LoadConfig must read TortoiseBots.World.GuildAcceptPlayers.MinLevel with fallback 10 clamped 1..255")
    if "GuildAcceptPlayersMinLevel()" not in code_only(botmgr_h):
        raise AssertionError("BotMgr must expose GuildAcceptPlayersMinLevel()")
    if re.search(r"^TortoiseBots\.World\.GuildAcceptPlayers\.MinLevel = 10$", conf, re.M) is None:
        raise AssertionError("tortoisebots.conf.dist must set TortoiseBots.World.GuildAcceptPlayers.MinLevel = 10")

    for doc_name, doc_text in (("forever/docs/TB-COMMANDS.md", tb_docs),
                               ("docs/play/commands/whispers.md", whispers_docs),
                               ("docs/server/settings/world-population.md", world_pop_docs)):
        if "GuildAcceptPlayers.MinLevel" not in doc_text:
            raise AssertionError("%s must mention GuildAcceptPlayers.MinLevel" % doc_name)

    for key in ("tb_guild_req_too_low", "tb_guild_req_declined_recently", "tb_guild_req_guild_busy"):
        if key not in join:
            raise AssertionError("TbHostGuildJoin.cpp must answer with the %r text" % key)

    for text in ("We take members from level {1}.",
                 "You turned down our invite; ask again in a few minutes.",
                 "We have sent many invites lately; try again in a few minutes."):
        if text not in catalog:
            raise AssertionError("TbTextCatalog.h is missing answer text %r" % text)

    # ---- No direct DB queries & core-free pure headers ----
    for name, text in (("TbHostGuildRequestPure.h", request_pure_h),
                       ("TbHostGuildInvitePure.h", invite_pure_h),
                       ("TbHostGuildJoin.cpp", join)):
        for forbidden in ("Database", "Query(", "LoginDatabase", "CharacterDatabase", "WorldDatabase"):
            if forbidden in text:
                raise AssertionError("%s must make no direct database query (%s)" % (name, forbidden))
    for name, text in (("TbHostGuildRequestPure.h", request_pure_h),
                       ("TbHostGuildInvitePure.h", invite_pure_h)):
        for inc in re.findall(r'#include\s+([<"])([^>"]+)', text):
            if inc[0] == '"' and not inc[1].endswith("Pure.h"):
                raise AssertionError("%s must stay core-free (it includes %s)" % (name, inc[1]))


class GuildRequestR2Wiring(unittest.TestCase):
    def test_wiring_intact(self):
        check(BOTMGR, BOTMGR_H, JOIN, HOST_GUILD, REQUEST_PURE_H, INVITE_PURE_H,
              CONF, TB_DOCS, WHISPERS_DOCS, WORLD_POP_DOCS, CATALOG)

    def test_mutations_fail(self):
        base = [BOTMGR, BOTMGR_H, JOIN, HOST_GUILD, REQUEST_PURE_H, INVITE_PURE_H,
                CONF, TB_DOCS, WHISPERS_DOCS, WORLD_POP_DOCS, CATALOG]
        mutations = [
            # drop Resolve
            (2, JOIN.replace("Ledger().Resolve(", "NoResolve(")),
            # drop RecordInvite
            (2, JOIN.replace("Ledger().RecordInvite(", "NoRecordInvite(")),
            # move RecordInvite before the refusal branch
            (2, JOIN.replace("if (!tbhost::guild::InviteSucceeded(outcome))",
                             "Ledger().RecordInvite(askerKey, guildId, nowMs);\n        if (!tbhost::guild::InviteSucceeded(outcome))")
                 .replace("        Ledger().RecordInvite(askerKey, guildId, nowMs);\n        WhisperRequestAnswer(bot, asker, RequestVerdict::Invite",
                          "        WhisperRequestAnswer(bot, asker, RequestVerdict::Invite")),
            # replace GuildBusy with false
            (2, JOIN.replace("Ledger().GuildBusy(guildId, nowMs)", "false")),
            # replace DeclinedRecently with false
            (2, JOIN.replace("Ledger().DeclinedRecently(askerKey, guildId, nowMs)", "false")),
            # drop askerLevel fill
            (2, JOIN.replace("facts.askerLevel = asker->GetLevel();", "")),
            # MinLevel fallback 10 -> 1
            (0, BOTMGR.replace('GetIntDefault("TortoiseBots.World.GuildAcceptPlayers.MinLevel", 10)',
                               'GetIntDefault("TortoiseBots.World.GuildAcceptPlayers.MinLevel", 1)')),
            # template 10 -> 1
            (6, CONF.replace("TortoiseBots.World.GuildAcceptPlayers.MinLevel = 10",
                             "TortoiseBots.World.GuildAcceptPlayers.MinLevel = 1")),
            # key name misspelled
            (0, BOTMGR.replace('"TortoiseBots.World.GuildAcceptPlayers.MinLevel"',
                               '"TortoiseBots.World.GuildAcceptPlayers.MinLvl"')),
            # re-add a TC_LOG_INFO in the silent block
            (2, JOIN.replace("if (facts.rateLimited)\n    {\n",
                             "if (facts.rateLimited)\n    {\n        TC_LOG_INFO(\"tortoisebots\", \"silent\");\n")),
            # ClassifyInvitePrecheck( replaced
            (3, HOST_GUILD.replace("ClassifyInvitePrecheck(", "NoPrecheck(")),
            # cache Store call removed
            (3, HOST_GUILD.replace("PoolVerdicts().Store(", "NoStore(")),
            # the failure window no longer consulted before the lookup
            (3, HOST_GUILD.replace("PoolVerdicts().FailureKnown(accountId, nowMs)", "false")),
            # a failed lookup no longer remembered
            (3, HOST_GUILD.replace("PoolVerdicts().StoreFailure(accountId, nowMs);", "")),
            # a failed lookup turned into a player verdict
            (3, HOST_GUILD.replace("PoolVerdicts().StoreFailure(accountId, nowMs);\n        return PoolOwnership::Unknown;",
                                   "PoolVerdicts().StoreFailure(accountId, nowMs);\n        return PoolOwnership::Player;")),
            # one answer text removed
            (10, CATALOG.replace("You turned down our invite; ask again in a few minutes.", "Declined.")),
            # one answer no longer goes through its own text
            (2, JOIN.replace('tbtext::Whisper(bot, asker, "tb_guild_req_guild_busy");',
                             'tbtext::Whisper(bot, asker, "tb_guild_req_full");')),
            # the docs row removed
            (9, WORLD_POP_DOCS.replace("GuildAcceptPlayers.MinLevel", "GuildAcceptPlayers.MinLvl")),
            # a WorldDatabase.Query comment in the pure header
            (4, REQUEST_PURE_H + "\n// WorldDatabase.Query(\"SELECT 1\");\n"),
        ]
        for i, (slot, mutation) in enumerate(mutations):
            args = list(base)
            if mutation == args[slot]:
                raise AssertionError("mutation %d changed nothing" % i)
            args[slot] = mutation
            with self.assertRaises(AssertionError, msg="mutation %d was not caught" % i):
                check(*args)


if __name__ == "__main__":
    unittest.main()