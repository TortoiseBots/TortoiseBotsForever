"""Turn the aotc.gg JSON dumps (scrape.js + recv.py) into the CSV files in forever/data/aotc/.

Usage: python3 -I convert.py <raw-dir> <out-dir> <talent-trees-csv> [--pvp-threshold 15] [--pvp-levels 60]

recv.py saves one receiver session into its own run folder (run-<UTC timestamp>) and the scraper writes one
run-<stamp>.json declaration per pass started there, so converting a folder reads only the dumps of that session: a
refused or failed capture leaves nothing behind for a later convert to mix in. The declarations list what the pass
was about to read, so the converter can name the declared PvP captures the folder does not hold, and it prints the
rulesets the folder's dumps cover.

A default pass writes talents_<class>_<spec>.json, gear_<class>_<spec>.json and the rest; a PvP pass writes
talents_pvp_<class>_<spec>_<ruleset>.json, each with a `ruleset` field. The site has its "Region and ruleset"
control on talents pages only, so a PvP pass has no gear or enchant dumps; any such dump in a folder is ignored.
Only the four PvP rulesets (US/EU/KR/TW PvP) are accepted, and a dump's file name must end with its own ruleset;
anything else (a Normal or Roleplay realm, a mismatched name) is skipped and printed, never filed as PvP. PvP
talent rows go to talent-picks-pvp.csv with a ruleset column, and pvp-talent-diff.md lists, per spec, the talents
whose level-60 pick rate on the PvP rulesets (all four together, weighted by characters) differs from the
all-realm data by more than the threshold (--pvp-levels picks another level group). Each spec's PvP Build page (the
top 100 characters by K/D, every ruleset mixed) goes to pvp-build.csv, one row per talent split, stat priority entry
and gear line. A convert removes the retired per-ruleset gear-pvp.csv and enchants-pvp.csv an earlier converter
wrote, so a stale file cannot survive a refresh.
"""
import argparse
import csv
import json
import re
import sys
from pathlib import Path

PVP_RULESETS = ['US PvP', 'EU PvP', 'KR PvP', 'TW PvP']
# Every spec the site has a PvP Build page for (scrape.js SPECS). pvp-build.csv is the whole site's build data, so a
# refresh replaces it only when it read them all: a narrow run must not shrink the committed file.
PVP_BUILD_SPECS = (
    ('paladin', 'retribution'), ('paladin', 'protection'), ('paladin', 'holy'),
    ('druid', 'feral'), ('druid', 'restoration'), ('druid', 'balance'),
    ('warrior', 'protection'), ('warrior', 'fury'), ('warrior', 'arms'),
    ('shaman', 'enhancement'), ('shaman', 'restoration'), ('shaman', 'elemental'),
    ('hunter', 'beast-mastery'), ('hunter', 'marksmanship'), ('hunter', 'survival'),
    ('priest', 'shadow'), ('priest', 'holy'), ('priest', 'discipline'),
    ('rogue', 'combat'), ('rogue', 'subtlety'), ('rogue', 'assassination'),
    ('mage', 'frost'), ('mage', 'arcane'), ('mage', 'fire'),
    ('warlock', 'affliction'), ('warlock', 'demonology'), ('warlock', 'destruction'),
)
BRACKETS = ['10–19', '20–29', '30–39', '40–49', '50–59', '60', 'All levels']
BR_OUT = {'10–19': '10-19', '20–29': '20-29', '30–39': '30-39', '40–49': '40-49', '50–59': '50-59', '60': '60', 'All levels': 'all'}

PICKS_HEADER = ['class', 'spec', 'levels', 'tab', 'tree', 'row', 'col', 'talent', 'spell_id', 'max_rank', 'pick_pct',
                'chars', 'eligible_chars', 'usual_rank', 'our_trait_node', 'our_talent_id', 'our_max_rank']
