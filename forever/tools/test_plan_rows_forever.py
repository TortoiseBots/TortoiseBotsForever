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
import sqlite3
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
    # TBF #279: the first plan for a new WoW Forever instance.
    'ruins_of_lordaeron': 2999,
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

    spawns, paths = P.read_spawns(map_id)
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
        # the courtyard gossip rows the script adds (the exporter refuses gossip): one per team, right before the door's
        # wait, each naming the door, so the party's own row talks and the other one is skipped
        w = next((t for t in steps.values() if t['kind'] == 'wait_object' and t['entry'] == 18895), None)
        before = [steps.get((int(w['leg']), int(w['seq']) - k)) for k in (1, 2)] if w else []
        got = {(t['entry'], t['param'], t['flags'], t['door']) for t in before if t}
        if got != {(3850, 1, 2, 18895), (3849, 1, 4, 18895)}:
            errs.append('shadowfang_keep: no per-team gossip rows (3850 flags 2, 3849 flags 4, door 18895) right before '
                        'the Courtyard Door wait')
        # live run 5 paused on this stables yard point: it is off this world's navmesh
        if any(t['kind'] == 'move' and abs(t['x'] + 260.549) < 0.01 and abs(t['y'] - 2283.210) < 0.01 for t in steps.values()):
            errs.append('shadowfang_keep: leg 5 still walks to -260.5 2283.2 (off the navmesh)')
        # live runs 2 and 6 paused on this gallery ledge point: no navmesh route reaches it
        if any(t['kind'] == 'move' and abs(t['x'] + 233.333) < 0.01 and abs(t['y'] - 2133.333) < 0.01 and abs(t['z'] - 83.402) < 0.05
               for t in steps.values()):
            errs.append('shadowfang_keep: a leg still walks to the gallery ledge -233.3 2133.3 83.4 (no navmesh route)')
    if plan['plan'] == 'razorfen_kraul':
        # live runs 2026-12-03 (#829): the leg 4 ledge moves at z 77.8 -> 73.1 have no floor in this world (the mesh floor under
        # them is z 108 -> 90) and the pack's pocket has no link from there; the hop loop paused at the cap three times
        if any(t['kind'] == 'move' and 1970 < t['x'] < 1990.5 and 1796 < t['y'] < 1802 and 73 < t['z'] < 78 for t in steps.values()):
            errs.append('razorfen_kraul: leg 4 still walks the pull group 9 ledge moves (no floor under them in this world)')
        # live runs 2026-12-03 round 2: the party ends leg 4 in the rotthorn pocket and the leg 5 'to' is the den entry
        # 189 yd away; the straight row is no walk from there (the hop loop paused 195 yd out), so the tail of leg 4 walks
        # the den corridor instead, every hop a sight line
        order = [t for _k, t in sorted(steps.items()) if _k[0] in (4, 5)]
        pull = max(i for i, t in enumerate(order) if t['leg'] == 4 and t['kind'] == 'pull')
        den = next(i for i, t in enumerate(order) if t['leg'] == 5 and t['seq'] == 0)
        chain = order[pull:den + 1]
        hops = [math.dist((a['x'], a['y'], a['z']), (b['x'], b['y'], b['z'])) for a, b in zip(chain, chain[1:])]
        if len(chain) < 2 or max(hops) > 60.0:
            errs.append('razorfen_kraul: the leg 4 -> leg 5 walk hops %.0f yd (the pocket to the den entry is no walk from '
                        'there: the tail of leg 4 must use the den corridor points)' % (max(hops) if hops else 0.0))
        # round 3: the corridor waypoint 2110.1 1827.2 stands 5.2 and 6.6 yd from the leg 8 pull group 0 spawns and leg 8
        # is not cleared yet, so the walk aggroed that pack mid-move. The corridor is the only way in: the pack is pulled
        # on the way in, right before that waypoint, and leg 8's own pull row stays (its units gone, it clears at once).
        pack = [(2105.500, 1822.470, 79.892), (2112.360, 1822.530, 80.536)]
        on_the_way = sorted((t for t in steps.values() if t['leg'] in (4, 5)), key=lambda t: (t['leg'], t['seq']))
        hit = next((i for i, t in enumerate(on_the_way)
                    if any(math.dist((t['x'], t['y'], t['z']), p) <= 15.0 for p in pack)), None)
        if hit is None or on_the_way[hit]['kind'] != 'pull' or str(on_the_way[hit]['entries']) != '4623':
            errs.append('razorfen_kraul: the leg 4 -> leg 5 corridor comes within 15 yd of the leg 8 pull group 0 pack on a '
                        '%s step, not a pull of 4623 (the walk would aggro the pack mid-move)'
                        % ('?' if hit is None else on_the_way[hit]['kind']))
        if not any(t['leg'] == 8 and t['kind'] == 'pull' and str(t['comment']) == 'pull group 0' for t in steps.values()):
            errs.append("razorfen_kraul: leg 8's own pull group 0 row is gone (it stays: its pack is cleared on the way in)")
    if plan['plan'] == 'gnomeregan':
        # live runs 2026-12-03/04 (#878): the leg 3 descent's seven pulls (17-35 yd apart) chain their packs when the run
        # leader's own 15-25 yd stand lands between two of them; the party reaches them with the healer at 2-15 % mana.
        # The wall must open with the 7849 pull, then a rest-to-full row, then hold each pack's fight on its own
        # back-off stand: the rest after the 7849 fight is what group 7 opens the wall on.
        leg3 = [t for _k, t in sorted(steps.items()) if _k[0] == 3]
        wall = [t for t in leg3 if t['kind'] == 'pull'
                and re.match(r'pull group (7|8|9|10|11|12|13)(;|$)', str(t['comment']))]
        if len(wall) != 7:
            errs.append('gnomeregan: the wall is %d pull rows, not 7 (pull groups 7-13)' % len(wall))
        else:
            at = leg3.index(wall[0])
            if at < 4 or leg3[at - 1]['kind'] != 'move' or leg3[at - 2]['kind'] != 'rest':
                errs.append('gnomeregan: the wall does not open with the 7849 move and pull, the rest-to-full row, '
                            'then the stand row of its first pull')
            elif not (int(leg3[at - 2]['flags']) & 1048576):
                errs.append('gnomeregan: the rest row before the wall is not a rest to 95 % (flag 1048576)')
            elif not (leg3[at - 3]['kind'] == 'pull' and str(leg3[at - 3]['entries']) == '7849'
                      and int(leg3[at - 3]['flags']) & 8192 and leg3[at - 4]['kind'] == 'move'
                      and str(leg3[at - 4]['comment']).startswith('Mobile Alert System 7849')):
                errs.append('gnomeregan: the Mobile Alert System 7849 is not pulled before the rest and before '
                            'pull group 7\'s stand')
            pos = lambda t: (float(t['x']), float(t['y']), float(t['z']))
            pack = {i: [pos(u) for u in units if (u['leg'], u['seq']) == (p['leg'], p['seq']) and u['role'] == 'pack']
                    for i, p in enumerate(wall)}
            for i, p in enumerate(wall):
                j = leg3.index(p)
                if j == 0 or leg3[j - 1]['kind'] != 'move':
                    errs.append('gnomeregan: %s has no stand row right before it' % p['comment'])
                if not (int(p['flags']) & 8192):
                    errs.append('gnomeregan: %s is not a stand pull (flag 8192)' % p['comment'])
                if not pack[i]:
                    errs.append('gnomeregan: %s has no pack unit row' % p['comment'])
                    continue
                stand = pos(leg3[j - 1]) if j else None
                # the party waits outside the pack's reach and inside the tank's shot; the next pack is out of reach
                near = min(math.dist(stand, q) for q in pack[i]) if stand else 0.0
                if stand and not 15.0 <= near <= 30.0:
                    errs.append('gnomeregan: %s stands %.1f yd from its pack (15-30 yd)' % (p['comment'], near))
                later = [q for t in wall[i + 1:] for q in pack[wall.index(t)]]
                if stand and later and min(math.dist(stand, q) for q in later) < 30.0:
                    errs.append('gnomeregan: %s stands within 30 yd of a pack not cleared yet' % p['comment'])
                others = [q for k in range(len(wall)) if k != i for q in pack[k]]
                if any(math.dist(pos(p), q) <= float(p['radius']) for q in others):
                    errs.append('gnomeregan: %s pulls a pack outside its own (radius %s)' % (p['comment'], p['radius']))
            # pull group 8's 10 yd still covers its own two units (within 4.2 yd) and not the patrol above.
            if max(math.dist(pos(wall[1]), q) for q in pack[1]) > float(wall[1]['radius']):
                errs.append('gnomeregan: pull group 8 leaves its own pack outside its radius')
            # live run 2026-12-04: the Mobile Alert System 7849 that spawns 10.7 yd from pull group 8's centre
            # (guid 20030144) was inside the 14.3 yd radius and joined the fight as a pack member. The row holds
            # 10 yd now: the patrol is outside it and the stand pull's gate waits for its lane instead.
            patrol = [s for s in by_entry.get(7849, [])
                      if abs(s['x'] + 772.734) < 0.01 and abs(s['y'] - 555.942) < 0.01]
            if not patrol:
                errs.append('gnomeregan: the Mobile Alert System spawn at -772.734 555.942 is gone from the spawn list')
            elif math.dist(pos(wall[1]), pos(patrol[0])) <= float(wall[1]['radius']):
                errs.append('gnomeregan: pull group 8 still holds the Mobile Alert System spawn in its radius')
            # That spawn walks a 177 yd loop past the stands of pull groups 8 and 9 (24.2 and 16.1 yd from it):
            # it is pulled alone before the first wall pull it can reach, at its own waypoint 5 (98.3 yd from the
            # nearest wall pack), with a radius that keeps the whole loop inside the patroller listing (radius + 30).
            patrol_pull = next((t for t in leg3 if t['kind'] == 'pull' and str(t['entries']) == '7849'), None)
            if patrol_pull is None:
                errs.append('gnomeregan: no pull row for the Mobile Alert System 7849 (it joins pull group 8 at the wall)')
            else:
                k = leg3.index(patrol_pull)
                stand = leg3[k - 1] if k else None
                if stand is None or stand['kind'] != 'move':
                    errs.append('gnomeregan: the 7849 pull has no stand row right before it')
                elif not (int(patrol_pull['flags']) & 8192):
                    errs.append('gnomeregan: the 7849 pull is not a stand pull (flag 8192)')
                if k != leg3.index(wall[0]) - 3:
                    errs.append('gnomeregan: the 7849 pull is not right before the rest-to-full row and pull '
                                'group 7\'s stand')
                if k < 1 or leg3[k - 1]['kind'] != 'move':
                    errs.append('gnomeregan: the 7849 pull has no move row right before it')
                elif leg3[k + 1]['kind'] != 'rest' or leg3[k + 1]['comment'] != 'rest to the full lines before the wall':
                    errs.append('gnomeregan: the 7849 pull does not come right before the rest-to-full row')
                if stand is not None and stand['kind'] == 'move':
                    wall_units = [q for t in wall for q in pack[wall.index(t)]]
                    if min(math.dist(pos(stand), q) for q in wall_units) < 30.0:
                        errs.append('gnomeregan: the 7849 stand is within 30 yd of a wall pack')
                    path = paths.get(800301440, [])
                    if not path:
                        errs.append('gnomeregan: the 7849 patrol path 800301440 is gone from the path list')
                    elif max(math.dist(pos(patrol_pull), q) for q in path) > float(patrol_pull['radius']) + 30.0:
                        errs.append('gnomeregan: the 7849 pull radius does not keep its whole loop in the patroller listing')
                    others = paths.get(800301430, [])
                    if others and min(math.dist(pos(stand), q) for q in others) < 40.0:
                        errs.append('gnomeregan: the 7849 stand is within 40 yd of the other wall patrol (800301430)')
                rows = [u for u in units if (u['leg'], u['seq']) == (patrol_pull['leg'], patrol_pull['seq'])]
                if len(rows) != 1 or rows[0]['role'] != 'patrol' or int(rows[0]['entry']) != 7849:
                    errs.append('gnomeregan: the 7849 pull does not have exactly one patrol unit row')
                elif patrol and math.dist(pos(rows[0]), pos(patrol[0])) > 0.1:
                    errs.append('gnomeregan: the 7849 patrol unit row is not on its spawn')
            # live run 2026-12-04: a 6232 of pull group 10's pack (16.5 yd from pull group 11's centre, 10.9 yd
            # from its stand) was left alive and joined pull group 11 as a second pack. The wait_clear row right
            # after pull group 10 holds the party until it is dead; pull group 11's own pack stays outside 12 yd.
            j10 = leg3.index(wall[3])
            row = leg3[j10 + 1] if j10 + 1 < len(leg3) else None
            if row is None or row['kind'] != 'wait_clear':
                errs.append('gnomeregan: no wait_clear row right after pull group 10')
            elif pos(row) != pos(wall[3]) or float(row['radius']) != 12.0:
                errs.append('gnomeregan: the wait_clear after pull group 10 is not at its pack centre with 12 yd')
            elif min(math.dist(pos(row), q) for q in pack[4]) <= 12.0:
                errs.append('gnomeregan: the wait_clear after pull group 10 reaches pull group 11\'s own pack')
    if plan['plan'] == 'razorfen_kraul':
        # The z 80 platform pack (pull group 10) is pulled from the plan's own platform stand: the 'pull group 20
        # approach' move at 2110.0 1600.0 82.1, 6.2 yd from the row's point and 1.4 yd above the pack's floor, which
        # the plan's route walks up to after the lower floor's packs. Its old place after pull group 9 has no walk up
        # there, so the pull picked the strays of the same entries below the platform (#877).
        platform = [(l, q) for (l, q), t in steps.items() if t['kind'] == 'pull'
                    and str(t['entries']) == '4442,4519,4516' and abs(float(t['x']) - 2104.14) < 0.01
                    and abs(float(t['y']) - 1601.53) < 0.01 and abs(float(t['z']) - 80.71) < 0.01]
        stand = [(l, q) for (l, q), t in steps.items() if l == 0 and t['kind'] == 'move'
                 and str(t['comment']) == 'pull group 20 approach']
        if len(platform) != 1:
            errs.append(f'razorfen_kraul: the z 80 platform pack is not exactly one pull row ({platform})')
        elif len(stand) != 1 or platform[0][0] != 0 or platform[0][1] != stand[0][1] + 1:
            errs.append('razorfen_kraul: the z 80 platform pack is not pulled right after the platform stand move '
                        '(pull group 20 approach at 2110.0 1600.0 82.1)')
        else:
            # Pull group 11's 4516 (2115.3 1580.9) is one pack with the platform pack (19.3 yd from its 4442, same
            # floor): its unit row is the platform row's, and no pull row of its own stands there (live 12-04: pulled
            # alone it woke the platform pack and wiped the party). The row's radius covers the merged spawn.
            lg, ps = platform[0]
            row = steps[platform[0]]
            merged = [(u['leg'], u['seq']) for u in units if u['leg'] == lg and u['seq'] == ps
                      and abs(float(u['x']) - 2115.27) < 0.01 and abs(float(u['y']) - 1580.91) < 0.01
                      and int(u['entry']) == 4516]
            if merged != [(lg, ps)]:
                errs.append('razorfen_kraul: pull group 11\'s 4516 at 2115.3 1580.9 is not one unit row of the '
                            'platform pull (the pack is pulled as one)')
            if any(t['kind'] == 'pull' and abs(float(t['x']) - 2115.27) < 0.01 and abs(float(t['y']) - 1580.91) < 0.01
                   for t in steps.values()):
                errs.append('razorfen_kraul: pull group 11 still has a pull row of its own at 2115.3 1580.9')
            if float(row['radius']) + 0.01 < 23.4:
                errs.append(f"razorfen_kraul: the platform pull's radius {row['radius']} does not reach pull group "
                            f"11's 4516 (23.4 yd from its point)")
            if not any((u['leg'], u['seq']) == platform[0] for u in units):
                errs.append('razorfen_kraul: the z 80 platform pull row carries no unit row')
        # Every move point between the row's old place (after pull group 9) and the stand keeps 15 yd from each pack a
        # later step owns: a walk that passes an unpulled pack aggroes it mid-move. The stand is the platform pack's
        # own pull's, so its distance is the exception.
        if platform:
            lg, ps = platform[0]
            for (l, q), t in sorted(steps.items()):
                if l != 0 or t['kind'] not in ('move', 'move_direct') or not 17 <= q < ps:
                    continue
                later = {(l2, q2) for (l2, q2), u in steps.items()
                         if l2 == l and q2 > q and u['kind'] in ('pull', 'boss')}
                near = [u for u in units if (u['leg'], u['seq']) in later
                        and math.dist((float(t['x']), float(t['y']), float(t['z'])),
                                      (float(u['x']), float(u['y']), float(u['z']))) < 15.0]
                if any((u['leg'], u['seq']) != (lg, ps) for u in near):
                    errs.append(f'razorfen_kraul: leg 0 move seq {q} stands under 15 yd from a pack a later step owns '
                                f'(the walk would aggro an unpulled pack)')
        # The early detour round the lower floor and the east ramp is gone (its moves passed leg 1-3 packs), and the
        # plan's own staircase rows are back.
        if any(t['kind'] in ('move', 'move_direct') and 'pull group 10 approach' in str(t['comment']) for t in steps.values()):
            errs.append('razorfen_kraul: the early platform approach walk is still in the plan')
        for c in ('approach path', 'pull group 20 approach', 'pull group 23 approach'):
            if not any(t['leg'] == 0 and t['kind'] == 'move' and str(t['comment']) == c for t in steps.values()):
                errs.append(f"razorfen_kraul: leg 0 lost the plan's own walk row {c!r}")
        # The stray 4442 at 2036.8 1475.8 keeps its own pull step in leg 1: no walk passes it any more.
        stray = [(l, q) for (l, q), t in steps.items() if t['kind'] == 'pull' and str(t['entries']) == '4442'
                 and abs(float(t['x']) - 2036.76) < 0.1 and abs(float(t['y']) - 1475.77) < 0.1]
        if len(stray) != 1 or stray[0][0] != 1:
            errs.append(f'razorfen_kraul: the stray 4442 at 2036.8 1475.8 is not exactly one leg-1 pull row ({stray})')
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
        # Event replacements derive from immutable Forever exports, rather
        # than replaying the older Turtle route over their prerequisite order.
        import low_plan_events
        if os.path.basename(path[0]) == low_plan_events.OUTPUTS.get(plan):
            low_plan_events.generate(plan, out)
            with open(out, 'rb') as generated, open(path[0], 'rb') as shipped_file:
                if generated.read() != shipped_file.read():
                    problems.append(f'{plan}: low_plan_events.py output differs')
            continue
        run = subprocess.run([sys.executable, os.path.join(HERE, 'plan_rows_forever.py'), '--from-steps',
                              '--plan', plan, '--sql', os.path.join(REPO, source), '--source', src_text, '--out', out],
                             capture_output=True, text=True)
        if run.returncode:
            problems.append(f'{plan}: the exporter failed: {run.stderr.strip()[:300]}')
            continue
        if open(out, 'rb').read() != open(path[0], 'rb').read():
            problems.append(f'{plan}: {path[0]} is not the current output of plan_rows_forever.py --from-steps')
    return problems


