#!/usr/bin/env python3
"""Wiring pins for the restored player chat surface (`.bot command`, `status`, `lease`, `cc`, `ready`,
`loot`, `focus`, `release`, `corpse run`, `learn`).

The core cannot run here, so these pins prove the live half keeps the contract the pure parser
(tools/test_player_chat_verbs.cpp) covers: the verbs ride Dispatch, the proxy feeds the named bot
through the whisper admission path, `cc`/`ready` resolve one bot, and the reads come from the host's
own session and lease tables.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"
PLAYER = SRC / "host" / "player"


def read(path):
    return Path(path).read_text()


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


class ChatSurfaceWiring(unittest.TestCase):
    def setUp(self):
        self.cmd = read(PLAYER / "TbPlayerCmd.cpp")
        self.ops = read(PLAYER / "TbPlayerOps.cpp")
        self.pure = read(PLAYER / "TbPlayerChatVerbsPure.h")
        self.addon_cpp = read(SRC / "host" / "TbAddonVerbs.cpp")
        self.addon_pure = read(SRC / "host" / "TbAddonVerbsPure.h")

    def test_dispatch_routes_every_restored_verb(self):
        body = function_body(self.cmd, r"bool Dispatch\(Player\* player, std::string_view rest\)\s*\{")
        routes = {
            "command": "HandleCommandProxy",
            "status": "HandleStatus",
            "lease": "HandleLease",
            "cc": "playerops::HandleCc",
            "ready": "playerops::HandleReady",
            "loot": "playerops::HandleLoot",
            "focus": "playerops::HandleFocus",
            "release": "playerops::HandleUpkeepOrder",
            "corpse": "playerops::HandleCorpseRun",
            "corpserun": "playerops::HandleCorpseRun",
            "learn": "playerops::HandleUpkeepOrder",
        }
        for verb, handler in routes.items():
            self.assertIn(f'verb == "{verb}"', body)
            self.assertIn(handler, body)

    def test_command_proxy_feeds_the_whisper_path(self):
        body = function_body(self.cmd, r"bool HandleCommandProxy\(.*?\)\s*\{")
        self.assertIn("playercmd::ParseForward", body)
        self.assertIn("ResolveBot(request.bot, bot, code)", body)
        self.assertIn("Decide(caller, facts, Tier::Tactical)", body)
        self.assertIn("chatin::Hear(bot, player, chatin::KindWhisper, request.words)", body)
        self.assertIn('"TortoiseBots: command " + bot->GetName() + ": ok forwarded: "', body)
        # The refusal is the whisper path's own code, not a generic failure.
        self.assertIn("chatin::CodeName(delivered.code)", body)

    def test_single_bot_cc_builds_the_executor_intent(self):
        body = function_body(self.ops, r"bool HandleCc\(.*?\)\s*\{")
        self.assertIn("playercmd::ParseCc", body)
        self.assertIn("playercmd::CcIntent(request)", body)
        self.assertIn('RunActionForPlayer(player, "cc"', body)
        # The mark and the bot name survive in the intent the executor parses.
        pure = read(PLAYER / "TbPlayerChatVerbsPure.h")
        cc = function_body(pure, r"inline std::string CcIntent\(CcRequest const& request\)\s*\{")
        self.assertIn('"cc " + request.mark', cc)
        self.assertIn('" " + request.bot', cc)

    def test_ready_answers_from_one_bot(self):
        body = function_body(self.ops, r"bool HandleReady\(.*?\)\s*\{")
        self.assertIn("playercmd::ParseBotName", body)
        self.assertIn('RunActionForPlayer(player, "ready", "ready", request.bot)', body)

    def test_status_reads_the_host_state(self):
        body = function_body(self.cmd, r"bool HandleStatus\(.*?\)\s*\{")
        for field in ("LifecycleWord(guid)", "BrainWord(guid)", "MoveWord(guid)", "MasterOf(guid)", "FocusMarkOf(bot"):
            self.assertIn(field, body)
        self.assertIn('", focus " + focus', body)
        self.assertIn('", master " + masterWord', body)

    def test_lease_reads_the_activity_table(self):
        body = function_body(self.cmd, r"bool HandleLease\(.*?\)\s*\{")
        self.assertIn("BotMgr::Instance().BotGuids()", body)
        self.assertIn("BotActivityLeaseManager::Instance().GetActivity(", body)
        self.assertIn("BotActivityName(activity)", body)
        self.assertIn("VisibleToCaller(player, bot)", body)

    def test_focus_writes_and_saves_the_rti_value(self):
        body = function_body(self.ops, r"bool HandleFocus\(.*?\)\s*\{")
        self.assertIn("playercmd::ParseFocus", body)
        self.assertIn("ai::DecideFocusOrder", body)
        self.assertIn("SetFocusMarkOf(bot, mark)", body)
        mark = function_body(self.ops, r"bool SetFocusMarkOf\(Player\* bot, std::string const& mark\)\s*\{")
        self.assertIn('GetValue<std::string>("rti")', mark)
        self.assertIn("rti->Set(mark)", mark)
        self.assertIn("sPlayerbotDbStore.Save(ai)", mark)

    def test_addon_advertises_the_restored_words(self):
        verbs = function_body(self.addon_pure, r"inline std::vector<std::string> PassthroughVerbs\(\)\s*\{")
        for verb in ("status", "lease", "command", "cc", "ready", "loot", "focus", "release", "corpse", "corpserun",
                     "learn"):
            self.assertIn(f'"{verb}"', verbs)
            self.assertIn(f'addon::RegisterVerb("{verb}"', self.addon_cpp)


if __name__ == "__main__":
    unittest.main()
