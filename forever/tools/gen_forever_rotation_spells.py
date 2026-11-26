#!/usr/bin/env python3
"""Generate the committed spell-name proof for the Forever rotation rows.

    python3 forever/tools/gen_forever_rotation_spells.py <dbc dir> <in list> <out csv>

Reads the local client's `SpellName.db2` and `SkillLineAbility.db2` (build 70959) and, for every (class, action,
spell name) line of the input list, resolves the spell id whose SkillLineAbility row sits on that class's skill
lines, together with the skill line and the acquire method it found there. The DB2 files themselves are never
committed.

A name with no class skill-line row does not resolve. The input line must then say `live` and carry the id (the
hotfix-only case: no client row at all, or a talent/rune spell the client's SkillLineAbility table does not list);
the name proof for those is the live `.tb spells <bot>` line. A live id must be one the client's name table gives
that spell; when the name table has no row for it, another client table (`Spell.db2` keeps the hotfix-only row)
must list the id, so an id no table carries still fails. Any other unresolved line stops the run with exit 1.

Input columns:  class,action,spell_name,name_source,spell_id
Output columns: class,action,spell_name,spell_id,skill_line,acquire,name_source

`action` keeps the strategy row's action name (a row with a target suffix, e.g. "penance on party", keeps it).
"""
import csv
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'observability', 'scripts'))

NAME_SOURCE_DB2 = 'SpellName.db2 70959'
NAME_SOURCE_LIVE = 'live .tb spells'

# Other client spell tables; an id the name table lacks must still have one of these rows.
CARRIED_TABLES = ('Spell.db2', 'SpellCooldowns.db2', 'SpellCategories.db2')

# The client's class skill lines (SkillLine.dbc ids of the class line and its two talent trees).
CLASS_SKILL_LINES = {
    'warrior': (26, 256, 257),
    'paladin': (184, 267, 594),
    'hunter': (50, 163, 51),
    'rogue': (38, 39, 253),
    'priest': (56, 78, 613),
    'shaman': (373, 374, 375),
    'mage': (6, 8, 237),
    'warlock': (354, 355, 593),
    'druid': (134, 573, 574),
}


def spell_names(dbc_dir):
    """{lower-case name: [spell ids]} from SpellName.db2.

    The client keeps one string table per section, concatenated, and a record's string offset is counted from the
    start of the concatenated record area (the reader in tools/observability/scripts/gen_forever_art.py exposes
    the parsed pieces, not a working name accessor for this table).
    """
    from gen_forever_art import DB2Reader

    reader = DB2Reader(os.path.join(dbc_dir, 'SpellName.db2'))
    record_area = sum(section[2] for section in reader.sections) * reader.record_size
    strings = b''.join(
        reader.raw[section[1] + section[2] * reader.record_size:
                   section[1] + section[2] * reader.record_size + section[3]]
        for section in reader.sections)

    names = {}
    for index, (record_offset, record_id) in enumerate(reader.records):
        value = struct.unpack_from('<I', reader.raw, record_offset)[0]
        if not value:
            continue
        position = index * reader.record_size + value - record_area
        end = strings.index(b'\0', position)
        name = strings[position:end].decode('utf-8', 'replace')
        if record_id is None:
            record_id = reader.get_id(index)
        names.setdefault(name.lower(), []).append(record_id)
    return names


def ability_rows(dbc_dir):
    """[(skill_line, spell, acquire_method)] from SkillLineAbility.db2 (columns 3, 4 and 8)."""
    from gen_forever_art import DB2Reader

    reader = DB2Reader(os.path.join(dbc_dir, 'SkillLineAbility.db2'))
    rows = []
    for index in range(len(reader.records)):
        rows.append((reader.get_int(index, 3), reader.get_int(index, 4), reader.get_int(index, 8)))
    return rows


def carried_spell_ids(dbc_dir):
    """Every id the other client spell tables list, for a name the name table lacks.

    A hotfix-only spell still has its `Spell.db2` row (and often a cooldown or
    category row); the name table is the only one that can be missing. Only the
    tables the client ships are read, so a made-up id matches nothing.
    """
    from gen_forever_art import DB2Reader

    ids = set()
    for table in CARRIED_TABLES:
        path = os.path.join(dbc_dir, table)
        if not os.path.exists(path):
            continue
        reader = DB2Reader(path)
        for index in range(len(reader.records)):
            ids.add(reader.get_id(index))
    return ids