PVP_PICKS_HEADER = PICKS_HEADER[:2] + ['ruleset'] + PICKS_HEADER[2:]
GEAR_HEADER = ['class', 'spec', 'population', 'slot', 'name', 'wowhead_id', 'pct', 'chars', 'of_chars']
PVP_BUILD_HEADER = ['class', 'spec', 'kind', 'slot', 'item', 'pct', 'count', 'total']
# The sections every PvP Build page documents. A dump that yields no row for one of them may not replace the
# committed file: that spec would silently lose the section while the file still looks whole.
BUILD_SECTIONS = (('talent_split', 'talent point splits'), ('stat_priority', 'stat priority'), ('gear', 'gear'))
# An earlier converter wrote a gear and an enchant file per ruleset. The site has no ruleset control on those pages,
# so a refresh must not leave the old files behind: a stale one would read as ruleset-scoped PvP data.
RETIRED_PVP_FILES = ('gear-pvp.csv', 'enchants-pvp.csv')


def norm(s):
    return re.sub(r'[^a-z0-9]', '', s.lower())


def load_trees(trees_csv):
    """(class, normalised name) -> tree rows; one talent can sit in one tab only, so the first row wins."""
    ours = {}
    with Path(trees_csv).open(encoding='utf-8') as f:
        rows = [l for l in f if not l.startswith('#')]
    for r in csv.DictReader(rows):
        ours.setdefault((r['class'], norm(r['name'])), []).append(r)
    return ours


def write(out, name, header, rows):
    with (out / name).open('w', newline='', encoding='utf-8') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(header)
        w.writerows(rows)
    print(f'{name}: {len(rows)} rows')


def drop_retired(out):
    """Remove the per-ruleset gear and enchant CSVs an earlier converter wrote; a refresh must never leave them."""
    for name in RETIRED_PVP_FILES:
        p = out / name
        if p.exists():
            p.unlink()
            print(f'removed retired {name}: the site has no per-ruleset gear or enchant pages')


def default_dumps(raw, prefix):
    """The default pass's dumps for one page kind, never the PvP ones."""
    return [p for p in sorted(raw.glob(f'{prefix}_*.json')) if not p.name.startswith(f'{prefix}_pvp_')]


def pvp_dumps(raw, prefix):
    return sorted(raw.glob(f'{prefix}_pvp_*.json'))


def slug(s):
    """The file-name form of a ruleset label, as scrape.js builds it (US PvP -> us-pvp)."""
    return re.sub(r'[^a-z0-9]+', '-', s.lower()).strip('-')


def canon_ruleset(name):
    """The canonical label of a PvP ruleset, or '' when `name` is not one of the four."""
    return {norm(r): r for r in PVP_RULESETS}.get(norm(str(name or '')))


def declared_runs(raw):
    """The PvP scopes scrape.js declared in this run folder: one document per pass started there (run-*.json)."""
    declared = []
    for p in sorted(Path(raw).glob('run*.json')):
        try:
            d = json.loads(p.read_text(encoding='utf-8'))
        except (OSError, ValueError):
            print(f'{p.name}: unreadable, its missing PvP captures are not reported')
            continue
        if d.get('pvp'):
            declared.append(d)
    return declared


def missing_pvp(raw, declared):
    """The declared PvP captures this run folder holds no dump for: a page the scraper refused or never reached."""
    raw = Path(raw)
    want = set()
    for run in declared:
        for name_in in run.get('rulesets') or []:
            canon = canon_ruleset(name_in)
            if not canon:
                continue
            for kind in run.get('kinds') or []:
                for cls, spec in run.get('pairs') or []:
                    want.add(f'{kind}_pvp_{cls}_{spec}_{slug(canon)}.json')
        for cls, spec in run.get('builds') or []:
            want.add(f'pvp-build-{cls}-{spec}.json')
    return sorted(n for n in want if not (raw / n).exists())


