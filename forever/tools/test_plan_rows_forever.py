#!/usr/bin/env python3
"""Tests of the dungeon plans the module ships in forever/sql/world (forever/sql/world/*_tortoisebots_plan_*.sql).

For every plan (its newest file, when an older one is superseded):
  * its plan row names a map of `EXPECTED_MAPS` (the dungeon-reference page's list), and the header line's leg, step,
    pull and unit counts are the rows actually in the file (the counts round-trip);
  * its legs are numbered 0.., have a non-empty unique name, its steps are 0.. inside every leg and start at leg 0
    seq 0, and every unit row sits on a step of its plan;
  * `.tb plan check`'s match (TbPlanMatch.h: 5 yd matched, 15 yd near, one-to-one) finds every unit row among the
    committed spawn list of its map (forever/data/plans/spawns-map<N>.tsv);
  * a pull step has a unit row, unless every entry of it has no spawn on the map (a script summons the pack);
  * the text columns fit the plan tables' columns (the live updater refuses a longer text, MySQL error 1406).

The rows then go through the loader's own checks (tools/test_dungeon_plan_rows.cpp: ParsePlanStepRowKind,
ParsePlanEntries, DungeonPlanTable::AddStep) and through the real plan table and start resolver
(forever/tools/test_plan_start.cpp): every plan loads and its first leg starts at step 0.

The Turtle-route plans (TBF #546) are also regenerated from their data/sql source by plan_rows_forever.py
--from-steps and compared byte for byte with the shipped file, so the commits stay the tool's output.

usage: python3 forever/tools/test_plan_rows_forever.py        (exit 0 = PASS)"""
import glob
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import plan_rows_forever as P  # noqa: E402

ROOT = os.path.dirname(HERE)                  # .../forever
REPO = os.path.dirname(ROOT)                  # the checkout
PLAN_FILES = sorted(glob.glob(os.path.join(ROOT, 'sql', 'world', '*_tortoisebots_plan_*.sql')))
WIDTH = {('ai_dungeon_plan', 'plan'): 32, ('ai_dungeon_plan', 'source'): 64, ('ai_dungeon_plan', 'comment'): 255,
         ('ai_dungeon_leg', 'name'): 32, ('ai_dungeon_leg', 'comment'): 255, ('ai_dungeon_step', 'kind'): 16,
         ('ai_dungeon_step', 'entries'): 255, ('ai_dungeon_step', 'comment'): 255,
         ('ai_dungeon_step_unit', 'role'): 8, ('ai_dungeon_step_unit', 'comment'): 255,
         ('ai_dungeon_boss', 'name'): 64}
ROLES = {'pack', 'boss', 'first', 'patrol'}
KINDS = {'move', 'move_direct', 'move_hop_exact', 'pull', 'boss', 'loot', 'open', 'open_proof', 'use_item', 'wait_object',
         'wait_clear', 'rest', 'ritual', 'hold', 'gossip', 'use_on'}

# Every plan the Forever install ships, and its map (docs/play/dungeon-reference.md).
EXPECTED_MAPS = {
    'ragefire_chasm': 389, 'wailing_caverns': 43, 'deadmines': 36, 'blackfathom_deeps': 48, 'blackrock_depths': 230,
    'dire_maul_east': 429, 'dire_maul_north': 429, 'gnomeregan': 90, 'lower_blackrock_spire': 229,
    'maraudon_orange': 349, 'maraudon_purple': 349, 'razorfen_downs': 129, 'razorfen_kraul': 47,
    'scarlet_armory': 189, 'scarlet_graveyard': 189, 'scarlet_library': 189, 'scholomance': 289,
    'stormwind_stockade': 34, 'stratholme_live': 329, 'shadowfang_keep': 33,
    # TBF #546: the remaining classic dungeons and the raids.
    'uldaman': 70, 'sunken_temple': 109, 'dire_maul_west': 429, 'stratholme_undead': 329, 'scarlet_cathedral': 189,
    'zulfarrak': 209, 'molten_core': 409, 'blackwing_lair': 469, 'onyxias_lair': 249, 'naxxramas': 533,
    'ruins_of_ahnqiraj': 509, 'temple_of_ahnqiraj': 531, 'zul_gurub': 309,
}

