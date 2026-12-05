#!/usr/bin/env python3
"""Generate local dungeon-event drafts from immutable Forever route exports.

No database, compiler, server or network access. Geometry, DB bindings and live
recovery remain review requirements; see docs/low-plan-events.md.
"""
import argparse
from copy import deepcopy
from pathlib import Path
import plan_rows_forever as rows

ROOT = Path(__file__).resolve().parents[1]
SQL = ROOT / 'sql/world'
SOURCES = {
    'sunken_temple': '2026_11_29_11',
    'blackrock_depths': '2026_11_23_12',
    'lower_blackrock_spire': '2026_11_23_16',
    'maraudon_orange': '2026_11_23_17',
    'maraudon_purple': '2026_11_23_18',
}
OUTPUTS = {name: f'2026_12_03_{95+i}_tortoisebots_plan_{name}.sql'
           for i, name in enumerate(list(SOURCES)[:4])}
NO_SKIP = 262144
DATA_ENCOUNTER = 40


def source(name):
    return rows.parse_sql((SQL / f'{SOURCES[name]}_tortoisebots_plan_{name}.sql').read_text())


def legs(table):
    result = []
    for leg in table['ai_dungeon_leg'][1]:
        steps = []
        for step in table['ai_dungeon_step'][1]:
            if step['leg'] == leg['leg']:
                s = deepcopy(step)
                s['_units'] = [deepcopy(u) for u in table['ai_dungeon_step_unit'][1]
                               if (u['leg'], u['seq']) == (s['leg'], s['seq'])]
                steps.append(s)
        result.append((leg['name'], steps))
    return result


def xyz(s):
    return tuple(s[k] for k in ('x', 'y', 'z'))


def new(kind, point, comment, **kw):
    s = dict(plan='', leg=0, seq=0, kind=kind, entry=0,
             x=point[0], y=point[1], z=point[2], radius=0,
             item=0, param=0, flags=0, timeout_s=120, entries='', comment=comment, _units=[])
    s.update(kw)
    return s


def path(steps, reverse=False):
    """Reuse route anchors, never duplicate combat or its one-to-one spawn rows."""
    result = [new('move', xyz(s), 'retrace cleared route') for s in steps if s['kind'] == 'move']
    return result[::-1] if reverse else result


def wait(entry, point, comment):
    # Plan state 1 is the host-normalized open/active state, not raw GOState.
    return new('wait_object', point, comment, entry=entry, param=1)


def unit(entry, point, role='boss'):
    return dict(plan='', leg=0, seq=0, idx=0, entry=entry,
                x=point[0], y=point[1], z=point[2], role=role, comment='pinned spawn')


def boss(entry, point, name):
    return new('boss', point, name, entry=entry, flags=NO_SKIP,
               timeout_s=300, _units=[unit(entry, point)])


def st(table):
    old = legs(table)
    a, j, w, d, m, e = [x[1] for x in old]
    # A units hold cannot finish from a corpse present before the hold starts.
    # This is one summoned boss, not a wave: use explicit boss/death evidence.
    # NoSkip preserves a pause if neither the summon nor its corpse is known.
    assert a[-1]['kind'] == 'hold' and a[-1]['entries'] == '8580'
    a[-1].update(kind='boss', entry=8580, entries='', flags=NO_SKIP,
                 comment='Atalalarion death proof; missing summon must pause')
    if not any(b['entry'] == 8580 for b in table['ai_dungeon_boss'][1]):
        table['ai_dungeon_boss'][1].append(dict(map=109, entry=8580, name="Atal'alarion"))
    assert xyz(j[4]) == xyz(w[73])
    # The six balcony protectors occur in these two routes. The dragons at
    # their ends are locked by Jammal'an and must not join the early circuit.
    east = j[:5] + w[74:-1]
    west = d[:-1]
    back = path(d[:-1], True) + path(w[73:-1], True)
    # First barrier approach in the retained Jammal'an route; the open-door
    # read is stronger than GetData(5), which updates on each protector death.
    jammalan = back + j[5:130] + [wait(149431, (-518.154, -85.235, -74.488),
                                            'all six protectors must open the barrier')] + j[130:]
    # Deferred trash before the common junction is still retained once.
    weaver = w[:74] + path(w[74:-1]) + [w[-1]]
    dream = path(d[:-1]) + [d[-1]]
    for s in east + west:
        if s['kind'] == 'pull' and set(s['entries'].split(',')) & {str(n) for n in range(5712, 5718)}:
            s['flags'] |= 1024  # NoDefer: these deaths unlock the barrier.
    jammalan[-1]['flags'] |= NO_SKIP
    return [('atalalarion', a), ('protectors_east', east), ('protectors_west', west),
            ('jammalan', jammalan), ('weaver', weaver), ('dreamscythe', dream), old[4], old[5]]


