#!/usr/bin/env python3
"""Convert Karrz's per-dungeon tactics tables into our `ai_boss_tactic` rows.

Source: Karrz's bots in ForeverCore branch `forever-bots`, files
src/modules/PlayerbotV2/Bot/Dungeon/Tactics/DungeonTacticsData_<dungeon>.cpp
(GPL-2.0, used with permission). The tables were read at commit b441bf74e0; the
three dungeon files this port ships are stockade, sfk and bfd.

Mapping (only what our table can express):
  * Mob::Boss rows only. His trash rows have no per-boss table on our side; the
    ones flagged CcPriority or with kill priority >= 4 are reported for the
    forever-agent plans instead, never turned into rows here.
  * Ctr::Interrupt      -> kind `interrupt`, spell_id (a spell that never has a
                           cast bar cannot be kicked and is reported, not written).
  * Ctr::Dispel         -> kind `dispel_priority`, spell_id; priority is 4 - his
                           severity (severity 3 first), and only severity >= 2 is
                           written, the bar his own advice applies. His severity 0
                           and 1 dispels are reported.
  * Ctr::StepOut        -> kind `avoid_cast`, spell_id, param 12 yd. The source
                           carries no radius: 12 yd is the five-man convention of
                           the existing rows (a 10 yd spell radius plus a 2 yd
                           margin). An instant spell gives the bot no cast bar to
                           step out of, so it is reported instead.
  * summons array       -> kind `kill_first`, target_entry in array order, unless
                           the entry is not a fight add (reasons in
                           NOT_FIGHT_ADDS).
  * Everything else (Ctr::Purge enemy buffs, Ctr::StopDamage, Ctr::None, enrage,
    charms, fears without a counter, ...) is reported as not mapped: our table
    has no row kind for it.

His `kCastUnknown` is not a cast time. Ours comes from data/boss/names.json, or,
for an interrupt, from the boss data's `int` flag without `ok.interrupt=nokick`
(a cast bar the core can kick); a spell with neither is reported, not written.

Before a row is written it must pass two source checks:
  * the spell is not marked SF::Unverified (his own "recalled, not checked" mark);
  * forever/data/waterys/tactic-spells.csv has the (dungeon, boss, spell) fact
    with exists=yes and cast evidence on Forever (the client DB2 build 70938
    check PR #540 used).

Usage:
    python3 forever/tools/karrz_tactics_convert.py --source-dir DIR \
        [--spells-csv PATH] [--names-json PATH] [--boss-csv PATH] [--out PATH] [--report PATH]

The shipped migration is forever/sql/world/2026_12_01_00_tortoisebots_boss_tactics_karrz.sql;
regenerate it from the three source files only when the source commit changes.
"""
import argparse
import csv
import json
import os
import re
import sys

KARRZ_COMMIT = "b441bf74e0"
SPELLS_CSV = "forever/data/waterys/tactic-spells.csv"
NAMES_JSON = "data/boss/names.json"
BOSS_CSV = "data/boss/boss_abilities.csv"

# His cast time for a spell his table does not know; not a cast time of its own.
CAST_UNKNOWN_MS = 0xFFFF

# The boss data's map column for each source file.
DUNGEON_SLUGS = {
    "stockade": "stormwind_stockade",
    "sfk": "shadowfang_keep",
    "bfd": "blackfathom_deeps",
}

# The emitted row's own convention for a StepOut blast (see the module docstring).
AVOID_RADIUS = 12

# Summons that are not fight adds, with the reason. Entries are (dungeon map name, boss entry, creature entry).
NOT_FIGHT_ADDS = {
    ("Shadowfang Keep", 4274, 4275):
        "Arugal's intro cameo (trigger, not an add)",
    ("Shadowfang Keep", 4274, 4627):
        "the Voidwalkers spawn from the gate script after Fenrus dies, so a row under him never fires",
    ("Blackfathom Deeps", 4829, 6729):
        "Morridune, a quest NPC, does not join the fight",
}

DUNGEONS = {
    "stockade": 34,
    "sfk": 33,
    "bfd": 48,
}


class Drop:
    def __init__(self, dungeon, boss, entry, spell, name, reason):
        self.dungeon = dungeon
        self.boss = boss
        self.entry = entry
        self.spell = spell
        self.name = name
        self.reason = reason

    def __str__(self):
        return "%s %s (%u) spell %u %s: %s" % (
            self.dungeon, self.boss, self.entry, self.spell, self.name, self.reason)


