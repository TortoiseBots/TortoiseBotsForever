#!/usr/bin/env python3
"""Generate the Forever instance table: what the bots can do in each WoW Forever instance.

    python3 forever/tools/forever_instances.py --core <checkout> --bosses forever/data/aotc/new-forever-bosses.csv \
        --mmaps-list forever/data/forever-instances/mmaps-7509ecbf.txt \
        --out forever/data/forever-instances.csv --md forever/docs/FOREVER-INSTANCES.md
    python3 forever/tools/forever_instances.py ... --check      # exit 1 when a committed output is stale

Every value comes from the pinned core's own text: the instance scripts under
`src/server/scripts/Custom/Classic/instances`, the SQL under `sql/custom/world`, and the module's own plans and boss
ability table. Nothing is hand-written here, and the two outputs are never edited by hand: a statement that carries no
column list is read through the column order in the core's own base schema. `--core` may be any path inside the
checkout: the Git worktree root is used, so a path that resolves to different inputs cannot change the table. The
checkout's HEAD must be `forever/PINNED_CORE`, and its scripts, SQL and base schema must be committed and present
(exit 2 otherwise), so a table generated from a different, edited or incomplete core cannot be committed by accident.

The entrance tables are kept by primary key and replayed in file order, so a teleport, trigger or safe location a
later migration deletes, replaces or updates is read the way the core ends up with it.

`--tdb` is an imported world dump used as a baseline: it is read before the core's own SQL, so a spawn or an
entrance a core migration removes stays removed.

Rows: every `classic_instance_*.cpp` whose map is not a vanilla 1.12 instance map, every non-vanilla
`instance_template` row in `sql/custom/world`, every instance in the aotc boss CSV that the core does not have, and
the two Legacy-list raids (Hyjal Summit, the Barrow Deeps) that the core does not have either.

Column meanings (the same list is in the generated Markdown header):
  instance     the core's own name for the instance
  map          the map id; empty (`-`) for an instance the core does not have
  present      `yes` when the pinned core has the instance
  script       the instance script name the core registers (cpp), or the instance_template script
  bosses       the number of rows in the script's ClassicDungeonBossEntry table
  boss_spawns  creature spawns per boss on the map after the core's own deletes, `entry=count`, semicolon separated
  entry        how a player gets in: `client-at` (areatrigger_teleport), `server-at` (server area trigger plus
               areatrigger_template_actions ActionType 2 to a world_safe_locs row on the map), `object` (a
               game object script in the SQL that names the map), or `unknown`
  enter_cmd    `yes` when `.tb enter` can use the entrance today; only `client-at` until map entrances through
               server area triggers land
  mmaps        `<map:04d>.mmap` when it is in the mmaps list, `no` when the list does not have it, `-` without a list
  pull_event   how many bosses are pulled by an event (no spawn on the map, or a SmartAI row commented "immune to
               players" or "Player in range - Attackable")
  kill_data    bosses with rows in the boss ability table, out of all bosses, and their AI kind (`cpp`, `smart`, `none`)
  plan         the `ai_dungeon_plan` name for the map, or `-`
  verdict      `no` unless the plan exists, the bots' enter command can use the entrance and the mmap is present; then
               `untested`; `yes` only when `forever/data/forever-instances/live.csv` has a passing row for the map
  aotc_pct     the highest aotc.gg kill share among the instance's bosses, or `-`
  note         the core's own `INFERRED` / `No sniff` flags from the SQL headers that name the map

The mmaps list is the `ls` of the test server's mmaps directory (names only). The live rows are written by hand from
live reports; the tool only reads them.
"""
import argparse
import csv
import glob
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
PIN_FILE = os.path.join(ROOT, "forever", "PINNED_CORE")
SCRIPT_DIR = os.path.join("src", "server", "scripts", "Custom", "Classic", "instances")
SCRIPT_GLOB = os.path.join(SCRIPT_DIR, "**", "classic_instance_*.cpp")
SQL_DIR = os.path.join("sql", "custom", "world")
SCHEMA_FILE = os.path.join("sql", "base", "dev", "world_database.sql")

CSV_COLUMNS = ["instance", "map", "present", "script", "bosses", "boss_spawns", "entry", "enter_cmd", "mmaps",
               "pull_event", "kill_data", "plan", "verdict", "aotc_pct", "note"]

# Vanilla 1.12 instance maps: they belong to #159, so the table names them only in its notes.
VANILLA_MAPS = {33, 34, 36, 43, 47, 48, 70, 90, 109, 129, 189, 209, 229, 230, 249, 289, 309, 329, 349, 389, 409, 429,
                469, 509, 531, 533}

# The Legacy achievements' raids: the pinned core has no map, script or instance_template for them.
NOT_IN_CORE = [
    ("Barrow Deeps", "not in the core (a Legacy raid: no map, script or instance_template)"),
    ("Hyjal Summit", "not in the core (a Legacy raid: no map, script or instance_template)"),
]

# The entrances the bots' enter command can use today; add "server-at" once maps can be entered through a server area
# trigger, and the enter_cmd and verdict columns follow.
ENTRY_KINDS_SUPPORTED = ("client-at",)
LIVE_PASS = {"pass", "yes", "ok", "clear", "cleared"}

# The entrance tables, keyed by their primary key as the core's own schema declares it. Only the columns the
# classification reads are kept; `columns` is also the core's own column order, the fallback for a statement that
# carries no column list and no base schema.
ENTRANCE_TABLES = {
    "areatrigger_teleport": {"keys": ("id",), "columns": ("id", "portlocid")},
    "world_safe_locs": {"keys": ("id",), "columns": ("id", "mapid")},
    "areatrigger_template_actions": {"keys": ("areatriggerid", "iscustom"),
                                     "columns": ("areatriggerid", "iscustom", "actiontype", "actionparam")},
    "areatrigger_create_properties": {"keys": ("id", "iscustom"),
                                      "columns": ("id", "iscustom", "areatriggerid", "isareatriggercustom")},
    "areatrigger": {"keys": ("spawnid",), "columns": ("spawnid", "areatriggercreatepropertiesid", "iscustom")},
}


def fold_name(name):
    """Compare instance names case-insensitively, ignoring apostrophes and a leading "The"."""
    folded = name.casefold().replace("'", "").replace("\u2019", "")
    folded = " ".join(folded.split())
    if folded.startswith("the "):
        folded = folded[4:]
    return folded