def ruleset_of(dump, path):
    """The dump's canonical PvP ruleset, or '' when the dump must be skipped.

    Only the four PvP rulesets are valid, and the file name must carry the same ruleset: a dump labelled Normal or
    Roleplay, or one whose name says another ruleset, is printed and left out of every PvP file.
    """
    ruleset = (dump.get('ruleset') or '').strip()
    if not ruleset:
        print(f'{path.name}: no ruleset field, skipped')
        return ''
    canon = canon_ruleset(ruleset)
    if not canon:
        print(f'{path.name}: ruleset {ruleset!r} is not one of {", ".join(PVP_RULESETS)}, skipped')
        return ''
    if not path.stem.endswith('_' + slug(canon)):
        print(f'{path.name}: file name does not end with the ruleset {slug(canon)}, skipped')
        return ''
    return canon


def talent_rows(d, ours, ruleset=None):
    """Rows of one talent dump: (picks, tree averages, splits, unmatched talents)."""
    cls, spec = d['cls'], d['spec']
    picks, avgs, splits, unmatched = [], [], [], set()
    for br in BRACKETS:
        b = d['brackets'].get(br)
        if not b:
            continue
        for ti, tree in enumerate(b['trees']):
            m = re.match(r'Average ([\d.]+) points in (.+?) over ([\d,]+) characters', tree['avg'] or '')
            tree_name = m.group(2) if m else f'tree{ti}'
            if m:
                avgs.append([cls, spec, BR_OUT[br], ti, tree_name, m.group(1), m.group(3).replace(',', '')])
            for name, spell, row, col, pct, chars, elig, usual, mx in tree['t']:
                # rare labels the page script left raw: "<0.1%: 3 of N ..." and "no character with enough points"
                lm = re.match(r'^(.*?): (?:<?([\d.]+)%: ([\d,]+) of ([\d,]+) characters with enough points(?:, usual rank (\d+) of (\d+))?|no character with enough points)$', name)
                if lm and pct is None:
                    name = lm.group(1)
                    if lm.group(2):
                        chars, elig = int(lm.group(3).replace(',', '')), int(lm.group(4).replace(',', ''))
                        pct = round(100.0 * chars / elig, 3) if elig else 0
                        usual = int(lm.group(5) or 0)
                        mx = int(lm.group(6)) if lm.group(6) else mx
                    else:
                        pct, chars, elig, usual = 0, 0, 0, 0
                hit = ours.get((cls, norm(name)))
                node = hit[0]['node'] if hit else ''
                tid = hit[0]['talent_id'] if hit else ''
                our_max = hit[0]['max_rank'] if hit else ''
                if not hit:
                    unmatched.add((cls, tree_name, name, spell))
                picks.append([cls, spec] + ([ruleset] if ruleset else []) +
                             [BR_OUT[br], ti, tree_name, row, col, name, spell, mx, pct, chars, elig, usual, node, tid, our_max])
    for split, pct, chars in d['brackets'].get('60', {}).get('splits', []):
        splits.append([cls, spec, split, pct, chars])
    return picks, avgs, splits, unmatched


def gear_rows(d):
    """Rows of one gear or enchant dump (both populations)."""
    rows = []
    for pop, entries in d['pops'].items():
        for slot, name, item_id, pct, chars, total in entries:
            sm = re.match(r'^(.*?)(\d+) pieces$', slot)
            if sm:  # item set bonus rows: the heading glues the set name and its size
                slot = f'Set: {sm.group(1)} ({sm.group(2)} pieces)'
            rows.append([d['cls'], d['spec'], pop, slot, name, item_id, pct, chars, total])
    return rows


def stat_rows(cls, spec, tokens):
    """Stat priority rows from the page's tokens: "Healing 245 › Spell Power 136 ≈ Intellect (about equal) 132 › ...";
    "≈" ties a stat to the one before it."""
    rows = []
    order, tied, name = 0, False, None
    for tok in tokens:
        if tok == '≈':
            tied = True
        elif tok in ('›', '(about equal)'):
            continue
        elif re.fullmatch(r'\d+', tok) and name:
            if not tied:
                order += 1
            rows.append([cls, spec, order, name, tok, 'yes' if tied else ''])
            name, tied = None, False
        else:
            name = tok
    return rows


