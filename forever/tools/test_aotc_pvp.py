#!/usr/bin/env python3
"""The aotc.gg PvP pass: convert.py's PvP files and the PvP talent diff.

  python3 forever/tools/test_aotc_pvp.py      (no server, no scraped data)

A small synthetic fixture stands in for recv.py's dumps: one default talent dump and two PvP dumps (US PvP and
EU PvP) whose pick rates differ per ruleset and per level group, one PvP Build dump (splits, stat priority and gear
of the top 100 by K/D) plus a minimal build dump for every other spec, plus stray PvP gear and enchant dumps (the
site has no ruleset control on those pages, so they must never produce a file). The checks prove that the default
files stay as they were (no ruleset column, no PvP rows), that PvP rows carry their ruleset, that the build dumps
write pvp-build.csv without a ruleset column, that the diff compares level 60 (not all levels) and weights the
rulesets by eligible characters rather than averaging their rates, that the threshold is configurable in both
directions, and that a PvP dump is skipped instead of being filed as PvP when its ruleset field is missing, names a
Normal or Roleplay realm, or its file name carries another ruleset. A receiver session writes into its own run
folder, so a failed refresh cannot leave an old dump for a later convert to mix in: the checks prove that a convert
of one run folder reads only that folder's dumps, that every pass declaration's missing PvP captures are listed, and
that a name with a pipe stays one Markdown cell. A refresh also removes the retired per-ruleset gear and enchant
CSVs an earlier converter wrote, so a stale file cannot survive it. pvp-build.csv is the whole site's build data:
the checks prove that a run which read only one spec, or a dump without talent point splits, stat priority or gear,
keeps the committed file and says why instead of replacing it.
Every file the test writes lives in a temporary directory, so a read-only checkout is enough to run it.
"""
import sys

sys.dont_write_bytecode = True  # a read-only checkout must work: nothing is written next to the sources

import csv
import importlib.util
import json
import os
import shutil
import subprocess
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CONVERT = os.path.join(ROOT, 'tools', 'aotc', 'convert.py')
RECV = os.path.join(ROOT, 'tools', 'aotc', 'recv.py')

failures = []
checks = 0


def check(cond, what):
    global checks
    checks += 1
    if not cond:
        failures.append(what)
        print('FAIL: %s' % what)