# The Turtle-route plans: the data/sql export each was derived from, and the source text in its plan row.
FROM_STEPS = {
    'uldaman': ('data/sql/world/20261104160000_world.sql', 'turtle-agent ca6fb6d dungeons/uldaman.json'),
    'sunken_temple': ('data/sql/world/20261025000300_world.sql', 'turtle-agent ad23bbb dungeons/sunken_temple.json'),
    'dire_maul_west': ('data/sql/world/20261104050000_world.sql', 'turtle-agent 4ea1333 dungeons/dire_maul_west.json'),
    'stratholme_undead': ('data/sql/world/20261104030000_world.sql', 'turtle-agent 1b9a5c6 dungeons/stratholme_undead.json'),
    'scarlet_cathedral': ('data/sql/world/20261104160000_world.sql', 'turtle-agent ca6fb6d dungeons/scarlet_cathedral.json'),
    'zulfarrak': ('data/sql/world/20261102190000_world.sql', 'turtle-agent 2f8583e dungeons/zulfarrak.json'),
    'molten_core': ('data/sql/world/20261104030000_world.sql', 'turtle-agent 1b9a5c6 dungeons/molten_core.json'),
    'blackwing_lair': ('data/sql/world/20261104030000_world.sql', 'turtle-agent 1b9a5c6 dungeons/blackwing_lair.json'),
    'onyxias_lair': ('data/sql/world/20261111090100_world.sql', 'turtle-agent 143052b9 dungeons/onyxias_lair.json'),
    'naxxramas': ('data/sql/world/20261104160000_world.sql', 'turtle-agent ca6fb6d dungeons/naxxramas.json'),
    'ruins_of_ahnqiraj': ('data/sql/world/20261104160000_world.sql', 'turtle-agent ca6fb6d dungeons/ruins_of_ahnqiraj.json'),
    'temple_of_ahnqiraj': ('data/sql/world/20261104030000_world.sql', 'turtle-agent 1b9a5c6 dungeons/temple_of_ahnqiraj.json'),
    'zul_gurub': ('data/sql/world/20261114140000_world.sql', 'turtle-agent 766d9b34 dungeons/zul_gurub.json'),
}


def shipped():
    """{plan: (path, map)}: the newest file of every plan (an older file is superseded by name order).
    A later migration that only updates a plan's rows (no ai_dungeon_plan row of its own) is not a plan."""
    out = {}
    for path in PLAN_FILES:
        text = open(path, encoding='utf-8').read()
        table = P.parse_sql(text)
        if 'ai_dungeon_plan' not in table:
            continue
        row = table['ai_dungeon_plan'][1][0]
        name = row['plan']
        if name not in out or path > out[name][0]:
            out[name] = (path, int(row['map']))
    return out


def read_plan(path):
    table = P.parse_sql(open(path, encoding='utf-8').read())
    return table


def header_counts(path, name):
    """(legs, steps, pulls, units) from the file's `-- <name>: map N, ...` line, or None."""
    head = None
    for line in open(path, encoding='utf-8'):
        if line.startswith(f'-- {name}: map '):
            head = line
            break
    if not head:
        return None
    m = re.match(r'-- \S+: map \d+, (\d+) legs, (\d+) steps, (\d+) pull groups, (\d+) unit rows', head.strip())
    return tuple(int(x) for x in m.groups()) if m else None