def build_missing_sections(dump):
    """The documented PvP Build sections the dump yields no row for: a capture missing one is unusable."""
    kinds = {row[2] for row in pvp_build_rows(dump)}
    return [label for kind, label in BUILD_SECTIONS if kind not in kinds]


def pvp_build_rows(d):
    """Rows of one PvP Build page: the top 100 characters of a spec by K/D, every ruleset mixed."""
    rows = []
    for split, pct, chars, total in d.get('splits') or []:
        rows.append([d['cls'], d['spec'], 'talent_split', split, '', pct, chars, '' if total is None else total])
    for row in stat_rows(d['cls'], d['spec'], d.get('stat_tokens') or []):
        rows.append([d['cls'], d['spec'], 'stat_priority', row[2], row[3], row[4], '', ''])
    for slot, item, pct, count, total in d.get('gear') or []:
        rows.append([d['cls'], d['spec'], 'gear', slot, item, pct, count, total])
    return rows


def pvp_diff_rows(out, threshold, levels):
    """Per (class, spec): talents whose PvP rate differs from the all-realm rate by more than `threshold` points.

    The PvP rate is the pick rate over every collected PvP ruleset at once, weighted by eligible characters, so a
    small ruleset cannot outweigh a large one. Returns (rows by spec, number of specs with a PvP row at `levels`).
    """
    all_csv, pvp_csv = out / 'talent-picks.csv', out / 'talent-picks-pvp.csv'
    if not pvp_csv.exists() or not all_csv.exists():
        return {}, 0
    base = {}
    with all_csv.open(encoding='utf-8') as f:
        for r in csv.DictReader(f):
            if r['levels'] != levels or not int(r['eligible_chars'] or 0):
                continue
            try:
                pct = float(r['pick_pct'])
            except (TypeError, ValueError):  # a page label convert.py could not parse: no rate, no comparison
                continue
            base[(r['class'], r['spec'], norm(r['talent']))] = (r['talent'], pct)
    totals = {}
    with pvp_csv.open(encoding='utf-8') as f:
        for r in csv.DictReader(f):
            if r['levels'] != levels:
                continue
            key = (r['class'], r['spec'], norm(r['talent']))
            agg = totals.setdefault(key, [r['talent'], 0, 0, set()])
            agg[1] += int(r['chars'] or 0)
            agg[2] += int(r['eligible_chars'] or 0)
            agg[3].add(r['ruleset'])
    specs = set((c, s) for (c, s, _) in totals)
    rows = {}
    for key, (name, chars, elig, rulesets) in totals.items():
        if not elig or key not in base:
            continue
        pvp_pct = 100.0 * chars / elig
        diff = pvp_pct - base[key][1]
        if abs(diff) <= threshold:
            continue
        rows.setdefault((key[0], key[1]), []).append((name, base[key][1], pvp_pct, diff, elig, len(rulesets)))
    for spec_rows in rows.values():
        spec_rows.sort(key=lambda r: (-abs(r[3]), r[0]))
    return rows, len(specs)


def pvp_diff_markdown(rows, threshold, levels, specs_seen):
    """The pvp-talent-diff.md text: one table per spec, largest difference first."""
    where = 'level 60' if levels == '60' else f'level group `{levels}`'
    lines = ['# PvP talent diff', '',
             f'Talents whose pick rate at {where} on the PvP rulesets differs from the all-realm data by more than '
             f'{threshold:g} percentage points. The PvP rate is every collected PvP ruleset together, weighted by '
             'eligible characters; a positive change means PvP players take the talent more. The all-realm file '
             'includes the PvP realms too, so the true gap between PvE and PvP realms is somewhat larger than shown. '
             'Generated by `forever/tools/aotc/convert.py` from `talent-picks.csv` and `talent-picks-pvp.csv`; do '
             'not edit.', '',
             f'{specs_seen} specs have PvP talent data at this level; {sum(len(r) for r in rows.values())} talents '
             f'are above the {threshold:g}-point threshold.', '']
    if not rows:
        lines += ['No talent differs by more than the threshold.', '']
        return '\n'.join(lines)
    for (cls, spec) in sorted(rows):
        lines += [f'## {cls.capitalize()} — {spec}', '',
                  '| Talent | All realms | PvP | Change | PvP chars | PvP rulesets |', '|---|---:|---:|---:|---:|---:|']
        for name, all_pct, pvp_pct, diff, chars, rulesets in rows[(cls, spec)]:
            cell = name.replace('|', '\\|')  # a pipe inside the cell would split the table row
            lines.append(f'| {cell} | {all_pct:.1f}% | {pvp_pct:.1f}% | {diff:+.1f} | {chars:,} | {rulesets} |')
        lines.append('')
    return '\n'.join(lines)