# ------------------------------------------------------------------------------------------------------------- text

_STRTOK = re.compile(r"\\.|'")
_DML = re.compile(r"(?im)(?:^|(?<=;))[ \t]*(INSERT|REPLACE|UPDATE|DELETE)\b")
_CREATE_HEAD = re.compile(r"(?is)CREATE TABLE\s+(?:IF NOT EXISTS\s+)?`?([A-Za-z_]\w*)`?\s*\(")
_COLUMN_LINE = re.compile(r"^\s*`([A-Za-z_]\w*)`")
_INSERT_HEAD = re.compile(r"(?is)\s*(?:(?:IGNORE|LOW_PRIORITY|HIGH_PRIORITY|DELAYED)\s+)*INTO\s+`?([A-Za-z_]\w*)`?")
_UPDATE_HEAD = re.compile(r"(?is)\s+`?([A-Za-z_]\w*)`?\s+SET\b")
_DELETE_HEAD = re.compile(r"(?is)\s+FROM\s+`?([A-Za-z_]\w*)`?")
_VALUES = re.compile(r"(?i)\bVALUES\b")


def _quotes_balanced(text, start, end):
    odd = 0
    for match in _STRTOK.finditer(text, start, end):
        if match.group() == "'":
            odd ^= 1
    return odd == 0


def statement_end(text, start):
    """Index of the `;` that ends the statement at `start` (a `;` inside a quoted string is not the end)."""
    pos = start
    while True:
        semi = text.find(";", pos)
        if semi < 0:
            return len(text)
        if _quotes_balanced(text, start, semi):
            return semi
        pos = semi + 1


def _skip_string(text, i, end):
    i += 1
    while i < end:
        char = text[i]
        if char == "\\":
            i += 2
        elif char == "'":
            if i + 1 < end and text[i + 1] == "'":
                i += 2
            else:
                return i + 1
        else:
            i += 1
    return end


def parse_tuple(text, i, end):
    """Read one `( ... )` value tuple at `i`; return its raw fields and the index just after it."""
    i += 1
    depth = 0
    start = i
    fields = []
    while i < end:
        char = text[i]
        if char == "'":
            i = _skip_string(text, i, end)
            continue
        if char == "(":
            depth += 1
        elif char == ")":
            if depth == 0:
                fields.append(text[start:i].strip())
                return fields, i + 1
            depth -= 1
        elif char == "," and depth == 0:
            fields.append(text[start:i].strip())
            start = i + 1
        i += 1
    raise ValueError("unterminated tuple")


def iter_tuples(text, start, end):
    i = start
    while True:
        i = text.find("(", i)
        if i < 0 or i >= end:
            return
        fields, i = parse_tuple(text, i, end)
        yield fields


def unquote(value):
    value = value.strip()
    if len(value) >= 2 and value[0] == "'" and value[-1] == "'":
        return value[1:-1].replace("''", "'").replace("\\'", "'").replace("\\\\", "\\")
    return value


def as_int(value):
    value = unquote(value)
    try:
        return int(value, 0)
    except (TypeError, ValueError):
        return None


def column_names(text, pos, end):
    """Column list of an INSERT: `(a,b,...)` right after the table name, or None when there is none."""
    while pos < end and text[pos].isspace():
        pos += 1
    if pos >= end or text[pos] != "(":
        return None, pos
    i = pos + 1
    depth = 0
    while i < end:
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            if depth == 0:
                names = [unquote(name).strip().strip("`").strip().casefold()
                         for name in text[pos + 1:i].split(",")]
                return names, i + 1
            depth -= 1
        i += 1
    return None, pos


def split_assignments(segment):
    """Split a `SET` clause into `name -> value` pairs (commas in strings and parentheses are kept)."""
    parts = []
    start = 0
    depth = 0
    i = 0
    while i < len(segment):
        char = segment[i]
        if char == "'":
            i = _skip_string(segment, i, len(segment))
            continue
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
        elif char == "," and depth == 0:
            parts.append(segment[start:i])
            start = i + 1
        i += 1
    parts.append(segment[start:])
    assignments = {}
    for part in parts:
        if "=" not in part:
            continue
        name, value = part.split("=", 1)
        assignments[name.strip().strip("`").strip().casefold()] = value.strip()
    return assignments


def header_block(text):
    """The leading `--` comment block of a SQL file."""
    lines = []
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("--") or stripped == "":
            lines.append(line)
        else:
            break
    return "\n".join(lines)


def header_maps(header):
    return {int(match) for match in re.findall(r"\bmap\s+(\d+)\b", header)}


# ------------------------------------------------------------------------------------------------- ingest: scripts

_ROWS_IN_TABLE = re.compile(r"\{([^{}]*)\}([ \t]*,?[ \t]*(?://[^\n]*)?)")
_ASSIGNMENT = re.compile(r"\b([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+|\d+)")


def _boss_display_name(constant, comment):
    if comment and "//" in comment:
        name = comment.split("//", 1)[1].strip()
        for cut in (" (", " - "):
            if cut in name:
                name = name.split(cut, 1)[0]
        if name:
            return name
    if constant.startswith("NPC_"):
        parts = constant[4:].split("_")
        if len(parts) > 1:
            parts = parts[1:]
        text = " ".join(parts).strip()
        if text:
            return text.title().replace("'S", "'s")
    return constant


def _script_literal(text, path, expr):
    literal = re.match(r'^"([^"]*)"$', expr)
    if literal:
        return literal.group(1)
    defined = re.search(r'#define\s+%s\s+"([^"]+)"' % re.escape(expr), text)
    if defined:
        return defined.group(1)
    for header in sorted(glob.glob(os.path.join(os.path.dirname(path), "*.h"))):
        with open(header, encoding="utf-8", errors="replace") as handle:
            defined = re.search(r'#define\s+%s\s+"([^"]+)"' % re.escape(expr), handle.read())
        if defined:
            return defined.group(1)
    return os.path.splitext(os.path.basename(path))[0]


