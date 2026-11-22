#!/usr/bin/env python3
"""Checks forever/data/run-knobs-139.tsv against the source (issue #139): every AiPlayerbot.DungeonRun* / BossStand* key has exactly one row,
a "read" row names real lines of TBF-built files that name the config member, a not-read / hard-coded / ported-other row has no reader
in any TBF-built file (so a port that forgets the table fails here), and the shipped conf.dist carries the table's status.

    python3 forever/tools/test_run_knobs.py
"""
import glob, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
os.chdir(ROOT)
STATUSES = {"read", "ported-now", "ported-other", "hard-coded", "not-read"}
failures = []


def fail(msg):
    failures.append(msg)
    print("FAIL: " + msg)


def source_keys():
    text = open("ai/playerbot/PlayerbotAIConfig.cpp", encoding="utf-8", errors="replace").read()
    keys = {}
    for m in re.finditer(r'config\.Get(Bool|Int|Float|String)Default\(\s*"AiPlayerbot\.((?:DungeonRun|BossStand)\w*)"', text):
        keys.setdefault(m.group(2), text.count("\n", 0, m.start()) + 1)
    return keys


def member_of(key):
    return key[0].lower() + key[1:]


def built_files():
    """The sources a TBF build compiles: forever/src (any), the slice list, the combat monitor TU."""
    files = set()
    for line in open("forever/SLICE-W4.txt"):
        line = line.strip()
        if line and not line.startswith("#"):
            files.add(line)
    for pat in ("forever/src/**/*.cpp", "forever/src/**/*.h"):
        files.update(glob.glob(pat, recursive=True))
    files.add("runtime/CombatMonitorService.cpp")
    return files


def read_lines(path, cache={}):
    if path not in cache:
        cache[path] = open(path, encoding="utf-8", errors="replace").read().split("\n")
    return cache[path]


def load_table():
    rows = {}
    for raw in open("forever/data/run-knobs-139.tsv", encoding="utf-8"):
        if raw.startswith("#") or not raw.strip():
            continue
        cols = raw.rstrip("\n").split("\t")
        if len(cols) != 5:
            fail("row has %d columns, want 5: %s" % (len(cols), raw[:60]))
            continue
        if cols[0] in rows:
            fail("key twice: " + cols[0])
        rows[cols[0]] = cols
    return rows


def has_member(path, member):
    rx = re.compile(r"\b" + re.escape(member) + r"\b")
    return any(rx.search(l) for l in read_lines(path))


def main():
    keys = source_keys()
    rows = load_table()
    built = built_files()
    for k in sorted(set(keys) - set(rows)):
        fail("key has no row in the table: " + k)
    for k in sorted(set(rows) - set(keys)):
        fail("row for a key the source does not read: " + k)
    counts = {}
    for k, (key, dflt, status, where, note) in rows.items():
        if k not in keys:
            continue
        counts[status] = counts.get(status, 0) + 1
        member = member_of(k)
        if status not in STATUSES:
            fail("%s: unknown status %s" % (k, status))
            continue
        if status in ("read", "ported-now"):
            cites = [c.strip() for c in where.split(";") if c.strip()]
            if not cites:
                fail("%s: %s with no file:line" % (k, status))
            for cite in cites:
                m = re.fullmatch(r"(.+):(\d+)", cite)
                if not m or not os.path.exists(m.group(1)):
                    fail("%s: bad citation %r" % (k, cite))
                    continue
                path, line = m.group(1), int(m.group(2))
                if path not in built:
                    fail("%s: %s is not a TBF-built file" % (k, path))
                lines = read_lines(path)
                if line > len(lines) or not re.search(r"\b" + member + r"\b", lines[line - 1]):
                    fail("%s: %s does not name %s" % (k, cite, member))
        else:
            for path in sorted(built):
                if path.endswith("PlayerbotAIConfig.cpp") or path.endswith("PlayerbotAIConfig.h"):
                    continue
                if os.path.exists(path) and has_member(path, member):
                    fail("%s is %s but %s reads it: update the table" % (k, status, path))
            # a file:line named in the note (or where) must exist, so a moved file or a deleted line is noticed
            for path, line in re.findall(r"((?:forever|ai|commands|runtime|host)/[\w/.-]+\.(?:cpp|h)):(\d+)", note + " " + where):
                if not os.path.exists(path) or int(line) > len(read_lines(path)):
                    fail("%s: citation %s:%s does not exist" % (k, path, line))
            if status == "not-read":
                m = re.fullmatch(r"TB reader: (.+):(\d+)", where)
                if m:
                    lines = read_lines(m.group(1))
                    if not re.search(r"\b" + member + r"\b", lines[int(m.group(2)) - 1]):
                        fail("%s: TB reader citation %s:%s does not name %s" % (k, m.group(1), m.group(2), member))
    gen = subprocess.run([sys.executable, "forever/tools/gen_aiplayerbot_conf.py", "--check"], capture_output=True, text=True)
    if gen.returncode != 0:
        fail("conf.dist is not what gen_aiplayerbot_conf.py writes: " + gen.stdout.strip())
    conf = open("forever/conf/aiplayerbot.conf.dist", encoding="utf-8").read()
    for k, (key, dflt, status, where, note) in rows.items():
        marker = "# AiPlayerbot.%s  (" % k
        at = conf.find(marker)
        if at < 0:
            fail("conf.dist has no entry for " + k)
            continue
        entry = conf[at:conf.find("\n\n", at)]
        wants = status in ("not-read", "hard-coded", "ported-other")
        if wants != ("#   TBF:" in entry):
            fail("conf.dist entry of %s %s a TBF note" % (k, "lacks" if wants else "has"))
    print("keys: %d  %s" % (len(rows), "  ".join("%s=%d" % kv for kv in sorted(counts.items()))))
    if failures:
        print("%d failure(s)" % len(failures))
        return 1
    print("run knobs table: OK")
    return 0


sys.exit(main())