def brd(table):
    out = legs(table)
    bar = out[7][1]
    plugger = (888.472, -177.929, -42.962)
    # Plugger's death activates Phalanx; Phalanx's ten-second update opens
    # the patrol door. Do not order Phalanx killed before that callback.
    excursion = [new('move', (863, -180, -43.7), 'bar interior approach; validate floor'),
                 boss(9499, plugger, 'Plugger starts the bar patrol'),
                 wait(170571, (870.693, -228.936, -43.751), 'wait for Phalanx patrol callback before crossing'),
                 boss(9502, (847.848, -230.067, -43.614), 'Phalanx after the bar door opens')]
    out[7] = (out[7][0], bar[:27] + excursion + bar[27:])
    mag = out[8][1]
    seven = [new('gossip', (1281.140, -282.151, -78.136),
                 'Doomrel menu 1947 first option; verify DB binding', entry=9039, param=1, door=170577),
             new('hold', (1260, -272, -78.198), 'Seven sequential event; Tomb data 3 DONE',
                 entry=3, param=3, flags=DATA_ENCOUNTER, radius=65, timeout_s=900,
                 entries='9039,9034,9035,9036,9037,9038,9040'),
             wait(170577, (1262.850, -293.797, -78.168), 'Seven exit must be open')]
    additions = {21: seven}
    # Use separate freshly killed keepers; click each brazier promptly with
    # its torch carrier. Core lock/key consumption still needs DB validation.
    # GO anchors are above floor: move to the floor beside each before using.
    for seq, entry, target, stand in (
            (40, 174744, (1330.140, -508.858, -88.871), (1330.140, -505, -91.94)),
            (57, 174745, (1431.130, -508.938, -88.871), (1431.130, -505, -91.93))):
        keepers = [u for u in mag[seq]['_units'] if u['entry'] == 9956]
        assert keepers
        corpse = xyz(keepers[0])
        additions[seq] = [new('loot', corpse, 'loot Flame Keeper torch; verify item/lock', entry=9956, item=11885),
                          new('move', stand, 'stand beside brazier on Lyceum floor'),
                          new('open', target, 'click this distinct brazier with torch carrier; lock checked', entry=entry, item=11885),
                          new('move', xyz(mag[seq]), 'return to retained Lyceum route')]
    # Proof precedes the first crossing of the golem-room doors.
    additions[96] = [new('hold', xyz(mag[96]), 'both braziers: Lyceum data 4 DONE',
                         entry=4, param=3, flags=DATA_ENCOUNTER, timeout_s=120),
                     wait(170573, (1389.55, -555.851, -92.009), 'east golem door open'),
                     wait(170574, (1370.65, -555.846, -92.009), 'west golem door open')]
    # The original loop crossed the throne door before its final Magmus row.
    mag[-1]['flags'] |= NO_SKIP
    additions[101] = [mag[-1]]
    additions[103] = [wait(170575, (1380.120, -710.482, -92.009), 'Magmus must open throne door before crossing')]
    result = []
    for s in mag[:-1]:
        result.append(s)
        result.extend(additions.get(s['seq'], []))
    out[8] = (out[8][0], result)
    table['ai_dungeon_boss'][1].extend(dict(map=230, entry=n, name=name) for n, name in
                                      [(9499, 'Plugger Spazzring'), (9502, 'Phalanx')] +
                                      [(n, name) for n, name in zip(range(9034, 9041),
                                       ['Haterel', 'Angerrel', 'Vilerel', 'Gloomrel', 'Seethrel', 'Doomrel', 'Doperel'])])
    return out