def test_unfightable_boss(shipped_files, work):
    """A boss this world spawns unattackable (4542, the Cathedral's Fairbanks) leaves no boss step and no unit row:
    a synthetic plan on map 189 drops its 4542 step (with the step's `first` unit 4540) and renumbers the step after
    it, and the shipped Cathedral plan has no such step while its leg-1 event hold stays."""
    problems = []
    source = os.path.join(work, 'unfightable.sql')
    with open(source, 'w') as out:
        out.write("""INSERT INTO `ai_dungeon_plan` (`plan`, `map`, `cc_priority`, `cc_always`, `kill_first`, `source`, `comment`) VALUES
('unfightable_test', 189, '', '', '', 'test', '');
INSERT INTO `ai_dungeon_leg` (`plan`, `leg`, `name`, `comment`) VALUES
('unfightable_test', 0, 'boss_leg', ''),
('unfightable_test', 1, 'next_leg', '');
INSERT INTO `ai_dungeon_step` (`plan`, `leg`, `seq`, `kind`, `entry`, `x`, `y`, `z`, `radius`, `item`, `param`, `flags`, `timeout_s`, `entries`, `comment`) VALUES
('unfightable_test', 0, 0, 'pull', 0, 876.701, 1322.550, 18.089, 10.000, 0, 0, 0, 0, '4295', 'pull group 0'),
('unfightable_test', 0, 1, 'boss', 4542, 1158.860, 1354.270, 30.389, 0, 0, 0, 0, 0, '4540', 'boss'),
('unfightable_test', 0, 2, 'move', 0, 900.000, 1300.000, 18.000, 0, 0, 0, 0, 0, '', 'out'),
('unfightable_test', 1, 0, 'pull', 0, 889.970, 1376.130, 18.760, 11.900, 0, 0, 0, 0, '4295', 'pull group 0'),
('unfightable_test', 1, 1, 'boss', 3975, 1965.090, -431.607, 6.261, 0, 0, 0, 0, 0, '', 'boss');
""")
    out = os.path.join(work, 'unfightable_out.sql')
    run = subprocess.run([sys.executable, os.path.join(HERE, 'plan_rows_forever.py'), '--from-steps',
                          '--plan', 'unfightable_test', '--sql', source, '--source', 'test', '--out', out],
                         capture_output=True, text=True)
    if run.returncode:
        return [f'synthetic: the exporter failed: {run.stderr.strip()[:300]}']
    if 'dropped boss step leg 0 seq 1: boss 4542 cannot be fought' not in run.stderr:
        problems.append(f'synthetic: the drop is not logged: {run.stderr.strip()[:300]}')
    T = read_plan(out)
    steps = {(int(s['leg']), int(s['seq'])): s for s in T['ai_dungeon_step'][1]}
    units = T.get('ai_dungeon_step_unit', (None, []))[1]
    if any(s['kind'] == 'boss' and int(s['entry']) == 4542 for s in steps.values()):
        problems.append('synthetic: the 4542 boss step is still there')
    if any(int(u['entry']) in (4542, 4540) for u in units):
        problems.append('synthetic: a unit row of the dropped boss or its first unit stays')
    if (0, 1) not in steps or steps[(0, 1)]['kind'] != 'move' or (1, 0) not in steps:
        problems.append(f'synthetic: the steps after the drop are not renumbered: {sorted(steps)}')
    # A fightable boss keeps its step and its unit row: the rule is the entry, not the step kind.
    if (1, 1) not in steps or steps[(1, 1)]['kind'] != 'boss' or int(steps[(1, 1)]['entry']) != 3975:
        problems.append('synthetic: the fightable boss step went too')
    if not any(int(u['entry']) == 3975 and u['role'] == 'boss' for u in units):
        problems.append('synthetic: the fightable boss kept no unit row')

    path = shipped_files.get('scarlet_cathedral')
    if not path:
        return problems + ['scarlet_cathedral: no shipped file']
    S = read_plan(path[0])
    steps = {(int(s['leg']), int(s['seq'])): s for s in S['ai_dungeon_step'][1]}
    if any(s['kind'] == 'boss' and int(s['entry']) == 4542 for s in steps.values()):
        problems.append('scarlet_cathedral: the shipped plan still has the 4542 boss step')
    if any(int(u['entry']) == 4542 for u in S.get('ai_dungeon_step_unit', (None, []))[1]):
        problems.append('scarlet_cathedral: the shipped plan still has a 4542 unit row')
    hold = [s for s in steps.values() if int(s['leg']) == 1 and s['kind'] == 'hold']
    if not hold or hold[0]['entries'] != '3976,3977':
        problems.append('scarlet_cathedral: the leg-1 event hold changed')
    return problems