def check(path, map_id):
    errs = []
    T = read_plan(path)
    plan = T['ai_dungeon_plan'][1][0]
    name = plan['plan']
    steps = {(int(s['leg']), int(s['seq'])): s for s in T['ai_dungeon_step'][1]}
    units = T.get('ai_dungeon_step_unit', (None, []))[1]
    legs = sorted(int(l['leg']) for l in T['ai_dungeon_leg'][1])

    for (t, c), w in WIDTH.items():
        for r in T.get(t, (None, []))[1]:
            if c in r and isinstance(r[c], str) and len(r[c]) > w:
                errs.append(f'{t}.{c} is {len(r[c])} characters (column {w}): {r[c][:40]}...')
    if plan['plan'] not in EXPECTED_MAPS:
        errs.append(f"plan {name}: not in the dungeon-reference list")
    elif map_id != EXPECTED_MAPS[name]:
        errs.append(f"plan {name}: map {map_id}, the reference lists {EXPECTED_MAPS[name]}")
    for s in steps.values():
        if s['kind'] not in KINDS:
            errs.append(f"unknown step kind {s['kind']} at leg {s['leg']} seq {s['seq']}")
    if not legs or legs != list(range(len(legs))):
        errs.append(f'legs are not numbered 0..{len(legs) - 1}: {legs}')
    names = [l['name'] for l in T['ai_dungeon_leg'][1]]
    if len(set(names)) != len(names) or any(not n for n in names):
        errs.append('leg names are not unique and non-empty')
    if not steps:
        errs.append('no steps')
    else:
        if min(steps) != (0, 0):
            errs.append(f'first step is {min(steps)}, not leg 0 seq 0')
        for leg in legs:
            seqs = sorted(s for (l, s) in steps if l == leg)
            if not seqs:
                errs.append(f'leg {leg} has no step')
            elif seqs != list(range(len(seqs))):
                errs.append(f'leg {leg}: steps are not numbered 0..{len(seqs) - 1}')
        if min(steps)[0] != 0:
            errs.append('the first step is not on leg 0')
    counts = header_counts(path, name)
    # The exporter writes the count line; the whole-plan generator (wc_plan_rows.py) does not, and the loader/start checks
    # below still cover it.
    if counts is not None:
        pulls = sum(1 for s in steps.values() if s['kind'] == 'pull')
        want = (len(legs), len(steps), pulls, len(units))
        if counts != want:
            errs.append(f'header says legs/steps/pulls/units {counts}, the rows are {want}')

    for u in units:
        if (int(u['leg']), int(u['seq'])) not in steps:
            errs.append(f"unit row leg {u['leg']} seq {u['seq']} has no step")
        if u['role'] not in ROLES:
            errs.append(f"unit row role {u['role']!r} is not pack/boss/first/patrol")

    spawns, _ = P.read_spawns(map_id)
    by_entry = {}
    for s in spawns:
        by_entry.setdefault(s['entry'], []).append(s)
    pairs = []
    for i, u in enumerate(units):
        if not by_entry.get(u['entry']):
            # A summoned creature has no spawn row: the plan check marks its unit optional (TbPlanMatch UnitCheck::optional).
            continue
        for s in by_entry[u['entry']]:
            d = math.dist((u['x'], u['y'], u['z']), (s['x'], s['y'], s['z']))
            if d <= P.NEAR_YD:
                pairs.append((d, i, s['guid']))
    pairs.sort()
    got, used = {}, set()
    for d, i, g in pairs:
        if i not in got and g not in used:
            got[i] = d
            used.add(g)
    # a patrol row may share its own step's pack spawn (TbPlanMatch pass 3)
    for i, u in enumerate(units):
        if i in got or u['role'] != 'patrol':
            continue
        if any(j in got and v['role'] != 'patrol' and (v['leg'], v['seq'], v['entry']) == (u['leg'], u['seq'], u['entry'])
               and math.dist((u['x'], u['y'], u['z']), (v['x'], v['y'], v['z'])) <= P.NEAR_YD for j, v in enumerate(units)):
            got[i] = 0.0
    for i, u in enumerate(units):
        if i not in got and by_entry.get(u['entry']):
            errs.append(f"unit row leg {u['leg']} seq {u['seq']} idx {u['idx']} {u['role']} {u['entry']} matches no free spawn")

    for s in steps.values():
        c = str(s['comment'])
        if s['kind'] == 'move' and c.startswith('pull group ') and c.endswith(' approach'):
            group = c[:-len(' approach')]
            if not any(t['leg'] == s['leg'] and t['kind'] == 'pull' and
                       re.match(rf"{re.escape(group)}(;|$)", str(t['comment'])) for t in steps.values()):
                errs.append(f"approach move leg {s['leg']} seq {s['seq']} leads to {group}, which is not in the plan")
        if s['kind'] == 'pull' and not any((u['leg'], u['seq']) == (s['leg'], s['seq']) for u in units):
            # No unit row is right for a pack a script summons (no spawn at all) and for a re-pull (every spawn within
            # reach is already taken by an earlier step). A free spawn within the pull's own reach with no unit row is
            # the data bug this catches.
            reach = max(float(s['radius']), 10.0)
            free = [sp for e in (int(x) for x in str(s['entries']).split(',') if x.strip())
                    for sp in by_entry.get(e, []) if sp['guid'] not in used
                    and math.dist((s['x'], s['y'], s['z']), (sp['x'], sp['y'], sp['z'])) <= reach]
            if free:
                errs.append(f"pull step leg {s['leg']} seq {s['seq']} has no unit row but a free spawn is within {reach:.0f} yd")
    if plan['plan'] == 'shadowfang_keep':
        # the courtyard gossip row the script adds (the exporter refuses gossip): Ashcrombe, right before the door's wait
        w = [t for t in steps.values() if t['kind'] == 'wait_object' and t['entry'] == 18895]
        g = w and steps.get((int(w[0]['leg']), int(w[0]['seq']) - 1))
        if not g or g['kind'] != 'gossip' or g['entry'] != 3850 or g['param'] != 1:
            errs.append('shadowfang_keep: no gossip 3850 (menu line 1) right before the Courtyard Door wait')
        # live run 5 paused on this stables yard point: it is off this world's navmesh
        if any(t['kind'] == 'move' and abs(t['x'] + 260.549) < 0.01 and abs(t['y'] - 2283.210) < 0.01 for t in steps.values()):
            errs.append('shadowfang_keep: leg 5 still walks to -260.5 2283.2 (off the navmesh)')
        # live runs 2 and 6 paused on this gallery ledge point: no navmesh route reaches it
        if any(t['kind'] == 'move' and abs(t['x'] + 233.333) < 0.01 and abs(t['y'] - 2133.333) < 0.01 and abs(t['z'] - 83.402) < 0.05
               for t in steps.values()):
            errs.append('shadowfang_keep: a leg still walks to the gallery ledge -233.3 2133.3 83.4 (no navmesh route)')
    return name, len(units), errs