class Row:
    def __init__(self, map_id, boss_entry, kind, target_entry, spell_id, priority, param, comment):
        self.map = map_id
        self.boss_entry = boss_entry
        self.kind = kind
        self.target_entry = target_entry
        self.spell_id = spell_id
        self.priority = priority
        self.param = param
        self.comment = comment

    def key(self):
        return (self.map, self.boss_entry, self.kind, self.target_entry, self.spell_id, 0, 100)

    def values(self):
        return (self.map, self.boss_entry, self.kind, self.target_entry, self.spell_id,
                self.priority, self.param, 0, 100, self.comment)


class Spell:
    def __init__(self, fields):
        self.spell = int(fields[0])
        self.name = unquote(fields[1])
        self.cast_ms = cast_ms(fields[3])
        self.tags = flags(fields[4], "Tag::")
        self.counters = flags(fields[19], "Ctr::")
        self.severity = int(fields[20])
        self.flags = flags(fields[22], "SF::")


class Mob:
    def __init__(self, fields):
        self.entry = int(fields[0])
        self.name = unquote(fields[1])
        self.flags = flags(fields[8], "Mob::")
        self.cc = flags(fields[10], "Cc::")
        self.priority = int(fields[11])
        self.spells_name = fields[14]
        self.spells_count = int(fields[15])
        self.summons_name = fields[16]
        self.summon_count = int(fields[17])
        self.note = unquote(fields[18])


class Dungeon:
    def __init__(self, key, map_id, name):
        self.key = key
        self.map = map_id
        self.name = name
        self.spells = {}   # per-mob entry -> [Spell]
        self.mobs = []
        self.summons = {}  # per-mob entry -> [creature entry]


def strip_comments(text):
    """Drop `//` comments outside string and character literals."""
    out = []
    i = 0
    quote = None
    while i < len(text):
        ch = text[i]
        if quote:
            out.append(ch)
            if ch == "\\" and i + 1 < len(text):
                out.append(text[i + 1])
                i += 2
                continue
            if ch == quote:
                quote = None
            i += 1
            continue
        if ch in "\"'":
            quote = ch
            out.append(ch)
            i += 1
            continue
        if ch == "/" and i + 1 < len(text) and text[i + 1] == "/":
            while i < len(text) and text[i] != "\n":
                i += 1
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def unquote(text):
    text = text.strip()
    if len(text) >= 2 and text[0] == '"' and text[-1] == '"':
        body = text[1:-1]
        return body.replace('\\"', '"').replace("\\\\", "\\")
    return text


def cast_ms(text):
    text = text.strip()
    if text == "kCastUnknown":
        return CAST_UNKNOWN_MS
    return int(text)


def flags(text, prefix):
    out = {part.strip()[len(prefix):] for part in text.split("|")
           if part.strip().startswith(prefix)}
    out.discard("None")
    return out


def arrays(text):
    """(name, body) for every `constexpr <type> <name>[] = { ... };` in text."""
    out = []
    for match in re.finditer(r"constexpr\s+[\w:]+\s+(k\w+)\[\]\s*=\s*\{", text):
        depth = 1
        i = match.end()
        start = i
        quote = None
        while i < len(text) and depth:
            ch = text[i]
            if quote:
                if ch == "\\":
                    i += 2
                    continue
                if ch == quote:
                    quote = None
            elif ch in "\"'":
                quote = ch
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
            i += 1
        out.append((match.group(1), text[start:i - 1]))
    return out


def rows(body):
    """The `{ ... }` tuples of an array body."""
    out = []
    depth = 0
    start = 0
    i = 0
    quote = None
    while i < len(body):
        ch = body[i]
        if quote:
            if ch == "\\":
                i += 2
                continue
            if ch == quote:
                quote = None
        elif ch in "\"'":
            quote = ch
        elif ch == "{":
            if depth == 0:
                start = i + 1
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                out.append(body[start:i])
        i += 1
    return out


def fields(text):
    out = []
    cur = []
    quote = None
    i = 0
    while i < len(text):
        ch = text[i]
        if quote:
            cur.append(ch)
            if ch == "\\":
                cur.append(text[i + 1] if i + 1 < len(text) else "")
                i += 2
                continue
            if ch == quote:
                quote = None
        elif ch in "\"'":
            quote = ch
            cur.append(ch)
        elif ch == ",":
            out.append("".join(cur).strip())
            cur = []
        else:
            cur.append(ch)
        i += 1
    if cur:
        out.append("".join(cur).strip())
    return out