def test_blackfathom_entry_walk(shipped_files, work):
    """The BFD plan starts at the instance entrance and walks in.

    The exported plan opened on the pool's floor 203 yd from the entrance, so a start at the entrance was refused
    (AiPlayerbot.ReactDistance) and a live run had to be teleported onto the pool. The per-plan fix writes the world's
    mesh route (every hop a complete `path-check` on map 48) as leg-0 move rows, ending on the surface above the pool
    point; the plan's own move to the pool point then follows.
    """
    problems = []
    path = shipped_files.get('blackfathom_deeps')
    if not path:
        return ['blackfathom_deeps: no shipped file']
    new = read_plan(path[0])
    previous = os.path.join(ROOT, 'sql', 'world', '2026_11_23_11_tortoisebots_plan_blackfathom_deeps.sql')
    if not os.path.exists(previous):
        return ['blackfathom_deeps: the previous migration is gone (the fix needs it as its input)']
    old = read_plan(previous)
    steps = [dict(s) for s in old['ai_dungeon_step'][1]]
    units = [dict(u) for u in old.get('ai_dungeon_step_unit', (None, []))[1]]
    log = []
    P.fix_blackfathom_deeps(steps, units, log)
    if not any('26 entry walk moves' in l for l in log):
        problems.append(f'blackfathom_deeps: the fix did not run: {log}')
    key = lambda r: (int(r['leg']), int(r['seq']), r['kind'], int(r['entry']), round(float(r['x']), 3), round(float(r['y']), 3),
                     round(float(r['z']), 3), str(r['comment']))
    got = sorted(key(r) for r in steps)
    want = sorted(key(r) for r in new['ai_dungeon_step'][1])
    if got != want:
        problems.append('blackfathom_deeps: the shipped steps are not the fix applied to the previous migration')
    ukey = lambda r: (int(r['leg']), int(r['seq']), int(r['idx']), int(r['entry']), round(float(r['x']), 3),
                      round(float(r['y']), 3), round(float(r['z']), 3), r['role'])
    if sorted(ukey(u) for u in units) != sorted(ukey(u) for u in new.get('ai_dungeon_step_unit', (None, []))[1]):
        problems.append('blackfathom_deeps: the unit rows of the fix differ from the shipped ones')

    leg0 = sorted((s for s in new['ai_dungeon_step'][1] if int(s['leg']) == 0), key=lambda s: int(s['seq']))
    first = leg0[0]
    if not (first['kind'] == 'move' and abs(float(first['x']) + 150.234) < 0.01 and abs(float(first['y']) - 106.594) < 0.01):
        problems.append(f'blackfathom_deeps: leg 0 seq 0 is not the instance entrance: {first}')
    pool = next((i for i, s in enumerate(leg0) if s['kind'] == 'move' and abs(float(s['x']) + 323.85) < 0.01
                 and abs(float(s['y']) - 193.84) < 0.01 and abs(float(s['z']) + 64.68) < 0.01), None)
    if pool is None:
        return problems + ['blackfathom_deeps: the pool point move is gone']
    entry = leg0[:pool]
    walk = [s for s in entry if s['kind'] == 'move']
    if any(s['kind'] not in ('move', 'pull') for s in entry):
        problems.append('blackfathom_deeps: the entry walk carries a row that is neither a move nor a pack pull')
    if not (abs(float(entry[-1]['x']) - float(leg0[pool]['x'])) < 0.01 and abs(float(entry[-1]['y']) - float(leg0[pool]['y'])) < 0.01
            and abs(float(entry[-1]['z']) - float(leg0[pool]['z'])) > 5.0):
        problems.append('blackfathom_deeps: the entry walk does not end on the surface above the pool point')
    hops = [math.dist((float(a['x']), float(a['y']), float(a['z'])), (float(b['x']), float(b['y']), float(b['z'])))
            for a, b in zip(walk, walk[1:])]
    if not hops or max(hops) > 32.0:
        problems.append(f'blackfathom_deeps: an entry hop is {max(hops or [0.0]):.1f} yd (the mesh route is at most 31)')

    # Every pack that stands within the check's near radius (15 yd) of a walk point is pulled on the way in: its own
    # pull row (same stand, radius and entries) sits before the nearest walk point, its unit rows are on that row, and
    # the leg it came from keeps its row without unit rows (it finds them gone). The packs come from the fix's own
    # input (the previous migration, which still has every unit row), so the rule is checked against the data it read.
    shipped_steps = new['ai_dungeon_step'][1]
    shipped_units = new.get('ai_dungeon_step_unit', (None, []))[1]
    by_step = {}
    for u in shipped_units:
        by_step.setdefault((int(u['leg']), int(u['seq'])), []).append(u)
    old_units = {}
    for u in old.get('ai_dungeon_step_unit', (None, []))[1]:
        old_units.setdefault((int(u['leg']), int(u['seq'])), []).append(u)
    walk_pts = [(float(s['x']), float(s['y']), float(s['z'])) for s in walk]
    entry_pulls = [s for s in entry if s['kind'] == 'pull']
    expected = 0
    for s in old['ai_dungeon_step'][1]:
        leg, seq = int(s['leg']), int(s['seq'])
        if s['kind'] != 'pull' or leg == 0 or (leg, seq) not in old_units:
            continue
        us = old_units[(leg, seq)]
        near = min(math.dist((float(u['x']), float(u['y']), float(u['z'])), p) for u in us for p in walk_pts)
        if near > 15.0:
            continue
        expected += 1
        row = next((p for p in entry_pulls if str(p['comment']) == f"cleared on the way in: leg {leg} {s['comment']}"), None)
        if row is None:
            problems.append(f"blackfathom_deeps: the pack of leg {leg} {s['comment']} ({s['entries']}, {near:.1f} yd off "
                            f"the walk) is not pulled on the way in")
            continue
        if (round(float(row['x']), 3), round(float(row['y']), 3), round(float(row['z']), 3),
                float(row['radius']), str(row['entries'])) != (round(float(s['x']), 3), round(float(s['y']), 3),
                                                               round(float(s['z']), 3), float(s['radius']), str(s['entries'])):
            problems.append(f"blackfathom_deeps: the entry-walk pull of leg {leg} {s['comment']} is not the pack's own row")
        moved = by_step.get((0, int(row['seq'])), [])
        if sorted((int(u['entry']), round(float(u['x']), 3), round(float(u['y']), 3)) for u in moved) != \
                sorted((int(u['entry']), round(float(u['x']), 3), round(float(u['y']), 3)) for u in us):
            problems.append(f"blackfathom_deeps: the unit rows of leg {leg} {s['comment']} did not move with its entry-walk pull")
        if by_step.get((leg, seq)):
            problems.append(f"blackfathom_deeps: leg {leg} {s['comment']} kept its unit rows")
    if expected != len(entry_pulls):
        problems.append(f'blackfathom_deeps: {len(entry_pulls)} entry-walk pulls for {expected} packs near the walk')

    # The fix is idempotent: a plan that already carries the walk is left alone.
    steps2 = [dict(s) for s in new['ai_dungeon_step'][1]]
    units2 = [dict(u) for u in new.get('ai_dungeon_step_unit', (None, []))[1]]
    before_steps, before_units = sorted(key(r) for r in steps2), sorted(ukey(u) for u in units2)
    log2 = []
    P.fix_blackfathom_deeps(steps2, units2, log2)
    if sorted(key(r) for r in steps2) != before_steps or sorted(ukey(u) for u in units2) != before_units:
        problems.append('blackfathom_deeps: the fix runs twice and duplicates the walk')
    if not any('already in the plan' in l for l in log2):
        problems.append(f'blackfathom_deeps: the second run is silent: {log2}')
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
            table = P.parse_sql(text)
            if 'ai_dungeon_plan' not in table:
                continue    # a later fix of single legs (TBF #928) is no plan insert
            inserting = path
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
        if path <= applied:
            continue
        later = open(path, encoding='utf-8').read()
        if not re.search(r"INSERT INTO `ai_dungeon_step`.*?\('zulfarrak',", later, re.S):
            continue
        if any(s['plan'] == 'zulfarrak' and (int(s['leg']), int(s['seq'])) == (leg, seq)
               for s in P.parse_sql(later).get('ai_dungeon_step', (None, []))[1]):
            return f'{os.path.basename(path)} re-inserts the zulfarrak steps after the trigger update'
    return ''


MARAUDON_SLUDGE_FIX = '2026_12_06_02_tortoisebots_plan_maraudon_orange_sludge_fix.sql'
MARAUDON_PLAN = '2026_12_03_98_tortoisebots_plan_maraudon_orange.sql'


