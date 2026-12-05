#!/usr/bin/env python3
"""Run the `.tb arena` command over every pool-bot spec and band, and write one table.

The command moves the bot to GM Island, spawns the mobs and logs one `[ARENA] result`
line per fight (diag/arena/common.md). This script only needs the dashboard (bot list),
that log and the console. Standard library only.

    python3 tools/arena_sweep.py --mobs mobs.json --out out [--dry-run]

One fight per bot at a time; bots run in parallel (`--parallel`, default 20).
"""
import argparse
import http.cookiejar
import json
import os
import re
import statistics
import subprocess
import sys
import threading
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

DEFAULT_CONSOLE = "/mnt/nvme/TortoiseBotsProjects/Forever/forever-local/console.sh"
DEFAULT_LOG = "/mnt/nvme/TortoiseBotsProjects/Forever/forever-local/logs/Server.log"
DEFAULT_DASHBOARD = "http://127.0.0.1:8096"
DASHBOARD_USER = "admin@forever"
DASHBOARD_PASSWORD = "admin"

START_RETRY_SECONDS = 20
MAX_START_RETRIES = 3
NO_SLOT_RETRY_SECONDS = 10
# A full island is a wait, not a bot failure; stop only if it stays full for ten minutes.
MAX_NO_SLOT_RETRIES = 60
RESULT_TIMEOUT_SECONDS = 150
# console.sh prints the last five server log lines after one second, so a parallel
# command's reply can be cut off; the start line in the log identifies our own start.
START_LOG_WAIT_SECONDS = 5.0
POLL_SECONDS = 0.2
# The command logs the result before teleporting the bot home; the next start would see
# "busy" while that teleport is in flight.
BOT_SETTLE_SECONDS = 3.0

# Player spell ids by name. Classic rank ids; a bot casts the rank it knows.
SPELL_IDS = {
    "frost nova": (122, 865, 6131, 10230, 27087),
    "raptor strike": (2973, 14260, 14261, 14262, 14263, 14264, 14265, 14266),
    "mongoose bite": (1495, 14269, 14270, 14271),
    "bear form": (5487,),
    "dire bear form": (9634,),
    "cat form": (768,),
    "moonkin form": (24858,),
}
FROST_NOVA_IDS = frozenset(SPELL_IDS["frost nova"])
HUNTER_MELEE_IDS = frozenset(SPELL_IDS["raptor strike"] + SPELL_IDS["mongoose bite"])
BEAR_FORM_IDS = frozenset(SPELL_IDS["bear form"] + SPELL_IDS["dire bear form"])
CAT_FORM_IDS = frozenset(SPELL_IDS["cat form"])
MOONKIN_FORM_IDS = frozenset(SPELL_IDS["moonkin form"])

CLASS_BY_ID = {
    1: "warrior",
    2: "paladin",
    3: "hunter",
    4: "rogue",
    5: "priest",
    7: "shaman",
    8: "mage",
    9: "warlock",
    11: "druid",
}

# The combat strategies SliceAiFactory adds per class and talent tab (forever/src/slice/
# SliceAiFactory.cpp), plus the `cat`/`bear` aliases the command's kit may use.
@dataclass(frozen=True)
class Spec:
    class_name: str
    name: str
    strategies: tuple
    form: str = ""

    @property
    def key(self):
        return f"{self.class_name} {self.name}"