def load_dungeon(path):
    with open(path, encoding="utf-8") as handle:
        text = strip_comments(handle.read())
    key_match = re.search(r"MapTactics const kTactics_(\w+)\s*=\s*\{\s*(\d+),\s*\"((?:[^\"\\]|\\.)*)\"", text)
    if not key_match:
        raise ValueError("%s: no kTactics map line" % path)
    key = key_match.group(1)
    dungeon = Dungeon(key, int(key_match.group(2)), unquote('"%s"' % key_match.group(3)))
    if dungeon.map != DUNGEONS.get(key):
        raise ValueError("%s: map %u does not match the expected map for %s" % (path, dungeon.map, key))
    for name, body in arrays(text):
        if name == "kMobs_" + key:
            dungeon.mobs = [Mob(fields(raw)) for raw in rows(body)]
        elif name.startswith("kSpells_" + key + "_"):
            entry = int(name.rsplit("_", 1)[1])
            dungeon.spells[entry] = [Spell(fields(raw)) for raw in rows(body)]
        elif name.startswith("kSummons_" + key + "_"):
            entry = int(name.rsplit("_", 1)[1])
            dungeon.summons[entry] = [int(v.strip().rstrip("u")) for v in body.split(",") if v.strip()]
    if not dungeon.mobs:
        raise ValueError("%s: no kMobs_%s table" % (path, key))
    # A stale or mistyped array reference silently drops a boss's rows; the mob row declares the counts.
    for mob in dungeon.mobs:
        spells = len(dungeon.spells.get(mob.entry, []))
        if mob.spells_count != spells:
            raise ValueError("%s: %s (%u) declares %u spells, kSpells_%s_%u has %u" % (
                path, mob.name, mob.entry, mob.spells_count, key, mob.entry, spells))
        summons = len(dungeon.summons.get(mob.entry, []))
        if mob.summon_count != summons:
            raise ValueError("%s: %s (%u) declares %u summons, kSummons_%s_%u has %u" % (
                path, mob.name, mob.entry, mob.summon_count, key, mob.entry, summons))
    return dungeon


def load_spells(path):
    facts = {}
    with open(path, encoding="utf-8", newline="") as handle:
        for fact in csv.DictReader(handle):
            facts[(fact["raid_or_dungeon"], fact["boss"], int(fact["spell_id"]))] = fact
    return facts


def load_cast_times(path):
    """Spell id -> the client cast time in ms, for the spells names.json records one for.

    `castMs` 0 means unknown there (see data/boss/README.md), so only non-zero entries are kept.
    """
    with open(path, encoding="utf-8") as handle:
        spells = json.load(handle)["spells"]
    return {int(spell): entry["castMs"] for spell, entry in spells.items() if entry.get("castMs")}


def load_kickable(path):
    """(map, boss entry, spell id) for every enemy cast our boss data records as kickable (`int`).

    The `int` flag is set from the core spell data (a cast time or a channel, not CF_TRIGGERED); a row
    marked `ok.interrupt=nokick` has the bar but cannot be kicked, so it is not evidence here.
    """
    out = set()
    with open(path, encoding="utf-8", newline="") as handle:
        for row in csv.DictReader(handle):
            flags = row["d"].split(";")
            if row["row"] == "ability" and "int" in flags and "ok.interrupt=nokick" not in flags:
                out.add((row["map"], int(row["boss"]), int(row["key"])))
    return out


def _cast_bar(dungeon, mob, spell, cast_times, kickable):
    """(has a cast bar, the reason when it does not). The source's kCastUnknown is not a cast time."""
    if spell.cast_ms != CAST_UNKNOWN_MS:
        return (True, None) if spell.cast_ms else (False, "instant, no cast bar")
    if cast_times.get(spell.spell):
        return True, None
    if (DUNGEON_SLUGS[dungeon.key], mob.entry, spell.spell) in kickable:
        return True, None
    return False, "the source cast time is unknown and our data has no client cast time"


def _comment(mob, spell, what):
    name = spell.name or "spell %u" % spell.spell
    return "%s: %s %u (%s)" % (mob.name, name, spell.spell, what)