# The pool between the west bypass and group 12 (live run 3 of PR #935, 2026-12-07): the lead's liquid scans found a floor 3.3-3.8
# yd under the water level -50.2 over x 902-923, y -288 to -316 (killed a priest at 917.3 -308.4 -52.6) and refused the move
# "crosses or ends in liquid". POOL_POINT is where the priest died; no leg-0 move between the last bypass point before the pool
# and pull group 12 stands within POOL_RADIUS of it (11 yd: the deep floor of the pool's south lobe reaches 8-10 yd from it, its
# northern lobe 21 yd; the rim cells below cover what the point does not), and none within RIM_CLEAR of a wet floor cell that
# the scans of that run reported at the rim (x, y, floor z; all under the water level -50.2). A straight hop may touch a rim cell
# no deeper than POOL_WADE_MAX (the south tip at 908.9 -319.1 is 0.2 yd deep) but never pass within a yard of a deeper one.
POOL_POINT = (917.3, -308.4)
POOL_RADIUS = 11.0
POOL_RIM_CLEAR = 3.5
POOL_WATER_LEVEL = -50.2
POOL_WADE_MAX = 1.5  # a hop through water this shallow is waded by the run (live run 3 waded 1.5 yd); deeper is refused
POOL_RIM_WET = [(906.5, -300.6, -53.6), (905.5, -300.9, -53.5), (907.1, -298.8, -52.3), (906.9, -298.7, -51.6),
                (902.9, -302.7, -50.8), (902.3, -303.5, -50.7), (902.9, -313.1, -52.1), (902.5, -309.9, -53.7),
                (901.7, -308.7, -53.4), (901.4, -308.0, -53.1), (905.9, -316.1, -51.5), (907.4, -317.0, -51.6),
                (908.9, -319.1, -50.4), (910.4, -317.0, -51.7), (911.9, -316.1, -51.7), (915.3, -314.3, -53.5)]


# Three Constrictor Vines 12220 (rooted) in no pull row of the plan, 7.5-8.3 yd from the west bypass point 895.5 -277.3: live run 3
# (PR #935) walked onto them and fought them mid-move with the Celebrian Dryad 11793 whose lap passes them. They get a pull of their
# own after the bypass point 918 -256, before the walk goes on past them.
WEST_VINES_COMMENT = 'pull vines west'
WEST_VINES = [(887.305, -278.695, -45.845), (889.728, -282.184, -45.845), (888.269, -275.058, -45.714)]
WEST_VINES_WAKE = 22.0  # 20 yd plus the levels a level-48 creature stands above a level-46 party
# The Celebrian Dryad 11793 that joined the west vines fight in live run 5 (2 x 11793 + 2 x 12220): group 13's patroller (spawn guid
# 20054129, path 800541290, lap through 894.6 -281.2 and 893.1 -281.4, 5-7 yd from the vines). It is a 'patrol' unit row of the vines
# step, not of group 13's.
WEST_DRYAD = (906.332, -335.134, -49.578)
WEST_DRYAD_PATH = '800541290'
WEST_DRYAD_REACH = 8.0  # the lap's waypoints pass this close to a vine
# Group 14 (three 12220 vines, 16-21.5 yd from the group 12 stand) and group 12 (23.2 yd from the nearest vine): live run 5 pulled
# group 12 from the stand 913.1 -319.8 and group 14 woke with it (nearest member 10.6 yd from the vines). No stand keeps group
# 12's pull clear of them, so group 14 is pulled first, from the same stand, and the stand is repeated before group 12.
GROUP12_STAND = (913.1, -319.8, -48.3)
# Live run 6 (PR #935 at 86e02e356): group 14 pulled from that stand, 15.5 yd from group 12, and a 12219 of group 12 joined the fight.
# Group 14 is pulled from the dry bypass point of the step before it instead (the navmesh floor there is -48.93, 24.7 yd from group 12,
# 25.0 / 25.3 / 20.9 yd from the vines; every hop to and from it is a complete map 349 navmesh walk with no water polygon).
GROUP14_STAND = (902.9, -319.1, -49.3)
GROUP14_STAND_CLEAR_YD = 22.0   # 20 yd plus the levels a level-48 creature stands above a level-46 party: group 12 must not wake
GROUP14_STAND_REACH_YD = 30.0   # a vine stays within the healer gate's 30 yd (kPullHealerMaxYd) of the stand
# The Celebrian Dryads 11793 of group 13 are one formation (creature_formations: leader 20054129 = the patroller, member 20054128 =
# the idle dryad at 1.955 yd, angle 90, group AI 515, read on the test server's world DB): the idle one walks with the patroller,
# so both join the west vines fight (live runs 5 and 6: 2 x 11793 + 2 x 12220).
WEST_DRYAD_FOLLOWER = (904.478, -335.754, -49.76)
WEST_DRYAD_SPAWN_YD = 60.0  # every 11793 spawn this close to the west vines pull centre must be owned by a unit row


def _maraudon_west_vines_errors(new_steps, by_new, skip_pos):
    """The west vines pull: one row, entries 12220, its radius holds the three vines and no other step's unit, every leg-0 move
    before it is WEST_VINES_WAKE yd or more from each vine (they wake for the pull, not on the walk), it comes right after a move,
    and it is 25 yd or more from every skipped sludge."""
    errors = []
    found = [q for q, s in new_steps.items() if s['kind'] == 'pull' and str(s['comment']) == WEST_VINES_COMMENT]
    if len(found) != 1:
        return [f'{len(found)} west vines pull rows, not one']
    q = found[0]
    s = new_steps[q]
    p = (float(s['x']), float(s['y']), float(s['z']))
    if str(s['entries']) != '12220' or int(s['flags']) != 0:
        errors.append(f'the west vines pull has entries {s["entries"]} flags {s["flags"]} (want 12220, 0)')
    for v in WEST_VINES:
        if math.dist(p, v) > float(s['radius']):
            errors.append(f'the west vine at {v} is outside the pull radius')
    for other, us in by_new.items():
        if other != q:
            for u in us:
                if math.dist(p, (float(u['x']), float(u['y']), float(u['z']))) <= float(s['radius']):
                    errors.append(f'a unit of seq {other} stands inside the west vines pull radius')
    if new_steps.get(q - 1, {}).get('kind') != 'move':
        errors.append('the west vines pull does not follow a move')
    for k in range(q):
        m = new_steps[k]
        if m['kind'] in ('move', 'move_direct', 'move_hop_exact'):
            near = min(math.dist((float(m['x']), float(m['y']), float(m['z'])), v) for v in WEST_VINES)
            if near < WEST_VINES_WAKE:
                errors.append(f'leg 0 seq {k} ({m["comment"]}) before the west vines pull is {near:.1f} yd from a vine')
    if min(math.dist(p, sp) for sp in skip_pos) < 25.0:
        errors.append('the west vines pull is within 25 yd of a skipped sludge')
    return errors


def _maraudon_group14_errors(new_steps, by_new):
    """Group 14 (three 12220 vines) is pulled before group 12, each from a 'pull stand' at GROUP12_STAND, with the stand row
    right before each pull; group 13 is pulled after group 12 and no longer names the dryad patroller; the dryad's lap passes
    WEST_DRYAD_REACH yd or less from a west vine (the data the patrol row stands on)."""
    errors = []
    q = {}
    pos3 = lambda r: (float(r['x']), float(r['y']), float(r['z']))
    for name in ('pull group 14', 'pull group 12', 'pull group 13', WEST_VINES_COMMENT):
        found = [k for k, s in new_steps.items() if str(s['comment']) == name]
        if len(found) != 1:
            return [f'{len(found)} rows named {name}, not one']
        q[name] = found[0]
    if not q[WEST_VINES_COMMENT] < q['pull group 14'] < q['pull group 12'] < q['pull group 13']:
        errors.append('the pulls are not in the order west vines, group 14, group 12, group 13 (group 12\'s pull must not '
                      'wake group 14: live run 5)')
    for name, want in (('pull group 14', GROUP14_STAND), ('pull group 12', GROUP12_STAND)):
        stand = new_steps.get(q[name] - 1, {})
        if stand.get('kind') != 'move' or str(stand.get('comment')) != 'pull stand' or math.dist(pos3(stand), want) > 0.05:
            errors.append(f'{name} has no pull stand at {want[:2]} right before it')
    if q['pull group 12'] != q['pull group 14'] + 2:
        errors.append('the stand is not repeated between pull group 14 and pull group 12')
    # Group 14's stand keeps group 12 asleep (live run 6: from 913.1 -319.8, 15.5 yd away, a 12219 joined), stays in reach of the
    # vines, is dry (above the pool's water level, clear of every wet rim cell) and so is the straight walk to the vines' pack.
    stand14 = new_steps.get(q['pull group 14'] - 1, {})
    if stand14:
        g12 = [pos3(u) for u in by_new.get(q['pull group 12'], [])]
        g14 = [pos3(u) for u in by_new.get(q['pull group 14'], []) if u['role'] == 'pack']
        s14 = pos3(stand14)
        if not g12 or len(g14) != 3:
            errors.append('pull group 12 has no unit rows or pull group 14 is not three vines')
        else:
            near12 = min(math.dist(s14, p) for p in g12)
            if near12 < GROUP14_STAND_CLEAR_YD:
                errors.append(f'the pull stand before pull group 14 is {near12:.1f} yd from a group 12 unit '
                              f'(want {GROUP14_STAND_CLEAR_YD:.0f} or more: live run 6, a 12219 joined from 15.5 yd)')
            vine = min(math.dist(s14, p) for p in g14)
            if vine > GROUP14_STAND_REACH_YD:
                errors.append(f'the pull stand before pull group 14 is {vine:.1f} yd from the nearest vine '
                              f'(want {GROUP14_STAND_REACH_YD:.0f} or less)')
            # The walk to the vine nearest the stand (the first target of a pull from there; the eastern vine 921.98 -335.18 is itself
            # 23.2 yd from group 12, so a melee fight on its north side is inside the ring from any stand: live run 7 decides).
            target = min(g14, key=lambda p: math.dist(s14, p))
            walk = min(math.dist(tuple(s14[k] + (target[k] - s14[k]) * i / 100 for k in range(3)), p)
                       for i in range(101) for p in g12)
            if walk < GROUP14_STAND_CLEAR_YD:
                errors.append(f'the straight walk from the stand to the nearest vine passes {walk:.1f} yd from a group 12 unit '
                              f'(want {GROUP14_STAND_CLEAR_YD:.0f} or more)')
        if s14[2] <= POOL_WATER_LEVEL:
            errors.append(f'the pull stand before pull group 14 is at z {s14[2]}, not above the water level {POOL_WATER_LEVEL}')
        for wx, wy, _ in POOL_RIM_WET:
            if math.dist(s14[:2], (wx, wy)) < POOL_RIM_CLEAR:
                errors.append(f'the pull stand before pull group 14 is {math.dist(s14[:2], (wx, wy)):.1f} yd from a wet cell {wx} {wy}')
    # Every 11793 spawn within WEST_DRYAD_SPAWN_YD of the west vines pull is owned: the patroller (a patrol row of that step) and
    # its formation follower (group 13's pack row), so neither is a surprise add at step 16.
    spawns, _ = P.read_spawns(349)
    vines = new_steps[q[WEST_VINES_COMMENT]]
    owned = {}
    for k, us in by_new.items():
        for u in us:
            owned.setdefault((round(float(u['x']), 3), round(float(u['y']), 3)), set()).add(k)
    for sp in spawns:
        if int(sp['entry']) == 11793 and math.dist((float(sp['x']), float(sp['y']), float(sp['z'])), pos3(vines)) <= WEST_DRYAD_SPAWN_YD:
            seqs = owned.get((round(float(sp['x']), 3), round(float(sp['y']), 3)), set())
            want = q[WEST_VINES_COMMENT] if abs(float(sp['x']) - WEST_DRYAD[0]) < 0.01 else q['pull group 13']
            if want not in seqs:
                errors.append(f'the 11793 spawn {sp["guid"]} at {sp["x"]} {sp["y"]} is not a unit row of seq {want}')
    follower = [sp for sp in spawns if int(sp['entry']) == 11793 and
                abs(float(sp['x']) - WEST_DRYAD_FOLLOWER[0]) < 0.01 and abs(float(sp['y']) - WEST_DRYAD_FOLLOWER[1]) < 0.01]
    if len(follower) != 1 or math.dist(WEST_DRYAD[:2], WEST_DRYAD_FOLLOWER[:2]) > 2.5:
        errors.append('the patroller\'s formation follower is no longer a spawn within 2.5 yd of it')
    if sorted(int(u['entry']) for u in by_new.get(q['pull group 13'], [])) != [11793]:
        errors.append('pull group 13 is not the one idle dryad (the patroller is a west vines unit row)')
    path = os.path.join(ROOT, 'data', 'plans', 'paths-map349.tsv')
    nodes = [(float(c[2]), float(c[3])) for c in (ln.split('\t') for ln in open(path, encoding='utf-8') if not ln.startswith('#'))
             if len(c) >= 5 and c[0] == WEST_DRYAD_PATH]
    if not nodes or min(math.dist(n, v[:2]) for n in nodes for v in WEST_VINES) > WEST_DRYAD_REACH:
        errors.append(f'path {WEST_DRYAD_PATH} no longer passes within {WEST_DRYAD_REACH} yd of a west vine')
    return errors


