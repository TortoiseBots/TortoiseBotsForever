#!/usr/bin/env python3
"""Wiring pins for bot automatic talent spending (TbTalents.{h,cpp} and hooks).

Run:
    python3 forever/tools/test_talents_wiring.py
    python3 forever/tools/test_talents_wiring.py --mutate
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FOREVER = ROOT / "forever"


def load():
    return {
        "scripts": (FOREVER / "src" / "TbScripts.cpp").read_text(encoding="utf-8"),
        "talents_h": (FOREVER / "src" / "host" / "TbTalents.h").read_text(encoding="utf-8"),
        "talents_cpp": (FOREVER / "src" / "host" / "TbTalents.cpp").read_text(encoding="utf-8"),
        "conf": (FOREVER / "conf" / "tortoisebots.conf.dist").read_text(encoding="utf-8"),
        "orders": (FOREVER / "src" / "host" / "TbOrders.cpp").read_text(encoding="utf-8"),
        "playercmd": (FOREVER / "src" / "host" / "player" / "TbPlayerCmd.cpp").read_text(encoding="utf-8"),
        "hire": (FOREVER / "src" / "host" / "hire" / "TbHireProvision.cpp").read_text(encoding="utf-8"),
        "run": (FOREVER / "src" / "host" / "run" / "TbRun.cpp").read_text(encoding="utf-8"),
        "temporary": "\n".join((FOREVER / "src" / "host" / f).read_text(encoding="utf-8") for f in TEMPORARY_ROLE_WRITERS),
    }


# The writers of a role held for a while (a run's start/end and #331, the group finder, the LFG fill, the bot LFG): they go
# through h3::SetBotRole / RestoreBotRole and must never reach the lasting role the talent build reads.
TEMPORARY_ROLE_WRITERS = ("run/TbRun.cpp", "TbHostGroupFinder.cpp", "TbHostLfgFill.cpp", "TbHostBotLfg.cpp")


def body(text, signature):
    """The text of one function: from its signature to the first line that is a lone closing brace."""
    start = text.find(signature)
    if start < 0:
        return ""
    end = text.find("\n}\n", start)
    return text[start:end if end >= 0 else len(text)]


def check(files):
    errors = []

    def pin(cond, msg):
        if not cond:
            errors.append(msg)

    s = files["scripts"]
    t = files["talents_cpp"]
    c = files["conf"]

    pin('#include "host/TbTalents.h"' in s, "TbScripts.cpp must include host/TbTalents.h")
    pin("TortoiseBots::talents::LoadConfig()" in s, "OnConfigLoad must call talents::LoadConfig()")
    pin('TortoiseBots::talents::Sync(player, "login")' in s, "OnLogin must call talents::Sync(player, \"login\")")
    pin('TortoiseBots::talents::Sync(player, "level")' in s, "OnLevelChanged must call talents::Sync(player, \"level\")")
    pin('{ "talents", TortoiseBots::talents::HandleTalentsCommand' in s, "tbTable must register 'talents' command")

    pin("TraitMgr::ValidateConfigForCommit" in t, "TbTalents.cpp must validate each step via TraitMgr::ValidateConfigForCommit")
    pin("UpdateTraitConfig" in t, "TbTalents.cpp must commit via Player::UpdateTraitConfig")
    pin('GetBoolDefault("TortoiseBots.AutoTalentsOnLevel", true)' in t, "TbTalents.cpp must read TortoiseBots.AutoTalentsOnLevel default true")
    pin('GetBoolDefault("TortoiseBots.Pool.CensusSpec", true)' in t, "TbTalents.cpp must read TortoiseBots.Pool.CensusSpec default true")
    pin("BotMgr::Instance().IsPoolBot(bot->GetGUID())" in t, "TbTalents.cpp must apply the census spec roll to pool bots only")
    pin("BotMgr::Instance().IsBot" in t, "TbTalents.cpp must check BotMgr::Instance().IsBot")

    pin(re.search(r"^TortoiseBots\.AutoTalentsOnLevel\s*=\s*1\b", c, re.M) is not None,
        "tortoisebots.conf.dist must set TortoiseBots.AutoTalentsOnLevel = 1")
    pin(re.search(r"^TortoiseBots\.Pool\.CensusSpec\s*=\s*1\b", c, re.M) is not None,
        "tortoisebots.conf.dist must set TortoiseBots.Pool.CensusSpec = 1")

    # #825: the talent build of a two-build tab (the druid's bear and cat) follows the points already spent and the bot's own lasting
    # role, never the forced role a run or a finder holds for a while (TbTalentsPure.h PickBuildVariant, test_talents.cpp 5e).
    apply = body(t, "TalentsReport ApplyTalents(")
    pin("GetPlayerLastingRole(guid)" in t and "GetPlayerForcedRole" not in t,
        "TbTalents.cpp must read the lasting role (GetPlayerLastingRole), never the forced role")
    pick = apply.find("report.variant = reset")
    early = apply.find("if (report.free <= 0)")
    pin(pick >= 0 and "PickBuildVariantForRespec(bot->GetClass(), report.tab, lastingRole, ranksBeforeReset)" in apply[pick:pick + 300]
        and "PickBuildVariant(bot->GetClass(), report.tab, lastingRole == 1, currentRanks)" in apply[pick:pick + 300],
        "ApplyTalents must pick the build from the points already spent, and a respec from the own role or the points before it")
    pin("RoleTreeTab(bot->GetClass(), lastingRole)" in apply and re.search(r"RoleTreeTab\(bot->GetClass\(\), lastingRole\),\s*reset\);", apply),
        "ApplyTalents must give the tab pick the own role's tree and say whether it is a respec")
    pin(0 <= pick < early, "ApplyTalents must pick the build before a fully spent bot returns (Describe names it)")
    o = files["orders"]
    apply_role = body(o, "bool ApplyRoleSpec(")
    pin(re.search(r"if \(write\.lasting\)\s*PlayerbotAIStorage::Instance\(\)\.SetPlayerLastingRole\(guid, write\.role\)", apply_role)
        is not None, "ApplyRoleSpec must write the lasting role only for a lasting write")
    for name in ("bool SetBotRole(", "bool RestoreBotRole("):
        fn = body(o, name)
        pin("SetPlayerLastingRole" not in fn and "lasting = true" not in fn,
            name + " (temporary roles) must not write the lasting role")
        pin("role = run::roles::RoleAfterTemporary(role, PlayerbotAIStorage::Instance().GetPlayerLastingRole(" in fn,
            name + " must put the bot's own role back in place of a release's none (RoleAfterTemporary)")
    pin(o.count("if (PlayerbotAIStorage::Instance().GetPlayerLastingRole(") >= 2,
        "both no-tank-kit refusals (`.tb role`, ApplyRoleSpec) must clear a lasting tank role")
    pin(re.search(r'o\.verb == "role"\)[\s\S]{0,400}write\.lasting = true;', o) is not None,
        "the `.tb role` order must write the lasting role")
    pin("SetPlayerLastingRole(bot->GetGUID(), role);" in o, "`.tb role` on a bot without an engine must store the lasting role")
    pin("write.lasting = true;" in files["playercmd"], "`.bot role` must write the lasting role")
    pin("roles::RunEndRole(plan, storedNow, lastingNow, target)" in body(files["run"], "void RestoreRoleChange("),
        "a run's end must put the bot's own role back through RunEndRole, never the role the start replaced")
    pin("SetPlayerLastingRole(guid, pending.role);" in files["hire"], "a hire must store its role as the lasting role")
    pin("SetPlayerLastingRole" not in files["temporary"] and "lasting = true" not in files["temporary"],
        "a run or a finder (temporary roles) must not write the lasting role")

    selfcheck = body(t, "void LogStartupSelfCheck(")
    pin("(step.variant ? variantTotal : total) += step.ranks;" in selfcheck,
        "LogStartupSelfCheck must count a tab's second build apart from the three tab builds")

    return errors


def mutate_check(files):
    mutations = [
        ("drop_config_load", "scripts", "TortoiseBots::talents::LoadConfig()", "// removed"),
        ("drop_login_sync", "scripts", 'TortoiseBots::talents::Sync(player, "login")', "// removed"),
        ("drop_level_sync", "scripts", 'TortoiseBots::talents::Sync(player, "level")', "// removed"),
        ("drop_cmd", "scripts", '{ "talents", TortoiseBots::talents::HandleTalentsCommand', "// removed"),
        ("drop_validate", "talents_cpp", "TraitMgr::ValidateConfigForCommit", "TraitMgr::ValidateConfig"),
        ("drop_conf_key", "conf", "TortoiseBots.AutoTalentsOnLevel = 1", "# removed"),
        ("talents_read_forced_role", "talents_cpp", "GetPlayerLastingRole(guid)", "GetPlayerForcedRole(guid)"),
        ("variant_after_early_return", "talents_cpp", "    if (report.free <= 0)\n        return report;\n    std::vector<uint32> const plan",
         "    std::vector<uint32> const plan"),
        ("lasting_on_every_write", "orders", "        if (write.lasting)\n            PlayerbotAIStorage::Instance().SetPlayerLastingRole",
         "            PlayerbotAIStorage::Instance().SetPlayerLastingRole"),
        ("tb_role_order_not_lasting", "orders", "        write.lasting = true;   // only `.tb role`", "        // only `.tb role`"),
        ("bot_role_not_lasting", "playercmd", "write.lasting = true;", ""),
        ("release_clears_own_role", "orders", "    role = run::roles::RoleAfterTemporary(role, PlayerbotAIStorage::Instance().GetPlayerLastingRole(guid));\n", ""),
        ("run_end_old_rule", "run", "roles::RunEndRole(plan, storedNow, lastingNow, target)", "roles::ShouldRestore(plan, storedNow)"),
        ("respec_variant_from_empty", "talents_cpp", "PickBuildVariantForRespec(bot->GetClass(), report.tab, lastingRole, ranksBeforeReset)",
         "PickBuildVariant(bot->GetClass(), report.tab, lastingRole == 1, currentRanks)"),
        ("no_role_tree", "talents_cpp", "RoleTreeTab(bot->GetClass(), lastingRole),", "-1,"),
        ("hire_not_lasting", "hire", "SetPlayerLastingRole(guid, pending.role);", ""),
        ("selfcheck_sums_all", "talents_cpp", "(step.variant ? variantTotal : total) += step.ranks;", "total += step.ranks;"),
        ("run_writes_lasting", "temporary", "RestoreBotRole(", "SetPlayerLastingRole("),
    ]
    for name, key, old, new in mutations:
        mutated = dict(files)
        mutated[key] = mutated[key].replace(old, new)
        errs = check(mutated)
        if not errs:
            print(f"FAIL: mutation {name} was not caught!")
            return 1
    print(f"OK: all {len(mutations)} mutations caught")
    return 0


def run_pure_test():
    """Compile and run the pure spec test TbTalents.cpp builds on."""
    gxx = shutil.which("g++")
    if not gxx:
        print("SKIP: no g++, the pure spec test did not run")
        return 0
    root = Path(__file__).resolve().parents[2]
    with tempfile.TemporaryDirectory(prefix="talents-") as tmp:
        exe = Path(tmp) / "test_talents"
        build = subprocess.run([gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(root),
                                str(root / "forever/tools/test_talents.cpp"), "-o", str(exe)],
                               capture_output=True, text=True)
        if build.returncode != 0:
            print("FAIL: test_talents.cpp did not compile:\n" + build.stderr[-4000:])
            return 1
        out = subprocess.run([str(exe)], capture_output=True, text=True)
    if out.returncode != 0 or "PASS: test_talents" not in out.stdout:
        print("FAIL: the pure spec test failed:\n" + out.stdout + out.stderr)
        return 1
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mutate", action="store_true")
    args = ap.parse_args()

    files = load()
    errs = check(files)
    if errs:
        for e in errs:
            print("FAIL:", e)
        return 1
    if run_pure_test():
        return 1
    print("OK: all talent wiring pins passed")
    if args.mutate:
        return mutate_check(files)
    return 0


if __name__ == "__main__":
    sys.exit(main())