SPECS = (
    Spec("warrior", "arms", ("arms",)),
    Spec("warrior", "fury", ("fury",)),
    Spec("warrior", "protection", ("protection",)),
    Spec("paladin", "holy", ("holy",)),
    Spec("paladin", "protection", ("protection",)),
    Spec("paladin", "retribution", ("retribution",)),
    Spec("hunter", "beast mastery", ("beast mastery",)),
    Spec("hunter", "marksmanship", ("marksmanship",)),
    Spec("hunter", "survival", ("survival",)),
    Spec("rogue", "assassination", ("assassination",)),
    Spec("rogue", "combat", ("combat",)),
    Spec("rogue", "subtlety", ("subtlety",)),
    Spec("priest", "discipline", ("discipline",)),
    Spec("priest", "holy", ("holy",)),
    Spec("priest", "shadow", ("shadow",)),
    Spec("shaman", "elemental", ("elemental",)),
    Spec("shaman", "enhancement", ("enhancement",)),
    Spec("shaman", "restoration", ("restoration",)),
    Spec("mage", "arcane", ("arcane",)),
    Spec("mage", "fire", ("fire",)),
    Spec("mage", "frost", ("frost",)),
    Spec("warlock", "affliction", ("affliction",)),
    Spec("warlock", "demonology", ("demonology",)),
    Spec("warlock", "destruction", ("destruction",)),
    Spec("druid", "balance", ("balance",), "moonkin"),
    Spec("druid", "feral cat", ("dps feral", "cat"), "cat"),
    Spec("druid", "feral bear", ("tank feral", "bear"), "bear"),
    Spec("druid", "restoration", ("restoration",)),
)
SPEC_BY_CLASS = {}
for _spec in SPECS:
    SPEC_BY_CLASS.setdefault(_spec.class_name, []).append(_spec)

# scenario -> (mob count, level offset from the bot)
SCENARIOS = (
    ("even", 1, 0),
    ("plus3", 1, 3),
    ("pair", 2, 0),
)

STARTED_RE = re.compile(r"started bot=(\S+)")
REFUSED_RE = re.compile(r"refused bot=(\S+) reason=(\S+)")


class SweepError(Exception):
    pass


@dataclass
class Config:
    console: str
    log: str
    dashboard: str
    mobs: str
    out: str
    bands: list
    bots: int = 2
    reps: int = 3
    parallel: int = 20
    dry_run: bool = False


@dataclass
class FightRequest:
    scenario: str
    rep: int
    mob: dict
    count: int
    level_offset: int

    def level_for(self, bot_level):
        return bot_level + self.level_offset


@dataclass
class WorkUnit:
    spec: Spec
    band: int
    bot: dict
    requests: list


@dataclass
class Deps:
    console_runner: object
    replacements: object
    sleep: object


def class_name(bot):
    value = bot.get("class")
    if isinstance(value, int):
        return CLASS_BY_ID.get(value, "")
    return str(value or "").strip().lower()


def strategy_names(bot):
    value = bot.get("strategy")
    if isinstance(value, (list, tuple)):
        raw = value
    else:
        raw = str(value or "").split(",")
    return [str(item).strip().lower() for item in raw if str(item).strip()]


def bot_level(bot):
    try:
        return int(float(bot.get("level")))
    except (TypeError, ValueError):
        return None


def bot_name(bot):
    return str(bot.get("name") or "")


def spec_for_bot(bot):
    """The spec whose class kit the bot's combat strategy list names, or None."""
    strategies = set(strategy_names(bot))
    cls = class_name(bot)
    for spec in SPEC_BY_CLASS.get(cls, ()):
        if any(name in strategies for name in spec.strategies):
            return spec
    return None


def rank_bots(bots, spec, band, window=4):
    ranked = []
    for bot in bots:
        if str(bot.get("kind", "")).lower() != "pool":
            continue
        if str(bot.get("state", "")).lower() in ("combat", "dead"):
            continue
        if spec_for_bot(bot) != spec:
            continue
        level = bot_level(bot)
        if level is None or abs(level - band) > window:
            continue
        ranked.append((abs(level - band), level, bot_name(bot), bot))
    ranked.sort(key=lambda item: item[:3])
    return [item[-1] for item in ranked]


def alternate_mobs(mobs):
    melee = [mob for mob in mobs if mob["kind"] == "melee"]
    caster = [mob for mob in mobs if mob["kind"] == "caster"]
    other = [mob for mob in mobs if mob["kind"] not in ("melee", "caster")]
    ordered = []
    for index in range(max(len(melee), len(caster))):
        if index < len(melee):
            ordered.append(melee[index])
        if index < len(caster):
            ordered.append(caster[index])
    ordered.extend(other)
    return ordered


def load_mobs(path):
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    bands = {}
    for band in data.get("bands", []):
        level = int(band["level"])
        mobs = []
        for mob in band.get("mobs", []):
            mobs.append({
                "entry": int(mob["entry"]),
                "name": str(mob.get("name", "")),
                "level": int(mob.get("level", level)),
                "kind": str(mob.get("kind", "melee")).strip().lower(),
            })
        bands[level] = mobs
    return bands