def test_reanchor_rules():
    """The re-anchor on a made-up map: a pack row 8 yd off takes its spawn; a repeated patrol is dropped; a Turtle-only
    entry is dropped; a pack row 22 yd off is re-anchored (15 < d <= 30)."""
    spawns = [dict(guid=1, entry=10, x=0, y=0, z=0, move=0, path=0), dict(guid=2, entry=11, x=50, y=0, z=0, move=2, path=7),
              dict(guid=3, entry=10, x=100, y=0, z=0, move=0, path=0)]
    paths = {7: [(50, 0, 0), (60, 0, 0)]}
    units = [dict(leg=0, seq=1, idx=0, entry=10, x=8, y=0, z=0, role='pack'),
             dict(leg=0, seq=1, idx=1, entry=11, x=61, y=0, z=0, role='patrol'),
             dict(leg=0, seq=2, idx=0, entry=11, x=61, y=0, z=0, role='patrol'),
             dict(leg=0, seq=2, idx=1, entry=99, x=0, y=0, z=0, role='pack'),
             dict(leg=0, seq=3, idx=0, entry=10, x=122, y=0, z=0, role='pack')]
    log = []
    kept, absent, _ = P.reanchor(dict(map=1), [], units, spawns, paths, log)
    pos = {(u['leg'], u['seq'], u['entry']): (u['x'], u['y']) for u in kept}
    assert pos == {(0, 1, 10): (0, 0), (0, 1, 11): (50, 0), (0, 3, 10): (100, 0)}, pos
    assert absent == {99}, absent
    assert any('same patrol' in l for l in log) and any('re-anchored' in l for l in log), log


