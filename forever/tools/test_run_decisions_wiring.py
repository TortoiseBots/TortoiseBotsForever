"""Wiring pins for TBF #307: `.tb run decisions`, the read path for a run's decision rows.

The rows are the decision capture's (runtime/DecisionCapture*), which the run leader's own tick writes; the command
is forever/src/host/run/TbRunCommands.cpp. This proves, by reading the sources, that (1) the verb is registered in the
one `.tb run` handler and parsed, (2) the read goes through the shared access check the run's controlling verbs use,
(3) capture off is a refusal that names the capture's own toggle (no second key), (4) the rows come from the capture's
bounded window, which the recorder feeds at every tick it records, (5) a row is never split over continuation lines,
and (6) the field table is documented as the stable interface.

Run: python3 -m unittest forever/tools/test_run_decisions_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def text(rel):
    return (ROOT / rel).read_text()


def decision_body():
    """The command's own section of TbRunCommands.cpp (after the parse branches)."""
    cpp = text("forever/src/host/run/TbRunCommands.cpp")
    marker = "// ---- decisions (#307)"
    assert marker in cpp, "the decisions section marker is gone"
    return cpp[cpp.index(marker):]


class RunDecisionsWiring(unittest.TestCase):
    def test_the_verb_is_registered_and_parsed(self):
        scripts = text("forever/src/TbScripts.cpp")
        self.assertEqual(scripts.count('{ "run",    TortoiseBots::run::HandleRun'), 1)
        cpp = text("forever/src/host/run/TbRunCommands.cpp")
        self.assertIn('verb != "decisions"', cpp)
        self.assertIn("decisions <leader|run> [since=<seq>] [limit=<n>]", cpp)
        # `since=` and `limit=`, once each, and a bad value is the shared refusals.
        body = cpp[cpp.index('else if (verb == "decisions")'):]
        self.assertIn('word.compare(0, 6, "since=")', body)
        self.assertIn('word.compare(0, 6, "limit=")', body)
        self.assertIn('"bad-argument"', body)
        self.assertIn("DecisionCapture::ClampRows(typed)", body)
        # A run id is accepted as well as a leader's name, and the run record
        # prints the id the command takes.
        self.assertIn("RunByArg(leaderName)", cpp)
        run_cpp = text("forever/src/host/run/TbRun.cpp")
        self.assertIn('N("run", int64(rec.runId))', run_cpp)

    def test_access_is_the_shared_run_check(self):
        body = decision_body()
        # The live rows use the run's shared observer check; a kept window uses
        # the same rule over the scope frozen when the run started (#318).
        self.assertIn("h3::CheckRunObserverAccess(handler, leader, code, detail)", body)
        self.assertIn("h3::CheckFinishedRunAccess(handler, frozen, code, detail)", body)
        self.assertIn('Fail(handler, args, "run", code, detail)', body)

    def test_capture_off_is_a_refusal_that_names_the_toggle(self):
        body = decision_body()
        self.assertIn("DecisionCaptureService::Instance().Enabled()", body)
        self.assertIn('"capture-off"', body)
        self.assertIn("AiPlayerbot.DecisionCapture.Enabled", body)
        self.assertIn('"no-capture"', body)

    def test_a_player_led_run_is_refused_and_starts_no_capture(self):
        body = decision_body()
        self.assertIn("if (rec && IsPlayerLed(*rec))", body)
        # The refusal comes before the lookup, so an empty capture cannot pass
        # for a run with no decisions.
        self.assertLess(body.index("IsPlayerLed(*rec)"), body.index("Rows(captureKey)"))
        run_cpp = text("forever/src/host/run/TbRun.cpp")
        self.assertIn("if (captureTicks)", run_cpp)
        self.assertIn("Create(tank->GetGUID(), name, plan, nowMs, 0, false)", run_cpp)
        self.assertIn("bool captureTicks = true", text("forever/src/host/run/TbRun.h"))

    def test_rows_come_from_the_capture_window_the_tick_feeds(self):
        body = decision_body()
        self.assertIn("DecisionCaptureService::Instance().Rows(captureKey)", body)
        self.assertIn("CaptureKey(rec->leader)", body)
        self.assertIn("DecisionCapture::Select(", body)
        run = text("forever/src/host/run/TbRun.cpp")
        self.assertEqual(run.count("DecisionCaptureService::Instance().Begin(CaptureKey(leader)"), 1)
        self.assertIn("uint64_t CaptureKey(ObjectGuid leader)", run)
        recorder = text("runtime/DecisionCaptureRecorder.h")
        self.assertIn("rows_.Push(std::move(row))", recorder)
        self.assertIn("RowLog const& rows() const", recorder)
        # The row is the tick's decision: the same `out` values the record carries.
        self.assertIn("row.state = static_cast<std::uint8_t>(run.state)", recorder)
        self.assertIn("row.order = order", recorder)
        # A tick whose record the file never took still has its row: the push
        # comes before the header backpressure return, and the one early return
        # that skips it is the repeated `done` (not a new decision).
        self.assertLess(recorder.index("rows_.Push(std::move(row))"),
                        recorder.index("if (headerPending_ && !PushHeader())"))
        self.assertLess(recorder.index("if (done && doneWritten_)"),
                        recorder.index("rows_.Push(std::move(row))"))
        # A row says what became of its record: one uniform stream would hide a
        # decision whose evidence never reached the disk.
        self.assertIn("rows_.SetNewestRecord(kRecordTick)", recorder)
        self.assertIn("rows_.SetNewestRecord(kRecordDropped)", recorder)
        self.assertIn("rows_.SetNewestRecord(accepted ? kRecordStub : kRecordDropped)", recorder)
        codec = text("tools/test_decision_capture_codec.cpp")
        self.assertIn("static void TestRowWindow()", codec)
        self.assertIn("TestRowWindow();", codec)
        self.assertIn("kRecordDropped", codec)
        self.assertIn("kRecordStub", codec)

    def test_one_row_never_splits_over_continuation_lines(self):
        body = decision_body()
        self.assertIn("DecisionCapture::kRowTextBytes", body)
        self.assertIn('S("record", DecisionCapture::RecordName(row.record))', body)
        self.assertIn("out.T(field.key, *field.value", body)
        rows = text("runtime/DecisionCaptureRows.h")
        self.assertIn("static_assert(kWorstRowLineBytes <= kRowLineBytes", rows)
        self.assertIn("inline constexpr std::size_t kRowLineBytes = 3000", rows)
        # The fixed key order and the clamps the command relies on live there too.
        self.assertIn('{ "order", &row.order }, { "note", &row.note }, { "say", &row.say }', rows)
        self.assertIn("inline constexpr int kMaxRows = 200", rows)
        self.assertIn("inline constexpr int kDefaultRows = 50", rows)

    def test_a_finished_run_keeps_its_rows_for_the_bounded_window(self):
        body = decision_body()
        # The header says the rows are the finished window's; the read path is
        # the same rows and the same capture id.
        self.assertIn("DecisionCaptureService::Instance().FinishedScope(captureKey, frozen)", body)
        self.assertIn('head.B("ended", true)', body)
        capture = text("runtime/DecisionCapture.h")
        self.assertIn("std::unordered_map<std::uint64_t, FinishedWindow> finished_", capture)
        self.assertIn("window.rows = it->second.recorder->TakeRows()", capture)
        self.assertIn("FinishedFor(commanderRaw)", capture)
        # The leader's next run takes over at once; the bound is the key, and 0
        # keeps no window at all.
        self.assertIn("finished_.erase(commanderRaw)", capture)
        self.assertIn("settings_.lastRunMinutes > 0", capture)
        self.assertIn("60ull * 1000ull", capture)
        self.assertIn("ClampLastRunMinutes", text("runtime/DecisionCaptureLimits.h"))
        self.assertIn('"AiPlayerbot.DecisionCapture.LastRunMinutes", 5', text("ai/playerbot/PlayerbotAIConfig.cpp"))
        self.assertIn("decisionCaptureLastRunMinutes", text("runtime/DecisionCapture.cpp"))

    def test_a_removed_run_record_still_answers_from_the_window(self):
        cpp = text("forever/src/host/run/TbRunCommands.cpp")
        # The read resolves a finished window when the run table no longer has
        # the record (a leader who left the world removes it), and it does not
        # fall back to an empty guid the access check would allow.
        self.assertIn("FindFinished(leaderName, finished)", cpp)
        self.assertIn("sCharacterCache->GetCharacterGuidByName(finished.leaderName)", cpp)
        self.assertIn("CaptureKey(leader) != finished.leaderRaw", cpp)
        self.assertIn("CheckRunObserverAccess(handler, leader, code, detail)", cpp)
        capture = text("runtime/DecisionCapture.h")
        self.assertIn("struct FinishedRun", capture)
        self.assertIn("bool FindFinished(", capture)
        self.assertIn("entry.second.leaderName", capture)
        self.assertIn("entry.second.runId", capture)
        run_cpp = text("forever/src/host/run/TbRun.cpp")
        self.assertIn("raw->runId", run_cpp)

    def test_a_finished_run_keeps_the_boundary_frozen_at_its_start(self):
        cpp = text("forever/src/host/run/TbRunCommands.cpp")
        # The read of a finished window authorizes against the scope frozen when
        # the run began, never against the (gone) leader's live state.
        self.assertIn("FinishedScope(captureKey, frozen)", cpp)
        self.assertIn("CheckFinishedRunAccess(handler, frozen, code, detail)", cpp)
        self.assertIn("CheckRunObserverAccess(handler, leader, code, detail)", cpp)
        capture = text("runtime/DecisionCapture.h")
        self.assertIn("bool FinishedScope(std::uint64_t commanderRaw, DecisionCapture::AccessScope& out) const", capture)
        self.assertIn("window.access = it->second.access", capture)
        # A window whose start recorded no owner has no name or run id to
        # address it by, so no read can fall back to an allowed empty scope.
        self.assertIn("entry.second.access.resolved", capture)
        host = text("forever/src/host/TbH3.cpp")
        self.assertIn("DecisionCapture::AccessScope CaptureAccessScope(ObjectGuid botGuid)", host)
        self.assertIn("guard::CheckFrozenAccess(scope", host)
        guard = text("forever/src/host/TbGuardPure.h")
        self.assertIn("CheckFrozenAccess(DecisionCapture::AccessScope const& scope", guard)
        run_cpp = text("forever/src/host/run/TbRun.cpp")
        self.assertIn("h3::CaptureAccessScope(leader)", run_cpp)
        off = text("forever/src/host/TbH3Off.cpp")
        self.assertIn("CheckFinishedRunAccess(", off)
        # The user-visible boundary is in the manual.
        docs = text("docs/server/decision-capture.md")
        self.assertIn("frozen", docs)

    def test_the_kept_windows_are_bounded_as_a_whole(self):
        capture = text("runtime/DecisionCapture.h")
        self.assertIn("kFinishedWindowBudgetBytes", capture)
        self.assertIn("TrimFinished()", capture)
        self.assertIn("finished window evicted", capture)
        self.assertIn("FinishedEvicted()", capture)
        rows = text("runtime/DecisionCaptureRows.h")
        self.assertIn("RowLogBytes", rows)
        cpp = text("tools/test_decision_capture_files.cpp")
        self.assertIn("TestFinishedWindowsStayWithinBudget", cpp)
        docs = text("docs/server/decision-capture.md")
        self.assertIn("32 MiB", docs)

    def test_the_field_table_is_documented_as_the_stable_interface(self):
        page = text("docs/play/dungeon-run-leader.md")
        self.assertIn(".tb run decisions <leader|run> [since=<seq>] [limit=<n>]", page)
        self.assertIn("stable", page)
        for key in ("seq", "t", "dt", "state", "phase", "step", "record", "order", "note", "say", "next", "more", "ended", "trunc"):
            self.assertRegex(page, r"`" + key + r"`", key)
        capture = text("docs/server/decision-capture.md")
        self.assertIn("`.tb run decisions`", capture)
        self.assertIn("trunc", capture)
        self.assertIn("512", capture)   # the window size the command reports over
        self.assertIn("LastRunMinutes", capture)


if __name__ == "__main__":
    unittest.main()