def build_plan(bots, mobs_by_band, bands, specs, bots_per_band, reps):
    units = []
    replacements = {}
    positions = {}
    for spec in specs:
        for band in bands:
            ranked = rank_bots(bots, spec, band)
            replacements[(spec.key, band)] = ranked[bots_per_band:]
            mobs = alternate_mobs(mobs_by_band.get(band, []))
            if not mobs:
                continue
            for bot in ranked[:bots_per_band]:
                requests = []
                for rep in range(reps):
                    for scenario, count, offset in SCENARIOS:
                        pos = positions.get(band, 0)
                        requests.append(FightRequest(
                            scenario, rep, mobs[pos % len(mobs)], count, offset))
                        positions[band] = pos + 1
                units.append(WorkUnit(spec, band, bot, requests))
    return units, replacements


class ReplacementPool:
    def __init__(self, mapping):
        self._queues = {key: list(value) for key, value in mapping.items()}
        self._lock = threading.Lock()

    def take(self, spec_key, band):
        with self._lock:
            queue = self._queues.get((spec_key, band))
            return queue.pop(0) if queue else None


def parse_result_line(line):
    """Parse one `[ARENA] result ...` line; None for any other line."""
    marker = "[ARENA] result "
    if marker not in line:
        return None
    fields = {}
    for token in line.split(marker, 1)[1].split():
        if "=" in token:
            key, value = token.split("=", 1)
            fields[key] = value
    try:
        row = {
            "bot": fields["bot"],
            "class": int(fields["class"]),
            "level": int(fields["level"]),
            "entry": int(fields["entry"]),
            "mob": fields.get("mob", ""),
            "moblevel": int(fields["moblevel"]),
            "count": int(fields["count"]),
            "outcome": fields["outcome"],
            "secs": float(fields["secs"]),
            "hp": float(fields["hp"]),
            "mobhp": float(fields.get("mobhp", 0)),
            "killed": int(fields.get("killed", 0)),
            "pet": int(fields.get("pet", 0)),
            "kit": fields.get("kit", ""),
            "casts": parse_casts(fields.get("casts", "")),
        }
    except (KeyError, ValueError):
        return None
    if "slot" in fields:
        try:
            row["slot"] = int(fields["slot"])
        except ValueError:
            pass
    return row


def parse_casts(text):
    casts = {}
    for item in text.split(";"):
        if ":" not in item:
            continue
        spell, count = item.split(":", 1)
        try:
            casts[int(spell)] = int(count)
        except ValueError:
            continue
    return casts


def cast_ids(row):
    return set(row.get("casts") or ())


def log_size(path):
    try:
        return os.path.getsize(path)
    except OSError:
        return 0


def wait_for_result(log_path, name, entry, count, start_offset, timeout, sleep):
    deadline = time.monotonic() + timeout
    offset = start_offset
    buffer = b""
    while time.monotonic() < deadline:
        try:
            with open(log_path, "rb") as handle:
                size = os.fstat(handle.fileno()).st_size
                if size < offset:
                    offset = 0
                    buffer = b""
                handle.seek(offset)
                chunk = handle.read()
                offset = handle.tell()
        except OSError:
            chunk = b""
        if chunk:
            buffer += chunk
            while b"\n" in buffer:
                raw, buffer = buffer.split(b"\n", 1)
                row = parse_result_line(raw.decode("utf-8", "replace"))
                if (row and row["bot"] == name and row["entry"] == entry
                        and row["count"] == count):
                    return row
            continue
        sleep(POLL_SECONDS)
    return None


def parse_reply(reply, name):
    """(started, refusal reason) for this bot from a console reply."""
    for match in STARTED_RE.finditer(reply):
        if match.group(1) == name:
            return True, None
    for match in REFUSED_RE.finditer(reply):
        if match.group(1) == name:
            return False, match.group(2)
    return None, None


def find_start(log_path, name, start_offset):
    try:
        with open(log_path, "rb") as handle:
            handle.seek(start_offset)
            chunk = handle.read()
    except OSError:
        return False
    needle = f" bot={name} ".encode()
    for raw in chunk.split(b"\n"):
        line = raw
        if b"[ARENA] start " in line and needle in line:
            return True
    return False