def write_tsv(files, path, with_legs):
    """The rows of every plan in one TSV, for test_dungeon_plan_rows.cpp / test_plan_start.cpp."""
    with open(path, 'w') as out:
        for name, (plan_path, _map) in sorted(files.items()):
            T = read_plan(plan_path)
            plan = T['ai_dungeon_plan'][1][0]
            if with_legs:
                out.write('\t'.join(['P', name, str(plan['map']), str(plan.get('cc_priority', '')), str(plan.get('cc_always', '')),
                                     str(plan.get('kill_first', '')), str(plan.get('cc_never', ''))]) + '\n')
                for l in sorted(T['ai_dungeon_leg'][1], key=lambda l: int(l['leg'])):
                    out.write('\t'.join(['L', name, str(l['leg']), l['name']]) + '\n')
            else:
                out.write('\t'.join(['P', name, str(plan['map'])]) + '\n')
            for s in sorted(T['ai_dungeon_step'][1], key=lambda s: (int(s['leg']), int(s['seq']))):
                out.write('\t'.join(['S', name, str(s['leg']), str(s['seq']), s['kind'], str(s['entry']),
                                     f"{float(s['x']):.3f}", f"{float(s['y']):.3f}", f"{float(s['z']):.3f}",
                                     f"{float(s['radius']):.3f}", str(s['item']), str(s['param']), str(s['flags']),
                                     str(s['timeout_s']), str(s['entries'])]) + '\n')


def run_rows_loader(files, work):
    tsv = os.path.join(work, 'rows.tsv')
    write_tsv(files, tsv, with_legs=False)
    binary = os.path.join(work, 'test_dungeon_plan_rows')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', os.path.join(REPO, 'tools', 'test_dungeon_plan_rows.cpp'),
                    '-o', binary], check=True)
    with open(tsv) as stdin:
        run = subprocess.run([binary], stdin=stdin, capture_output=True, text=True)
    lines = run.stdout.strip().splitlines()
    if run.returncode or not lines or not lines[-1].startswith('rows ') or not lines[-1].endswith(' refused 0'):
        return f"the loader refused rows: {run.stdout.strip()[:600]}"
    return ''


def run_start(files, work):
    tsv = os.path.join(work, 'plans.tsv')
    write_tsv(files, tsv, with_legs=True)
    binary = os.path.join(work, 'test_plan_start')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-I', REPO,
                    os.path.join(REPO, 'forever', 'tools', 'test_plan_start.cpp'), '-o', binary], check=True)
    run = subprocess.run([binary, tsv], capture_output=True, text=True)
    if run.returncode or 'plan start: PASS' not in run.stdout:
        return f"a plan does not start: {(run.stdout + run.stderr).strip()[:600]}"
    return ''


def test_from_steps_reproduces(shipped_files, work):
    """Every Turtle-route plan is the tool's output for its data/sql source, byte for byte."""
    problems = []
    for plan, (source, src_text) in sorted(FROM_STEPS.items()):
        path = shipped_files.get(plan)
        if not path:
            problems.append(f'{plan}: no shipped file')
            continue
        out = os.path.join(work, f'plan_{plan}.sql')
        run = subprocess.run([sys.executable, os.path.join(HERE, 'plan_rows_forever.py'), '--from-steps',
                              '--plan', plan, '--sql', os.path.join(REPO, source), '--source', src_text, '--out', out],
                             capture_output=True, text=True)
        if run.returncode:
            problems.append(f'{plan}: the exporter failed: {run.stderr.strip()[:300]}')
            continue
        if open(out, 'rb').read() != open(path[0], 'rb').read():
            problems.append(f'{plan}: {path[0]} is not the current output of plan_rows_forever.py --from-steps')
    return problems