def _maraudon_pool_errors(new_steps, group11_seq):
    """No move from the first bypass point after group 11 to pull group 12 ends in or crosses the pool: each is POOL_RADIUS yd
    or more from POOL_POINT and POOL_RIM_CLEAR or more from every probed wet rim cell, and no hop between them passes closer
    (sampled every yd)."""
    errors = []
    pull12 = [q for q, s in new_steps.items() if str(s['comment']) == 'pull group 12']
    if len(pull12) != 1:
        return ['no single pull group 12 row for the pool check']
    pts = [(q, (float(new_steps[q]['x']), float(new_steps[q]['y']))) for q in range(group11_seq + 1, pull12[0])
           if new_steps[q]['kind'] == 'move']
    pts = [(q, p) for q, p in pts if q >= 15]
    if not any(q >= 17 for q, _ in pts):
        errors.append('no move between the bypass and pull group 12 for the pool check')
    prev = None
    for q, p in pts:
        near = math.dist(p, POOL_POINT)
        if near < POOL_RADIUS:
            errors.append(f'leg 0 seq {q} is {near:.1f} yd from the pool point {POOL_POINT} (want {POOL_RADIUS} or more)')
        for wx, wy, _ in POOL_RIM_WET:
            if math.dist(p, (wx, wy)) < POOL_RIM_CLEAR:
                errors.append(f'leg 0 seq {q} is {math.dist(p, (wx, wy)):.1f} yd from a wet pool cell at {wx} {wy}')
        if prev is not None:
            n = max(1, math.ceil(math.dist(prev, p)))
            for i in range(n + 1):
                s = tuple(prev[k] + (p[k] - prev[k]) * i / n for k in range(2))
                if math.dist(s, POOL_POINT) < POOL_RADIUS - 6.0 or \
                        any(math.dist(s, (wx, wy)) < 1.0 for wx, wy, wz in POOL_RIM_WET if POOL_WATER_LEVEL - wz > POOL_WADE_MAX):
                    errors.append(f'the hop into leg 0 seq {q} passes through the pool at {s[0]:.1f} {s[1]:.1f}')
                    break
        prev = p
    return errors


