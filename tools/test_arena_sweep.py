"""Tests for tools/arena_sweep.py: spec mapping, bot picking, parsing, table and fakes.

Run with: nice -n 19 python3 tools/test_arena_sweep.py
"""
import contextlib
import io
import json
import pathlib
import re
import sys
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import arena_sweep as sweep  # noqa: E402

CLASS_IDS = {"warrior": 1, "paladin": 2, "hunter": 3, "rogue": 4,
             "priest": 5, "shaman": 7, "mage": 8, "warlock": 9, "druid": 11}
COMMAND_RE = re.compile(r"^\.tb arena (\S+) (\d+) (\d+) level=(\d+)$")


def spec(key):
    return next(item for item in sweep.SPECS if item.key == key)


def make_bot(name, cls="warrior", level=15, strategy="arms", state="idle",
             kind="pool", zone="Elwynn Forest"):
    return {"name": name, "class": cls, "level": level, "state": state,
            "kind": kind, "strategy": strategy + ", dps assist, close, buff",
            "zone": zone}


def make_row(spec_key, band, scenario, outcome, hp=50.0, secs=10.0, level=15,
             moblevel=15, pet=1, casts=None):
    return {"spec": spec_key, "band": band, "scenario": scenario,
            "outcome": outcome, "hp": hp, "secs": secs, "level": level,
            "moblevel": moblevel, "pet": pet, "casts": casts or {}}


class FakeDashboard:
    """HTTP dashboard: JSON login with a cookie, then a bot list."""

    def __init__(self, bots):
        dashboard = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_POST(self):
                if self.path != "/api/v1/auth/login":
                    self.send_error(404)
                    return
                length = int(self.headers.get("Content-Length", 0))
                body = json.loads(self.rfile.read(length) or b"{}")
                if (body.get("username") != sweep.DASHBOARD_USER
                        or body.get("password") != sweep.DASHBOARD_PASSWORD):
                    self.send_error(401)
                    return
                payload = b'{"ok":true}'
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Set-Cookie", "sid=test; Path=/")
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)

            def do_GET(self):
                if self.path != "/api/v1/bots":
                    self.send_error(404)
                    return
                payload = json.dumps(dashboard.bots).encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)

        self.bots = bots
        self.httpd = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)
        self.thread.start()
        self.url = f"http://127.0.0.1:{self.httpd.server_address[1]}"

    def close(self):
        self.httpd.shutdown()
        self.httpd.server_close()
        self.thread.join(timeout=5)


def result_line(bot, entry, count, mob_level, casts="116:1", outcome="won"):
    return (
        f"[ARENA] result bot={bot['name']} class={CLASS_IDS[bot['class']]} "
        f"level={bot['level']} entry={entry} mob=Test_Mob moblevel={mob_level} "
        f"count={count} outcome={outcome} secs=1.2 hp=50.0 mobhp=0 "
        f"killed={count} pet=1 kit=arms,dps_assist slot=0 casts={casts}")


def fake_console(log_path, bots_by_name, calls=None, replies=None):
    """Console double: writes the result line and returns the next canned reply."""
    lock = threading.Lock()
    pending = list(replies or [])
    calls = calls if calls is not None else []

    def runner(command):
        match = COMMAND_RE.match(command)
        if not match:
            return "TortoiseBots: arena refused bot=? reason=unparsed-reply"
        name, entry, count, level = match.groups()
        entry, count, level = int(entry), int(count), int(level)
        bot = bots_by_name[name]
        reply = pending.pop(0) if pending else (
            f"TortoiseBots: arena started bot={name} slot=0")
        with lock:
            calls.append(command)
            if "started" in reply:
                casts = ("122:1" if bot["class"] == "mage" and count == 2
                         else "116:1")
                with open(log_path, "a", encoding="utf-8") as handle:
                    handle.write(result_line(bot, entry, count, level,
                                             casts=casts) + "\n")
        return reply

    return runner