def test_zulfarrak_trigger_is_armed_by_the_shipped_migrations():
    """The shipped Zul'Farrak plan's walk-in move names trigger 962 after every migration.

    The generated plan writes the move with entry 0 (the Turtle route's hand-set UPDATE is not an
    INSERT, so --from-steps cannot carry it), and AiPlayerbot.BotAreaTriggers defaults to empty. A
    later migration must arm 962, or an all-bot run never starts at_zumrah."""
    files = sorted(glob.glob(os.path.join(ROOT, 'sql', 'world', '*_tortoisebots_plan_*.sql')))
    inserting = None
    rows = {}
    for path in files:
        text = open(path, encoding='utf-8').read()
        if re.search(r"INSERT INTO `ai_dungeon_step`.*?\('zulfarrak',", text, re.S):
            inserting = path
            table = P.parse_sql(text)
            rows = {(int(s['leg']), int(s['seq'])): dict(s)
                    for s in table['ai_dungeon_step'][1] if s['plan'] == 'zulfarrak'}
    if inserting is None or not rows:
        return 'no migration inserts the zulfarrak steps'
    leg, seq = 11, 101
    row = rows.get((leg, seq))
    if row is None:
        return f'zulfarrak: no step at leg {leg} seq {seq}'
    if row['kind'] != 'move':
        return f'zulfarrak: leg {leg} seq {seq} is {row["kind"]}, not move'
    applied = None
    for path in files:
        if path <= inserting:
            continue
        text = open(path, encoding='utf-8').read()
        for m in re.finditer(r"UPDATE `ai_dungeon_step` SET `entry` = (\d+)(.*?)WHERE ([^;]*);", text, re.S):
            where = m.group(3)
            if not (re.search(r"`plan` = 'zulfarrak'", where) and re.search(r"`leg` = %d" % leg, where) and
                    re.search(r"`seq` = %d" % seq, where)):
                continue
            row['entry'] = m.group(1)
            comment = re.search(r"`comment` = '((?:[^']|'')*)'", m.group(2))
            if comment:
                row['comment'] = comment.group(1).replace("''", "'")
            applied = path
    if row['entry'] != '962':
        return f'zulfarrak: leg {leg} seq {seq} entry is {row["entry"]}, not 962'
    if 'needs AiPlayerbot.BotAreaTriggers' in row['comment']:
        return f'zulfarrak: leg {leg} seq {seq} still asks for the allowlist'
    if applied is None:
        return 'no migration after the insert arms 962'
    # A later re-insert would write entry 0 over it.
    for path in files:
        if path > applied and re.search(r"INSERT INTO `ai_dungeon_step`.*?\('zulfarrak',",
                                      open(path, encoding='utf-8').read(), re.S):
            return f'{os.path.basename(path)} re-inserts the zulfarrak steps after the trigger update'
    return ''


def main():
    test_reanchor_rules()
    print('re-anchor rules: PASS')
    if not PLAN_FILES:
        print('FAIL: no plan files found')
        return 1
    if shutil.which('g++') is None:
        print('FAIL: g++ is needed for the loader and start checks')
        return 1
    files = shipped()
    missing = sorted(set(EXPECTED_MAPS) - set(files))
    extra = sorted(set(files) - set(EXPECTED_MAPS))
    bad = 0
    for name, (path, map_id) in sorted(files.items()):
        got, n, errs = check(path, map_id)
        print(f"{got}: {n} unit rows, map {map_id}, {'PASS' if not errs else 'FAIL'}")
        for e in errs[:10]:
            print('   ', e)
        bad += bool(errs)
    print('missing plans:', ', '.join(missing) or 'none')
    print('plans not on the reference:', ', '.join(extra) or 'none')
    bad += bool(missing)
    with tempfile.TemporaryDirectory() as work:
        problem = run_rows_loader(files, work)
        print('loader rows:', 'PASS' if not problem else 'FAIL')
        if problem:
            print('   ', problem)
            bad += 1
        problem = run_start(files, work)
        print('first leg starts:', 'PASS' if not problem else 'FAIL')
        if problem:
            print('   ', problem)
            bad += 1
        for problem in test_from_steps_reproduces(files, work):
            print('reproduce:', problem)
            bad += 1
    problem = test_zulfarrak_trigger_is_armed_by_the_shipped_migrations()
    print('zulfarrak trigger:', 'PASS' if not problem else 'FAIL')
    if problem:
        print('   ', problem)
        bad += 1
    print('PASS' if not bad else f'FAIL ({bad} plans/checks)')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
