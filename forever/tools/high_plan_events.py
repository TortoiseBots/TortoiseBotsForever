"""Pinned-core event corrections applied after static spawn matching.

Coordinates identify script summons and committed DB spawns, not certified paths.
"""
import math

PLANS = {'scholomance', 'stratholme_live', 'stratholme_undead', 'dire_maul_east', 'dire_maul_west'}
STAMP = 'high events v1'
NO_SKIP = 262144


def apply(plan, tables, steps, units, read_spawns, read_objects):
    name = plan['plan']
    if name not in PLANS or STAMP in plan['comment']:
        return
    original = {(s['leg'], s['seq']): s for s in steps}
    owners = {id(u): original[(u['leg'], u['seq'])] for u in units}
    objects = read_objects(plan['map'])

    def row(leg, kind, entry, xyz, **kw):
        s = dict(plan=name, leg=leg, seq=-1, kind=kind, entry=entry,
                 x=xyz[0], y=xyz[1], z=xyz[2], radius=0, item=0,
                 param=0, flags=0, timeout_s=0, entries='', comment='')
        s.update(kw)
        return s

    def boss(leg, entry, xyz, label):
        s = row(leg, 'boss', entry, xyz, flags=NO_SKIP, timeout_s=180, comment=label)
        _, bosses = tables['ai_dungeon_boss']
        if not any(b['entry'] == entry for b in bosses):
            bosses.append(dict(map=plan['map'], entry=entry, name=label))
        return s

    def gate(leg, entry):
        return row(leg, 'wait_object', entry, objects[entry][0], radius=40,
                   param=1, timeout_s=120, comment='Wait for the scripted door to open')

    def insert_before(target, additions):
        pos = steps.index(target)
        steps[pos:pos] = additions

    def insert_after(target, additions):
        pos = steps.index(target) + 1
        steps[pos:pos] = additions

    if name == 'scholomance':
        leg = max(s['leg'] for s in steps) + 1
        tables['ai_dungeon_leg'][1].append(dict(plan=name, leg=leg, name='darkmaster_gandling', comment='Six chamber bosses summon the final boss'))
        for s in steps:
            if s['kind'] == 'boss' and s['entry'] in (10504,11261,10507,10901,10505,10502):
                s['flags'] |= NO_SKIP
        steps.append(boss(leg, 1853, (180.771,-5.4286,75.5702), 'Darkmaster Gandling'))
    elif name == 'stratholme_live':
        trigger = next(owners[id(u)] for u in units if u['entry'] == 10418
                       and math.dist((u['x'],u['y'],u['z']), (3664.290,-3157.060,128.357)) < 0.01)
        insert_after(trigger, [boss(trigger['leg'],10808,(3614.7,-3187.64,131.406),'Timmy the Cruel')])
        for leg in tables['ai_dungeon_leg'][1]:
            if leg['name'] == 'grand_crusader_dathrohan':
                leg['name'] = 'dathrohan_balnazzar'
    elif name == 'stratholme_undead':
        for leg, entry, door in ((1,10437,175379),(2,10438,175381),(3,10436,175380)):
            b = next(s for s in steps if s['leg']==leg and s['kind']=='boss' and s['entry']==entry)
            ac = next(s for s in steps if s['leg']==leg and s['kind']=='pull' and s['entries']=='10399')
            b['flags'] |= NO_SKIP
            # The moves between Nerub's inside pack and the following outside pack
            # also enter the closed ziggurat. Keep that complete detour after his death.
            start = steps.index(ac)
            end = start+1
            while end<len(steps) and steps[end]['leg']==leg and steps[end]['kind']=='move':
                end+=1
            detour = steps[start:end]
            del steps[start:end]
            insert_after(b, [gate(leg,door)] + detour)
        # Check the passage before the leg's approach crosses it, not after arriving inside.
        first = next(s for s in steps if s['leg']==4)
        insert_before(first,[row(4,'hold',6,(first['x'],first['y'],first['z']),
                                 flags=8,param=3,timeout_s=120,comment='All three ziggurat crystals must be dead')])
        old = next(s for s in steps if s['leg']==4 and s['kind']=='hold' and s['flags']==0)
        pos = steps.index(old)
        # The inner Baron door opens only with the delayed Black Guard spawn,
        # unlike the outer door which also opens to release Ramstein.
        steps[pos:pos+1] = [
            boss(4,10439,(4033.009,-3404.3293,115.3554),'Ramstein the Gorger'),
            row(4,'hold',175796,objects[175796][0],radius=40,
                flags=16,param=1,timeout_s=180,
                comment='Wait for the delayed Black Guard release to open the inner door'),
            row(4,'pull',0,(3995.31,-3425.23,120.99),radius=90,
                entries='11030,10394',comment='Pull surviving released waves'),
            row(4,'wait_clear',0,(3995.31,-3425.23,120.99),radius=90,
                timeout_s=180,comment='Require the released wave area clear, including on resume')]
        for s in steps:
            if s['kind']=='boss' and s['entry']==10440:
                s['flags'] |= NO_SKIP
    elif name == 'dire_maul_east':
        iron = next(s for s in read_spawns(429)[0] if s['entry']==11491)
        first = next(s for s in steps if s['leg']==3)
        insert_before(first,[row(3,'gossip',14241,(iron['x'],iron['y'],iron['z']),
                                 param=1,timeout_s=120,door=176907,
                                 comment='Redeemed Ironbark opens the Conservatory after Zevrim dies'),gate(3,176907)])
        for s in steps:
            if s['kind']=='boss' and s['entry']==11490:
                s['flags'] |= NO_SKIP
    elif name == 'dire_maul_west':
        spawns = read_spawns(429)[0]
        pylons = [177259,177257,177258,179505,179504]
        available = set(pylons)
        existing = {(u['entry'],u['x'],u['y'],u['z']) for u in units}
        for hold in [s for s in steps if s['kind']=='hold' and s['entry'] in pylons]:
            here=(hold['x'],hold['y'],hold['z'])
            entry=min(available,key=lambda e: math.dist(here,objects[e][0]))
            available.remove(entry)
            pos=objects[entry][0]
            members=[s for s in spawns if s['entry'] in (11480,11483)
                     and math.dist((s['x'],s['y'],s['z']),pos)<=20]
            if not members:
                raise ValueError(f'No pinned pylon members for {entry}')
            stand=min(members,key=lambda s: math.dist(here,(s['x'],s['y'],s['z'])))
            hold.update(entry=entry,x=pos[0],y=pos[1],z=pos[2],radius=45,
                        entries='',comment='Require the pylon object active after clearing both guardian types')
            missing=[s for s in members if (s['entry'],s['x'],s['y'],s['z']) not in existing]
            if missing:
                pull=row(hold['leg'],'pull',0,(stand['x'],stand['y'],stand['z']),radius=45,
                         entries=','.join(str(e) for e in sorted({s['entry'] for s in missing})),
                         comment='Clear the remaining registered pylon guardians')
                insert_before(hold,[pull])
                for idx,s in enumerate(missing):
                    u=dict(plan=name,leg=hold['leg'],seq=-1,idx=idx,entry=s['entry'],x=s['x'],y=s['y'],z=s['z'],role='pack',comment='')
                    units.append(u);owners[id(u)]=pull
                    existing.add((s['entry'],s['x'],s['y'],s['z']))
        for s in steps:
            if s['kind']=='boss' and s['entry'] in (11496,11486):
                s['flags'] |= NO_SKIP
    # Rebind units to step identity, not mutable sequence numbers, after every insertion/move.
    counts={}
    for s in steps:
        s['seq']=counts.get(s['leg'],0);counts[s['leg']]=s['seq']+1
    for u in units:
        s=owners[id(u)];u['leg']=s['leg'];u['seq']=s['seq']
    units.sort(key=lambda u:(u['leg'],u['seq'],u['idx']))
    counts={}
    for u in units:
        key=(u['leg'],u['seq']);u['idx']=counts.get(key,0);counts[key]=u['idx']+1
    plan['comment'] += '; '+STAMP+'; navigation and live proof pending'
