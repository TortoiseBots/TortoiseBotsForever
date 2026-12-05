"""Make each member of the Lost Dwarves an explicit completion requirement."""
NO_SKIP = 262144
SKIP_UNREACHABLE = 4096
DWARVES = (6906, 6907, 6908)


def apply(plan, tables, steps, units):
    if plan['plan'] != 'uldaman':
        return
    baelog = next(s for s in steps if s['kind'] == 'boss' and s['entry'] == 6906)
    leg, seq = baelog['leg'], baelog['seq']
    members = {u['entry']: u for u in units
               if u['leg'] == leg and u['seq'] == seq and u['entry'] in DWARVES}
    for offset, entry in enumerate(DWARVES):
        boss = next((s for s in steps if s['kind'] == 'boss' and s['entry'] == entry), None)
        if boss is None:
            member = members[entry]
            boss = dict(baelog, entry=entry, seq=seq + offset / 10,
                        entries='', comment='Lost Dwarves')
            for axis in ('x', 'y', 'z'):
                boss[axis] = member[axis]
            steps.append(boss)
            member.update(seq=boss['seq'], role='boss')
        boss['flags'] = (boss['flags'] | NO_SKIP) & ~SKIP_UNREACHABLE
    baelog['entries'] = ','.join(e for e in str(baelog['entries']).split(',')
                                if e and int(e) not in DWARVES)
    cols, registry = tables.setdefault('ai_dungeon_boss', (['map', 'entry', 'name'], []))
    for entry in DWARVES:
        if not any(r['map'] == plan['map'] and r['entry'] == entry for r in registry):
            registry.append(dict(map=plan['map'], entry=entry, name=''))
