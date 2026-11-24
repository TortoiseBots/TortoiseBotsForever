#!/usr/bin/env python3
"""Wiring pins for the module's ForeverLua bot provider (host/TbLuaBots.{h,cpp}, TbLuaBotsPure.h) and its mapping test.

Run:
  python3 -m unittest forever/tools/test_lua_bots_wiring.py
  python3 forever/tools/test_lua_bots_wiring.py --mutate

The pure mapping is compiled and run from test_lua_bots_check.cpp; the pins below cover what a source test can: the
slice/engine guards, the CMake option, the one registration and the never-unregister rule, every field the engine's
BotProvider.h names, and that the snapshot comes from the host tables (no database, no core header in the pure half).
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS = ROOT / "forever" / "tools"
PURE = (ROOT / "forever/src/host/TbLuaBotsPure.h").read_text()
HEADER = (ROOT / "forever/src/host/TbLuaBots.h").read_text()
CPP = (ROOT / "forever/src/host/TbLuaBots.cpp").read_text()
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
CMAKE = (ROOT / "CMakeLists.txt").read_text()
H3 = (ROOT / "forever/src/host/TbH3.h").read_text()
PARTY = (ROOT / "forever/src/host/TbPartyState.cpp").read_text()
BOTMGR = (ROOT / "forever/src/TbBotMgr.h").read_text()
CHECK_CPP = TOOLS / "test_lua_bots_check.cpp"

GUARD = "#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1 && defined(TBF_WITH_FOREVER_LUA) && TBF_WITH_FOREVER_LUA"


def check_scripts_registration(scripts_src):
    if scripts_src.count("TortoiseBots::luabots::Register();") != 1:
        raise AssertionError("AddSC_tortoisebots must call luabots::Register() exactly once")
    if "TortoiseBots::luabots::Shutdown();" not in scripts_src:
        raise AssertionError("the world script's OnShutdown must call luabots::Shutdown()")
    addsc = scripts_src.index("void AddSC_tortoisebots()")
    shutdown = scripts_src.index("void OnShutdown() override")
    register = scripts_src.index("TortoiseBots::luabots::Register();")
    if register < addsc:
        raise AssertionError("Register() must be called from AddSC_tortoisebots")
    if shutdown > register:
        raise AssertionError("Shutdown() must be in the world script's OnShutdown")
    guarded = scripts_src[max(0, register - 220):register]
    if "TBF_WITH_FOREVER_LUA" not in guarded:
        raise AssertionError("Register() must be inside the engine guard")
    guarded = scripts_src[shutdown:scripts_src.index("TortoiseBots::luabots::Shutdown();")]
    if "TBF_WITH_FOREVER_LUA" not in guarded:
        raise AssertionError("Shutdown() must be inside the engine guard")
    if "#include \"host/TbLuaBots.h\"" not in scripts_src:
        raise AssertionError("TbScripts must include host/TbLuaBots.h")
    # TBF-B1 review finding 1: the cached role/spec words are invalidated on the level and talent hooks.
    invalidate = "TortoiseBots::luabots::Invalidate("
    if scripts_src.count(invalidate) != 3:
        raise AssertionError("OnLevelChanged, OnFreeTalentPointsChanged and OnTalentsReset must each invalidate the bot cache once")
    for hook in ("void OnLevelChanged(", "void OnFreeTalentPointsChanged(", "void OnTalentsReset("):
        at = scripts_src.index(hook)
        end = scripts_src.find("\n    void On", at + 1)
        body = scripts_src[at:end if end > 0 else len(scripts_src)]
        if invalidate not in body:
            raise AssertionError(f"{hook.strip()} must invalidate the cached spec/role")
        call = body.index(invalidate)
        guard = body.rfind("#if", 0, call)
        closed = body.rfind("#endif", 0, call)
        if guard < 0 or guard < closed or "TBF_WITH_FOREVER_LUA" not in body[guard:call]:
            raise AssertionError(f"{hook.strip()} must call Invalidate inside the engine guard")


def check_cmake(cmake_src):
    if not re.search(r'host/\([^)]*TbLuaBots[^)]*\)\\\\\.cpp', cmake_src):
        raise AssertionError("CMakeLists must exclude host/TbLuaBots.cpp from the option-OFF build (the slice-only filter)")
    block = re.search(r"\nif\(BUILD_FOREVER_LUA\)(.*?)\nendif\(\)", cmake_src, re.S)
    if not block:
        raise AssertionError("CMakeLists must have an if(BUILD_FOREVER_LUA) block")
    body = block.group(1)
    if "TBF_WITH_FOREVER_LUA=1" not in body or "forever-lua-engine" not in body:
        raise AssertionError("the BUILD_FOREVER_LUA block must define TBF_WITH_FOREVER_LUA=1 and link forever-lua-engine")
    if "EXISTS" not in body or "BotProvider.h" not in body or "FATAL_ERROR" not in body:
        raise AssertionError("BUILD_FOREVER_LUA must fail at configure when the engine's BotProvider.h is absent")


def check_provider(cpp_src):
    if GUARD not in cpp_src:
        raise AssertionError("TbLuaBots.cpp must be wrapped in the slice+engine guard")
    if '#include "engine/BotProvider.h"' not in cpp_src:
        raise AssertionError("the provider must implement engine/BotProvider.h")
    if '#include "host/TbLuaBotsPure.h"' not in cpp_src:
        raise AssertionError("the provider must map through TbLuaBotsPure.h")
    if "registerBotProvider(nullptr)" in cpp_src or "registerBotProvider(nullptr)" in HEADER:
        raise AssertionError("the provider is never unregistered")
    for token in ("std::atomic<bool> g_available", "bool available() override",
                  "g_available.store(true", "g_available.store(false", "compare_exchange_strong",
                  "new TbfBotProvider()"):
        if token not in cpp_src:
            raise AssertionError(f"provider lost {token}")
    for token in ("bots.BotGuids()", "bots.FindBot(", "bots.MasterOf(", "h3::CommanderGuid(",
                  "bots.OwnerBnetOf(", "h3::RoleText(", "h3::RoleForced(", "h3::SpecText(", "h3::EngineStateText(",
                  "h3::LastOrder(", "run::All()", "run::StateName(", "GetMemberSlots()",
                  "ObjectAccessor::FindPlayer("):
        if token not in cpp_src:
            raise AssertionError(f"provider lost its source {token}")
    for bad in ("CharacterDatabase.", "WorldDatabase.", "LoginDatabase.", "->Query(", "PQuery("):
        if bad in cpp_src:
            raise AssertionError(f"provider must not query the database ({bad})")
    # TBF-B1 review finding 1: the snapshot reads the per-bot role/spec cache, it does not rescan the talents per tick.
    for token in ("SpecRoleCache", "g_specRole", "uint32 const nowMs = getMSTime()",
                  "if (!specRole.Fresh(key, nowMs))", "specRole.Store(", "specRole.Retain(",
                  "state.role = cached.role;", "state.spec = cached.spec;", "void Invalidate(ObjectGuid const& bot)"):
        if token not in cpp_src:
            raise AssertionError(f"provider lost its spec/role cache: {token}")
    for bad in ("state.role = h3::RoleText(", "state.spec = h3::SpecText("):
        if bad in cpp_src:
            raise AssertionError(f"the snapshot must read the cache, not rescan the talents ({bad})")
    # Review finding 5: master comes from the bot's master, never from the commander; a dead member travels alive=false.
    if "state.master = playerAt(bots.MasterOf(guid));" not in cpp_src:
        raise AssertionError("master must come from BotMgr::MasterOf (not from the commander)")
    if "state.commander = playerAt(h3::CommanderGuid(guid));" not in cpp_src:
        raise AssertionError("commander must come from h3::CommanderGuid")
    if "MemberFrom(halves(slot.guid), bots.IsBot(slot.guid), online != nullptr," not in cpp_src or \
            "online && online->IsInWorld(), online && online->IsAlive()" not in cpp_src:
        raise AssertionError("a group member's alive flag must be its real state (a dead member must report alive=false)")
    # Every field of BotProvider.h's BotInfo/RunInfo/OrderInfo/RunEventInfo is assigned by the .cpp.
    body = cpp_src[cpp_src.index("void toEngine(BotRow const& in"):cpp_src.index("void toEngine(GroupRow const& in")]
    for field in ("player", "name", "level", "cls", "role", "roleForced", "spec", "hasEngine", "engineState",
                  "alive", "inCombat", "master", "commander", "group", "owner", "lastOrder", "hasRun", "run"):
        if f"out.{field} = " not in body and f"out.{field})" not in body and f"out.{field}," not in body:
            raise AssertionError(f"BotInfo.{field} is not copied")
    order = cpp_src[cpp_src.index("void toEngine(OrderRow const& in"):cpp_src.index("void toEngine(RunRow const& in")]
    for field in ("seq", "verb", "result", "state", "code", "message"):
        if f"out.{field} = " not in order:
            raise AssertionError(f"OrderInfo.{field} is not copied")
    run = cpp_src[cpp_src.index("void toEngine(RunRow const& in"):cpp_src.index("void toEngine(BotRow const& in")]
    for field in ("leader", "plan", "state", "step", "steps", "why"):
        if f"out.{field} = " not in run:
            raise AssertionError(f"RunInfo.{field} is not copied")
    members = cpp_src[cpp_src.index("void toEngine(GroupRow const& in"):cpp_src.index("SnapshotRows readSnapshot(")]
    for field in ("guid", "isBot", "alive", "inWorld"):
        if f"info.{field} = " not in members:
            raise AssertionError(f"GroupMemberInfo.{field} is not copied")
    events = cpp_src[cpp_src.index("void takeRunEvents"):cpp_src.index("private:\n    RunCursor")]
    for field in ("kind", "leader", "plan", "step", "leg", "why"):
        if f"info.{field} = " not in events:
            raise AssertionError(f"RunEventInfo.{field} is not copied")
    if "RunKind(event.kind)" not in events:
        raise AssertionError("takeRunEvents must filter the ring by kind")


def check_pure_purity(pure_src):
    for line in pure_src.splitlines():
        stripped = line.strip()
        if stripped.startswith("#include") and not re.match(r'#include <(cstddef|cstdint|map|set|string|utility|vector)>', stripped):
            raise AssertionError(f"TbLuaBotsPure.h must stay game-free and engine-free: {stripped}")


def check_exports(h3_src, party_src, botmgr_src):
    for name in ("RoleText", "RoleForced", "SpecText", "EngineStateText"):
        if name not in h3_src:
            raise AssertionError(f"TbH3.h must declare h3::{name}")
        if f"std::string {name}(" not in party_src and f"bool {name}(" not in party_src:
            raise AssertionError(f"TbPartyState.cpp must define h3::{name}")
    if "OwnerBnetOf" not in botmgr_src:
        raise AssertionError("BotMgr must expose OwnerBnetOf (the memoised Battle.net owner)")
    # Review finding 4: the four words are engine-only; a slice build without ForeverLua carries none of their code.
    if not re.search(r'#if defined\(TBF_WITH_FOREVER_LUA\) && TBF_WITH_FOREVER_LUA\s*\nstd::string RoleText\(.*?\n#endif',
                     party_src, re.S):
        raise AssertionError("the four h3 bot-API definitions must sit inside the TBF_WITH_FOREVER_LUA guard")
    if not re.search(r'#if defined\(TBF_WITH_FOREVER_LUA\) && TBF_WITH_FOREVER_LUA\s*\nstd::string RoleText\(.*?\n#endif',
                     h3_src, re.S):
        raise AssertionError("the four h3 bot-API declarations must sit inside the TBF_WITH_FOREVER_LUA guard")


class LuaBotsWiring(unittest.TestCase):
    def test_scripts_wiring(self):
        check_scripts_registration(SCRIPTS)

    def test_cmake_guard(self):
        check_cmake(CMAKE)

    def test_provider_mapping(self):
        check_provider(CPP)

    def test_pure_header_is_game_free(self):
        check_pure_purity(PURE)

    def test_word_exports(self):
        check_exports(H3, PARTY, BOTMGR)

    def test_pure_mapping_runs(self):
        gxx = shutil.which("g++") or shutil.which("c++")
        if not gxx:
            self.skipTest("no C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_lua_bots_check"
            build = subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(CHECK_CPP), "-o", str(exe)],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                self.fail("test_lua_bots_check.cpp does not compile:\n" + build.stderr[-3000:])
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            if run.returncode != 0 or "0 failed" not in run.stdout:
                self.fail("pure mapping test failed:\n" + run.stdout + run.stderr)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        mutations = [
            ("register-once", lambda: check_scripts_registration(SCRIPTS.replace("TortoiseBots::luabots::Register();", ""))),
            ("cmake-slice-filter", lambda: check_cmake(CMAKE.replace("|TbLuaBots", ""))),
            ("atomic-available", lambda: check_provider(CPP.replace("std::atomic<bool> g_available", "bool g_available"))),
            ("owner-copy", lambda: check_provider(CPP.replace("out.owner = in.owner;", ""))),
            ("pure-include", lambda: check_pure_purity(PURE + '\n#include "Player.h"\n')),
            ("master-from-commander", lambda: check_provider(CPP.replace(
                "state.master = playerAt(bots.MasterOf(guid));",
                "state.master = playerAt(h3::CommanderGuid(guid));"))),
            ("member-alive-true", lambda: check_provider(CPP.replace(
                "online && online->IsInWorld(), online && online->IsAlive()",
                "online && online->IsInWorld(), true"))),
            ("spec-uncached", lambda: check_provider(CPP.replace("state.spec = cached.spec;", "state.spec = h3::SpecText(bot);"))),
            ("no-invalidate", lambda: check_scripts_registration(SCRIPTS.replace(
                "TortoiseBots::luabots::Invalidate(player->GetGUID());", "// removed", 1))),
            ("no-cmake-guard", lambda: check_cmake(CMAKE.replace('if(NOT EXISTS "${TB_ENGINE_BOT_PROVIDER}")', 'if(FALSE)'))),
        ]
        failed = False
        for name, mutate in mutations:
            try:
                mutate()
            except AssertionError:
                print(f"MUTATION CAUGHT: {name}")
            else:
                print(f"ERROR: mutation survived: {name}", file=sys.stderr)
                failed = True
        sys.exit(1 if failed else 0)
    else:
        unittest.main(argv=[sys.argv[0]])