class ArenaSweepTest(unittest.TestCase):
    def test_spec_mapping(self):
        cases = [
            ("warrior", "arms", "warrior arms"),
            ("warrior", "fury", "warrior fury"),
            ("warrior", "protection", "warrior protection"),
            ("paladin", "holy", "paladin holy"),
            ("paladin", "protection", "paladin protection"),
            ("paladin", "retribution", "paladin retribution"),
            ("hunter", "beast mastery", "hunter beast mastery"),
            ("hunter", "marksmanship", "hunter marksmanship"),
            ("hunter", "survival", "hunter survival"),
            ("rogue", "assassination", "rogue assassination"),
            ("rogue", "combat", "rogue combat"),
            ("rogue", "subtlety", "rogue subtlety"),
            ("priest", "discipline", "priest discipline"),
            ("priest", "holy", "priest holy"),
            ("priest", "shadow", "priest shadow"),
            ("shaman", "elemental", "shaman elemental"),
            ("shaman", "enhancement", "shaman enhancement"),
            ("shaman", "restoration", "shaman restoration"),
            ("mage", "arcane", "mage arcane"),
            ("mage", "fire", "mage fire"),
            ("mage", "frost", "mage frost"),
            ("warlock", "affliction", "warlock affliction"),
            ("warlock", "demonology", "warlock demonology"),
            ("warlock", "destruction", "warlock destruction"),
            ("druid", "balance", "druid balance"),
            ("druid", "dps feral", "druid feral cat"),
            ("druid", "cat", "druid feral cat"),
            ("druid", "tank feral", "druid feral bear"),
            ("druid", "bear", "druid feral bear"),
            ("druid", "restoration", "druid restoration"),
        ]
        for cls, strategies, expected in cases:
            with self.subTest(cls=cls, strategies=strategies):
                got = sweep.spec_for_bot({"class": cls, "strategy": strategies})
                self.assertEqual(got.key if got else None, expected)
        self.assertIsNone(sweep.spec_for_bot(
            {"class": "warrior", "strategy": "retribution"}))

    def test_bot_picking_and_plan(self):
        bots = [
            make_bot("Alpha", level=15),
            make_bot("Beta", level=16),
            make_bot("Gamma", level=13),
            make_bot("Delta", level=19),
            make_bot("Epsilon", level=20),
            make_bot("Zeta", level=15, state="combat"),
            make_bot("Eta", level=15, state="dead"),
            make_bot("Theta", level=15, kind="normal"),
            make_bot("Iota", cls="mage", strategy="frost"),
        ]
        ranked = sweep.rank_bots(bots, spec("warrior arms"), 15)
        self.assertEqual([bot["name"] for bot in ranked],
                         ["Alpha", "Beta", "Gamma", "Delta"])

        mobs = {15: [
            {"entry": 1, "name": "Melee", "level": 15, "kind": "melee"},
            {"entry": 2, "name": "Caster", "level": 15, "kind": "caster"},
        ]}
        units, replacements = sweep.build_plan(
            bots, mobs, [15], [spec("warrior arms")], bots_per_band=2, reps=1)
        self.assertEqual([unit.bot["name"] for unit in units], ["Alpha", "Beta"])
        first = units[0].requests
        second = units[1].requests
        self.assertEqual([(r.scenario, r.count, r.level_offset) for r in first],
                         [("even", 1, 0), ("plus3", 1, 3), ("pair", 2, 0)])
        self.assertEqual([r.mob["kind"] for r in first], ["melee", "caster", "melee"])
        self.assertEqual([r.mob["kind"] for r in second], ["caster", "melee", "caster"])
        self.assertEqual([bot["name"] for bot in replacements[("warrior arms", 15)]],
                         ["Gamma", "Delta"])

    def test_result_line_parsing(self):
        line = (
            "2026-12-05 12:00:00 [ARENA] result bot=Alpha class=1 level=35 "
            "entry=1234 mob=Forest_Wolf moblevel=38 count=2 outcome=won secs=12.5 "
            "hp=63.2 mobhp=0 killed=2 pet=1 kit=arms,dps_assist slot=3 "
            "casts=1680:4;71:2")
        row = sweep.parse_result_line(line)
        self.assertEqual(row["bot"], "Alpha")
        self.assertEqual(row["entry"], 1234)
        self.assertEqual(row["moblevel"], 38)
        self.assertEqual(row["count"], 2)
        self.assertEqual(row["outcome"], "won")
        self.assertEqual(row["secs"], 12.5)
        self.assertEqual(row["hp"], 63.2)
        self.assertEqual(row["pet"], 1)
        self.assertEqual(row["slot"], 3)
        self.assertEqual(row["casts"], {1680: 4, 71: 2})
        self.assertIsNone(sweep.parse_result_line("not an arena line"))
        self.assertIsNone(sweep.parse_result_line(
            "[ARENA] result bot=Alpha entry=oops"))

    def test_table_numbers_and_red_rule(self):
        warrior = spec("warrior arms")
        rows = [
            make_row("warrior arms", 15, "even", "won", hp=60, secs=10),
            make_row("warrior arms", 15, "even", "won", hp=40, secs=20),
            make_row("warrior arms", 15, "even", "died", hp=0, secs=30),
            make_row("warrior arms", 15, "plus3", "won", hp=80, secs=40),
            make_row("warrior arms", 15, "pair", "won", hp=20, secs=50),
        ]
        table = sweep.render_table(rows, [warrior], [15])
        line = next(item for item in table.splitlines() if "warrior arms | 15" in item)
        self.assertEqual(
            line,
            "| ❌ warrior arms | 15 | 5 | 67% | 100% | 100% | 50% | 30.0 | 1 | 0 | – |")

        # 90% is not below 90; a death at the bot's level still turns the row red.
        edge = [make_row("warrior arms", 15, "even", "won") for _ in range(9)]
        edge.append(make_row("warrior arms", 15, "even", "died",
                             level=15, moblevel=15))
        self.assertTrue(sweep.is_red(edge))
        # The same death above the bot's level is not the red case.
        above = [make_row("warrior arms", 15, "even", "won") for _ in range(9)]
        above.append(make_row("warrior arms", 15, "even", "died",
                              level=15, moblevel=18))
        self.assertFalse(sweep.is_red(above))
        # Below the bot's level is.
        below = [make_row("warrior arms", 15, "even", "won") for _ in range(9)]
        below.append(make_row("warrior arms", 15, "even", "died",
                              level=18, moblevel=15))
        self.assertTrue(sweep.is_red(below))
        self.assertFalse(sweep.is_red([]))

        clear = [make_row("warrior arms", 15, "even", "won")]
        line = next(item for item in sweep.render_table(clear, [warrior], [15]).splitlines()
                    if "warrior arms | 15" in item)
        self.assertTrue(line.startswith("| warrior arms | 15 | 1 | 100% |"))

    def test_tools_column_checks(self):
        hunter = spec("hunter survival")
        rows = [
            make_row("hunter survival", 15, "even", "won", pet=1,
                     casts={2973: 1}),
            make_row("hunter survival", 15, "plus3", "won", pet=1),
        ]
        self.assertEqual(sweep.tool_checks(hunter, rows),
                         [("pet", True), ("melee", True)])
        rows[1]["pet"] = 0
        self.assertIn(("pet", False), sweep.tool_checks(hunter, rows))

        mage = spec("mage frost")
        pair = [make_row("mage frost", 15, "pair", "won", casts={865: 1})]
        self.assertEqual(sweep.tool_checks(mage, pair), [("nova", True)])
        self.assertEqual(sweep.tool_checks(mage, [make_row(
            "mage frost", 15, "pair", "won")]), [("nova", False)])

        cat = spec("druid feral cat")
        self.assertEqual(sweep.tool_checks(cat, [make_row(
            "druid feral cat", 55, "even", "won", level=55,
            casts={768: 1})]), [("cat", True)])
        bear = spec("druid feral bear")
        self.assertEqual(sweep.tool_checks(bear, [make_row(
            "druid feral bear", 55, "even", "won", level=55,
            casts={9634: 1})]), [("bear", True)])
        balance = spec("druid balance")
        self.assertEqual(sweep.tool_checks(balance, [make_row(
            "druid balance", 55, "even", "won", level=55,
            casts={24858: 1})]), [("moonkin", True)])
        self.assertEqual(sweep.tool_checks(balance, [make_row(
            "druid balance", 15, "even", "won", level=15)]), [])

    def test_attempt_fight_retries_and_no_slot(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = pathlib.Path(tmp) / "Server.log"
            log.touch()
            bot = make_bot("Alpha")
            request = sweep.FightRequest(
                "even", 0, {"entry": 1234, "name": "Rat", "level": 15,
                            "kind": "melee"}, 1, 0)
            cfg = sweep.Config("", str(log), "", "", "", [15])

            old_retry = sweep.START_RETRY_SECONDS
            old_no_slot = sweep.NO_SLOT_RETRY_SECONDS
            sweep.START_RETRY_SECONDS = 0
            sweep.NO_SLOT_RETRY_SECONDS = 0
            try:
                replies = [
                    "TortoiseBots: arena refused bot=Alpha reason=busy",
                    "TortoiseBots: arena refused bot=Alpha reason=busy",
                    "TortoiseBots: arena started bot=Alpha slot=0",
                ]
                runner = fake_console(str(log), {"Alpha": bot}, replies=replies)
                row, refusals = sweep.attempt_fight(
                    cfg, request, bot, runner,
                    lambda _seconds: None)
                self.assertEqual(row["outcome"], "won")
                self.assertEqual([item["reason"] for item in refusals],
                                 ["busy", "busy"])

                replies = [
                    "TortoiseBots: arena refused bot=Alpha reason=no-slot",
                    "TortoiseBots: arena started bot=Alpha slot=0",
                ]
                row, refusals = sweep.attempt_fight(
                    cfg, request, bot,
                    fake_console(str(log), {"Alpha": bot}, replies=replies),
                    lambda _seconds: None)
                self.assertEqual(row["outcome"], "won")
                self.assertEqual([item["reason"] for item in refusals], ["no-slot"])

                always = lambda _command: (
                    "TortoiseBots: arena refused bot=Alpha reason=dead")
                row, refusals = sweep.attempt_fight(
                    cfg, request, bot, always,
                    lambda _seconds: None)
                self.assertIsNone(row)
                self.assertEqual(len(refusals), 4)
            finally:
                sweep.START_RETRY_SECONDS = old_retry
                sweep.NO_SLOT_RETRY_SECONDS = old_no_slot

    def test_unrelated_console_reply_falls_back_to_the_log_start(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = pathlib.Path(tmp) / "Server.log"
            log.touch()
            bot = make_bot("Alpha")
            request = sweep.FightRequest(
                "even", 0, {"entry": 1234, "name": "Rat", "level": 15,
                            "kind": "melee"}, 1, 0)
            cfg = sweep.Config("", str(log), "", "", "", [15])

            def runner(_command):
                with open(log, "a", encoding="utf-8") as handle:
                    handle.write("[ARENA] start bot=Alpha class=1 level=15 "
                                 "entry=1234 mob=Test_Mob moblevel=15 count=1\n")
                    handle.write(result_line(bot, 1234, 1, 15) + "\n")
                # The tail happened to show another bot's start line.
                return "TortoiseBots: arena started bot=Other slot=0"

            old_wait = sweep.START_LOG_WAIT_SECONDS
            sweep.START_LOG_WAIT_SECONDS = 0.2
            try:
                row, refusals = sweep.attempt_fight(
                    cfg, request, bot, runner, lambda _seconds: None)
            finally:
                sweep.START_LOG_WAIT_SECONDS = old_wait
            self.assertEqual(row["outcome"], "won")
            self.assertEqual(refusals, [])

    def test_another_bots_reply_is_not_ours(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = pathlib.Path(tmp) / "Server.log"
            log.touch()
            bot = make_bot("Alpha")
            request = sweep.FightRequest(
                "even", 0, {"entry": 1234, "name": "Rat", "level": 15,
                            "kind": "melee"}, 1, 0)
            cfg = sweep.Config("", str(log), "", "", "", [15])
            runner = lambda _command: (
                "TortoiseBots: arena started bot=Other slot=0")
            old_wait = sweep.START_LOG_WAIT_SECONDS
            old_retry = sweep.START_RETRY_SECONDS
            sweep.START_LOG_WAIT_SECONDS = 0.01
            sweep.START_RETRY_SECONDS = 0
            try:
                row, refusals = sweep.attempt_fight(
                    cfg, request, bot, runner, lambda _seconds: None)
            finally:
                sweep.START_LOG_WAIT_SECONDS = old_wait
                sweep.START_RETRY_SECONDS = old_retry
            self.assertIsNone(row)
            self.assertEqual([item["reason"] for item in refusals],
                             ["unparsed-reply"] * 4)

    def test_replacement_bot_runs_the_fight(self):
        bots = [make_bot("Alpha"), make_bot("Beta")]
        mobs = {15: [{"entry": 1, "name": "Melee", "level": 15, "kind": "melee"}]}
        units, replacements = sweep.build_plan(
            bots, mobs, [15], [spec("warrior arms")], bots_per_band=1, reps=1)
        with tempfile.TemporaryDirectory() as tmp:
            log = pathlib.Path(tmp) / "Server.log"
            log.touch()
            cfg = sweep.Config("", str(log), "", "", "", [15])

            def runner(command):
                if "Alpha" in command:
                    return "TortoiseBots: arena refused bot=Alpha reason=dead"
                name = "Beta"
                entry, count, level = COMMAND_RE.match(command).groups()[1:]
                with open(log, "a", encoding="utf-8") as handle:
                    handle.write(result_line(bots[1], int(entry), int(count),
                                             int(level)) + "\n")
                return f"TortoiseBots: arena started bot={name} slot=0"

            old_retry = sweep.START_RETRY_SECONDS
            sweep.START_RETRY_SECONDS = 0
            try:
                deps = sweep.Deps(runner, sweep.ReplacementPool(replacements),
                                  lambda _seconds: None)
                rows = sweep.run_work_unit(units[0], cfg, deps)
            finally:
                sweep.START_RETRY_SECONDS = old_retry
            self.assertEqual(len(rows), 3)
            self.assertTrue(all(row["bot"] == "Beta" for row in rows))
            self.assertTrue(all(row["replaced"] for row in rows))
            self.assertEqual([item["reason"] for item in rows[0]["refusals"]],
                             ["dead", "dead", "dead", "dead"])

    def test_full_sweep_with_fake_dashboard_console_and_log(self):
        bots = [
            make_bot("Alpha", level=15),
            make_bot("Magey", cls="mage", level=15, strategy="frost"),
        ]
        dashboard = FakeDashboard(bots)
        try:
            with tempfile.TemporaryDirectory() as tmp:
                mobs_path = pathlib.Path(tmp) / "mobs.json"
                mobs_path.write_text(json.dumps({"bands": [{"level": 15, "mobs": [
                    {"entry": 11, "name": "Melee", "level": 15, "kind": "melee"},
                    {"entry": 22, "name": "Caster", "level": 15, "kind": "caster"},
                ]}]}))
                log = pathlib.Path(tmp) / "Server.log"
                log.touch()
                out = pathlib.Path(tmp) / "out"
                calls = []
                cfg = sweep.Config(
                    console="/bin/false", log=str(log), dashboard=dashboard.url,
                    mobs=str(mobs_path), out=str(out), bands=[15], bots=1,
                    reps=1, parallel=2)
                runner = fake_console(str(log),
                                      {bot["name"]: bot for bot in bots}, calls)
                stdout = io.StringIO()
                rc = sweep.run_sweep(
                    cfg, specs=[spec("warrior arms"), spec("mage frost")],
                    console_runner=runner, sleep=lambda _seconds: None,
                    stdout=stdout)
                self.assertEqual(rc, 0)
                self.assertEqual(len(calls), 6)
                lines = (out / "results.jsonl").read_text().splitlines()
                self.assertEqual(len(lines), 6)
                rows = [json.loads(line) for line in lines]
                self.assertEqual({row["spec"] for row in rows},
                                 {"warrior arms", "mage frost"})
                self.assertEqual({row["scenario"] for row in rows},
                                 {"even", "plus3", "pair"})
                self.assertTrue(all(row["band"] == 15 for row in rows))
                table = (out / "table.md").read_text()
                self.assertIn("| warrior arms | 15 | 3 |", table)
                self.assertIn("nova ✅", table)
                self.assertNotIn("❌ warrior arms", table)

                # Dry run: the same plan, no command and no output files.
                dry_out = pathlib.Path(tmp) / "dry"
                dry_cfg = sweep.Config(
                    console="/bin/false", log=str(log), dashboard=dashboard.url,
                    mobs=str(mobs_path), out=str(dry_out), bands=[15], bots=1,
                    reps=1, parallel=2, dry_run=True)
                dry_stdout = io.StringIO()
                sweep.run_sweep(
                    dry_cfg, specs=[spec("warrior arms"), spec("mage frost")],
                    console_runner=lambda _command: self.fail("dry run sent a command"),
                    stdout=dry_stdout)
                plan = dry_stdout.getvalue().splitlines()
                self.assertEqual(len(plan), 6)
                self.assertTrue(all(line.startswith("dry-run:") for line in plan))
                self.assertFalse(dry_out.exists())
        finally:
            dashboard.close()

    def test_cli_main_with_a_console_script(self):
        bots = [make_bot("Alpha", level=15)]
        dashboard = FakeDashboard(bots)
        try:
            with tempfile.TemporaryDirectory() as tmp:
                root = pathlib.Path(tmp)
                mobs_path = root / "mobs.json"
                mobs_path.write_text(json.dumps({"bands": [{"level": 15, "mobs": [
                    {"entry": 11, "name": "Melee", "level": 15, "kind": "melee"},
                    {"entry": 22, "name": "Caster", "level": 15, "kind": "caster"},
                ]}]}))
                log = root / "Server.log"
                log.touch()
                console = root / "console.sh"
                console.write_text(
                    "#!/usr/bin/env python3\n"
                    "import re, sys\n"
                    "cmd = sys.argv[1]\n"
                    "m = re.match(r'^\\.tb arena (\\S+) (\\d+) (\\d+) level=(\\d+)$', cmd)\n"
                    "name, entry, count, level = m.groups()\n"
                    f"line = ('[ARENA] result bot=%s class=1 level=%s entry=%s '\n"
                    f"        'mob=Test_Mob moblevel=%s count=%s outcome=won secs=1.0 '\n"
                    f"        'hp=50.0 mobhp=0 killed=%s pet=1 kit=arms slot=0 casts=') % (\n"
                    f"            name, level, entry, level, count, count)\n"
                    f"with open({str(log)!r}, 'a') as handle:\n"
                    f"    handle.write(line + '\\n')\n"
                    f"print('TortoiseBots: arena started bot=%s slot=0' % name)\n")
                console.chmod(0o755)
                out = root / "out"
                old_settle = sweep.BOT_SETTLE_SECONDS
                sweep.BOT_SETTLE_SECONDS = 0
                try:
                    with contextlib.redirect_stdout(io.StringIO()):
                        rc = sweep.main([
                            "--console", str(console), "--log", str(log),
                            "--dashboard", dashboard.url, "--mobs", str(mobs_path),
                            "--out", str(out), "--bands", "15", "--bots", "1",
                            "--reps", "1", "--parallel", "1",
                        ])
                finally:
                    sweep.BOT_SETTLE_SECONDS = old_settle
                self.assertEqual(rc, 0)
                rows = [json.loads(line) for line in
                        (out / "results.jsonl").read_text().splitlines()]
                self.assertEqual(len(rows), 3)
                self.assertTrue(all(row["spec"] == "warrior arms" for row in rows))
                self.assertIn("| warrior arms | 15 | 3 |", (out / "table.md").read_text())
        finally:
            dashboard.close()

    def test_parse_bands(self):
        self.assertEqual(sweep.parse_bands("15, 35,55"), [15, 35, 55])


if __name__ == "__main__":
    unittest.main()