def convert(raw, out, trees_csv, pvp_threshold=15.0, pvp_levels='60'):
    raw, out = Path(raw), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    drop_retired(out)
    ours = load_trees(trees_csv)

    picks, avgs, splits, unmatched = [], [], [], set()
    for p in default_dumps(raw, 'talents'):
        d = json.loads(p.read_text(encoding='utf-8'))
        p_, a_, s_, miss = talent_rows(d, ours)
        picks += p_
        avgs += a_
        splits += s_
        unmatched |= miss
    # a PvP-only raw directory leaves the all-realm files alone (the compare then reads the committed ones)
    if picks:
        write(out, 'talent-picks.csv', PICKS_HEADER, picks)
        write(out, 'talent-tree-points.csv', ['class', 'spec', 'levels', 'tab', 'tree', 'avg_points', 'chars'], avgs)
        write(out, 'talent-splits-60.csv', ['class', 'spec', 'split', 'pct', 'chars'], splits)

    pvp_picks, pvp_seen = [], set()
    for p in pvp_dumps(raw, 'talents'):
        d = json.loads(p.read_text(encoding='utf-8'))
        ruleset = ruleset_of(d, p)
        if not ruleset:
            continue
        p_, _, _, miss = talent_rows(d, ours, ruleset)
        pvp_picks += p_
        pvp_seen.add(ruleset)
        unmatched |= miss
    if pvp_picks:
        write(out, 'talent-picks-pvp.csv', PVP_PICKS_HEADER, pvp_picks)
    write(out, 'talent-unmatched.csv', ['class', 'tree', 'talent', 'spell_id'], sorted(unmatched))

    # the PvP Build pages: one per spec, the top 100 characters by K/D across every ruleset (not per ruleset)
    build_rows, build_specs, incomplete = [], set(), []
    for p in sorted(raw.glob('pvp-build-*.json')):
        d = json.loads(p.read_text(encoding='utf-8'))
        build_specs.add((d['cls'], d['spec']))
        missing = build_missing_sections(d)
        if missing:
            incomplete.append(f'{p.name}: {", ".join(missing)}')
            continue
        build_rows += pvp_build_rows(d)
    unread = [f'{cls}/{spec}' for cls, spec in PVP_BUILD_SPECS if (cls, spec) not in build_specs]
    if build_rows and not incomplete and not unread:
        write(out, 'pvp-build.csv', PVP_BUILD_HEADER, build_rows)
    elif build_rows or incomplete:
        why = []
        if incomplete:
            why.append(f'{len(incomplete)} without a section ({"; ".join(incomplete)})')
        if unread:
            why.append(f'{len(unread)} specs not read ({", ".join(unread)})')
        print('kept pvp-build.csv: ' + '; '.join(why))

    # gear / enchants / stat priority (when present); the site offers no ruleset control there, so all PvP dump
    # names for these kinds (from an older folder) are ignored
    for kind in ('gear', 'enchants'):
        rows = []
        for p in default_dumps(raw, kind):
            rows += gear_rows(json.loads(p.read_text(encoding='utf-8')))
        if rows:
            write(out, f'{kind}-60.csv', GEAR_HEADER, rows)

    rows = []
    for p in default_dumps(raw, 'overview'):
        d = json.loads(p.read_text(encoding='utf-8'))
        rows += stat_rows(d['cls'], d['spec'], d['tokens'])
    if rows:
        write(out, 'stat-priority-60.csv', ['class', 'spec', 'order', 'stat', 'weight', 'about_equal_to_previous'], rows)

    p = raw / 'census.json'
    if p.exists():
        d = json.loads(p.read_text(encoding='utf-8'))
        t = d['text']
        write(out, 'census-levels.csv', ['level', 'chars'], d['levels'])
        num = lambda s: int(s.replace(',', ''))
        lvl60 = {m.group(1).lower(): (num(m.group(2)), m.group(3)) for m in re.finditer(r'\n(\w+)\n\n([\d,]+)\n([\d.]+)%', t.split('Level 60 by class')[1].split('WoW Forever race distribution')[0])}
        rows = []
        for m in re.finditer(r'\n(\w+)\n: Alliance ([\d.]+)% \(([\d,]+)\), Horde ([\d.]+)% \(([\d,]+)\)', t):
            cls = m.group(1).lower()
            a, h = num(m.group(3)), num(m.group(5))
            rows.append([cls, a + h, a, h, *lvl60.get(cls, ('', ''))])
        write(out, 'census-classes.csv', ['class', 'chars', 'alliance', 'horde', 'chars_60', 'pct_of_class_at_60'], rows)
        female = {}
        for part in ('By class, female share', 'By race, female share'):
            seg = t.split(part)[1].split('By race, female share' if 'class' in part else 'Classes and races')[0]
            for m in re.finditer(r'\n([A-Za-z ]+)\n([\d.]+)%', seg):
                female[m.group(1).strip()] = m.group(2)
        rows = []
        for fac in ('Alliance', 'Horde'):
            seg = t.split('Races by faction')[1].split('Classes and races by ruleset')[0]
            seg = seg.split(fac + '\n')[1].split('Horde\n')[0] if fac == 'Alliance' else seg.split('\nHorde\n')[1]
            for m in re.finditer(r'\n([A-Za-z ]+)\n\n([\d.]+)%\n', seg):
                rows.append([m.group(1).strip(), fac.lower(), m.group(2), female.get(m.group(1).strip(), '')])
        write(out, 'census-races.csv', ['race', 'faction', 'pct_of_faction', 'female_pct'], rows)
        write(out, 'census-class-gender.csv', ['class', 'female_pct'],
              [[c.lower(), female[c]] for c in ('Priest', 'Druid', 'Mage', 'Hunter', 'Rogue', 'Warlock', 'Shaman', 'Paladin', 'Warrior') if c in female])
        rows = []
        for title, kind in (('Most played pairings', 'most'), ('Least played pairings', 'least')):
            seg = t.split(title)[1].split('Least played pairings' if kind == 'most' else 'New to Forever')[0]
            for m in re.finditer(r'\n(\d+)\n\n([A-Za-z ]+?)\n\n(?:NEW\n)?([\d.]+)%\n([\d.]+k)', seg):
                rows.append([kind, m.group(1), m.group(2), m.group(3), m.group(4)])
        write(out, 'census-race-class-pairs.csv', ['list', 'rank', 'pair', 'pct_of_all', 'chars'], rows)

    p = raw / 'page_stats.json'
    if p.exists():
        t = json.loads(p.read_text(encoding='utf-8'))['text']
        rows = []
        for mode in ('Normal', 'PvP'):
            seg = t.split('Causes of death: Normal vs PvP')[1].split('How players travel')[0].split('\n' + mode + '\n')[1]
            for m in re.finditer(r'(Monsters|Other players|Dungeons and raids|Environment): (\d+)% \(([\d,]+) deaths\)', seg):
                rows.append(['death_cause_' + mode.lower(), m.group(1), m.group(2), m.group(3).replace(',', '')])
                if m.group(1) == 'Environment':
                    break
        seg = t.split('How players travel')[1].split('New WoW Forever bosses')[0]
        rows += [['travel', m.group(1), m.group(2), ''] for m in re.finditer(r'\n([A-Z][a-z ]+)\n([\d.]+)%', seg)]
        seg = t.split('What players consume')[1]
        rows += [['consume', m.group(1), m.group(2), ''] for m in re.finditer(r'\n([A-Z][a-z ]+)\n([\d.]+)%', seg)]
        fav = re.search(r'Favorite bandage: (.*)', seg)
        if fav:
            rows += [['bandage', m.group(1).strip(), m.group(2), ''] for m in re.finditer(r'([A-Za-z ]+?) (\d+)%', fav.group(1))]
        write(out, 'behaviour-stats.csv', ['what', 'name', 'pct', 'count'], rows)
        seg = t.split('New WoW Forever bosses')[1].split('What players consume')[0]
        rows = []
        for m in re.finditer(r'\n(.+?)\n([\d.]+)%', seg):
            glued = m.group(1).strip()  # "Edwin VanCleefDeadmines": the instance starts at the last lower-to-upper step
            cut = [i + 1 for i in range(len(glued) - 1) if glued[i].islower() and glued[i + 1].isupper()][-1]
            rows.append([glued[:cut], glued[cut:], m.group(2)])
        write(out, 'new-forever-bosses.csv', ['boss', 'instance', 'pct_of_characters_killed'], rows)

    p = raw / 'page_legacy_points.json'
    if p.exists():
        t = json.loads(p.read_text(encoding='utf-8'))['text']
        rows, group = [], ''
        lines = [l.strip() for l in t.split('How to earn Legacy Points')[2].split('\n') if l.strip()]
        for i, l in enumerate(lines):
            if i + 1 < len(lines) and re.match(r'^\d+ Legacy Points?$', lines[i + 1]):
                group = l
            elif re.match(r'^\d+ Legacy Points?$', l) or i + 1 >= len(lines):
                continue
            elif lines[i + 1].endswith('.') and not l.endswith('.'):
                rows.append([group, l, lines[i + 1]])
        write(out, 'legacy-achievements.csv', ['group', 'achievement', 'criteria'], rows)

    p = raw / 'population.json'
    if p.exists():
        d = json.loads(p.read_text(encoding='utf-8'))
        write(out, 'spec-population.csv', ['class', 'spec', 'pct_of_class_60', 'class_chars_60'], d['rows'])

    if pvp_picks:
        diff, specs_seen = pvp_diff_rows(out, pvp_threshold, pvp_levels)
        (out / 'pvp-talent-diff.md').write_text(pvp_diff_markdown(diff, pvp_threshold, pvp_levels, specs_seen), encoding='utf-8')
        print(f'pvp-talent-diff.md: {sum(len(r) for r in diff.values())} talents in {len(diff)} specs '
              f'above {pvp_threshold:g} points, {specs_seen} specs with PvP data at levels {pvp_levels}')

    if pvp_seen:
        print('PvP rulesets with dumps in this run: ' + ', '.join(sorted(pvp_seen)))
    missing = missing_pvp(raw, declared_runs(raw))
    if missing:
        print(f'missing PvP captures ({len(missing)}): ' + ', '.join(missing))


def main(argv=None):
    ap = argparse.ArgumentParser(description='Turn the aotc.gg JSON dumps into forever/data/aotc CSV files.')
    ap.add_argument('raw', help='the directory recv.py saved the JSON dumps in')
    ap.add_argument('out', help='output directory (forever/data/aotc)')
    ap.add_argument('trees_csv', help='forever/data/waterys/talent-trees-70959.csv')
    ap.add_argument('--pvp-threshold', type=float, default=15.0,
                    help='percentage points a PvP pick rate must differ from all realms to be listed (default 15)')
    ap.add_argument('--pvp-levels', default='60',
                    help="level group the PvP compare uses: '60' or 'all' (default 60)")
    a = ap.parse_args(argv)
    convert(a.raw, a.out, a.trees_csv, a.pvp_threshold, a.pvp_levels)


if __name__ == '__main__':
    main()