def load_convert():
    spec = importlib.util.spec_from_file_location('aotc_convert', CONVERT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def load_recv():
    spec = importlib.util.spec_from_file_location('aotc_recv', RECV)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def talent(name, spell, row, col, pct, chars, elig, mx, tree='Arms'):
    return [name, spell, row, col, pct, chars, elig, 1, mx]


def talent_dump(cls, spec, all_levels, level_60, chars_60, ruleset=None):
    dump = {'url': f'/forever/talents/{cls}/{spec}', 'cls': cls, 'spec': spec, 'cols': 'name,spell,row,col,pct,chars,eligible,usualRank,maxRank',
            'brackets': {
                '60': {'trees': [{'avg': f'Average 51.0 points in Arms over {chars_60} characters', 't': level_60}],
                       'splits': [['31/20/0', 62.5, 125]]},
                'All levels': {'trees': [{'avg': 'Average 40.0 points in Arms over 1000 characters', 't': all_levels}], 'splits': []},
            }}
    if ruleset:
        dump['ruleset'] = ruleset
    return dump


def write_json(directory, name, data):
    with open(os.path.join(directory, name), 'w', encoding='utf-8') as f:
        json.dump(data, f)


def read_csv(path):
    with open(path, encoding='utf-8', newline='') as f:
        return list(csv.DictReader(f))


def header_of(path):
    with open(path, encoding='utf-8', newline='') as f:
        return next(csv.reader(f))


def build_fixture(raw, build_specs=()):
    trees = os.path.join(raw, '..', 'talent-trees.csv')
    with open(trees, 'w', encoding='utf-8') as f:
        f.write('# synthetic talent trees\n')
        f.write('class,tree,tab,row,gate,node,talent_id,max_rank,parents,name\n')
        f.write('warrior,1117,0,0,0,105958,124,3,,Improved Heroic Strike\n')
        f.write('warrior,1117,0,1,0,105967,12294,1,,Mortal Strike\n')
        f.write('warrior,1117,0,2,0,105949,12289,3,,Improved Hamstring\n')
        f.write('warrior,1117,0,3,0,105958,12323,1,,Piercing Howl\n')
        f.write('warrior,1117,0,4,0,105961,5308,1,,Execute\n')

    # all realms at 60: Mortal Strike 90%, Improved Hamstring 40%, Sweeping Strikes 70%, Piercing Howl 15%
    write_json(raw, 'talents_warrior_arms.json', talent_dump(
        'warrior', 'arms',
        [talent('Mortal Strike', 12294, 0, 0, 80.0, 800, 1000, 1),
         talent('Piercing Howl', 12323, 0, 1, 50.0, 500, 1000, 1)],
        [talent('Mortal Strike', 12294, 0, 0, 90.0, 180, 200, 1),
         talent('Improved Hamstring', 12289, 0, 1, 40.0, 80, 200, 3),
         talent('Sweeping Strikes', 12292, 0, 2, 70.0, 140, 200, 3),
         talent('Piercing Howl', 12323, 0, 3, 15.0, 30, 200, 1),
         talent('Execute', 5308, 0, 4, 50.0, 100, 200, 1)], 200))

    # US PvP: Mortal Strike 95 of 100, Improved Hamstring 100 of 200, Sweeping Strikes 20 of 100, Piercing Howl 90 of 100
    write_json(raw, 'talents_pvp_warrior_arms_us-pvp.json', talent_dump(
        'warrior', 'arms',
        [talent('Mortal Strike', 12294, 0, 0, 55.0, 550, 1000, 1),
         talent('Piercing Howl', 12323, 0, 1, 55.0, 550, 1000, 1)],
        [talent('Mortal Strike', 12294, 0, 0, 95.0, 95, 100, 1),
         talent('Improved Hamstring', 12289, 0, 1, 50.0, 100, 200, 3),
         talent('Sweeping Strikes', 12292, 0, 2, 20.0, 20, 100, 3),
         talent('Piercing Howl', 12323, 0, 3, 90.0, 90, 100, 1),
         talent('Execute', 5308, 0, 4, 65.0, 65, 100, 1)], 100, 'US PvP'))
    # EU PvP: a small realm (20 eligible for Improved Hamstring), Piercing Howl at 100%
    write_json(raw, 'talents_pvp_warrior_arms_eu-pvp.json', talent_dump(
        'warrior', 'arms',
        [talent('Mortal Strike', 12294, 0, 0, 55.0, 550, 1000, 1),
         talent('Piercing Howl', 12323, 0, 1, 55.0, 550, 1000, 1)],
        [talent('Mortal Strike', 12294, 0, 0, 90.0, 90, 100, 1),
         talent('Improved Hamstring', 12289, 0, 1, 100.0, 20, 20, 3),
         talent('Sweeping Strikes', 12292, 0, 2, 30.0, 30, 100, 3),
         talent('Piercing Howl', 12323, 0, 3, 100.0, 100, 100, 1)], 100, 'EU PvP'))

    write_json(raw, 'gear_warrior_arms.json', {'cls': 'warrior', 'spec': 'arms', 'kind': 'gear',
                                               'pops': {'all_60': [['Head', 'Lionheart Helm', 'item=12640', 37.5, 75, 200]]}})
    write_json(raw, 'pvp-build-warrior-arms.json', {
        'url': '/forever/warrior/arms/pvp', 'cls': 'warrior', 'spec': 'arms', 'kind': 'pvp_build',
        'splits': [['31/20/0', 62.5, 125, 200], ['20/31/0', 12.5, 25, None]],
        'stat_tokens': ['Strength', '245', '›', 'Agility', '136', '≈', 'Stamina', '(about equal)', '132'],
        'gear': [['Head', 'Lionheart Helm', 26.0, 25, 98]]})
    for cls, spec in build_specs:
        if (cls, spec) == ('warrior', 'arms'):
            continue
        write_json(raw, f'pvp-build-{cls}-{spec}.json', {
            'url': f'/forever/{cls}/{spec}/pvp', 'cls': cls, 'spec': spec, 'kind': 'pvp_build',
            'splits': [['30/21/0', 50.0, 5, 10]],
            'stat_tokens': ['Strength', '100'],
            'gear': [['Head', 'Test Helm', 10.0, 1, 10]]})
    write_json(raw, 'gear_pvp_warrior_arms_us-pvp.json', {'cls': 'warrior', 'spec': 'arms', 'kind': 'gear', 'ruleset': 'US PvP',
                                                          'pops': {'all_60': [['Head', 'Lionheart Helm', 'item=12640', 95.0, 95, 100]]}})
    write_json(raw, 'enchants_pvp_warrior_arms_us-pvp.json', {'cls': 'warrior', 'spec': 'arms', 'kind': 'enchants', 'ruleset': 'US PvP',
                                                              'pops': {'all_60': [['Head', 'Lesser Arcanum', 'ench=1234', 99.0, 99, 100]]}})
    return trees


def run_convert(convert, raw, out, trees, threshold=15.0, levels='60'):
    convert.convert(raw, out, trees, threshold, levels)


def main():
    convert = load_convert()
    base = tempfile.mkdtemp(prefix='aotc-pvp-test-')
    try:
        raw = os.path.join(base, 'raw')
        os.makedirs(raw)
        trees = build_fixture(raw, convert.PVP_BUILD_SPECS)
        out = os.path.join(base, 'out')
        run_convert(convert, raw, out, trees)

        # the default files: exactly as before, no ruleset column, no PvP rows
        check(header_of(os.path.join(out, 'talent-picks.csv')) == convert.PICKS_HEADER, 'talent-picks.csv keeps its header')
        check('ruleset' not in header_of(os.path.join(out, 'talent-picks.csv')), 'talent-picks.csv has no ruleset column')
        picks = read_csv(os.path.join(out, 'talent-picks.csv'))
        check(len(picks) == 7, f'talent-picks.csv holds only the default dump (5 at 60 + 2 at all levels, got {len(picks)})')
        check(all(r['levels'] in ('60', 'all') for r in picks), 'default picks carry both level groups')
        check(len(read_csv(os.path.join(out, 'talent-splits-60.csv'))) == 1, 'splits come from the default dump once')
        check(len(read_csv(os.path.join(out, 'talent-tree-points.csv'))) == 2, 'tree points from the default dump')
        check(header_of(os.path.join(out, 'gear-60.csv')) == convert.GEAR_HEADER, 'gear-60.csv keeps its header')
        gear = read_csv(os.path.join(out, 'gear-60.csv'))
        check(len(gear) == 1 and gear[0]['pct'] == '37.5', 'gear-60.csv holds the default dump only')
        check(not os.path.exists(os.path.join(out, 'enchants-60.csv')), 'no default enchant dump, no enchants-60.csv')

        # PvP rows: a ruleset column, one row per ruleset, matched to our trees as well
        pvp_path = os.path.join(out, 'talent-picks-pvp.csv')
        check(os.path.exists(pvp_path), 'talent-picks-pvp.csv written')
        check(header_of(pvp_path) == convert.PVP_PICKS_HEADER, 'talent-picks-pvp.csv header has ruleset after spec')
        pvp = read_csv(pvp_path)
        check(len(pvp) == 13, f'5 talents in US PvP and 4 in EU at 60 + 2 talents x 2 at all levels (13 rows, got {len(pvp)})')
        check(sorted(set(r['ruleset'] for r in pvp)) == ['EU PvP', 'US PvP'], 'each row names its ruleset')
        ms = [r for r in pvp if r['talent'] == 'Mortal Strike' and r['levels'] == '60']
        check(len(ms) == 2 and sorted(r['pick_pct'] for r in ms) == ['90.0', '95.0'], 'PvP rows keep their own percentages')
        check(all(r['our_trait_node'] == '105967' for r in ms), 'PvP talents are matched to our trees too')
        check(ms[0]['levels'] == '60' and ms[0]['spec'] == 'arms', 'PvP rows keep class, spec and level group')
        unmatched = read_csv(os.path.join(out, 'talent-unmatched.csv'))
        check([r['talent'] for r in unmatched] == ['Sweeping Strikes'], 'a PvP-only unmatched talent is listed once')

        check(not os.path.exists(os.path.join(out, 'gear-pvp.csv')),
              'a PvP gear dump is ignored: the site has no ruleset control on gear pages')
        check(not os.path.exists(os.path.join(out, 'enchants-pvp.csv')),
              'a PvP enchant dump is ignored: the site has no ruleset control on enchant pages')

        # a refresh removes the retired per-ruleset gear and enchant CSVs, so a stale file cannot survive it
        out_retired = os.path.join(base, 'out-retired')
        os.makedirs(out_retired)
        for name in ('gear-pvp.csv', 'enchants-pvp.csv'):
            with open(os.path.join(out_retired, name), 'w', encoding='utf-8') as f:
                f.write('stale\n')
        with open(os.path.join(out_retired, 'notes.txt'), 'w', encoding='utf-8') as f:
            f.write('keep\n')
        run = subprocess.run([sys.executable, CONVERT, raw, out_retired, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a refresh into a directory holding retired files succeeds')
        check(not os.path.exists(os.path.join(out_retired, 'gear-pvp.csv')),
              'a refresh removes the retired gear-pvp.csv')
        check(not os.path.exists(os.path.join(out_retired, 'enchants-pvp.csv')),
              'a refresh removes the retired enchants-pvp.csv')
        check(os.path.exists(os.path.join(out_retired, 'notes.txt')), 'a refresh leaves other files alone')
        check('removed retired gear-pvp.csv' in run.stdout, 'the run says it removed the retired gear file')
        check('removed retired enchants-pvp.csv' in run.stdout, 'the run says it removed the retired enchant file')

        # the PvP Build page: splits, stat priority and gear of the top 100 by K/D, one row per value
        build_path = os.path.join(out, 'pvp-build.csv')
        check(os.path.exists(build_path), 'pvp-build.csv written from the build dump')
        check(header_of(build_path) == convert.PVP_BUILD_HEADER, 'pvp-build.csv has the class/spec/kind/slot header')
        check('ruleset' not in header_of(build_path), 'pvp-build.csv has no ruleset column: the page mixes rulesets')
        build = read_csv(build_path)
        check(len(build) == 6 + 26 * 3,
              f'the detailed dump (6 rows) plus 26 minimal specs (3 each, got {len(build)})')
        arms = [r for r in build if r['class'] == 'warrior' and r['spec'] == 'arms']
        split_row = [r for r in arms if r['kind'] == 'talent_split']
        check(split_row[0]['slot'] == '31/20/0' and split_row[0]['pct'] == '62.5' and split_row[0]['count'] == '125'
              and split_row[0]['total'] == '200', 'a talent split keeps its split, share, characters and total')
        check(split_row[1]['total'] == '', 'a split without a stated total leaves it empty')
        stats = [r for r in arms if r['kind'] == 'stat_priority']
        check(stats[0]['slot'] == '1' and stats[0]['item'] == 'Strength' and stats[0]['pct'] == '245',
              'stat priority keeps its order, stat and weight')
        check([r['item'] for r in stats] == ['Strength', 'Agility', 'Stamina'], 'every stat priority row is kept')
        gear_build = [r for r in arms if r['kind'] == 'gear']
        check(gear_build[0]['slot'] == 'Head' and gear_build[0]['item'] == 'Lionheart Helm'
              and gear_build[0]['pct'] == '26.0' and gear_build[0]['count'] == '25' and gear_build[0]['total'] == '98',
              'a build gear row keeps slot, item, share, characters and total')
        check(not os.path.exists(os.path.join(out, 'stat-priority-60.csv')),
              'the build page writes no all-realm stat priority file')

        # the diff: level 60, weighted by eligible characters, threshold 15 points
        md_path = os.path.join(out, 'pvp-talent-diff.md')
        check(os.path.exists(md_path), 'pvp-talent-diff.md written')
        md = open(md_path, encoding='utf-8').read()
        check('## Warrior — arms' in md, 'the diff has a table per spec')
        check('| Piercing Howl | 15.0% | 95.0% | +80.0 | 200 | 2 |' in md, 'Piercing Howl: weighted PvP 95% vs 15%, +80 points')
        check('| Sweeping Strikes | 70.0% | 25.0% | -45.0 | 200 | 2 |' in md, 'Sweeping Strikes: 25% vs 70%, -45 points')
        check('Improved Hamstring' not in md,
              'Improved Hamstring is 54.5% weighted (not the 75% mean of the two rulesets): 14.5 points is below 15')
        check('Mortal Strike' not in md, 'a 2.5-point difference stays out of the diff')
        check('Execute' not in md, 'a difference of exactly 15.0 points is not more than the 15-point threshold')
        check(md.index('Piercing Howl') < md.index('Sweeping Strikes'), 'the largest difference comes first')
        check('2 talents' in md, 'the header counts the talents above the threshold')

        # threshold is configurable, and the level group too
        out50 = os.path.join(base, 'out50')
        run_convert(convert, raw, out50, trees, threshold=50.0)
        md50 = open(os.path.join(out50, 'pvp-talent-diff.md'), encoding='utf-8').read()
        check('Piercing Howl' in md50 and 'Sweeping Strikes' not in md50, 'a 50-point threshold keeps only +80')
        check('1 talent' in md50, 'the 50-point run counts one talent')
        check('15.0% | 95.0% | +80.0' in md50, 'the 50-point threshold does not change the numbers')
        out10 = os.path.join(base, 'out10')
        run_convert(convert, raw, out10, trees, threshold=10.0)
        md10 = open(os.path.join(out10, 'pvp-talent-diff.md'), encoding='utf-8').read()
        check('Improved Hamstring' in md10 and 'Execute' in md10 and '4 talents' in md10,
              'a 10-point threshold adds the 14.5-point and 15.0-point talents')
        out_all = os.path.join(base, 'out-all')
        run_convert(convert, raw, out_all, trees, levels='all')
        md_all = open(os.path.join(out_all, 'pvp-talent-diff.md'), encoding='utf-8').read()
        check('Mortal Strike' in md_all and 'Piercing Howl' not in md_all,
              'the compare uses the chosen level group: at all levels Mortal Strike is the one that differs')

        # a PvP talent dump without its ruleset is skipped, not filed as PvP
        raw2 = os.path.join(base, 'raw2')
        os.makedirs(raw2)
        trees2 = build_fixture(raw2, convert.PVP_BUILD_SPECS)
        for other in ('talents_pvp_warrior_arms_eu-pvp.json', 'gear_pvp_warrior_arms_us-pvp.json',
                      'enchants_pvp_warrior_arms_us-pvp.json'):
            os.remove(os.path.join(raw2, other))
        dump = json.load(open(os.path.join(raw2, 'talents_pvp_warrior_arms_us-pvp.json'), encoding='utf-8'))
        del dump['ruleset']
        write_json(raw2, 'talents_pvp_warrior_arms_us-pvp.json', dump)
        out2 = os.path.join(base, 'out2')
        run_convert(convert, raw2, out2, trees2)
        check(not os.path.exists(os.path.join(out2, 'talent-picks-pvp.csv')), 'an unruleset PvP dump writes no PvP file')
        check(not os.path.exists(os.path.join(out2, 'pvp-talent-diff.md')), 'and no diff')

        # a PvP-only raw directory keeps the all-realm files the out directory already has
        raw3 = os.path.join(base, 'raw3')
        os.makedirs(raw3)
        for name in ('talents_pvp_warrior_arms_us-pvp.json', 'talents_pvp_warrior_arms_eu-pvp.json'):
            shutil.copy(os.path.join(raw, name), os.path.join(raw3, name))
        out4 = os.path.join(base, 'out4')
        shutil.copytree(out, out4)
        before = open(os.path.join(out4, 'talent-picks.csv'), encoding='utf-8').read()
        run_convert(convert, raw3, out4, trees)
        check(open(os.path.join(out4, 'talent-picks.csv'), encoding='utf-8').read() == before,
              'a PvP-only raw directory leaves the existing all-realm CSV alone')
        check('Piercing Howl' in open(os.path.join(out4, 'pvp-talent-diff.md'), encoding='utf-8').read(),
              'and the diff compares against that existing file')

        # only the four PvP rulesets are accepted, and a dump's name must carry its ruleset
        raw5 = os.path.join(base, 'raw5')
        shutil.copytree(raw, raw5)
        for name in ('talents_pvp_warrior_arms_us-pvp.json', 'talents_pvp_warrior_arms_eu-pvp.json',
                     'gear_pvp_warrior_arms_us-pvp.json', 'enchants_pvp_warrior_arms_us-pvp.json'):
            os.remove(os.path.join(raw5, name))
        write_json(raw5, 'talents_pvp_warrior_arms_us-normal.json',
                   dict(json.load(open(os.path.join(raw, 'talents_pvp_warrior_arms_us-pvp.json'), encoding='utf-8')), ruleset='US Normal'))
        write_json(raw5, 'talents_pvp_warrior_arms_eu-roleplay.json',
                   dict(json.load(open(os.path.join(raw, 'talents_pvp_warrior_arms_eu-pvp.json'), encoding='utf-8')), ruleset='EU Roleplay'))
        out5 = os.path.join(base, 'out5')
        run = subprocess.run([sys.executable, CONVERT, raw5, out5, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a run with Normal and Roleplay dumps does not fail')
        check(not os.path.exists(os.path.join(out5, 'talent-picks-pvp.csv')),
              'Normal and Roleplay dumps write no PvP rows')
        check('is not one of US PvP, EU PvP, KR PvP, TW PvP' in run.stdout, 'the run says why a Normal dump was skipped')
        check(not os.path.exists(os.path.join(out5, 'pvp-talent-diff.md')), 'and no diff')

        # a dump whose file name names another ruleset is refused too
        raw6 = os.path.join(base, 'raw6')
        shutil.copytree(raw, raw6)
        for name in ('talents_pvp_warrior_arms_us-pvp.json', 'talents_pvp_warrior_arms_eu-pvp.json',
                     'gear_pvp_warrior_arms_us-pvp.json', 'enchants_pvp_warrior_arms_us-pvp.json'):
            os.remove(os.path.join(raw6, name))
        write_json(raw6, 'talents_pvp_warrior_arms_kr-pvp.json',
                   dict(json.load(open(os.path.join(raw, 'talents_pvp_warrior_arms_us-pvp.json'), encoding='utf-8')), ruleset='US PvP'))
        out6 = os.path.join(base, 'out6')
        run = subprocess.run([sys.executable, CONVERT, raw6, out6, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a run with a mismatched dump name does not fail')
        check(not os.path.exists(os.path.join(out6, 'talent-picks-pvp.csv')), 'a dump named for another ruleset is skipped')
        check('file name does not end with the ruleset us-pvp' in run.stdout, 'the run names the file-name mismatch')

        # an accepted dump's label is written in its canonical form
        raw7 = os.path.join(base, 'raw7')
        shutil.copytree(raw, raw7)
        for name in ('talents_pvp_warrior_arms_us-pvp.json', 'talents_pvp_warrior_arms_eu-pvp.json',
                     'gear_pvp_warrior_arms_us-pvp.json', 'enchants_pvp_warrior_arms_us-pvp.json'):
            os.remove(os.path.join(raw7, name))
        write_json(raw7, 'talents_pvp_warrior_arms_tw-pvp.json',
                   dict(json.load(open(os.path.join(raw, 'talents_pvp_warrior_arms_us-pvp.json'), encoding='utf-8')), ruleset='tw pvp'))
        out7 = os.path.join(base, 'out7')
        run_convert(convert, raw7, out7, trees)
        rows7 = read_csv(os.path.join(out7, 'talent-picks-pvp.csv'))
        check(rows7 and set(r['ruleset'] for r in rows7) == {'TW PvP'}, 'a lower-case ruleset is written canonically')

        # the command line the README gives
        out3 = os.path.join(base, 'out3')
        run = subprocess.run([sys.executable, CONVERT, raw, out3, trees, '--pvp-threshold', '50'],
                             capture_output=True, text=True)
        check(run.returncode == 0, 'convert.py runs from the command line (%s)' % run.returncode)
        check(run.returncode == 0 and '1 talent' in open(os.path.join(out3, 'pvp-talent-diff.md'), encoding='utf-8').read(),
              '--pvp-threshold reaches the diff')
        check('missing PvP captures' not in run.stdout,
              'a raw directory without run.json reports no missing captures')

        # each receiver session gets a fresh run folder: a refused capture leaves nothing for a later convert
        recv = load_recv()
        runs = os.path.join(base, 'recv-runs')
        first = recv.run_dir(runs, '20260101-120000')
        second = recv.run_dir(runs, '20260101-120000')
        check(os.path.isdir(first) and os.path.isdir(second) and first != second,
              'each receiver session gets its own run folder')
        check(os.path.basename(second) == 'run-20260101-120000-2',
              'a second session in the same second gets its own folder (%s)' % os.path.basename(second))

        # converting one run folder reads only that run's dumps
        old = os.path.join(runs, 'run-20260101-100000')
        new = os.path.join(runs, 'run-20260101-110000')
        os.makedirs(old)
        os.makedirs(new)
        shutil.copy(os.path.join(raw, 'talents_pvp_warrior_arms_us-pvp.json'), old)
        shutil.copy(os.path.join(raw, 'talents_pvp_warrior_arms_eu-pvp.json'), new)
        out8 = os.path.join(base, 'out8')
        run_convert(convert, new, out8, trees)
        rows8 = read_csv(os.path.join(out8, 'talent-picks-pvp.csv'))
        check(rows8 and set(r['ruleset'] for r in rows8) == {'EU PvP'},
              'a convert of one run folder holds only that run\'s dumps, never the earlier run\'s')

        # the declarations of every pass started in the folder together name the captures it does not hold
        declared = os.path.join(runs, 'run-20260101-130000')
        os.makedirs(declared)
        shutil.copy(os.path.join(raw, 'talents_pvp_warrior_arms_us-pvp.json'), declared)
        write_json(declared, 'run-20260101t130000000z.json',
                   {'pvp': True, 'started': '2026-01-01T13:00:00Z', 'rulesets': ['US PvP'], 'kinds': ['talents'],
                    'pairs': [['warrior', 'arms']]})
        write_json(declared, 'run-20260101t131000000z.json',
                   {'pvp': True, 'started': '2026-01-01T13:10:00Z', 'rulesets': ['KR PvP'], 'kinds': ['talents'],
                    'pairs': [['warrior', 'arms']]})
        out9 = os.path.join(base, 'out9')
        run = subprocess.run([sys.executable, CONVERT, declared, out9, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a run with a missing capture still converts')
        check('missing PvP captures (1): talents_pvp_warrior_arms_kr-pvp.json' in run.stdout,
              'the run names the declared capture it does not hold, from any of its passes')
        check('PvP rulesets with dumps in this run: US PvP' in run.stdout,
              'the run names the rulesets its dumps cover')
        empty = os.path.join(base, 'empty-run')
        os.makedirs(empty)
        declared_only = [{'pvp': True, 'rulesets': ['US PvP'], 'kinds': ['talents'],
                          'pairs': [['warrior', 'arms']], 'builds': [['warrior', 'arms']]}]
        check(convert.missing_pvp(empty, declared_only) ==
              ['pvp-build-warrior-arms.json', 'talents_pvp_warrior_arms_us-pvp.json'],
              'a declared PvP build page with no dump is listed as missing')

        # pvp-build.csv is the whole site's build data: only a run that read every spec replaces it
        raw10 = os.path.join(base, 'raw10')
        os.makedirs(raw10)
        shutil.copy(os.path.join(raw, 'pvp-build-warrior-arms.json'), raw10)
        out10b = os.path.join(base, 'out10b')
        run = subprocess.run([sys.executable, CONVERT, raw10, out10b, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a narrow build run converts without failing')
        check(not os.path.exists(os.path.join(out10b, 'pvp-build.csv')),
              'a one-spec build run writes no pvp-build.csv')
        check(not os.path.exists(os.path.join(out10b, 'talent-picks.csv')),
              'a build-only run writes no all-realm talent file')
        check('kept pvp-build.csv' in run.stdout and '26 specs not read' in run.stdout,
              'a one-spec run says it kept the file and which specs it did not read')

        out_partial = os.path.join(base, 'out-partial')
        shutil.copytree(out, out_partial)
        before_build = open(os.path.join(out_partial, 'pvp-build.csv'), encoding='utf-8').read()
        run = subprocess.run([sys.executable, CONVERT, raw10, out_partial, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a one-spec refresh into a full directory does not fail')
        check(open(os.path.join(out_partial, 'pvp-build.csv'), encoding='utf-8').read() == before_build,
              'a narrow refresh never overwrites the committed pvp-build.csv')
        check(convert.PVP_BUILD_SPECS == tuple(dict.fromkeys(convert.PVP_BUILD_SPECS)) and len(convert.PVP_BUILD_SPECS) == 27,
              'the expected build coverage is the 27 site specs, once each')

        # a build dump whose talent-split section was not read does not count towards coverage either
        raw_unsplit = os.path.join(base, 'raw-unsplit')
        shutil.copytree(raw, raw_unsplit)
        for name in ('gear_pvp_warrior_arms_us-pvp.json', 'enchants_pvp_warrior_arms_us-pvp.json'):
            os.remove(os.path.join(raw_unsplit, name))
        dump = json.load(open(os.path.join(raw_unsplit, 'pvp-build-warrior-arms.json'), encoding='utf-8'))
        dump['splits'] = []
        write_json(raw_unsplit, 'pvp-build-warrior-arms.json', dump)
        out_unsplit = os.path.join(base, 'out-unsplit')
        shutil.copytree(out, out_unsplit)
        before_unsplit = open(os.path.join(out_unsplit, 'pvp-build.csv'), encoding='utf-8').read()
        run = subprocess.run([sys.executable, CONVERT, raw_unsplit, out_unsplit, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a run with an unsplit build dump does not fail')
        check(open(os.path.join(out_unsplit, 'pvp-build.csv'), encoding='utf-8').read() == before_unsplit,
              'a build dump without talent splits leaves the committed pvp-build.csv alone')
        check('1 without a section (pvp-build-warrior-arms.json: talent point splits)' in run.stdout,
              'the run names the build dump and section it could not use')

        # a full set of build filenames must not replace the CSV when a dump lacks a section: the rows of that
        # section would disappear for that spec while the file still looks complete
        raw_sec = os.path.join(base, 'raw-missing-section')
        shutil.copytree(raw, raw_sec)
        dump = json.load(open(os.path.join(raw_sec, 'pvp-build-warrior-arms.json'), encoding='utf-8'))
        dump['stat_tokens'] = []
        write_json(raw_sec, 'pvp-build-warrior-arms.json', dump)
        other = json.load(open(os.path.join(raw_sec, 'pvp-build-paladin-retribution.json'), encoding='utf-8'))
        other['gear'] = []
        write_json(raw_sec, 'pvp-build-paladin-retribution.json', other)
        out_sec = os.path.join(base, 'out-missing-section')
        shutil.copytree(out, out_sec)
        before_sec = open(os.path.join(out_sec, 'pvp-build.csv'), encoding='utf-8').read()
        run = subprocess.run([sys.executable, CONVERT, raw_sec, out_sec, trees], capture_output=True, text=True)
        check(run.returncode == 0, 'a run with a build dump missing a section does not fail')
        check(open(os.path.join(out_sec, 'pvp-build.csv'), encoding='utf-8').read() == before_sec,
              'a full set of build filenames with a dump missing a section leaves the committed pvp-build.csv alone')
        check('2 without a section' in run.stdout, 'the run counts every incomplete build dump')
        check('pvp-build-warrior-arms.json: stat priority' in run.stdout,
              'the run names a dump and the stat priority section it lacks')
        check('pvp-build-paladin-retribution.json: gear' in run.stdout,
              'the run names a second dump and the gear section it lacks')

        # a talent name with a pipe stays one Markdown cell
        md_pipe = convert.pvp_diff_markdown({('warrior', 'arms'): [('A | B', 10.0, 50.0, 40.0, 12, 2)]}, 15.0, '60', 1)
        check('| A \\| B | 10.0% | 50.0% | +40.0 | 12 | 2 |' in md_pipe,
              'a talent name with a pipe is escaped, not left to split the table row')
    finally:
        shutil.rmtree(base, ignore_errors=True)

    print('test_aotc_pvp: %d checks, %d failed' % (checks, len(failures)))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