def convert(dungeons, facts, cast_times, kickable):
    rows_out = []
    drops = []
    for dungeon in dungeons:
        for mob in dungeon.mobs:
            if "Boss" not in mob.flags:
                continue
            for spell in dungeon.spells.get(mob.entry, []):
                if "Unverified" in spell.flags:
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                      "source marks it unverified"))
                    continue
                fact = facts.get((dungeon.name, mob.name, spell.spell))
                if fact is None:
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                      "no entry in our client spell check"))
                    continue
                if fact["exists"] != "yes":
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                      "absent from the client DB2 build 70938"))
                    continue
                if "no static evidence" in fact["cast_on_forever"]:
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                      "no cast evidence in our world data"))
                    continue

                if "Interrupt" in spell.counters:
                    has_bar, why = _cast_bar(dungeon, mob, spell, cast_times, kickable)
                    if not has_bar:
                        drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                          "marked interrupt but " + why))
                    else:
                        rows_out.append(Row(dungeon.map, mob.entry, "interrupt", 0, spell.spell, 0, 0,
                                            _comment(mob, spell, "interrupt, severity %u" % spell.severity)))
                if "Dispel" in spell.counters:
                    if spell.severity < 2:
                        drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                          "dispel below his severity-2 bar"))
                    else:
                        rows_out.append(Row(dungeon.map, mob.entry, "dispel_priority", 0, spell.spell,
                                            4 - spell.severity, 0,
                                            _comment(mob, spell, "dispel, severity %u" % spell.severity)))
                if "StepOut" in spell.counters:
                    has_bar, why = _cast_bar(dungeon, mob, spell, cast_times, kickable)
                    if not has_bar:
                        drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                          "step-out without a cast bar: " + why))
                    else:
                        rows_out.append(Row(dungeon.map, mob.entry, "avoid_cast", 0, spell.spell, 0,
                                            AVOID_RADIUS,
                                            _comment(mob, spell, "step out %u yd" % AVOID_RADIUS)))
                if "Purge" in spell.counters:
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                      "purge an enemy buff: our table has no row kind for it"))
                if "StopDamage" in spell.counters:
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                      "hold damage on an immune caster: our table has no row kind for it"))
                if not spell.counters:
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, spell.spell, spell.name,
                                      "no counter in the source"))

            for order, summon in enumerate(dungeon.summons.get(mob.entry, []), 1):
                reason = NOT_FIGHT_ADDS.get((dungeon.name, mob.entry, summon))
                if reason:
                    drops.append(Drop(dungeon.name, mob.name, mob.entry, 0, "summon %u" % summon,
                                      "kill first: " + reason))
                    continue
                rows_out.append(Row(dungeon.map, mob.entry, "kill_first", summon, 0, order, 0,
                                    "%s: summon %u dies first (%u of %u)" % (
                                        mob.name, summon, order, mob.summon_count)))

    unique = {}
    for row in rows_out:
        unique.setdefault(row.key(), row)
    # One line per fact: the same spell can sit in two target variants or appear in a summon array more than once.
    unique_drops = {}
    for drop in drops:
        unique_drops.setdefault((drop.dungeon, drop.entry, drop.spell, drop.name, drop.reason), drop)
    return (sorted(unique.values(), key=lambda r: (r.map, r.boss_entry, r.kind, r.spell_id)),
            sorted(unique_drops.values(), key=lambda d: (d.dungeon, d.entry, d.spell, d.reason)))


def sql_quote(text):
    return text.replace("\\", "\\\\").replace("'", "''")


def render_sql(rows_out):
    header = """-- Dungeon tactics for The Stockade (34), Shadowfang Keep (33) and Blackfathom Deeps (48), ported from
-- Karrz's ForeverCore branch `forever-bots` (DungeonTacticsData_stockade.cpp, DungeonTacticsData_sfk.cpp and
-- DungeonTacticsData_bfd.cpp at %s), GPL-2.0, used with permission.
--
-- Generated by forever/tools/karrz_tactics_convert.py; the mapping rules and every dropped spell are in that
-- file and in its report. Only what our table can express is written: interrupts, dispels and step-outs from
-- boss spells, and kill-first adds. Rows are keyed by the exact primary key and inserted only when missing, so a
-- re-run changes nothing and an operator row with the same key keeps its values.
--
-- Idempotent: re-running the statement inserts only the rows that are still missing. Never edit this file once
-- applied; add a newer migration.
""" % KARRZ_COMMIT
    if not rows_out:
        return header + "\n-- No row survived the source filters.\n"
    values = ",\n".join(
        "(%u, %u, '%s', %u, %u, %u, %g, %u, %u, '%s')" % (
            r.map, r.boss_entry, r.kind, r.target_entry, r.spell_id, r.priority, r.param, 0, 100,
            sql_quote(r.comment))
        for r in rows_out)
    return header + """
INSERT IGNORE INTO `ai_boss_tactic`
(`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `priority`, `param`, `hp_min`, `hp_max`, `comment`)
VALUES
%s;
""" % values