def lbrs(table):
    out = legs(table)
    out[5][1][-1]['flags'] |= NO_SKIP
    out.insert(6, ('gizrul', [new('boss', (-193.914, -338.148, 64.488),
                                'summoned Gizrul; missing summon must pause, never waive',
                                entry=10268, flags=NO_SKIP, radius=75, timeout_s=300)]))
    table['ai_dungeon_boss'][1].append(dict(map=229, entry=10268, name='Gizrul the Slavener'))
    return out


def orange(table):
    out = legs(table)
    purple = source('maraudon_purple')
    common = legs(purple)[1][1][95:]
    old = out[2][1]
    assert xyz(old[252]) == xyz(common[0])
    # Purple's two approach packs are already cleared by the orange route.
    # Reuse their anchors as moves only after proving each companion spawn
    # was in the orange prefix; never assign one spawn to two combat rows.
    cleared = {(u['entry'], *xyz(u)) for s in old[:253] for u in s['_units']}
    for i, s in enumerate(common):
        if s['kind'] == 'pull':
            assert all((u['entry'], *xyz(u)) in cleared for u in s['_units'])
            common[i] = new('move', xyz(s), 'already-cleared Celebras approach pack')
    out[2:3] = [('celebras_the_cursed', old[:253] + common[1:]),
                ('landslide', path(common[:-1], True) + old[253:])]
    table['ai_dungeon_boss'][1].extend(deepcopy(b) for b in purple['ai_dungeon_boss'][1] if b['entry'] == 12225)
    return out


BUILDERS = dict(sunken_temple=st, blackrock_depths=brd, lower_blackrock_spire=lbrs, maraudon_orange=orange)


def generate(name, destination):
    table = source(name)
    plan = table['ai_dungeon_plan'][1][0]
    plan['source'] = 'low_plan_events.py; pinned core 909a69a07dc1; live unverified'
    chunks = BUILDERS[name](table)
    leg_rows, steps, units = [], [], []
    for leg, (title, chunk) in enumerate(chunks):
        leg_rows.append(dict(plan=name, leg=leg, name=title, comment=''))
        for seq, original in enumerate(chunk):
            s = deepcopy(original)
            attached = s.pop('_units')
            s.update(plan=name, leg=leg, seq=seq)
            steps.append(s)
            for idx, u in enumerate(attached):
                u.update(plan=name, leg=leg, seq=seq, idx=idx)
                units.append(u)
    table['ai_dungeon_leg'] = (table['ai_dungeon_leg'][0], leg_rows)
    # These immutable inputs have no optional item-leg requirements. Clear
    # any stale per-plan needs before replacing/renumbering the legs.
    table['ai_dungeon_leg_need'] = (['plan', 'leg', 'item'], [])
    rows.write(str(destination), ['-- Generated by forever/tools/low_plan_events.py; do not edit.',
                                 '-- Draft: source/order checked; live routes, bindings and recovery unverified.',
                                 '-- Pinned core: 909a69a07dc19bec30bbe5729f566aee2a34fe3f.'],
               plan, table, steps, units)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out-dir', type=Path, required=True)
    args = ap.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    for name, filename in OUTPUTS.items():
        generate(name, args.out_dir / filename)
        print(filename)


if __name__ == '__main__':
    main()