def live_id_proven(spell_name, spell_id, names, carried_ids=()):
    """True when a live line is consistent with the client tables.

    The `live` marker covers a name the client's SkillLineAbility table does not
    teach (talent/rune-learned) or does not carry at all (hotfix-only). When the
    client does name the spell, the id on the line must be one of that name's ids:
    a mistyped or unrelated id would otherwise bless a wrong spell, and an id the
    table gives another name fails the same way. A name the name table does not
    carry is accepted only when another client table lists the id
    (`carried_ids`), so a typo that no table knows still fails; no client table
    names such an id, so that row's name proof stays the live `.tb spells` line.
    """
    if spell_id in names.get(spell_name.lower(), ()):
        return True
    if spell_id in {named for name_ids in names.values() for named in name_ids}:
        return False
    return spell_id in carried_ids


def resolve_spell(spell_name, skill_lines, names, abilities):
    """(spell id, skill line, acquire method) for a name on the class's lines, or None.

    Several ranks may match; the lowest id is rank 1, the one a bot learns first.
    """
    ids = set(names.get(spell_name.lower(), ()))
    if not ids:
        return None
    hits = sorted((spell, line, acquire) for line, spell, acquire in abilities
                  if spell in ids and line in skill_lines)
    return hits[0] if hits else None


def generate(dbc_dir, in_list, out_csv):
    with open(in_list, encoding='utf-8', newline='') as handle:
        input_rows = list(csv.DictReader(handle))

    names = spell_names(dbc_dir)
    abilities = ability_rows(dbc_dir)
    carried_ids = carried_spell_ids(dbc_dir)

    output = []
    failed = []
    for row in input_rows:
        class_name = row['class'].strip().lower()
        action = row['action'].strip()
        spell_name = row['spell_name'].strip()
        source = row['name_source'].strip()
        if class_name not in CLASS_SKILL_LINES:
            failed.append('%s: unknown class %r' % (action, row['class']))
            continue

        if source == 'live':
            if not row.get('spell_id', '').strip():
                failed.append('%s: a live line needs a spell id' % action)
                continue
            spell_id = int(row['spell_id'])
            if not live_id_proven(spell_name, spell_id, names, carried_ids):
                failed.append('%s: live id %d is not "%s" in the client tables'
                              % (action, spell_id, spell_name))
                continue
            skill_line = ''
            acquire = ''
            name_source = NAME_SOURCE_LIVE
        else:
            resolved = resolve_spell(spell_name, CLASS_SKILL_LINES[class_name], names, abilities)
            if not resolved:
                failed.append('%s: "%s" has no %s skill-line row (mark the line live if the bot still has it)'
                              % (action, spell_name, class_name))
                continue
            spell_id, skill_line, acquire = resolved
            name_source = NAME_SOURCE_DB2

        output.append([row['class'].strip(), action, spell_name, spell_id, skill_line, acquire, name_source])

    if failed:
        for problem in failed:
            print('FAIL: ' + problem, file=sys.stderr)
        return 1

    with open(out_csv, 'w', encoding='utf-8', newline='') as handle:
        writer = csv.writer(handle, lineterminator='\n')
        writer.writerow(['class', 'action', 'spell_name', 'spell_id', 'skill_line', 'acquire', 'name_source'])
        writer.writerows(output)
    print('wrote %d rows to %s' % (len(output), out_csv))
    return 0


def main(argv):
    if len(argv) == 2 and argv[1] in ('-h', '--help'):
        print(__doc__.strip())
        return 0
    if len(argv) != 4:
        print(__doc__.strip().splitlines()[2], file=sys.stderr)
        print('pass --help for the columns and the live-name rule', file=sys.stderr)
        return 2
    return generate(argv[1], argv[2], argv[3])


if __name__ == '__main__':
    sys.exit(main(sys.argv))