def test_maraudon_orange_sludge_fix():
    """Issue #929: the Creeping Sludge 12222 packs of Maraudon (orange) leg 0.

    The 2026-12-06 level-46 runs wiped at pull groups 6 and 7 (group 7's five sludges wake group 8's two 16-18 yd away, inside
    the 20 yd call-for-help ring: seven elites in one fight, from any stand; groups 9 and 10 stand 19.5 yd apart and wake as
    one more pack of seven). The rows-only migration replaces leg 0's rows: pull groups 6 and 11 each get a stand move right
    before them, 19-25 yd from their nearest sludge and over 30 yd from every unit still alive, and pull groups 7, 8, 9 and 10
    are NOT fought: their pull, stand and unit rows are gone (106 - 14 = 92 unit rows) and the walk goes round them on four
    seven bypass moves (the first three stay 25 yd or more from each of their fourteen sludges, the navmesh's one neck is 23 yd from
    group 10 and no path keeps 25 there: the migration's header says so; the last four go round the pool on the way to group 12, see
    POOL_POINT) and a dry pull stand before group 12; every kept row of every leg is 25 yd or more from them in 3D;
    each pull's radius holds its own units and no other step's; the unit rows are the old ones; no leg-0 move-to-move hop is
    over 60 yd; the plan row (kill_first) stays; the migration replays twice over the old rows with the same result.
    Live run 3 walked onto three Constrictor Vines 12220 that no pull row named, 7.5 yd from the west bypass point 895.5 -277.3:
    they are a pull of their own (WEST_VINES) after the second bypass point, 22 yd or more from every move before it, and the
    dryad patroller that joined them is a 'patrol' unit row of that step (WEST_DRYAD), no longer group 13's.
    Live run 5 woke group 14 (three 12220 vines 16-21.5 yd from the group 12 stand) with the group 12 pull: group 14 is now pulled
    first from the same stand, the stand is repeated before group 12 (_maraudon_group14_errors)."""
    import sqlite3
    path = os.path.join(ROOT, 'sql', 'world', MARAUDON_SLUDGE_FIX)
    old_path = os.path.join(ROOT, 'sql', 'world', MARAUDON_PLAN)
    if not os.path.exists(path):
        return [f'{MARAUDON_SLUDGE_FIX} is gone']
    errors = []
    text = open(path, encoding='utf-8').read()
    code = re.sub(r'^--.*$', '', text, flags=re.M)
    T = read_plan(path)
    O = read_plan(old_path)
    if 'ai_dungeon_plan' in T or re.search(r"(UPDATE|INSERT INTO|DELETE FROM) `ai_dungeon_(plan|leg|boss|leg_need)`", code):
        errors.append('the migration touches the plan, leg, leg_need or boss rows (rows of leg 0 only)')
    if set(re.findall(r"`plan` = '(\w+)'", code)) != {'maraudon_orange'} or \
            set(re.findall(r"^\('(\w+)', \d+, \d+,", code, re.M)) != {'maraudon_orange'}:
        errors.append('the migration names another plan than maraudon_orange')
    if "'12217,12219,12222'" not in open(old_path, encoding='utf-8').read():
        errors.append('the plan row no longer lists 12222 in kill_first (the migration leaves it)')
    new_steps = {int(s['seq']): s for s in T['ai_dungeon_step'][1]}
    new_units = T['ai_dungeon_step_unit'][1]
    if any(int(s['leg']) != 0 for s in T['ai_dungeon_step'][1]) or any(int(u['leg']) != 0 for u in new_units):
        errors.append('a migration row is not leg 0')
    if sorted(new_steps) != list(range(len(new_steps))):
        errors.append(f'leg 0 seqs are not 0..{len(new_steps) - 1}')
    pulls = sum(1 for s in new_steps.values() if s['kind'] == 'pull')
    head = re.search(r'^-- maraudon_orange leg 0: (\d+) steps, (\d+) pull groups, (\d+) unit rows$', text, re.M)
    if not head or tuple(int(g) for g in head.groups()) != (len(new_steps), pulls, len(new_units)):
        errors.append(f'header {head.groups() if head else None}, rows {(len(new_steps), pulls, len(new_units))}')

    def pos(r):
        return (float(r['x']), float(r['y']), float(r['z']))

    # The old leg 0, to compare the unit rows and the kept steps.
    old_steps = {int(s['seq']): s for s in O['ai_dungeon_step'][1] if int(s['leg']) == 0}
    old_units = [u for u in O['ai_dungeon_step_unit'][1] if int(u['leg']) == 0]
    def unit_key(u):
        return (int(u['entry']), round(float(u['x']), 3), round(float(u['y']), 3), round(float(u['z']), 3), u['role'])

    # Pull groups 7, 8, 9 and 10 are skipped: their fourteen sludges stay asleep, their rows are gone.
    skip_comments = ('pull group 7', 'pull group 8', 'pull group 9', 'pull group 10')
    skipped = [u for u in old_units if str(old_steps[int(u['seq'])]['comment']) in skip_comments]
    if len(old_units) != 106 or len(skipped) != 14 or len(new_units) != 95:
        errors.append(f'{len(new_units)} unit rows (want 95 = {len(old_units)} - {len(skipped)} + 3 west vines, the plan had 106 '
                      'and 14 skipped)')
    skip_pos = [pos(u) for u in skipped]
    if any(str(s['comment']) in skip_comments for s in new_steps.values()):
        errors.append('a skipped pull group (7, 8, 9, 10) still has a pull row')
    if {unit_key(u) for u in skipped} & {unit_key(u) for u in new_units}:
        errors.append('a skipped sludge still has a unit row')

    old_by_comment = {}
    for u in old_units:
        old_by_comment.setdefault(str(old_steps[int(u['seq'])]['comment']), []).append(unit_key(u))
    # The dryad patroller leaves group 13's row for the west vines step (it is the same creature, role 'pack' there).
    dryad_key = (11793,) + tuple(round(c, 3) for c in WEST_DRYAD) + ('pack',)
    if dryad_key not in old_by_comment.get('pull group 13', []):
        errors.append('the old group 13 row no longer names the dryad patroller (the test expects to move it)')
    else:
        old_by_comment['pull group 13'].remove(dryad_key)
    by_new = {}
    for u in new_units:
        by_new.setdefault(int(u['seq']), []).append(u)
    for q, s in new_steps.items():
        if s['kind'] in ('pull', 'boss') and not by_new.get(q):
            errors.append(f'leg 0 seq {q} is a {s["kind"]} without unit rows')
    for q, us in by_new.items():
        if q not in new_steps:
            errors.append(f'unit rows on a leg 0 seq {q} with no step')
        elif new_steps[q]['kind'] == 'pull' and str(new_steps[q]['comment']) == WEST_VINES_COMMENT:
            want = [(12220, x, y, z, 'pack') for x, y, z in WEST_VINES] + [(11793,) + WEST_DRYAD + ('patrol',)]
            if sorted(unit_key(u) for u in us) != sorted(want):
                errors.append(f'leg 0 seq {q} ({WEST_VINES_COMMENT}): the units are not the three west vines and the dryad patrol')
        elif new_steps[q]['kind'] == 'pull':
            if sorted(unit_key(u) for u in us) != sorted(old_by_comment.get(str(new_steps[q]['comment']), [])):
                errors.append(f'leg 0 seq {q} ({new_steps[q]["comment"]}): the units are not the plan\'s')
    row = lambda s: (s['kind'], str(s['comment']), str(s['entry']), str(s['entries']), round(float(s['radius']), 3),
                     pos(s), int(s['flags']), int(s['item']))
    if sorted(row(s) for s in new_steps.values() if s['kind'] != 'move' and str(s['comment']) != WEST_VINES_COMMENT) != \
            sorted(row(s) for s in old_steps.values() if s['kind'] != 'move' and str(s['comment']) not in skip_comments):
        errors.append('a pull or boss row of leg 0 changed (the rows keep their radius, entries and point; groups 7-10 are gone)')
    added = [s for s in new_steps.values() if s['kind'] == 'move' and
             not any(row(s) == row(o) for o in old_steps.values())]
    # The old leg 0 less the four skipped pull rows, plus fifteen new moves: three stands (groups 6, 11 and 12), seven bypass moves
    # and five route points (the entrance split and the way to the stands).
    # And one new pull: the west vines.
    # And one more stand: the group 12 stand is repeated after the group 14 pull.
    if len(new_steps) != len(old_steps) - len(skip_comments) + 17 or len(added) != 16:
        errors.append(f'{len(new_steps)} steps from {len(old_steps)} less {len(skip_comments)} skipped pulls, {len(added)} of the new rows '
                      'are new moves (want 16 added and the west vines pull, 50 steps)')
    errors.extend(_maraudon_group14_errors(new_steps, by_new))
    errors.extend(_maraudon_west_vines_errors(new_steps, by_new, skip_pos))

    # Hops: no move-to-move hop of leg 0 over 60 yd (the loader's warning); the old plan had one, seq 0 to 6.
    prev = None
    prev_q = None
    for q in sorted(new_steps):
        s = new_steps[q]
        if s['kind'] in ('move', 'move_direct', 'move_hop_exact'):
            if prev is not None and math.dist(pos(prev), pos(s)) > 60.0:
                errors.append(f'move seq {q} is {math.dist(pos(prev), pos(s)):.1f} yd from the move before it')
            # Every hop, not only its end points: the segment, sampled every 1 yd, stays 23.0 yd or more from each skipped
            # sludge. The navmesh's one neck, (931,-262) to (918,-256), is named in the message if it fails.
            if prev is not None:
                a, b = pos(prev), pos(s)
                steps_n = max(1, math.ceil(math.dist(a, b)))
                hop_min = min(math.dist(tuple(a[k] + (b[k] - a[k]) * i / steps_n for k in range(3)), p)
                              for i in range(steps_n + 1) for p in skip_pos)
                if hop_min < 23.0:
                    neck = ' (this is the one neck hop (931,-262) -> (918,-256))' \
                        if (round(a[0]), round(a[1]), round(b[0]), round(b[1])) == (931, -262, 918, -256) else ''
                    errors.append(f'hop seq {prev_q} -> {q} ({prev["comment"]} -> {s["comment"]}) passes {hop_min:.1f} yd '
                                  f'from a skipped sludge (want 23.0 or more){neck}')
            prev = s
            prev_q = q

    # The sludge pulls kept (groups 6 and 11): a stand right before, 19-25 yd from the nearest own sludge, over 30 yd from every
    # live unit (the later packs, the skipped sludges and every other leg's).
    spawns, _ = P.read_spawns(349)
    other_legs_units = [pos(u) for u in O['ai_dungeon_step_unit'][1] if int(u['leg']) != 0]
    order = ['pull group 6', 'pull group 11']
    keys = []
    for comment in order:
        found = [q for q, s in new_steps.items() if s['kind'] == 'pull' and str(s['comment']) == comment]
        if len(found) != 1:
            errors.append(f'{comment}: {len(found)} rows, not one')
            continue
        keys.append(found[0])
    if len(keys) != 2 or keys != sorted(keys):
        errors.append('the sludge pulls are not in the order groups 6, 11')
        keys = []
    for q in keys:
        pull = new_steps[q]
        own = by_new[q]
        if any(str(u['entry']) != '12222' for u in own):
            errors.append(f'{pull["comment"]}: a unit is not a Creeping Sludge 12222')
        for u in own:
            if math.dist(pos(pull), pos(u)) > float(pull['radius']):
                errors.append(f'{pull["comment"]}: unit {u["entry"]} is outside the pull radius')
        for other, us in by_new.items():
            if other != q:
                for u in us:
                    if math.dist(pos(pull), pos(u)) <= float(pull['radius']):
                        errors.append(f'{pull["comment"]}: a unit of seq {other} stands inside its radius')
        stand = new_steps.get(q - 1)
        if stand is None or stand['kind'] != 'move' or str(stand['comment']) != 'pull stand':
            errors.append(f'{pull["comment"]} has no pull stand right before it')
            continue
        nearest = min(math.dist(pos(stand), pos(u)) for u in own)
        if not 19.0 <= nearest <= 25.0:
            errors.append(f'{pull["comment"]}: the stand is {nearest:.1f} yd from its nearest sludge (want 19-25)')
        later = [pos(u) for k, us in by_new.items() if k > q for u in us] + skip_pos + other_legs_units
        live = min(math.dist(pos(stand), p) for p in later)
        if live <= 30.0:
            errors.append(f'{pull["comment"]}: the stand is {live:.1f} yd from the next live pack')
    if keys and keys[1] != keys[0] + 2:
        errors.append('pull group 11 does not follow pull group 6')
    # The skipped sludges stay asleep: the bypass moves right after pull group 11 (up to the next pull) are 25 yd or more from
    # every one of them in 3D, so is every other kept row of this leg and of every other leg, and no kept pull's radius reaches one.
    if keys:
        bypass = []
        for q in range(keys[1] + 1, len(new_steps)):
            if new_steps[q]['kind'] == 'pull' and str(new_steps[q]['comment']) == WEST_VINES_COMMENT and len(bypass) == 2:
                continue  # the west vines are pulled between the second and the third bypass point
            if new_steps[q]['kind'] != 'move' or str(new_steps[q]['comment']) != 'bypass path':
                break
            bypass.append(q)
        after = new_steps.get(keys[1] + 2 + len(bypass), {}).get('comment')
        pull14 = new_steps.get(keys[1] + 3 + len(bypass), {}).get('comment')
        if len(bypass) != 7 or after != 'pull stand' or pull14 != 'pull group 14':
            errors.append(f'{len(bypass)} bypass moves after pull group 11, then {after}, then {pull14} '
                          '(want seven with the west vines pull after the second, a pull stand, then pull group 14)')
        for q in bypass:
            near = min(math.dist(pos(new_steps[q]), p) for p in skip_pos)
            if near < 25.0:
                errors.append(f'bypass move seq {q} is {near:.1f} yd from a skipped sludge (want 25 or more)')
        errors.extend(_maraudon_pool_errors(new_steps, keys[1]))
    for q, s in new_steps.items():
        near = min(math.dist(pos(s), p) for p in skip_pos)
        if near < 25.0:
            errors.append(f'leg 0 seq {q} ({s["comment"]}) is {near:.1f} yd from a skipped sludge')
        if s['kind'] == 'pull' and near <= float(s['radius']):
            errors.append(f'leg 0 seq {q} ({s["comment"]}) pulls a skipped sludge')
    for s in O['ai_dungeon_step'][1]:
        if int(s['leg']) != 0 and min(math.dist(pos(s), p) for p in skip_pos) < 25.0:
            errors.append(f'leg {s["leg"]} seq {s["seq"]} is within 25 yd of a skipped sludge')
    for p in skip_pos:
        if not any(math.dist(p, (float(sp['x']), float(sp['y']), float(sp['z']))) < 0.01 for sp in spawns):
            errors.append(f'a skipped sludge at {p} is not a spawn of map 349')
    # Every spawn the units name is a real spawn of map 349.
    spawn_keys = {(int(sp['entry']), round(float(sp['x']), 3), round(float(sp['y']), 3), round(float(sp['z']), 3))
                  for sp in spawns}
    for u in new_units:
        if unit_key(u)[:4] not in spawn_keys and u['role'] != 'patrol':
            errors.append(f'unit {u["entry"]} at {unit_key(u)[1:4]} is not a spawn')

    # Replay: the old plan's rows, then the migration twice. Leg 0 changes, every other row stays.
    with sqlite3.connect(':memory:') as db:
        db.executescript('CREATE TABLE ai_dungeon_step (plan TEXT, leg INTEGER, seq INTEGER, kind TEXT, entry INTEGER,'
                         ' x REAL, y REAL, z REAL, radius REAL, item INTEGER, param INTEGER, flags INTEGER,'
                         ' timeout_s INTEGER, entries TEXT, comment TEXT);'
                         'CREATE TABLE ai_dungeon_step_unit (plan TEXT, leg INTEGER, seq INTEGER, idx INTEGER,'
                         ' entry INTEGER, x REAL, y REAL, z REAL, role TEXT, comment TEXT);')
        scols = ['plan', 'leg', 'seq', 'kind', 'entry', 'x', 'y', 'z', 'radius', 'item', 'param', 'flags', 'timeout_s',
                 'entries', 'comment']
        ucols = ['plan', 'leg', 'seq', 'idx', 'entry', 'x', 'y', 'z', 'role', 'comment']
        for s in O['ai_dungeon_step'][1]:
            db.execute('INSERT INTO ai_dungeon_step VALUES (%s)' % ','.join('?' * len(scols)), [s[c] for c in scols])
        for u in O['ai_dungeon_step_unit'][1]:
            db.execute('INSERT INTO ai_dungeon_step_unit VALUES (%s)' % ','.join('?' * len(ucols)), [u[c] for c in ucols])
        db.execute("INSERT INTO ai_dungeon_step VALUES ('other_plan', 0, 0, 'move', 0, 1, 2, 3, 0, 0, 0, 0, 0, '', 'x')")
        db.execute("INSERT INTO ai_dungeon_step_unit VALUES ('other_plan', 0, 1, 0, 1, 1, 2, 3, 'pack', '')")
        rest_steps = "SELECT * FROM ai_dungeon_step WHERE leg <> 0 OR plan <> 'maraudon_orange' ORDER BY 1,2,3"
        rest_units = "SELECT * FROM ai_dungeon_step_unit WHERE leg <> 0 OR plan <> 'maraudon_orange' ORDER BY 1,2,3,4"
        other_steps, other_units = db.execute(rest_steps).fetchall(), db.execute(rest_units).fetchall()
        sql = text.replace('START TRANSACTION;', 'BEGIN;')
        want = (len(new_steps), len(new_units))
        for run in (1, 2):
            db.executescript(sql)
            got = (db.execute("SELECT COUNT(*) FROM ai_dungeon_step WHERE plan = 'maraudon_orange' AND leg = 0"
                              ).fetchone()[0],
                   db.execute("SELECT COUNT(*) FROM ai_dungeon_step_unit WHERE plan = 'maraudon_orange' AND leg = 0"
                              ).fetchone()[0])
            if got != want:
                errors.append(f'after run {run} leg 0 holds {got} steps/units, not {want}')
            if db.execute(rest_steps).fetchall() != other_steps:
                errors.append(f'run {run} changed a step of another leg or plan')
            if db.execute(rest_units).fetchall() != other_units:
                errors.append(f'run {run} changed a unit of another leg or plan')
    return errors