def wait_for_start(log_path, name, start_offset, timeout, sleep):
    deadline = time.monotonic() + timeout
    while True:
        if find_start(log_path, name, start_offset):
            return True
        if time.monotonic() >= deadline:
            return False
        sleep(POLL_SECONDS)


def run_console(path, command, timeout=90):
    try:
        proc = subprocess.run([path, command], capture_output=True, text=True,
                              timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as error:
        return f"console-error: {error}"
    return (proc.stdout or "") + (proc.stderr or "")


def attempt_fight(cfg, request, bot, console_runner, sleep):
    """One fight on one bot: (result-or-synthetic row, refusal records), or None if refused."""
    name = bot_name(bot)
    level = bot_level(bot)
    if level is None:
        return None, [{"bot": name, "reason": "unknown-level"}]
    mob_level = request.level_for(level)
    refusals = []
    retries = 0
    no_slot_waits = 0
    while True:
        start_offset = log_size(cfg.log)
        reply = console_runner(
            f".tb arena {name} {request.mob['entry']} {request.count} level={mob_level}")
        started, reason = parse_reply(reply, name)
        if started is not True and find_start(cfg.log, name, start_offset):
            started = True
        if started is None:
            if wait_for_start(cfg.log, name, start_offset,
                              START_LOG_WAIT_SECONDS, sleep):
                started = True
        if started:
            row = wait_for_result(cfg.log, name, request.mob["entry"], request.count,
                                  start_offset, RESULT_TIMEOUT_SECONDS, sleep)
            if row is not None:
                return row, refusals
            return {
                "bot": name,
                "level": level,
                "entry": request.mob["entry"],
                "mob": request.mob.get("name", ""),
                "moblevel": mob_level,
                "count": request.count,
                "outcome": "timeout",
                "secs": float(RESULT_TIMEOUT_SECONDS),
                "hp": 0.0,
                "mobhp": 100.0,
                "killed": 0,
                "pet": 0,
                "casts": {},
                "synthetic": True,
            }, refusals
        refusals.append({"bot": name, "reason": reason or "unparsed-reply",
                             "reply": reply[:200].strip()})
        if reason == "no-slot":
            no_slot_waits += 1
            if no_slot_waits > MAX_NO_SLOT_RETRIES:
                return None, refusals
            sleep(NO_SLOT_RETRY_SECONDS)
            continue
        if retries >= MAX_START_RETRIES:
            return None, refusals
        retries += 1
        sleep(START_RETRY_SECONDS)


def refused_row(spec, band, request, bot, refusals):
    level = bot_level(bot)
    return {
        "spec": spec.key,
        "band": band,
        "scenario": request.scenario,
        "rep": request.rep,
        "bot": bot_name(bot),
        "level": level,
        "entry": request.mob["entry"],
        "mob": request.mob.get("name", ""),
        "moblevel": request.level_for(level) if level is not None else None,
        "count": request.count,
        "outcome": "refused",
        "refusals": refusals,
    }


def run_work_unit(unit, cfg, deps):
    spec = unit.spec
    band = unit.band
    bot = unit.bot
    original = bot_name(bot)
    rows = []
    pending = []
    index = 0
    while index < len(unit.requests):
        request = unit.requests[index]
        row, refusals = attempt_fight(cfg, request, bot,
                                      deps.console_runner, deps.sleep)
        pending.extend(refusals)
        if row is None:
            replacement = deps.replacements.take(spec.key, band)
            if replacement is not None:
                bot = replacement
                continue
            rows.append(refused_row(spec, band, request, bot, pending))
            pending = []
            for rest in unit.requests[index + 1:]:
                rows.append(refused_row(spec, band, rest, bot, []))
            break
        row.update({
            "spec": spec.key,
            "band": band,
            "scenario": request.scenario,
            "rep": request.rep,
            "mob_entry": request.mob["entry"],
            "mob_kind": request.mob["kind"],
            "requested_bot": original,
            "replaced": bot_name(bot) != original,
            "refusals": pending,
        })
        rows.append(row)
        pending = []
        index += 1
        if index < len(unit.requests):
            deps.sleep(BOT_SETTLE_SECONDS)
    return rows


def fetch_bots(base_url, timeout=30):
    base = base_url.rstrip("/")
    jar = http.cookiejar.CookieJar()
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(jar))
    payload = json.dumps({
        "username": DASHBOARD_USER,
        "password": DASHBOARD_PASSWORD,
    }).encode("utf-8")
    login = urllib.request.Request(
        base + "/api/v1/auth/login", data=payload,
        headers={"Content-Type": "application/json"}, method="POST")
    try:
        with opener.open(login, timeout=timeout) as response:
            response.read()
        with opener.open(base + "/api/v1/bots", timeout=timeout) as response:
            data = json.loads(response.read().decode("utf-8"))
    except (OSError, ValueError) as error:
        raise SweepError(f"dashboard {base}: {error}") from error
    if isinstance(data, dict):
        for key in ("bots", "data", "items"):
            if isinstance(data.get(key), list):
                data = data[key]
                break
        else:
            raise SweepError(f"dashboard {base}: no bot list in the response")
    if not isinstance(data, list):
        raise SweepError(f"dashboard {base}: the bot list is not a list")
    return data


