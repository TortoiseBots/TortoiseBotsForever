#!/usr/bin/env python3
"""A row that runs on the Forever build must be able to resolve every AI key it names.

The Forever build replaces the full build's registry with the generated
forever/src/slice/SliceAiObjectContext.cpp plus the class contexts it compiles unchanged. A key the full
build registers but the slice does not is served by the inert stand-in (SliceMissingKeyGuard.h): a value
reads null, a trigger is never active. Nothing is logged once at the read, so a row naming such a key
silently never fires.

That is how `bane of havoc target` failed live: WarlockTriggers.cpp reads it, ValueContext.h:169 registers
it, the generated slice context did not, and every Bane of Havoc check saw a null second target.

So, for every Forever-guarded row in a file the slice compiles:
  * the trigger, action and value names the guarded block itself names are keys the slice must serve, and
  * the value names read by the implementation of each trigger/action the row names are too.

Keys are looked up in the slice's own registries (the generated context plus the class contexts the slice
compiles), never in the full build. Run: python3 forever/tools/test_forever_row_keys_registered.py
"""
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)

import slice_registry_check as chk  # noqa: E402

FOREVER_GUARD = '#if defined(TORTOISEBOTS_CORE_FOREVER) && TORTOISEBOTS_CORE_FOREVER'

_cache = {}


def read(rel):
    key = ('raw', rel)
    if key not in _cache:
        with open(os.path.join(ROOT, rel), encoding='utf-8', errors='replace') as f:
            _cache[key] = f.read()
    return _cache[key]


def text_of(rel):
    """The file's source with comments blanked, read once."""
    if rel not in _cache:
        _cache[rel] = chk.strip_comments(read(rel))
    return _cache[rel]


def refs_of(rel):
    """Every string-literal key reference in a file, scanned once."""
    key = ('refs', rel)
    if key not in _cache:
        _cache[key] = list(chk.refs_in(rel, text_of(rel)))
    return _cache[key]


def slice_files():
    """The sources the Forever build compiles (forever/SLICE-W4.txt)."""
    return [line.strip() for line in read(chk.SLICE_LIST).splitlines()
            if line.strip() and not line.startswith('#')]


def forever_blocks(text):
    """The text between `#if defined(TORTOISEBOTS_CORE_FOREVER) && TORTOISEBOTS_CORE_FOREVER` and its #endif."""
    blocks, current = [], None
    for line in text.splitlines():
        marker = line.strip()
        if marker == FOREVER_GUARD and current is None:
            current = []
            continue
        if marker == '#endif' and current is not None:
            blocks.append('\n'.join(current))
            current = None
            continue
        if current is not None:
            current.append(line)
    return blocks


def forever_rows():
    """[(source, kind, name)] for every key reference inside a Forever guard of a slice source.

    Only the handful of slice files that carry the guard are comment-stripped and scanned.
    """
    if 'rows' in _cache:
        return _cache['rows']
    rows = []
    for rel in slice_files():
        if not rel.endswith(('.cpp', '.h')):
            continue
        if FOREVER_GUARD not in read(rel):
            continue
        for block in forever_blocks(text_of(rel)):
            for kind, name, _typ, _has_only in chk.refs_in(rel, block):
                rows.append((rel, kind, name))
    _cache['rows'] = rows
    return rows


def registered_keys():
    """kind -> {key} the slice serves: the generated slice context plus the class contexts it compiles."""
    slice_registry = chk.slice_registry()
    class_keys = chk.warrior_keys()
    return {kind: set(slice_registry[kind]) | set(class_keys[kind]) for kind in chk.KINDS}


def creators():
    """kind -> {key: creator entry}, class contexts first (they register on top of the slice), then the full build."""
    out = {kind: {} for kind in chk.KINDS}
    for ctx in chk.CLASS_CONTEXTS:
        for entry in chk.parse_creators(ctx):
            out[entry['kind']][entry['key']] = entry
    full = chk.full_registry()
    for kind in chk.KINDS:
        for key, entry in full[kind].items():
            out[kind].setdefault(key, entry)
    return out


def defining_sources(class_name, sources):
    """The slice sources that implement a class (`Class::member`), found by a raw-text search, then comment-stripped."""
    key = ('defs', class_name)
    if key not in _cache:
        marker = class_name + '::'
        _cache[key] = [rel for rel in sources
                       if rel.endswith(('.cpp', '.h')) and marker in read(rel)]
    return _cache[key]


class ForeverRowKeysRegisteredTest(unittest.TestCase):

    def test_guarded_row_keys_are_served_by_the_slice(self):
        """Every key a Forever-guarded row names is registered by the slice or a class context."""
        served = registered_keys()
        missing, rows = [], 0
        for rel, kind, name in forever_rows():
            if name.startswith('::') or '::' in name:
                continue
            rows += 1
            if name not in served[kind]:
                missing.append('%s %r (%s)' % (kind, name, rel))
        self.assertGreater(rows, 0, 'no Forever-guarded key found: the guard string changed?')
        self.assertEqual([], missing,
                         'a Forever-guarded row names a key the slice does not register:\n  ' + '\n  '.join(missing))

    def test_guarded_row_implementations_read_registered_values(self):
        """Every value read by the code of a trigger/action a Forever row names is registered by the slice."""
        served = registered_keys()['value']
        known = creators()
        missing = set()
        resolved = 0
        for rel, kind, name in forever_rows():
            if kind not in ('trigger', 'action') or name.startswith('::'):
                continue
            entry = known[kind].get(name)
            if entry is None:
                continue
            for class_name in re.findall(r'\bnew\s+(\w+)', entry['expr']):
                files = defining_sources(class_name, slice_files())
                if not files:
                    continue
                resolved += 1
                for source in files:
                    for k, value, _t, _h in refs_of(source):
                        if k == 'value' and value not in served:
                            missing.add('%r read by %s (%s, named by the %s row in %s)'
                                        % (value, class_name, source, name, rel))
        self.assertGreater(resolved, 0, 'no Forever row resolved to its implementation: the lookups changed?')
        self.assertEqual(set(), missing,
                         'a Forever row\'s implementation reads a value the slice does not register:\n  '
                         + '\n  '.join(sorted(missing)))


if __name__ == '__main__':
    unittest.main()