# TBF #928: the first live Zul'Farrak run (forever-test1, 2026-12-06) and what its migration fixes.
ZF_FIX = os.path.join(ROOT, 'sql', 'world', '2026_12_06_00_tortoisebots_plan_zulfarrak_leg9_fix.sql')
ZF_LONG_HOP_YD = 60.0          # DungeonPlanPolicy.h CountLongHops: kLongHopYd of the loader's warning
ZF_USE_REACH_YD = 5.0          # INTERACTION_DISTANCE 5.5 minus kInteractMargin 0.5 (RemoteCommanderTasks.h)
ZF_ARRIVE_YD = 3.0             # kArriveYd (DungeonRunPolicy.h): a walk is done this close to its point
ZF_STAND_MAX_YD = ZF_USE_REACH_YD - ZF_ARRIVE_YD   # a chest stand this far from its chest keeps the arrived bot in reach
ZF_FIX_LEGS = (9, 11)          # the only legs the fix migration may write
# The return from the north pulls: the dry east bank of leg 9's pool, read on map 209's navmesh tiles
# (every point 0 yd off the mesh, no hop across a water polygon; the hop from (1706 1206) to the leg 10 start keeps 2 yd).
ZF_RETURN = [(1706.0, 1206.0, 9.15), (1690.667, 1199.733, 9.433)]


def zf_apply_fix(rows, units, text):
    """The zulfarrak step and unit rows after the fix migration: its DELETEs, its INSERTs, its UPDATE."""
    table = P.parse_sql(text)
    rows = {k: dict(v) for k, v in rows.items()}
    units = [dict(u) for u in units]
    for m in re.finditer(r"DELETE FROM `(ai_dungeon_step|ai_dungeon_step_unit)` WHERE `plan` = 'zulfarrak' AND `leg` = (\d+);",
                         text):
        leg = int(m.group(2))
        if m.group(1) == 'ai_dungeon_step':
            rows = {k: v for k, v in rows.items() if k[0] != leg}
        else:
            units = [u for u in units if int(u['leg']) != leg]
    for s in table.get('ai_dungeon_step', (None, []))[1]:
        rows[(int(s['leg']), int(s['seq']))] = dict(s)
    units += [dict(u) for u in table.get('ai_dungeon_step_unit', (None, []))[1]]
    for m in re.finditer(r"UPDATE `ai_dungeon_step` SET `x` = ([-\d.]+), `y` = ([-\d.]+), `z` = ([-\d.]+),.*?"
                         r"WHERE `plan` = 'zulfarrak' AND `leg` = (\d+) AND `seq` = (\d+)", text, re.S):
        row = rows[(int(m.group(4)), int(m.group(5)))]
        row['x'], row['y'], row['z'] = m.group(1), m.group(2), m.group(3)
    return rows, units


def zf_xyz(row):
    return (float(row['x']), float(row['y']), float(row['z']))


def test_zulfarrak_leg9_and_chest_fix():
    """TBF #928: leg 9 starts at the leg 8 end and has no 260 yd hop, no use_on of the Mallet, a dry way back from the north
    pulls, contiguous rows and unit rows on its pull steps; leg 11's first chest stand is inside the loot reach; the
    migration writes the same rows when it runs twice."""
    problems = []
    base = None
    for path in sorted(glob.glob(os.path.join(ROOT, 'sql', 'world', '*_tortoisebots_plan_zulfarrak.sql'))):
        table = read_plan(path)
        base = ({(int(s['leg']), int(s['seq'])): s for s in table['ai_dungeon_step'][1]},
                [u for u in table['ai_dungeon_step_unit'][1]])
    if base is None:
        return ['no zulfarrak plan file']
    if not os.path.exists(ZF_FIX):
        return [f'{os.path.basename(ZF_FIX)} is missing']
    text = open(ZF_FIX, encoding='utf-8').read()
    rows, units = zf_apply_fix(base[0], base[1], text)
    again_rows, again_units = zf_apply_fix(rows, units, text)
    if again_rows != rows or sorted(map(str, again_units)) != sorted(map(str, units)):
        problems.append('the migration is not idempotent: a second run writes other rows')
    if not re.search(r"DELETE FROM `ai_dungeon_step_unit` WHERE `plan` = 'zulfarrak' AND `leg` = 9;.*?"
                     r"DELETE FROM `ai_dungeon_step` WHERE `plan` = 'zulfarrak' AND `leg` = 9;.*?INSERT INTO `ai_dungeon_step`",
                     text, re.S):
        problems.append('the migration does not delete the leg 9 rows (children first) before inserting them')
    if 'DELETE FROM `ai_dungeon_plan`' in text or 'DELETE FROM `ai_dungeon_leg`' in text:
        problems.append('the migration touches more than the leg 9 and leg 11 rows')
    # Every DELETE or UPDATE of a step or unit row names leg 9 or leg 11 (an INSERT is checked by the rows above).
    for m in re.finditer(r"\b(DELETE FROM|UPDATE)\s+`(ai_dungeon_step(?:_unit)?)`(.*?);", text, re.S):
        leg_m = re.search(r"`leg` = (\d+)", m.group(3))
        if leg_m is None or int(leg_m.group(1)) not in ZF_FIX_LEGS:
            named = leg_m.group(1) if leg_m else 'no leg'
            problems.append(f'the migration {m.group(1)} {m.group(2)} rows of {named}, not legs {sorted(ZF_FIX_LEGS)}')
    leg9 = sorted((k[1], v) for k, v in rows.items() if k[0] == 9)
    if [k for k, _ in leg9] != list(range(len(leg9))):
        problems.append(f'leg 9 seqs are not 0..{len(leg9) - 1}: {[k for k, _ in leg9]}')
    if any(r['kind'] == 'use_on' or str(r['item']) == '9240' for _, r in leg9):
        problems.append('leg 9 still uses the Mallet (item 9240 is not in this world)')
    if leg9 and leg9[-1][1]['kind'] != 'boss':
        problems.append('leg 9 does not end on its boss row')
    # The hops the loader counts: a move more than 60 yd from the move before it, over the plan's order.
    order = sorted(rows.items())
    moves = [(k, zf_xyz(r)) for k, r in order if r['kind'] in ('move', 'move_direct')]
    for (ka, a), (kb, b) in zip(moves, moves[1:]):
        if kb[0] == 9 and math.dist(a, b) > ZF_LONG_HOP_YD:
            problems.append(f'leg {kb[0]} seq {kb[1]} is {math.dist(a, b):.0f} yd from the move before it {ka}')
    first = next(r for k, r in leg9 if r['kind'] == 'move')
    leg8_end = zf_xyz(rows[max(k for k in rows if k[0] == 8)])
    if math.dist(zf_xyz(first), leg8_end) > 15.0:
        problems.append(f'leg 9 opens {math.dist(zf_xyz(first), leg8_end):.0f} yd from the leg 8 end {leg8_end}')
    if any(float(r['y']) > 1300.0 for _, r in leg9):
        problems.append('leg 9 still has a row of the old north route (y over 1300)')
    tail = [zf_xyz(r) for _, r in leg9 if r['kind'] == 'move'][-len(ZF_RETURN):]
    if tail != ZF_RETURN:
        problems.append(f'leg 9 does not end its walk on the dry east-bank way {ZF_RETURN}: {tail}')
    for _, r in leg9:
        if r['kind'] == 'pull' and not any(int(u['leg']) == 9 and int(u['seq']) == int(r['seq']) for u in units):
            problems.append(f'leg 9 seq {r["seq"]} is a pull without a unit row')
    for u in units:
        if (int(u['leg']), int(u['seq'])) not in rows:
            problems.append(f'unit row leg {u["leg"]} seq {u["seq"]} stands on no step')
    # leg 11: every chest stand (a move row directly before a loot of a chest) is within ZF_STAND_MAX_YD of its chest, so
    # a stand plus the 3 yd arrival stays inside the 5 yd loot reach.
    chests = sorted(k for k, r in rows.items() if k[0] == 11 and r['kind'] == 'loot' and str(r['entry']) == '128403')
    if not chests:
        problems.append('leg 11 has no chest loot rows')
    for _, seq in chests:
        stand, loot = rows.get((11, seq - 1)), rows[(11, seq)]
        if stand is None or stand['kind'] != 'move':
            problems.append(f'leg 11 seq {seq} loots a chest with no move before it as its stand')
            continue
        d = math.dist(zf_xyz(stand)[:2], zf_xyz(loot)[:2])
        if d > ZF_STAND_MAX_YD:
            problems.append(f'leg 11 seq {seq - 1} stand is {d:.2f} yd from its chest (seq {seq}), over {ZF_STAND_MAX_YD:.1f} yd: '
                            f'with the {ZF_ARRIVE_YD:.0f} yd arrival the lead bot may stand {d + ZF_ARRIVE_YD:.1f} yd away '
                            f'(reach {ZF_USE_REACH_YD:.0f})')
    first = rows.get((11, 9))
    if first is None or first['kind'] != 'loot':
        problems.append('leg 11 seq 9 is not the loot of the first chest')
    else:
        spawns = [(float(p[2]), float(p[3])) for p in
                  (l.split('\t') for l in open(os.path.join(ROOT, 'data', 'plans', 'spawns-map209.tsv'))
                   if l and l[0].isdigit()) if p[1] == str(first['entry'])]
        if not any(math.dist(sp, zf_xyz(first)[:2]) < 0.5 for sp in spawns):
            problems.append('the first chest row is not on a spawn of entry %s' % first['entry'])
    return problems


