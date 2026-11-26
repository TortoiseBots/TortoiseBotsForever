#!/usr/bin/env python3
"""Wiring pins for #331: the run start's roles come back when the run ends.

Run:
  python3 -m unittest forever/tools/test_run_roles_wiring.py
  python3 forever/tools/test_run_roles_wiring.py --mutate

The pure plan (forever/src/host/run/TbRunRolesPure.h) is compiled and run from test_run_roles_check.cpp; the pins below cover what a
source test can: `Finish` restores before the party stays, `Remove` does it as a safety net before the flush, both starts keep the
plan on the record, the old one-bot helpers are gone and `RestoreBotRole` writes the stored role and the role map when there is no
engine. `--mutate` drops the finish restore, the removal restore, the demotion branch and the stored path, and each must fail.
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
RUN_CPP_PATH = ROOT / "forever/src/host/run/TbRun.cpp"
RUN_H_PATH = ROOT / "forever/src/host/run/TbRun.h"
ORDERS_PATH = ROOT / "forever/src/host/TbOrders.cpp"
ORDERS_API_PATH = ROOT / "forever/src/host/TbOrdersApi.h"
HEADER_PATH = ROOT / "forever/src/host/run/TbRunRolesPure.h"
CHECK_CPP = ROOT / "forever/tools/test_run_roles_check.cpp"


def read(path):
    return path.read_text() if path.exists() else ""


RUN_CPP = read(RUN_CPP_PATH)
RUN_H = read(RUN_H_PATH)
ORDERS = read(ORDERS_PATH)
ORDERS_API = read(ORDERS_API_PATH)
HEADER = read(HEADER_PATH)


def region(text, start, end):
    begin = text.index(start)
    return text[begin:text.index(end, begin)]


def check_finish(run_cpp):
    body = region(run_cpp, "uint32 Finish(RunRec& rec", "uint32 EndEarly(")
    call = 'RestoreStartRoles(rec.roleChanges, "run end");'
    if call not in body:
        raise AssertionError("Finish must put the start's roles back: " + call)
    if body.index(call) < body.index("h3::HoldRunLead(rec.leader, false);"):
        raise AssertionError("the restore comes after the lead is released")
    if body.index(call) > body.index("StayParty(rec)"):
        raise AssertionError("the restore comes before the stay: SetBotRole sets follow, the stay that follows must win")


def check_remove(run_cpp):
    body = region(run_cpp, "bool Remove(ObjectGuid leader)", "std::vector<RunRec*> All()")
    call = 'RestoreStartRoles(it->second->roleChanges, "removal");'
    if call not in body:
        raise AssertionError("Remove must restore a live record's roles as a safety net: " + call)
    if "Ended(*it->second)" not in body[body.index(call) - 120:body.index(call)]:
        raise AssertionError("the removal restore is only for a live record (an ended one has an empty list)")
    if body.index(call) > body.index("if (FlushHook)"):
        raise AssertionError("the restore comes before the flush hook")


def check_starts(run_cpp):
    for start, end, log in (("StartOutcome StartRun(", "StartOutcome StartPlayerLedRun(", "LogRunTank(leader"),
                            ("StartOutcome StartPlayerLedRun(", "StopOutcome StopRun(", "LogRunTank(tank")):
        body = region(run_cpp, start, end)
        if "CommitStartRoles(" not in body:
            raise AssertionError(start + " must commit its role plan: CommitStartRoles(")
        if "rec->roleChanges = std::move(changes);" not in body:
            raise AssertionError(start + " must keep the plan on the record: rec->roleChanges = std::move(changes);")
        if body.index("rec->roleChanges = std::move(changes);") > body.index(log):
            raise AssertionError(start + " writes the plan before the tank log reads it")
        if body.count('RestoreStartRoles(changes, "refusal")') < 1:
            raise AssertionError(start + " must restore its plan on a refusal: RestoreStartRoles(changes, \"refusal\")")


def check_no_old_helpers(run_cpp):
    for old in ("PrepareRunTank(", "RestoreRunTank("):
        if old in run_cpp:
            raise AssertionError("the one-bot helper " + old + " is replaced by the plan")


def check_record_field(run_h):
    if "std::vector<RoleChange> roleChanges;" not in run_h:
        raise AssertionError("RunRec keeps the start's role changes: std::vector<RoleChange> roleChanges;")
    body = region(run_h, "struct RoleChange", "std::vector<RoleChange> roleChanges;")
    for field in ("ObjectGuid guid;", "std::string name;", "uint8 previous = 0;", "uint8 set = 0;"):
        if field not in body:
            raise AssertionError("RoleChange carries " + field)


def check_restore_offline(orders):
    if "bool RestoreBotRole(ObjectGuid guid, uint8 role, std::string& how)" not in orders:
        raise AssertionError("RestoreBotRole in TbOrders.cpp")
    body = region(orders, "bool RestoreBotRole(ObjectGuid guid", "uint32 CancelRunOrders(")

    def at(text):
        if text not in body:
            raise AssertionError("RestoreBotRole is missing " + text)
        return body.index(text)

    at("ObjectAccessor::FindPlayer(guid)")
    stored = at('how = "stored";')
    for write in ("PlayerbotAIStorage::Instance().SetPlayerForcedRole(guid, role);", "Roles()[guid] = role;", "Roles().erase(guid);"):
        if at(write) > stored:
            raise AssertionError("the offline path writes " + write + " before it answers how=stored")
    at('how = "engine";')
    for db in ("sPlayerbotDbStore", "CharacterDatabase", "LoginDatabase", "WorldDatabase"):
        if db in body:
            raise AssertionError("RestoreBotRole touches no DB: " + db)
    if "bool RestoreBotRole(" not in read(ORDERS_API_PATH):
        raise AssertionError("TbOrdersApi.h declares RestoreBotRole")


def check_header_purity(header):
    for core in ("Player.h", "ObjectGuid.h", "Define.h", "PlayerbotAIStorage.h", "TbOrdersApi.h"):
        if '#include "' + core + '"' in header:
            raise AssertionError("the plan header stays pure: no core include (" + core + ")")
    for needed in ("constexpr uint8_t kNone = 0, kTank = 1, kDps = 4;", "struct Member", "struct Change",
                   "std::vector<Change> PlanStartRoles(", "inline bool ShouldRestore(Change const& c, uint8_t storedNow)"):
        if needed not in header:
            raise AssertionError("the plan header carries " + needed)


def _compiler():
    return shutil.which("g++") or shutil.which("c++")


def check_pure(header_text=None):
    gxx = _compiler()
    if not gxx:
        return
    with tempfile.TemporaryDirectory() as tmp:
        args = [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra"]
        if header_text is not None:
            shadow = pathlib.Path(tmp) / "forever/src/host/run"
            shadow.mkdir(parents=True)
            (shadow / "TbRunRolesPure.h").write_text(header_text)
            args += ["-I", tmp]
        args += ["-I", str(ROOT), str(CHECK_CPP), "-o", str(pathlib.Path(tmp) / "test_run_roles_check")]
        build = subprocess.run(args, capture_output=True, text=True)
        if build.returncode != 0:
            raise AssertionError("test_run_roles_check.cpp does not compile:\n" + build.stderr[-3000:])
        run = subprocess.run([str(pathlib.Path(tmp) / "test_run_roles_check")], capture_output=True, text=True)
        if run.returncode != 0 or "0 failed" not in run.stdout:
            raise AssertionError("the run role plan test failed:\n" + run.stdout + run.stderr)


class RolePlan(unittest.TestCase):
    def test_pure_plan_runs(self):
        if not _compiler():
            self.skipTest("no C++ compiler")
        check_pure()

    def test_header_stays_pure(self):
        check_header_purity(HEADER)

    def test_record_keeps_the_plan(self):
        check_record_field(RUN_H)


class RunEndRestore(unittest.TestCase):
    def test_finish_restores_before_the_stay(self):
        check_finish(RUN_CPP)

    def test_remove_restores_before_the_flush(self):
        check_remove(RUN_CPP)

    def test_both_starts_keep_their_plan(self):
        check_starts(RUN_CPP)

    def test_the_one_bot_helpers_are_gone(self):
        check_no_old_helpers(RUN_CPP)

    def test_restore_works_without_an_engine(self):
        check_restore_offline(ORDERS)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        mutations = [
            ("finish-restore", lambda: check_finish(RUN_CPP.replace('RestoreStartRoles(rec.roleChanges, "run end");', ""))),
            ("remove-restore", lambda: check_remove(RUN_CPP.replace('RestoreStartRoles(it->second->roleChanges, "removal");', ""))),
            ("demotion-branch", lambda: check_pure(HEADER.replace("members[i].countsAsTank", "false"))),
            ("offline-path", lambda: check_restore_offline(ORDERS.replace('how = "stored";', 'how = "engine";'))),
        ]
        missed = 0
        for name, run in mutations:
            try:
                run()
            except AssertionError:
                print("mutate caught: " + name)
            else:
                print("MUTATE MISSED: " + name)
                missed += 1
        sys.exit(1 if missed else 0)
    unittest.main()