def parse_instance_cpp(path):
    """The map, script name, header name and encounter table of one classic_instance_*.cpp.

    A map id written as a constant the file does not define is left unknown; the caller matches that script back to
    its instance_template row instead (the vanilla scripts name their map that way).
    """
    with open(path, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    match = re.search(r"InstanceMapScript\(\s*([^,()]+?)\s*,\s*([^,()]+?)\s*\)", text)
    if not match:
        return None
    script = _script_literal(text, path, match.group(1).strip())
    map_expr = match.group(2).strip()
    if map_expr.isdigit():
        map_id = int(map_expr)
    else:
        found = re.search(r"\b(?:constexpr\s+\w+|#define)\s+%s\s*[= ]\s*(\d+)" % re.escape(map_expr), text)
        map_id = int(found.group(1)) if found else None

    name = None
    for line in text.splitlines():
        header = re.match(r"^//\s*Classic 1\.60 \(Forever\):\s*(.*?)\s*(?:\(\s*map\b|,\s*map\b)", line)
        if header:
            name = header.group(1).strip().rstrip(",:")
            break
    if not name:
        name = os.path.basename(os.path.dirname(path)).replace("_", " ").title()

    constants = {key: int(value, 0) for key, value in _ASSIGNMENT.findall(text)}

    table = re.search(r"ClassicDungeonBossEntry\s+\w+\[\]\s*=\s*\{", text)
    bosses = []
    if table:
        body_start = table.end()
        depth = 1
        i = body_start
        while i < len(text) and depth:
            if text[i] == "{":
                depth += 1
            elif text[i] == "}":
                depth -= 1
            i += 1
        body = text[body_start:i - 1]
        for row_match in _ROWS_IN_TABLE.finditer(body):
            fields = [field.strip() for field in row_match.group(1).split(",")]
            if len(fields) < 2:
                continue
            raw_entry = fields[1]
            entry = int(raw_entry) if raw_entry.isdigit() else constants.get(raw_entry)
            if entry is None:
                continue
            bosses.append({"entry": entry, "name": _boss_display_name(raw_entry, row_match.group(2))})
    return {"map": map_id, "script": script, "name": name, "bosses": bosses, "cpp": True}


def load_instance_scripts(core):
    instances = {}
    unresolved = []
    for path in sorted(glob.glob(os.path.join(core, SCRIPT_GLOB), recursive=True)):
        info = parse_instance_cpp(path)
        if not info:
            continue
        if info["map"] is None:
            unresolved.append(info)
        elif info["map"] not in instances:
            instances[info["map"]] = info
    return instances, unresolved


# ------------------------------------------------------------------------------------------------- ingest: SQL

def table_columns(text):
    """table -> its columns in declaration order, from a `CREATE TABLE` schema."""
    tables = {}
    for match in _CREATE_HEAD.finditer(text):
        start = match.end() - 1
        depth = 0
        i = start
        while i < len(text):
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        columns = [_COLUMN_LINE.match(line) for line in text[start + 1:i].splitlines()]
        tables[match.group(1).casefold()] = [column.group(1).casefold() for column in columns if column]
    return tables


class CoreData:
    def __init__(self, maps, boss_entries):
        self.maps = set(maps)
        self.boss_entries = set(boss_entries)
        self.instance_template = {}     # map -> script
        self.rows = {table: {} for table in ENTRANCE_TABLES}  # table -> primary key -> row fields
        self.creature = {}              # (map, entry) -> set(guid)
        self.smart_flags = set()        # boss entries with an event-pull SmartAI comment
        self.ai_state = {}              # entry -> {"ainame":..., "script":...}
        self.header_flags = {}          # map -> set(flags)
        self.go_script_maps = set()     # maps whose SQL header names them and sets a gameobject ScriptName
        self.columns = {}               # table -> column names from the core's base schema

    def schema(self, core):
        """The base schema's column order, so a statement without a column list is still read positionally."""
        path = os.path.join(core, SCHEMA_FILE)
        if not os.path.isfile(path):
            return
        with open(path, encoding="utf-8", errors="replace") as handle:
            self.columns = table_columns(handle.read())

    def templates(self, core):
        for path in sorted(glob.glob(os.path.join(core, SQL_DIR, "*.sql"))):
            self._scan_file(path, custom=True)

    def tdb(self, path):
        self._scan_file(path, custom=False)

    def _scan_file(self, path, custom):
        with open(path, encoding="utf-8", errors="replace") as handle:
            text = handle.read()
        if custom:
            self._read_headers(text)
        interesting = {"instance_template", "world_safe_locs", "areatrigger_teleport", "areatrigger_create_properties",
                       "areatrigger_template_actions", "areatrigger", "creature", "creature_template",
                       "smart_scripts"}
        for match in _DML.finditer(text):
            kind = match.group(1).upper()
            if kind in ("INSERT", "REPLACE"):
                head = _INSERT_HEAD.match(text, match.end())
                if not head or head.group(1).casefold() not in interesting:
                    continue
                table = head.group(1).casefold()
                cols, pos = column_names(text, head.end(), len(text))
                if cols is None:
                    cols = self.columns.get(table)
                semi = text.find(";", pos)
                if semi < 0:
                    semi = len(text)
                values = _VALUES.search(text, pos, semi)
                if not values:  # an INSERT ... SELECT: its rows exist only in the database at run time
                    continue
                end = statement_end(text, values.end())
                self._insert(table, cols, text, values.end(), end)
            elif kind == "UPDATE":
                head = _UPDATE_HEAD.match(text, match.end())
                if not head or head.group(1).casefold() not in interesting:
                    continue
                table = head.group(1).casefold()
                end = statement_end(text, head.end())
                if table in ENTRANCE_TABLES:
                    self._entrance_update(table, text[head.end():end])
                else:
                    self._update(table, text[head.end():end])
            else:  # DELETE
                head = _DELETE_HEAD.match(text, match.end())
                if not head or head.group(1).casefold() not in interesting:
                    continue
                table = head.group(1).casefold()
                end = statement_end(text, head.end())
                if table in ENTRANCE_TABLES:
                    self._entrance_delete(table, text[head.end():end])
                    continue
                where = re.search(r"(?is)\bWHERE\b", text[head.end():end])
                if table == "creature" and where:
                    self._delete_creature(text[head.end() + where.end():end])

    def _read_headers(self, text):
        header = header_block(text)
        maps = header_maps(header)
        if not maps:
            return
        flags = set()
        if "INFERRED" in header:
            flags.add("INFERRED")
        if re.search(r"No sniff", header):
            flags.add("No sniff")
        if re.search(r"(?is)\bUPDATE\s+`?gameobject_template`?\s+SET\s+[^;]*?`?ScriptName`?\s*=\s*'([^']+)'",
                     text):
            self.go_script_maps.update(maps)
        for map_id in maps:
            if flags:
                self.header_flags.setdefault(map_id, set()).update(flags)

    # -- INSERT/REPLACE rows
    def _insert(self, table, cols, text, start, end):
        if table in ENTRANCE_TABLES:
            self._entrance_insert(table, cols, text, start, end)
        elif table == "creature":
            self._creature(cols, text, start, end)
        elif table == "creature_template":
            self._creature_template(cols, text, start, end)
        elif table == "smart_scripts":
            self._smart_scripts(cols, text, start, end)
        elif table == "instance_template":
            self._instance_template(cols, text, start, end)

    # -- the entrance tables, kept by primary key so a later statement replaces the row it names
    @staticmethod
    def _entrance_columns(table, cols):
        if cols:
            found = {name: cols.index(name) for name in ENTRANCE_TABLES[table]["columns"] if name in cols}
            if found:
                return found
        return {name: index for index, name in enumerate(ENTRANCE_TABLES[table]["columns"])}

    @staticmethod
    def _entrance_key(table, row):
        values = [row.get(name) for name in ENTRANCE_TABLES[table]["keys"]]
        if any(value is None for value in values):
            return None
        return values[0] if len(values) == 1 else tuple(values)

    def _entrance_insert(self, table, cols, text, start, end):
        spec = ENTRANCE_TABLES[table]
        indexes = self._entrance_columns(table, cols)
        if any(name not in indexes for name in spec["keys"]):
            return
        store = self.rows[table]
        for fields in iter_tuples(text, start, end):
            row = {}
            for name, index in indexes.items():
                if index < len(fields):
                    value = as_int(fields[index])
                    if value is not None:
                        row[name] = value
            key = self._entrance_key(table, row)
            if key is not None:
                store[key] = row

    def _entrance_update(self, table, body):
        where_at = re.search(r"(?is)\bWHERE\b", body)
        if not where_at:
            return
        assignments = split_assignments(body[:where_at.start()])
        columns = ENTRANCE_TABLES[table]["columns"]
        values = {name: as_int(value) for name, value in assignments.items() if name in columns}
        values = {name: value for name, value in values.items() if value is not None}
        if not values:
            return
        keys = ENTRANCE_TABLES[table]["keys"]
        store = self.rows[table]
        for key, row in list(store.items()):
            if not _row_matches(body[where_at.end():], row):
                continue
            row.update(values)
            if any(name in values for name in keys):
                del store[key]
                moved = self._entrance_key(table, row)
                if moved is not None:
                    store[moved] = row

    def _entrance_delete(self, table, body):
        where_at = re.search(r"(?is)\bWHERE\b", body)
        store = self.rows[table]
        if not where_at:
            store.clear()
            return
        where = body[where_at.end():]
        for key, row in list(store.items()):
            if _row_matches(where, row):
                del store[key]

    @staticmethod
    def _index(cols, name, fallback):
        if cols and name in cols:
            return cols.index(name)
        return fallback

    def _field(self, fields, cols, name, fallback):
        index = self._index(cols, name, -1 if fallback is None else fallback)
        if index is None or index < 0 or index >= len(fields):
            return None
        return as_int(fields[index])

    def _string_field(self, fields, cols, name, fallback):
        index = self._index(cols, name, fallback)
        if index is None or index < 0 or index >= len(fields):
            return None
        return unquote(fields[index])

    def _creature(self, cols, text, start, end):
        fast = cols is None or cols[:3] == ["guid", "id", "map"]
        if fast:
            pattern = re.compile(r"\(\s*(\d+)\s*,\s*(-?\d+)\s*,\s*(\d+)")
            for match in pattern.finditer(text, start, end):
                map_id = int(match.group(3))
                entry = int(match.group(2))
                if map_id not in self.maps or entry not in self.boss_entries:
                    continue
                fields, _ = parse_tuple(text, match.start(), end)
                self._add_creature(map_id, entry, as_int(fields[0]))
            return
        for fields in iter_tuples(text, start, end):
            map_id = self._field(fields, cols, "map", None)
            entry = self._field(fields, cols, "id", None)
            guid = self._field(fields, cols, "guid", 0)
            if map_id is not None and map_id in self.maps and entry in self.boss_entries:
                self._add_creature(map_id, entry, guid)

    def _add_creature(self, map_id, entry, guid):
        if guid is None:
            return
        self.creature.setdefault((map_id, entry), set()).add(guid)

    def _delete_creature(self, where):
        """Apply the creature DELETE rows in file order, so a spawn a later file removes is not counted."""
        for key in list(self.creature):
            map_id, entry = key
            guids = {guid for guid in self.creature[key] if not _where_matches(where, guid, entry, map_id)}
            if guids:
                self.creature[key] = guids
            else:
                del self.creature[key]

    def _creature_template(self, cols, text, start, end):
        if cols is None:
            return
        entry_idx = self._index(cols, "entry", -1)
        if entry_idx < 0:
            return
        pattern = re.compile(r"\(\s*(\d+)\s*,")
        for match in pattern.finditer(text, start, end):
            entry = int(match.group(1))
            if entry not in self.boss_entries:
                continue
            fields, _ = parse_tuple(text, match.start(), end)
            state = self.ai_state.setdefault(entry, self._blank_ai())
            ainame = self._string_field(fields, cols, "ainame", None)
            script = self._string_field(fields, cols, "scriptname", None)
            if ainame is not None:
                state["ainame"] = ainame
            if script is not None:
                state["script"] = script

    def _smart_scripts(self, cols, text, start, end):
        source_idx = self._index(cols, "source_type", 1)
        comment_idx = self._index(cols, "comment", -1)
        last = None
        pattern = re.compile(r"\(\s*(-?\d+)\s*,")
        for match in pattern.finditer(text, start, end):
            entry = int(match.group(1))
            if entry not in self.boss_entries or entry in self.smart_flags:
                continue
            fields, _ = parse_tuple(text, match.start(), end)
            index = comment_idx if comment_idx >= 0 else len(fields) - 1
            if index >= len(fields):
                continue
            comment = unquote(fields[index]).casefold()
            source = as_int(fields[source_idx]) if 0 <= source_idx < len(fields) else 0
            if source == 0 and ("immune to players" in comment or "player in range - attackable" in comment):
                self.smart_flags.add(entry)

    def _instance_template(self, cols, text, start, end):
        if cols and "map" in cols:
            map_idx = cols.index("map")
            script_idx = cols.index("script") if "script" in cols else -1
            for fields in iter_tuples(text, start, end):
                map_id = as_int(fields[map_idx]) if map_idx < len(fields) else None
                if map_id is None:
                    continue
                script = unquote(fields[script_idx]) if 0 <= script_idx < len(fields) else ""
                self.instance_template[map_id] = script
            return
        for fields in iter_tuples(text, start, end):
            if len(fields) < 2:
                continue
            map_id = as_int(fields[0])
            if map_id is not None:
                self.instance_template[map_id] = unquote(fields[2]) if len(fields) > 2 else ""

    # -- UPDATE rows
    def _update(self, table, body):
        where_at = re.search(r"(?is)\bWHERE\b", body)
        if not where_at:
            return
        assignments = split_assignments(body[:where_at.start()])
        where = body[where_at.end():]
        if table == "instance_template":
            map_id = re.search(r"(?i)\bmap`?\s*=\s*'?(\d+)'?", where)
            if map_id and "script" in assignments:
                self.instance_template[int(map_id.group(1))] = unquote(assignments["script"]).strip("'")
        elif table == "creature_template":
            entries = _where_entries(where)
            if not entries:
                return
            for entry in entries:
                if entry not in self.boss_entries:
                    continue
                state = self.ai_state.setdefault(entry, self._blank_ai())
                if "ainame" in assignments:
                    state["ainame"] = unquote(assignments["ainame"])
                if "scriptname" in assignments:
                    state["script"] = unquote(assignments["scriptname"])

    @staticmethod
    def _blank_ai():
        return {"ainame": "", "script": ""}


def _strip_outer_parens(text):
    """`((a AND b))` -> `a AND b`, only while the first `(` pairs with the last `)`."""
    text = text.strip()
    while text.startswith("(") and text.endswith(")"):
        depth = 0
        for i, char in enumerate(text):
            if char == "(":
                depth += 1
            elif char == ")":
                depth -= 1
                if depth == 0 and i != len(text) - 1:
                    return text
        text = text[1:-1].strip()
    return text


def _where_matches(where, guid, entry, map_id):
    """Evaluate a creature WHERE clause against one row; an unknown condition never matches (keep the row)."""
    where = _strip_outer_parens(where)
    for branch in re.split(r"(?i)\bOR\b", where):
        branch = _strip_outer_parens(branch)
        between = re.search(r"(?is)`?guid`?\s+BETWEEN\s+(\d+)\s+AND\s+(\d+)", branch)
        if between:
            if not int(between.group(1)) <= guid <= int(between.group(2)):
                continue
            branch = branch[:between.start()] + branch[between.end():]
        matched = True
        for cond in re.split(r"(?i)\bAND\b", branch):
            cond = _strip_outer_parens(cond.strip())
            if not cond:
                continue
            single = re.match(r"(?is)^`?(map|id|guid)`?\s*=\s*'?(\d+)'?$", cond)
            group = re.match(r"(?is)^`?(map|id|guid)`?\s+IN\s*\(([^)]*)\)$", cond)
            value = {"map": map_id, "id": entry, "guid": guid}.get(single.group(1).casefold()) if single else None
            if single:
                matched = matched and value == int(single.group(2))
            elif group:
                allowed = {int(number) for number in re.findall(r"-?\d+", group.group(2))}
                field = {"map": map_id, "id": entry, "guid": guid}.get(group.group(1).casefold())
                matched = matched and field in allowed
            else:
                matched = False
        if matched:
            return True
    return False


def _row_matches(where, row):
    """Evaluate a WHERE clause against one entrance row; a condition the parser does not know never matches."""
    where = _strip_outer_parens(where)
    for branch in re.split(r"(?i)\bOR\b", where):
        branch = _strip_outer_parens(branch)
        between = re.search(r"(?is)`?(\w+)`?\s+BETWEEN\s+(-?\d+)\s+AND\s+(-?\d+)", branch)
        if between:
            value = row.get(between.group(1).casefold())
            if value is None or not int(between.group(2)) <= value <= int(between.group(3)):
                continue
            branch = branch[:between.start()] + branch[between.end():]
        matched = True
        for cond in re.split(r"(?i)\bAND\b", branch):
            cond = _strip_outer_parens(cond.strip())
            if not cond:
                continue
            compare = re.match(r"(?is)^`?(\w+)`?\s*(!=|<>|=)\s*'?(-?\d+)'?$", cond)
            listed = re.match(r"(?is)^`?(\w+)`?\s+IN\s*\(([^)]*)\)$", cond)
            pairs = re.match(r"(?is)^\(\s*`?(\w+)`?\s*,\s*`?(\w+)`?\s*\)\s+IN\s*\((.*)\)$", cond)
            null = re.match(r"(?is)^`?(\w+)`?\s+IS\s+(NOT\s+)?NULL$", cond)
            value = row.get(compare.group(1).casefold()) if compare else None
            if compare:
                wanted = int(compare.group(3))
                if value is None:
                    matched = False
                elif compare.group(2) == "=":
                    matched = matched and value == wanted
                else:
                    matched = matched and value != wanted
            elif pairs:
                allowed = {tuple(int(field) for field in pair)
                           for pair in re.findall(r"\(\s*(-?\d+)\s*,\s*(-?\d+)\s*\)", pairs.group(3))}
                key = (row.get(pairs.group(1).casefold()), row.get(pairs.group(2).casefold()))
                matched = matched and key in allowed
            elif listed:
                allowed = {int(number) for number in re.findall(r"-?\d+", listed.group(2))}
                matched = matched and row.get(listed.group(1).casefold()) in allowed
            elif null:
                is_null = row.get(null.group(1).casefold()) is None
                matched = matched and (not is_null if null.group(2) else is_null)
            else:
                matched = False
        if matched:
            return True
    return False


def _where_entries(where):
    entries = set()
    for match in re.finditer(r"(?i)`?entry`?\s*=\s*'?(\d+)'?", where):
        entries.add(int(match.group(1)))
    for match in re.finditer(r"(?i)`?entry`?\s+IN\s*\(([^)]*)\)", where):
        entries.update(int(value) for value in re.findall(r"-?\d+", match.group(1)))
    return entries


def ai_kind(state):
    if not state:
        return "none"
    if state.get("script", "").strip():
        return "cpp"
    if state.get("ainame", "").strip().casefold() == "smartai":
        return "smart"
    return "none"


# ------------------------------------------------------------------------------------------------- module inputs

def load_boss_csv(path):
    """aotc boss rows: boss name, instance name, percent of characters who killed it."""
    instances = {}
    if not path or not os.path.isfile(path):
        return instances
    with open(path, newline="", encoding="utf-8") as handle:
        for entry in csv.DictReader(handle):
            instance = (entry.get("instance") or "").strip()
            if not instance:
                continue
            pct = (entry.get("pct_of_characters_killed") or "").strip()
            record = instances.setdefault(fold_name(instance), {"name": instance, "pct": None, "bosses": []})
            record["bosses"].append((entry.get("boss") or "").strip())
            if pct.isdigit():
                record["pct"] = max(record["pct"] or 0, int(pct))
    return instances


def load_ability_entries(path):
    entries = set()
    if not path or not os.path.isfile(path):
        return entries
    with open(path, newline="", encoding="utf-8") as handle:
        for entry in csv.DictReader(handle):
            value = (entry.get("boss") or "").strip()
            if value.isdigit():
                entries.add(int(value))
    return entries


def load_plans(directory):
    plans = {}
    if not directory or not os.path.isdir(directory):
        return plans
    for path in sorted(glob.glob(os.path.join(directory, "*.sql"))):
        with open(path, encoding="utf-8", errors="replace") as handle:
            text = handle.read()
        for match in _DML.finditer(text):
            if match.group(1).upper() not in ("INSERT", "REPLACE"):
                continue
            head = _INSERT_HEAD.match(text, match.end())
            if not head or head.group(1).casefold() != "ai_dungeon_plan":
                continue
            cols, pos = column_names(text, head.end(), len(text))
            semi = text.find(";", pos)
            values = _VALUES.search(text, pos, len(text) if semi < 0 else semi)
            if not cols or not values:
                continue
            if "map" not in cols or "plan" not in cols:
                continue
            end = statement_end(text, values.end())
            for fields in iter_tuples(text, values.end(), end):
                map_id = as_int(fields[cols.index("map")]) if cols.index("map") < len(fields) else None
                name = unquote(fields[cols.index("plan")]) if cols.index("plan") < len(fields) else ""
                if map_id is not None and name:
                    plans.setdefault(map_id, set()).add(name)
    return plans


def load_live(path):
    passed = set()
    if not path or not os.path.isfile(path):
        return passed
    with open(path, newline="", encoding="utf-8") as handle:
        for entry in csv.DictReader(handle):
            value = (entry.get("map") or "").strip()
            if not value.isdigit():
                continue
            result = (entry.get("result") or "").strip().casefold()
            if result in LIVE_PASS:
                passed.add(int(value))
            else:
                passed.discard(int(value))
    return passed


def load_mmaps(path):
    if not path:
        return None
    if not os.path.isfile(path):
        raise FileNotFoundError(path)
    with open(path, encoding="utf-8", errors="replace") as handle:
        return {line.strip() for line in handle if line.strip()}


# ------------------------------------------------------------------------------------------------- build

def entry_kind(map_id, data):
    safe_locs = data.rows["world_safe_locs"]
    for teleport in data.rows["areatrigger_teleport"].values():
        loc = safe_locs.get(teleport.get("portlocid"))
        if loc and loc.get("mapid") == map_id:
            return "client-at"
    for spawn in data.rows["areatrigger"].values():
        props = spawn.get("areatriggercreatepropertiesid")
        if props is None:
            continue
        is_custom = spawn.get("iscustom") or 0
        prop = (data.rows["areatrigger_create_properties"].get((props, is_custom))
                or data.rows["areatrigger_create_properties"].get((props, 0)))
        if not prop:
            continue
        area = prop.get("areatriggerid")
        custom_area = prop.get("isareatriggercustom")
        if custom_area is None:
            custom_area = prop.get("iscustom") or 0
        action = data.rows["areatrigger_template_actions"].get((area, custom_area))
        if action and action.get("actiontype") == 2:
            loc = safe_locs.get(action.get("actionparam"))
            if loc and loc.get("mapid") == map_id:
                return "server-at"
    if map_id in data.go_script_maps:
        return "object"
    return "unknown"


def build(core, bosses_csv, abilities_csv=None, plans_dir=None, tdb=None, mmaps_list=None, live_csv=None):
    """The table as a list of dicts; `boss_detail` is kept for the Markdown, the CSV writes CSV_COLUMNS only."""
    instances, unresolved = load_instance_scripts(core)
    boss_entries = {boss["entry"] for info in instances.values() for boss in info["bosses"]}

    data = CoreData(set(instances), boss_entries)
    data.schema(core)
    if tdb:
        data.tdb(tdb)  # the imported baseline first, so a later core DELETE still removes its rows
    data.templates(core)

    script_maps = {}
    for map_id, script in data.instance_template.items():
        if script:
            script_maps.setdefault(script, map_id)
    for info in unresolved:
        map_id = script_maps.get(info["script"])
        if map_id is not None and map_id not in instances:
            info["map"] = map_id
            instances[map_id] = info

    for map_id, script in data.instance_template.items():
        if map_id in VANILLA_MAPS:
            continue
        info = instances.setdefault(map_id, {"map": map_id, "script": script, "name": "Map %d" % map_id,
                                             "bosses": [], "cpp": False})
        if not info.get("cpp"):
            info["script"] = info["script"] or script

    plans = load_plans(plans_dir)
    abilities = load_ability_entries(abilities_csv)
    live = load_live(live_csv)
    mmaps = load_mmaps(mmaps_list)
    aotc = load_boss_csv(bosses_csv)

    rows = []
    for map_id in sorted(instances):
        if map_id in VANILLA_MAPS:
            continue
        info = instances[map_id]
        bosses = info["bosses"]
        detail = []
        for boss in bosses:
            entry = boss["entry"]
            spawns = len(data.creature.get((map_id, entry), ()))
            flagged = entry in data.smart_flags
            detail.append({
                "name": boss["name"],
                "entry": entry,
                "spawns": spawns,
                "pull": "event" if spawns == 0 or flagged else "spawn",
                "abilities": entry in abilities,
                "ai": ai_kind(data.ai_state.get(entry)),
            })
        kind = entry_kind(map_id, data)
        names = aotc.get(fold_name(info["name"]))
        map_plans = sorted(plans.get(map_id, ()))
        mmap_name = "%04d.mmap" % map_id
        if mmaps is None:
            mmaps_cell = "-"
        else:
            mmaps_cell = mmap_name if mmap_name in mmaps else "no"
        fighters = sum(1 for boss in detail if boss["abilities"])
        kinds = sorted({boss["ai"] for boss in detail})
        if detail:
            kill_data = "%d/%d %s" % (fighters, len(detail), ",".join(kinds))
        else:
            kill_data = "-"
        row = {
            "instance": info["name"],
            "map": str(map_id),
            "present": "yes",
            "script": info["script"] or "-",
            "bosses": str(len(detail)),
            "boss_spawns": ";".join("%d=%d" % (boss["entry"], boss["spawns"]) for boss in detail) or "-",
            "entry": kind,
            "enter_cmd": "yes" if kind in ENTRY_KINDS_SUPPORTED else "no",
            "mmaps": mmaps_cell,
            "pull_event": str(sum(1 for boss in detail if boss["pull"] == "event")),
            "kill_data": kill_data,
            "plan": ";".join(map_plans) or "-",
            "aotc_pct": str(names["pct"]) if names and names["pct"] is not None else "-",
            "note": ", ".join(sorted(data.header_flags.get(map_id, ()))) or "-",
            "boss_detail": detail,
        }
        eligible = (row["plan"] != "-" and kind in ENTRY_KINDS_SUPPORTED and mmaps_cell not in ("-", "no"))
        row["verdict"] = ("yes" if map_id in live else "untested") if eligible else "no"
        rows.append(row)

    seen = {fold_name(info["name"]) for info in instances.values()}
    for name, reason in NOT_IN_CORE:
        if fold_name(name) in seen:
            continue
        seen.add(fold_name(name))
        rows.append({
            "instance": name, "map": "-", "present": "no", "script": "-", "bosses": "-", "boss_spawns": "-",
            "entry": "-", "enter_cmd": "no", "mmaps": "-", "pull_event": "-", "kill_data": "-", "plan": "-",
            "verdict": "no", "aotc_pct": str(aotc[fold_name(name)]["pct"]) if aotc.get(fold_name(name), {}).get("pct")
            is not None else "-", "note": reason, "boss_detail": [],
        })
    for folded, record in aotc.items():
        if folded in seen:
            continue
        seen.add(folded)
        rows.append({
            "instance": record["name"], "map": "-", "present": "no", "script": "-", "bosses": "-",
            "boss_spawns": "-", "entry": "-", "enter_cmd": "no", "mmaps": "-", "pull_event": "-", "kill_data": "-",
            "plan": "-", "verdict": "no", "aotc_pct": str(record["pct"]) if record["pct"] is not None else "-",
            "note": "not in the core", "boss_detail": [],
        })
    return rows


# ------------------------------------------------------------------------------------------------- output

def render_csv(rows):
    out = io.StringIO()
    writer = csv.writer(out, lineterminator="\n")
    writer.writerow(CSV_COLUMNS)
    for row in rows:
        writer.writerow([row.get(column, "") for column in CSV_COLUMNS])
    return out.getvalue()


MD_LEGEND = """\
- **instance** - the core's own name for the instance.
- **map** - the map id; `-` for an instance the core does not have.
- **present** - `yes` when the pinned core has the instance (a map, a script or an `instance_template` row).
- **script** - the instance script the core registers, or the `instance_template` script.
- **bosses** - rows in the script's `ClassicDungeonBossEntry` table.
- **boss_spawns** - creature spawns per boss on the map after the core's own deletes, `entry=count`, separated by `;`.
- **entry** - how players get in: `client-at` (an `areatrigger_teleport` row),
  `server-at` (an `areatrigger` spawn whose `areatrigger_template_actions` ActionType 2 leads to a `world_safe_locs`
  row on the map), `object` (a game object script in the SQL that names the map) or `unknown`.
- **enter_cmd** - `yes` when the bots' enter command can use that entrance; only `client-at` today.
- **mmaps** - the map's `.mmap` when it is in the tested mmaps list, `no` when it is missing, `-` without a list.
- **pull_event** - bosses that are pulled by an event: no spawn on the map, or a SmartAI row commented
  "immune to players" or "Player in range - Attackable".
- **kill_data** - bosses with rows in `data/boss/boss_abilities.csv`, out of all bosses, and the bosses' AI kind.
- **plan** - the `ai_dungeon_plan` names for the map.
- **verdict** - `no` unless a plan exists, the bots' enter command can use the entrance and the mmap is present; then
  `untested`; `yes` only after a passing row in `live.csv`.
- **aotc_pct** - the highest aotc.gg kill share among the instance's bosses.
- **note** - the core's own `INFERRED` / `No sniff` flags from the SQL headers that name the map.
"""


def render_md(rows):
    lines = [
        "# WoW Forever instances: what the bots can do (generated)",
        "",
        "Generated from the core pinned in `forever/PINNED_CORE` by `forever/tools/forever_instances.py`. "
        "Do not edit this file by hand: rerun the generator.",
        "",
        "```",
        "python3 forever/tools/forever_instances.py --core <core checkout> "
        "--bosses forever/data/aotc/new-forever-bosses.csv "
        "--mmaps-list forever/data/forever-instances/mmaps-7509ecbf.txt "
        "--out forever/data/forever-instances.csv --md forever/docs/FOREVER-INSTANCES.md",
        "```",
        "",
        "## Columns",
        "",
        MD_LEGEND,
        "## The table",
        "",
        "| " + " | ".join(CSV_COLUMNS) + " |",
        "|" + "|".join(" --- " for _ in CSV_COLUMNS) + "|",
    ]
    for row in rows:
        lines.append("| " + " | ".join(str(row.get(column, "")) for column in CSV_COLUMNS) + " |")
    lines += ["", "## Bosses", ""]
    for row in rows:
        if not row.get("boss_detail"):
            continue
        lines.append("### %s (map %s)" % (row["instance"], row["map"]))
        lines.append("")
        lines.append("| boss | entry | spawns on the map | pull | ability rows | AI |")
        lines.append("| --- | --- | --- | --- | --- | --- |")
        for boss in row["boss_detail"]:
            lines.append("| %s | %d | %d | %s | %s | %s |" % (
                boss["name"], boss["entry"], boss["spawns"], boss["pull"],
                "yes" if boss["abilities"] else "no", boss["ai"]))
        lines.append("")
    lines += [
        "## Not listed",
        "",
        "The vanilla 1.12 instance maps (33, 34, 36, 43, 47, 48, 70, 90, 109, 129, 189, 209, 229, 230, 249, 289, 309,",
        "329, 349, 389, 409, 429, 469, 509, 531, 533) belong to #159 and are not part of this table.",
        "",
        "Hyjal Summit and the Barrow Deeps are named by the Legacy achievements, but the pinned core has no map, script",
        "or `instance_template` row for them, so no bot can go there.",
        "",
        "## Live rows",
        "",
        "A verdict only becomes `yes` after a run reported in `forever/data/forever-instances/live.csv`",
        "(`map,date,result,report`; `result` is `pass` for a clear).",
        "",
    ]
    return "\n".join(lines)


# ------------------------------------------------------------------------------------------------- main

def pin_matches(core, pin):
    try:
        result = subprocess.run(["git", "-C", core, "rev-parse", "HEAD"], capture_output=True, text=True,
                                timeout=30)
    except (OSError, subprocess.SubprocessError):
        return False
    return result.returncode == 0 and result.stdout.strip().lower() == pin.strip().lower()


def worktree_root(core):
    """The root of the Git worktree `core` is in, or None; `core` itself may be any path inside the checkout."""
    try:
        result = subprocess.run(["git", "-C", core, "rev-parse", "--show-toplevel"], capture_output=True,
                                text=True, timeout=30)
    except (OSError, subprocess.SubprocessError):
        return None
    root = result.stdout.strip()
    return os.path.realpath(root) if result.returncode == 0 and root else None


def missing_core_inputs(root):
    """The core text the table is built from that `root` does not have; empty means it has all of it."""
    missing = []
    if not glob.glob(os.path.join(root, SCRIPT_GLOB), recursive=True):
        missing.append(os.path.join("src", "server", "scripts", "Custom", "Classic", "instances"))
    if not glob.glob(os.path.join(root, SQL_DIR, "*.sql")):
        missing.append(SQL_DIR)
    if not os.path.isfile(os.path.join(root, SCHEMA_FILE)):
        missing.append(SCHEMA_FILE)  # the column order a statement without a column list is read through
    return missing


def dirty_core_inputs(root):
    """`git status` lines for the three inputs, so a change not in the pinned commit cannot reach the table."""
    try:
        result = subprocess.run(["git", "-C", root, "status", "--porcelain", "--untracked-files=all", "--",
                                 SCRIPT_DIR, SQL_DIR, SCHEMA_FILE], capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return ["the core scripts, SQL or base schema (git status failed)"]
    if result.returncode != 0:
        return ["the core scripts, SQL or base schema (git status failed)"]
    return [line.strip() for line in result.stdout.splitlines() if line.strip()]


def read_pin():
    with open(PIN_FILE, encoding="utf-8") as handle:
        return handle.read().strip()


def main(argv=None):
    parser = argparse.ArgumentParser(description="Generate the Forever instance table.")
    parser.add_argument("--core", required=True,
                        help="the ForeverCore checkout at forever/PINNED_CORE (any path inside it)")
    parser.add_argument("--bosses", required=True, help="forever/data/aotc/new-forever-bosses.csv")
    parser.add_argument("--tdb", help="optional imported world SQL, read before the core's own SQL")
    parser.add_argument("--mmaps-list", help="the test server's mmaps `ls` (names only)")
    parser.add_argument("--out", required=True, help="the CSV to write")
    parser.add_argument("--md", required=True, help="the Markdown to write")
    parser.add_argument("--check", action="store_true", help="exit 1 when a committed output is stale")
    args = parser.parse_args(argv)

    pin = read_pin()
    root = worktree_root(args.core)
    if root is None:
        print("forever_instances: %s is not inside a Git checkout" % args.core, file=sys.stderr)
        return 2
    if not pin_matches(root, pin):
        print("forever_instances: %s is not at the pinned core %s" % (root, pin), file=sys.stderr)
        return 2
    missing = missing_core_inputs(root)
    if missing:
        print("forever_instances: %s has no %s" % (root, "; no ".join(missing)), file=sys.stderr)
        return 2
    dirty = dirty_core_inputs(root)
    if dirty:
        print("forever_instances: %s has uncommitted changes in %s" % (root, "; ".join(dirty[:3])),
              file=sys.stderr)
        return 2
    for name, path in (("--bosses", args.bosses), ("--tdb", args.tdb), ("--mmaps-list", args.mmaps_list)):
        if path and not os.path.isfile(path):
            print("forever_instances: %s %s does not exist" % (name, path), file=sys.stderr)
            return 2

    rows = build(
        core=root,
        bosses_csv=args.bosses,
        abilities_csv=os.path.join(ROOT, "data", "boss", "boss_abilities.csv"),
        plans_dir=os.path.join(ROOT, "forever", "sql", "world"),
        tdb=args.tdb,
        mmaps_list=args.mmaps_list,
        live_csv=os.path.join(ROOT, "forever", "data", "forever-instances", "live.csv"),
    )
    outputs = {args.out: render_csv(rows), args.md: render_md(rows)}

    if args.check:
        stale = []
        for path, text in outputs.items():
            try:
                with open(path, encoding="utf-8") as handle:
                    current = handle.read()
            except FileNotFoundError:
                current = None
            if current != text:
                stale.append(path)
        if stale:
            print("forever_instances: stale: %s" % ", ".join(stale), file=sys.stderr)
            return 1
        print("forever_instances: up to date (%d rows)" % len(rows))
        return 0

    for path, text in outputs.items():
        directory = os.path.dirname(path)
        if directory and not os.path.isdir(directory):
            os.makedirs(directory)
        with open(path, "w", encoding="utf-8", newline="") as handle:
            handle.write(text)
    print("forever_instances: wrote %s and %s (%d rows)" % (args.out, args.md, len(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
