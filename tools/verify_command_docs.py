#!/usr/bin/env python3
"""The `.bot` command docs must agree with the player command handler, both ways.

Reads the verbs the player command handler answers (forever/src/host/player/TbPlayerCmd.cpp,
the `verb == "<name>"` tests) and checks:

* every verb shows up in docs/play/commands/README.md, either as `.bot <name>` or as an
  alias written next to it;
* every `.bot` word the command tables advertise is still answered, so removing a verb
  from the code cannot leave the tables promising it. The tables of README.md and
  roster-and-hiring.md are read; a row documented elsewhere than docs/ is out of scope;
* no sentence that calls a command unavailable names a word the handler answers. A
  mention followed by a concrete sub-command word (`.bot hire raid`) is about that
  sub-command, not the word, and is left alone; `...`, `<placeholder>` and a closing
  quote or bracket all count as the bare command.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'forever' / 'src' / 'host' / 'player' / 'TbPlayerCmd.cpp'
DOC = ROOT / 'docs' / 'play' / 'commands' / 'README.md'
ROSTER = ROOT / 'docs' / 'play' / 'commands' / 'roster-and-hiring.md'
TABLE_PAGES = (DOC, ROSTER)
DOCS = ROOT / 'docs'

UNAVAILABLE = re.compile(
    r'not\s+(?:in|part\s+of)\s+this\s+build'
    r'|not\s+on\s+ForeverCore'
    r'|not\s+(?:available|built|registered|answered)'
    r'|(?:does|do)\s+not\s+exist\s+here',
    re.IGNORECASE)
BOT_WORD = re.compile(r'`?\.bot\s+([a-z][a-z0-9_-]*)')


def verb_names():
    return sorted(set(re.findall(r'verb == "([^"]+)"', SOURCE.read_text())))


def table_rows(path):
    for line in path.read_text().splitlines():
        if line.lstrip().startswith('|') and '.bot' in line:
            yield line


def advertised_words():
    """(path, word) for every `.bot` word in a command table row that points into docs/."""
    for path in TABLE_PAGES:
        for row in table_rows(path):
            if 'forever/docs/' in row:
                continue
            for word in BOT_WORD.findall(row):
                yield path, word


def bare_mention(line, word):
    """True when `word` is named without a concrete sub-command after it."""
    for match in BOT_WORD.finditer(line):
        if match.group(1) != word:
            continue
        rest = line[match.end():]
        token = re.match(r'[ \t]*([^\s`/|,;)\]}]*)', rest).group(1)
        if not token or token.startswith(('<', '...', '…')):
            return True
    return False


def stale_claims(verbs):
    answered = set(verbs)
    found = []
    for path in sorted(DOCS.rglob('*.md')):
        for number, line in enumerate(path.read_text().splitlines(), 1):
            for sentence in re.split(r'(?<=[.!?])\s+', line):
                if not UNAVAILABLE.search(sentence):
                    continue
                for word in BOT_WORD.findall(sentence):
                    if word in answered and bare_mention(sentence, word):
                        found.append((path.relative_to(ROOT), number, word))
    return found


def main():
    names = verb_names()
    if not names:
        print('verify_command_docs: no verbs found in TbPlayerCmd.cpp')
        return 1
    failures = 0

    rows = [line for line in DOC.read_text().splitlines() if '.bot ' in line]
    missing = [name for name in names
               if not any(re.search(r'(\.bot |`)' + re.escape(name) + r'\b', row) for row in rows)]
    if missing:
        print('verify_command_docs: commands missing from docs/play/commands/README.md:')
        for name in missing:
            print(f'  .bot {name}')
        failures += 1

    answered = set(names)
    advertised = sorted({(path.relative_to(ROOT), word) for path, word in advertised_words()})
    stale = [(page, word) for page, word in advertised if word not in answered]
    if stale:
        print('verify_command_docs: commands advertised in a table but not answered by TbPlayerCmd.cpp:')
        for page, word in stale:
            print(f'  {page}: .bot {word}')
        failures += 1

    claimed_missing = stale_claims(names)
    if claimed_missing:
        print('verify_command_docs: commands called unavailable although TbPlayerCmd.cpp answers them:')
        for page, number, word in claimed_missing:
            print(f'  {page}:{number}: .bot {word}')
        failures += 1

    if failures:
        return 1
    print(f'verify_command_docs: all {len(names)} .bot verbs documented.')


if __name__ == '__main__':
    sys.exit(main())