def win_percent(rows):
    if not rows:
        return None
    won = sum(1 for row in rows if row.get("outcome") == "won")
    return 100.0 * won / len(rows)


def median(values):
    return statistics.median(values) if values else None


def is_red(spec_rows):
    even = [row for row in spec_rows if row.get("scenario") == "even"
            and row.get("outcome") != "refused"]
    if not even:
        return False
    percent = win_percent(even)
    if percent is not None and percent < 90:
        return True
    for row in even:
        if row.get("outcome") != "died":
            continue
        level = row.get("level")
        mob_level = row.get("moblevel")
        if level is not None and mob_level is not None and mob_level <= level:
            return True
    return False


def tool_checks(spec, rows):
    if not rows:
        return []
    checks = []
    if spec.class_name in ("hunter", "warlock"):
        # A pet can die in the fight; the spec fails only when most fights had none.
        checks.append(("pet", sum(row.get("pet") == 1 for row in rows) * 2 > len(rows)))
    if spec.form == "bear":
        checks.append(("bear", any(cast_ids(row) & BEAR_FORM_IDS for row in rows)))
    elif spec.form == "cat":
        checks.append(("cat", any(cast_ids(row) & CAT_FORM_IDS for row in rows)))
    elif spec.form == "moonkin":
        eligible = [row for row in rows if (row.get("level") or 0) >= 40]
        if eligible:
            checks.append(("moonkin",
                           any(cast_ids(row) & MOONKIN_FORM_IDS for row in eligible)))
    if spec.class_name == "mage":
        pair = [row for row in rows if row.get("scenario") == "pair"]
        if pair:
            checks.append(("nova", any(cast_ids(row) & FROST_NOVA_IDS for row in pair)))
    if spec.class_name == "hunter" and spec.name == "survival":
        checks.append(("melee", any(cast_ids(row) & HUNTER_MELEE_IDS for row in rows)))
    return checks


def render_table(rows, specs, bands):
    results = [row for row in rows if row.get("outcome") != "refused"]
    refused = [row for row in rows if row.get("outcome") == "refused"]
    lines = [
        "| Spec | Band | Fights | Even | +3 | Pair | Median HP | Median s | Deaths | Broke/TO | Tools |",
        "| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :--- |",
    ]
    for spec in specs:
        for band in bands:
            spec_rows = [row for row in results
                         if row.get("spec") == spec.key and row.get("band") == band]
            by_scenario = {
                scenario: [row for row in spec_rows if row.get("scenario") == scenario]
                for scenario, _, _ in SCENARIOS
            }
            wins = [row for row in spec_rows if row.get("outcome") == "won"]
            hp = median([row.get("hp") for row in wins
                         if row.get("hp") is not None])
            secs = median([row.get("secs") for row in spec_rows
                           if row.get("secs") is not None])
            deaths = sum(1 for row in spec_rows if row.get("outcome") == "died")
            broke = sum(1 for row in spec_rows
                        if row.get("outcome") in ("broke", "timeout"))
            checks = tool_checks(spec, spec_rows)
            tools = ", ".join(
                f"{label} {'✅' if ok else '❌'}" for label, ok in checks) or "–"

            def pct(scenario):
                value = win_percent(by_scenario[scenario])
                return "–" if value is None else f"{value:.0f}%"

            spec_cell = f"❌ {spec.key}" if is_red(spec_rows) else spec.key
            lines.append(
                f"| {spec_cell} | {band} | {len(spec_rows)} | {pct('even')} | "
                f"{pct('plus3')} | {pct('pair')} | "
                f"{'–' if hp is None else f'{hp:.0f}%'} | "
                f"{'–' if secs is None else f'{secs:.1f}'} | {deaths} | {broke} | {tools} |")
    total_refusals = sum(len(row.get("refusals") or []) for row in results + refused)
    lines.append("")
    lines.append(f"Refusals: {total_refusals} start refusal(s); "
                 f"{len(refused)} fight(s) did not run (see results.jsonl).")
    lines.append("❌ = even win rate below 90%, or an even-scenario death to a mob "
                 "at or below the bot's level.")
    return "\n".join(lines) + "\n"


