#!/usr/bin/env python3
"""The spell-name mirror gives a renamed Forever spell its Classic name only while the core still carries the
renamed one (a data fix on the core's side makes it a no-op). Pins the three ids the bot's rows ask for by name.

    python3 forever/tools/test_spell_name_mirror_wiring.py
"""
import os
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
MIRROR = 'forever/src/compat/TbSpellEntry.cpp'


def read(rel):
    with open(os.path.join(ROOT, rel), encoding='utf-8') as f:
        return f.read()


def mirror_blocks(text):
    """The `if (info->Id == ...) if (entry->SpellName[...] == ...) ...` statements."""
    blocks = []
    lines = text.splitlines()
    for i, line in enumerate(lines):
        if 'info->Id ==' in line:
            block = [line.strip()]
            for follow in lines[i + 1:i + 3]:
                block.append(follow.strip())
            blocks.append(' '.join(block))
    return blocks


class SpellNameMirrorWiringTest(unittest.TestCase):
    def setUp(self):
        self.blocks = mirror_blocks(read(MIRROR))

    def test_the_curse_of_agony_ids_keep_their_mirror(self):
        self.assertTrue(any('info->Id == 980' in b and 'info->Id == 1014' in b for b in self.blocks),
                        'the 980/1014 mirror is gone')
        self.assertTrue(any('980' in b and 'Bane of Agony' in b and 'Curse of Agony' in b for b in self.blocks))

    def test_curse_of_doom_603_is_mirrored(self):
        self.assertTrue(any('info->Id == 603' in b for b in self.blocks), 'no mirror for Curse of Doom 603')
        self.assertTrue(any('info->Id == 603' in b and 'Bane of Doom' in b and 'Curse of Doom' in b for b in self.blocks),
                        '603 must translate Bane of Doom back to Curse of Doom')

    def test_every_mirror_only_fires_on_the_renamed_name(self):
        # The rename is conditional on the core's own name, so a core data fix
        # turns the mirror into a no-op instead of overwriting the new name.
        for block in self.blocks:
            self.assertIn('entry->SpellName[LOCALE_enUS] ==', block)
            self.assertIn('entry->SpellName[LOCALE_enUS] =', block)


if __name__ == '__main__':
    unittest.main()