def render_report(rows_out, drops, dungeons):
    lines = ["# Karrz tactics conversion report", ""]
    lines.append("Mapped rows: %u. Dropped spells and summons: %u." % (len(rows_out), len(drops)))
    lines.append("")
    lines.append("| Map | Boss | Kind | Spell | Target | Priority | Param | Comment |")
    lines.append("|---|---|---|---|---|---|---|---|")
    for row in rows_out:
        lines.append("| %u | %u | %s | %u | %u | %u | %g | %s |" % (
            row.map, row.boss_entry, row.kind, row.spell_id, row.target_entry, row.priority, row.param,
            row.comment.replace("|", "\\|")))
    lines.append("")
    lines.append("## Not mapped")
    lines.append("")
    lines.append("| Dungeon | Boss (entry) | Spell | Reason |")
    lines.append("|---|---|---|---|")
    for drop in sorted(drops, key=lambda d: (d.dungeon, d.entry, d.spell)):
        if not drop.spell:
            spell = drop.name
        elif drop.name:
            spell = "%u %s" % (drop.spell, drop.name)
        else:
            spell = "%u" % drop.spell
        lines.append("| %s | %s (%u) | %s | %s |" % (
            drop.dungeon, drop.boss, drop.entry, spell.replace("|", "\\|"), drop.reason))
    lines.append("")
    lines.append("## Trash for the forever-agent plans (not rows here)")
    lines.append("")
    lines.append("| Dungeon | Mob (entry) | Kill priority | CC | Reason |")
    lines.append("|---|---|---|---|---|")
    for dungeon in dungeons:
        for mob in dungeon.mobs:
            if "Boss" in mob.flags:
                continue
            reasons = []
            if "CcPriority" in mob.flags:
                reasons.append("CcPriority")
            if mob.priority >= 4:
                reasons.append("priority %u" % mob.priority)
            if not reasons:
                continue
            cc = ", ".join(sorted(mob.cc)) or "none"
            lines.append("| %s | %s (%u) | %u | %s | %s |" % (
                dungeon.name, mob.name, mob.entry, mob.priority, cc, " and ".join(reasons)))
    lines.append("")
    return "\n".join(lines)


def main(argv=None):
    repo_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--source-dir", required=True,
                        help="folder holding DungeonTacticsData_<dungeon>.cpp")
    parser.add_argument("--spells-csv", default=os.path.join(repo_root, SPELLS_CSV))
    parser.add_argument("--names-json", default=os.path.join(repo_root, NAMES_JSON),
                        help="client cast times (data/boss/names.json)")
    parser.add_argument("--boss-csv", default=os.path.join(repo_root, BOSS_CSV),
                        help="boss data whose `int` flag marks a kickable cast (data/boss/boss_abilities.csv)")
    parser.add_argument("--out", help="write the SQL here instead of stdout")
    parser.add_argument("--report", help="write the markdown report here")
    args = parser.parse_args(argv)

    dungeons = []
    for key in DUNGEONS:
        path = os.path.join(args.source_dir, "DungeonTacticsData_%s.cpp" % key)
        if not os.path.isfile(path):
            parser.error("missing %s" % path)
        dungeons.append(load_dungeon(path))
    facts = load_spells(args.spells_csv)
    cast_times = load_cast_times(args.names_json)
    kickable = load_kickable(args.boss_csv)
    rows_out, drops = convert(dungeons, facts, cast_times, kickable)
    sql = render_sql(rows_out)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as handle:
            handle.write(sql)
    else:
        sys.stdout.write(sql)
    if args.report:
        with open(args.report, "w", encoding="utf-8") as handle:
            handle.write(render_report(rows_out, drops, dungeons))
    return 0


if __name__ == "__main__":
    sys.exit(main())