def test_dire_maul_east_live_fix():
    """Issue #920's live-run fixes in the rows-only dire_maul_east migration.

    The plan file 2026_12_03_92 stays byte-identical to regenerate_high_plans.py, so the fix is a newer migration
    that replaces the step and unit rows only. It must pull the spawn-point group in parts from the start stand, give
    the treant/crusher and satyr packs a stand out of the next live pack's reach, and leave no move-to-move hop over
    60 yd (the loader's warning)."""
    path = os.path.join(ROOT, 'sql', 'world', '2026_12_06_00_tortoisebots_plan_dire_maul_east_live_fix.sql')
    if not os.path.exists(path):
        return ['the dire_maul_east live-fix migration is gone']
    T = read_plan(path)
    steps = {(int(s['leg']), int(s['seq'])): s for s in T['ai_dungeon_step'][1]}
    units = T.get('ai_dungeon_step_unit', (None, []))[1]
    errors = []
    if 'ai_dungeon_plan' in T:
        errors.append('the live-fix migration inserts a plan row (the plan test would treat it as the plan)')
    legs = sorted({l for (l, _q) in steps})
    if legs != [0, 1, 2, 3]:
        errors.append(f'legs are {legs}')
    for leg in legs:
        seqs = sorted(q for (l, q) in steps if l == leg)
        if seqs != list(range(len(seqs))):
            errors.append(f'leg {leg} steps are not 0..{len(seqs) - 1}')
    if not steps or min(steps) != (0, 0):
        errors.append('the first step is not leg 0 seq 0')
    counts = header_counts(path, 'dire_maul_east')
    pulls = sum(1 for s in steps.values() if s['kind'] == 'pull')
    want = (len(legs), len(steps), pulls, len(units))
    if counts != want:
        errors.append(f'header counts {counts}, rows {want}')

    def dist(a, b):
        return math.dist((float(a['x']), float(a['y']), float(a['z'])),
                         (float(b['x']), float(b['y']), float(b['z'])))

    # Decision 4: every move-to-move hop at most 60 yd.
    prev = None
    for s in (steps[k] for k in sorted(steps)):
        if s['kind'] in ('move', 'move_direct', 'move_hop_exact'):
            if prev is not None and dist(prev, s) > 60.0:
                errors.append(f"move leg {s['leg']} seq {s['seq']} is {dist(prev, s):.1f} yd from the move before it")
            prev = s

    by_step = {}
    for u in units:
        by_step.setdefault((int(u['leg']), int(u['seq'])), []).append(u)
    if any(s['kind'] == 'pull' and not by_step.get((int(s['leg']), int(s['seq']))) for s in steps.values()):
        errors.append('a pull step has no unit row')

    spawns, _ = P.read_spawns(429)
    spawn_keys = {(int(sp['entry']), round(float(sp['x']), 3), round(float(sp['y']), 3), round(float(sp['z']), 3))
                  for sp in spawns}
    by_entry = {}
    for sp in spawns:
        by_entry.setdefault(int(sp['entry']), []).append(sp)
    seen = {}
    for u in units:
        key = (int(u['entry']), round(float(u['x']), 3), round(float(u['y']), 3), round(float(u['z']), 3))
        if key not in spawn_keys:
            # A patrol row may sit on a waypoint: the plan test matches it to a spawn of its entry within 25 yd.
            near = min((math.dist((float(u['x']), float(u['y']), float(u['z'])),
                                  (float(sp['x']), float(sp['y']), float(sp['z'])))
                        for sp in by_entry.get(int(u['entry']), [])), default=float('inf'))
            if u['role'] != 'patrol' or near > P.PATROL_YD:
                errors.append(f"unit {u['entry']} at {key[1:]} is not a spawn")
        if key in seen and seen[key] != (int(u['leg']), int(u['seq'])):
            errors.append(f"unit {u['entry']} at {key[1:]} is owned by two steps")
        seen[key] = (int(u['leg']), int(u['seq']))

    # Decision 1: the opening group is pulled in parts from the start stand.
    stand = next((s for s in steps.values() if s['kind'] == 'move' and abs(float(s['x']) + 188.8) < 0.01
                  and abs(float(s['y']) + 336.267) < 0.01), None)
    if stand is None:
        return errors + ['the opening stand move at -188.8 -336.3 is gone']
    order = [steps[(0, q)] for q in range(1 + max(q for (l, q) in steps if l == 0))]
    opening = order[order.index(stand) + 1:order.index(stand) + 7]
    if [s['kind'] for s in opening] != ['pull'] * 6:
        errors.append(f'the six rows after the opening stand are {[s["kind"] for s in opening]}')
    else:
        want_entries = ['11464', '13196', '11465', '13022', '13022', '13022']
        got_entries = [str(s['entries']) for s in opening]
        if got_entries != want_entries:
            errors.append(f'opening pull entries are {got_entries}, not {want_entries}')
        if any(int(s['flags']) & 8192 == 0 for s in opening):
            errors.append('an opening pull is not a stand pull (flag 8192)')
        lashers = [s for s in opening if str(s['entries']) == '13022']
        if [int(s['item']) for s in lashers] != [3, 2, 2]:
            errors.append(f"the whip lasher pulls carry {[int(s['item']) for s in lashers]}, not 3/2/2")
        opening_units = [u for s in opening for u in by_step.get((0, int(s['seq'])), [])]
        want_keys = [11464, 11465] + [13022] * 7 + [13196]
        if sorted(int(u['entry']) for u in opening_units) != want_keys:
            errors.append(f'the opening pulls own {sorted(int(u["entry"]) for u in opening_units)}')
        near = min(dist(stand, u) for u in opening_units)
        if near < 40.0:
            errors.append(f'the opening stand is {near:.1f} yd from an opening unit (the party stands in the group)')
        paths = {}
        for line in open(os.path.join(ROOT, 'data', 'plans', 'paths-map429.tsv'), encoding='utf-8'):
            if line.startswith('#'):
                continue
            pid, _node, x, y, z = line.split()
            paths.setdefault(int(pid), []).append((float(x), float(y), float(z)))
        for pid in (803009440, 803009470):
            near = min(math.dist((float(stand['x']), float(stand['y']), float(stand['z'])), pt) for pt in paths[pid])
            if near < 35.0:
                errors.append(f'patrol {pid} comes within {near:.1f} yd of the opening stand')
    if any(int(s['leg']) == 0 and s['kind'] == 'pull'
           and str(s['comment']) in ('pull group 10', 'pull group 11', 'pull group 12') for s in steps.values()):
        errors.append('an old opening pull row (leg 0 groups 10-12) is still in the plan')
    g8 = next((s for s in steps.values() if int(s['leg']) == 0 and s['kind'] == 'pull'
               and str(s['comment']) == 'pull group 8'), None)
    if g8 is None or str(g8['entries']) != '11462':
        errors.append(f"pull group 8 is {None if g8 is None else g8['entries']}, not the treants only")

    # Decisions 2 and 3: one stand per pack, out of the next live pack's reach.
    for group in (8, 9, 14, 15, 25):
        pull = next((s for s in steps.values() if int(s['leg']) == 0 and s['kind'] == 'pull'
                     and str(s['comment']) == f'pull group {group}'), None)
        if pull is None:
            errors.append(f'pull group {group} is gone')
            continue
        key = (int(pull['leg']), int(pull['seq']))
        prev = steps.get((key[0], key[1] - 1))
        if prev is None or prev['kind'] != 'move' or str(prev['comment']) != 'pull stand':
            errors.append(f'pull group {group} has no stand move right before it')
            continue
        own = min((dist(prev, u) for u in by_step.get(key, [])), default=float('inf'))
        if own > 45.0:
            errors.append(f'the pull group {group} stand is {own:.1f} yd from its own pack')
        later = [u for (l, q), us in by_step.items() if (l, q) > key for u in us]
        other = min((dist(prev, u) for u in later), default=float('inf'))
        if other <= 30.0:
            errors.append(f'the pull group {group} stand is {other:.1f} yd from the next live pack')
        reach = max(float(pull['radius']), 10.0)
        if min((dist(pull, u) for u in later), default=float('inf')) <= reach:
            errors.append(f'pull group {group} reaches the next live pack')
        if group == 25 and len(by_step.get(key, [])) > 3:
            errors.append('the satyr group is larger than three and not split')

    # The rows-only migration is idempotent and puts the tangler first in kill_first.
    with sqlite3.connect(':memory:') as db:
        db.executescript('CREATE TABLE ai_dungeon_plan (plan TEXT, kill_first TEXT);'
                         'CREATE TABLE ai_dungeon_step (plan TEXT, leg INTEGER, seq INTEGER, kind TEXT, entry INTEGER,'
                         ' x REAL, y REAL, z REAL, radius REAL, item INTEGER, param INTEGER, flags INTEGER,'
                         ' timeout_s INTEGER, entries TEXT, comment TEXT, door INTEGER);'
                         'CREATE TABLE ai_dungeon_step_unit (plan TEXT, leg INTEGER, seq INTEGER, idx INTEGER,'
                         ' entry INTEGER, x REAL, y REAL, z REAL, role TEXT, comment TEXT);'
                         "INSERT INTO ai_dungeon_plan VALUES ('dire_maul_east', '11461,13196,11457');")
        sql = open(path, encoding='utf-8').read().replace('START TRANSACTION;', 'BEGIN;')
        for _ in range(2):
            db.executescript(sql)
            got = (db.execute('SELECT COUNT(*) FROM ai_dungeon_step').fetchone()[0],
                   db.execute('SELECT COUNT(*) FROM ai_dungeon_step_unit').fetchone()[0])
            if got != (len(steps), len(units)):
                errors.append(f'the migration is not idempotent (second run leaves {got})')
                break
        if db.execute('SELECT kill_first FROM ai_dungeon_plan').fetchone()[0] != '11464,13196,11461,11457':
            errors.append('the migration does not put the tangler first in kill_first')
    return errors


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
        problems = test_unfightable_boss(files, work)
        print('unfightable boss:', 'PASS' if not problems else 'FAIL')
        for problem in problems:
            print('   ', problem)
        bad += bool(problems)
        problems = test_blackfathom_entry_walk(files, work)
        print('blackfathom entry walk:', 'PASS' if not problems else 'FAIL')
        for problem in problems:
            print('   ', problem)
        bad += bool(problems)
        for problem in test_from_steps_reproduces(files, work):
            print('reproduce:', problem)
            bad += 1
    problem = test_zulfarrak_trigger_is_armed_by_the_shipped_migrations()
    print('zulfarrak trigger:', 'PASS' if not problem else 'FAIL')
    if problem:
        print('   ', problem)
        bad += 1
    problems = test_zulfarrak_leg9_and_chest_fix()
    print('zulfarrak leg 9 and chest fix:', 'PASS' if not problems else 'FAIL')
    for problem in problems:
        print('   ', problem)
    bad += bool(problems)
    problems = test_maraudon_orange_sludge_fix()
    print('maraudon_orange sludge fix:', 'PASS' if not problems else 'FAIL')
    for problem in problems:
        print('   ', problem)
    bad += bool(problems)
    problems = test_dire_maul_east_live_fix()
    print('dire_maul_east live fix:', 'PASS' if not problems else 'FAIL')
    for problem in problems:
        print('   ', problem)
    bad += bool(problems)
    print('PASS' if not bad else f'FAIL ({bad} plans/checks)')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