def dry_run_lines(units, out):
    for unit in units:
        level = bot_level(unit.bot)
        for request in unit.requests:
            scenario_level = (level + request.level_offset
                              if level is not None else None)
            out.write(
                f"dry-run: {unit.spec.key} band={unit.band} bot={bot_name(unit.bot)} "
                f"scenario={request.scenario} rep={request.rep} "
                f"mob={request.mob['entry']} ({request.mob['kind']}) "
                f"level={scenario_level} count={request.count}\n")


def run_sweep(cfg, specs=SPECS, console_runner=None, fetch_bots_fn=None,
              sleep=time.sleep, stdout=None):
    stdout = stdout or sys.stdout
    try:
        mobs_by_band = load_mobs(cfg.mobs)
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise SweepError(f"mobs {cfg.mobs}: {error}") from error
    bots = (fetch_bots_fn(cfg.dashboard) if fetch_bots_fn
            else fetch_bots(cfg.dashboard))
    units, replacements = build_plan(bots, mobs_by_band, cfg.bands, specs,
                                     cfg.bots, cfg.reps)
    if cfg.dry_run:
        if not units:
            print("arena_sweep: no bot matched any spec/band", file=stdout)
        dry_run_lines(units, stdout)
        return 0
    out = Path(cfg.out)
    out.mkdir(parents=True, exist_ok=True)
    runner = console_runner or (lambda command: run_console(cfg.console, command))
    deps = Deps(runner, ReplacementPool(replacements), sleep)
    rows = []
    if units:
        with ThreadPoolExecutor(max_workers=max(1, min(cfg.parallel, len(units)))) as pool:
            for part in pool.map(lambda unit: run_work_unit(unit, cfg, deps), units):
                rows.extend(part)
    with (out / "results.jsonl").open("w", encoding="utf-8") as handle:
        for row in rows:
            handle.write(json.dumps(row, sort_keys=False) + "\n")
    table = render_table(rows, specs, cfg.bands)
    (out / "table.md").write_text(table, encoding="utf-8")
    print(f"arena_sweep: {len(rows)} rows -> {out / 'results.jsonl'}, "
          f"{out / 'table.md'}", file=stdout)
    return 0


def parse_bands(text):
    bands = []
    for part in text.split(","):
        part = part.strip()
        if part:
            bands.append(int(part))
    return bands


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--console", default=DEFAULT_CONSOLE)
    parser.add_argument("--log", default=DEFAULT_LOG)
    parser.add_argument("--dashboard", default=DEFAULT_DASHBOARD)
    parser.add_argument("--mobs", required=True, help="mobs JSON")
    parser.add_argument("--out", required=True, help="output directory")
    parser.add_argument("--bands", default="15,35,55")
    parser.add_argument("--bots", type=int, default=2)
    parser.add_argument("--reps", type=int, default=3)
    parser.add_argument("--parallel", type=int, default=20)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv)
    cfg = Config(
        console=args.console,
        log=args.log,
        dashboard=args.dashboard,
        mobs=args.mobs,
        out=args.out,
        bands=parse_bands(args.bands),
        bots=args.bots,
        reps=args.reps,
        parallel=args.parallel,
        dry_run=args.dry_run,
    )
    try:
        return run_sweep(cfg)
    except SweepError as error:
        print(f"arena_sweep: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
