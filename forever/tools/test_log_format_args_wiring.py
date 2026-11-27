#!/usr/bin/env python3
"""Log format guard (TBF #381): no 64-bit guid value under a too-narrow integer conversion.

`ObjectGuid::GetCounter()` returns uint64. Printed through `%d`/`%u` (and the other
integer conversions that read 4 bytes) the `printf` family reads the low half and
then shifts every following argument, so the rest of the line is garbage. The bot
log sinks are printf-style (`sLog.outX` through the compat proxy, `BotLog`, and the
SC_LOG / TB_LOG_* macros that forward to sLog), and a literal format string is the
only place the mistake is visible.

The check reads every module C++ file, finds the printf-style log calls whose first
argument is a literal format string, and pairs each conversion with its argument.
An argument that is a bare `something.GetCounter()` under an integer conversion
that is 4 bytes on a supported build (`%d`, `%u`, `%lu`, ...) is an error; a cast
to a fixed width (`(unsigned long long)`, `uint32(...)`) or a conversion that is
8 bytes on every supported build (`%llu`, `%zu`) is accepted. A `tbhost::GuidKey`
argument must use one of those 64-bit conversions too, because `%lu` is 8 bytes
only on LP64.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent

SOURCE_DIRS = ("ai", "forever", "runtime", "behavior", "host")

# The printf-style sinks: the compat proxy (`sLog.outX`), BotLog (`outX(...)`), and the
# macros that forward a format to sLog: SC_LOG (bot diagnostics) and TB_LOG_BASIC/DETAIL/DEBUG
# (module verbosity, host/ModuleLog.h).
SINK_RE = re.compile(
    r'(?:\.|->)\s*(?:outBasic|outDetail|outError|outErrorDb|outInfo|outString|outDebug)\s*\('
)
MACRO_SINK_RE = re.compile(r'\b(?:SC_LOG|TB_LOG_BASIC|TB_LOG_DETAIL|TB_LOG_DEBUG)\s*\(')

# A conversion: flags, width, precision, length modifier, conversion character.
SPEC_RE = re.compile(
    r"%(?P<flags>[-+ #0']*)"
    r"(?P<width>\*|\d+)?"
    r"(?:\.(?P<prec>\*|\d+))?"
    r"(?P<len>hh|h|ll|l|j|z|t|L)?"
    r"(?P<conv>[diouxXeEfgGaAcspn%])"
)
INT_CONVERSIONS = set("diouxX")
# 4 bytes on at least one supported build: `long` is 32 bits on Windows, so `%lu` does
# not carry the 64-bit counter there.
THIRTY_TWO_BIT_LENGTHS = {"", "h", "hh", "l"}
SIXTY_FOUR_BIT_LENGTHS = {"ll", "j", "z", "t"}

# The 64-bit guid key the loot logs print (TbGuidKey.h). `%lu` is only 8 bytes on
# LP64, 4 on Windows, so the key needs a fixed 64-bit conversion.
GUID_KEY_RE = re.compile(r'tbhost::GuidKey\s*\(')

# A cast in front of the argument supplies the width: `(unsigned long long)`,
# `static_cast<...>(...)`, or a fixed-width function-style cast like `uint32(...)`.
CAST_PREFIX_RE = re.compile(
    r'^(?:\(\s*(?:unsigned\s+long\s+long|unsigned\s+long|long\s+long|unsigned\s+int|'
    r'unsigned|signed|int|long|uint8_t|uint16_t|uint32_t|uint64_t|int8_t|int16_t|int32_t|int64_t|'
    r'size_t|std::size_t)\s*\)'
    r'|static_cast\s*<[^<>]+>\s*\('
    r'|(?:unsigned\s+long\s+long|unsigned\s+long|unsigned\s+int|long\s+long|'
    r'uint8|uint16|uint32|uint64|int8|int16|int32|int64|uint8_t|uint16_t|uint32_t|uint64_t|'
    r'int8_t|int16_t|int32_t|int64_t|size_t|unsigned|signed|int|long)\s*\()'
)

# The argument ends at `GetCounter()`: the whole value is the counter, no cast.
BARE_COUNTER_TAIL_RE = re.compile(r"\.GetCounter\s*\(\s*\)\s*\)*$")


def is_bare_counter(arg):
    """True for `bot->GetGUID().GetCounter()` and false for a cast form or any other expression."""
    return bool(BARE_COUNTER_TAIL_RE.search(arg)) and not CAST_PREFIX_RE.match(arg)


def strip_comments(text):
    """Remove // and /* */ comments, keeping string literals intact."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n:
                if text[j] == '\\':
                    j += 2
                    continue
                if text[j] == '"':
                    break
                j += 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == '/' and i + 1 < n and text[i + 1] == '/':
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
            i = j
        elif c == '/' and i + 1 < n and text[i + 1] == '*':
            j = text.find('*/', i + 2)
            j = n if j < 0 else j
            out.append(re.sub(r'[^\n]', ' ', text[i:j + 2]))
            i = j + 2
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def find_close(text, open_pos):
    """Index of the parenthesis that closes the one at open_pos, or -1."""
    depth = 0
    i, n = open_pos, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            i += 1
            while i < n:
                if text[i] == '\\':
                    i += 2
                    continue
                if text[i] == '"':
                    break
                i += 1
        elif c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return -1


def split_args(text):
    """Split a call's argument list at top-level commas."""
    args, depth, cur = [], 0, []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n:
                if text[j] == '\\':
                    j += 2
                    continue
                if text[j] == '"':
                    break
                j += 1
            cur.append(text[i:j + 1])
            i = j + 1
            continue
        if c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
        if c == ',' and depth == 0:
            args.append(''.join(cur).strip())
            cur = []
        else:
            cur.append(c)
        i += 1
    if ''.join(cur).strip():
        args.append(''.join(cur).strip())
    return args


def literal_concat(expr):
    """The value of adjacent string literals only, or None when other tokens are present."""
    expr = expr.strip()
    if not expr or not expr.startswith('"'):
        return None
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', expr)
    rest = re.sub(r'"((?:[^"\\]|\\.)*)"', '', expr).strip()
    return ''.join(parts) if not rest else None


def bad_counter_args(fmt, args):
    """The offending (specifier, argument) pairs of one log call: GetCounter under 4 bytes."""
    bad = []
    index = 0
    for m in SPEC_RE.finditer(fmt):
        if m.group('conv') == '%':
            continue
        consumed = 1 + (1 if m.group('width') == '*' else 0) + (1 if m.group('prec') == '*' else 0)
        if index + consumed > len(args):
            return bad
        arg = args[index + consumed - 1]
        index += consumed
        conv = m.group('conv')
        length = m.group('len') or ''
        if conv in INT_CONVERSIONS and length in THIRTY_TWO_BIT_LENGTHS and is_bare_counter(arg):
            bad.append((m.group(0), arg))
    return bad


def bad_guid_key_args(fmt, args):
    """The offending pairs of one log call: a 64-bit GuidKey under a conversion that is 4 bytes on Windows."""
    bad = []
    index = 0
    for m in SPEC_RE.finditer(fmt):
        if m.group('conv') == '%':
            continue
        consumed = 1 + (1 if m.group('width') == '*' else 0) + (1 if m.group('prec') == '*' else 0)
        if index + consumed > len(args):
            return bad
        arg = args[index + consumed - 1]
        index += consumed
        if m.group('conv') not in INT_CONVERSIONS:
            continue
        # `long` is 32 bits on Windows, so `%lu` does not carry a 64-bit key there.
        if (m.group('len') or '') not in SIXTY_FOUR_BIT_LENGTHS and GUID_KEY_RE.search(arg):
            bad.append((m.group(0), arg))
    return bad


def iter_log_calls(text):
    """(offset, format, args) for every printf-style log call with a literal format in one file."""
    clean = strip_comments(text)
    for matches in (SINK_RE.finditer(clean), MACRO_SINK_RE.finditer(clean)):
        for m in matches:
            open_pos = m.end() - 1
            close = find_close(clean, open_pos)
            if close < 0:
                continue
            args = split_args(clean[open_pos + 1:close])
            if not args:
                continue
            fmt = literal_concat(args[0])
            if fmt is None:
                continue
            yield m.start(), fmt, args[1:]


def scan_source(name, text, check=bad_counter_args):
    """(line number, specifier, argument) for every argument `check` rejects in one file."""
    return [
        (text[:offset].count('\n') + 1, spec, arg)
        for offset, fmt, args in iter_log_calls(text)
        for spec, arg in check(fmt, args)
    ]


def module_sources():
    for d in SOURCE_DIRS:
        base = ROOT / d
        if not base.is_dir():
            continue
        for p in sorted(base.rglob('*')):
            if p.suffix in ('.cpp', '.h', '.inc'):
                yield p


_MODULE_PROBLEMS = None


def module_problems():
    """(counter findings, guid-key findings) over every module source, scanned once."""
    global _MODULE_PROBLEMS
    if _MODULE_PROBLEMS is None:
        counter, key = [], []
        for path in module_sources():
            text = path.read_text(encoding='utf-8', errors='replace')
            name = path.relative_to(ROOT)
            for offset, fmt, args in iter_log_calls(text):
                line = text[:offset].count('\n') + 1
                for spec, arg in bad_counter_args(fmt, args):
                    counter.append(f"{name}:{line}: {spec} <- {arg}")
                for spec, arg in bad_guid_key_args(fmt, args):
                    key.append(f"{name}:{line}: {spec} <- {arg}")
        _MODULE_PROBLEMS = (counter, key)
    return _MODULE_PROBLEMS


class LogFormatArgs(unittest.TestCase):
    def test_detector_catches_counter_under_32bit_specifier(self):
        bad_source = '''
void f(Player* bot) {
    sLog.outDetail("bot #%d %s:%d <%s>", bot->GetGUID().GetCounter(), "A", 1, bot->GetName().c_str());
    SC_LOG("bot #%u", bot->GetGUID().GetCounter());
    TB_LOG_BASIC("bot #%u", bot->GetGUID().GetCounter());
    TB_LOG_DETAIL("bot #%lu", bot->GetGUID().GetCounter());
}
'''
        findings = scan_source('inline.cpp', bad_source)
        self.assertEqual(findings, [
            (3, '%d', 'bot->GetGUID().GetCounter()'),
            (4, '%u', 'bot->GetGUID().GetCounter()'),
            (5, '%u', 'bot->GetGUID().GetCounter()'),
            (6, '%lu', 'bot->GetGUID().GetCounter()'),
        ])

    def test_detector_accepts_64bit_conversion_and_cast(self):
        good_source = '''
void f(Player* bot) {
    sLog.outDetail("bot #%llu <%s>", (unsigned long long)bot->GetGUID().GetCounter(), "bot");
    sLog.outDetail("bot #%llu <%s>", bot->GetGUID().GetCounter(), "bot");
    sLog.outDetail("bot #%u <%s>", uint32(bot->GetGUID().GetCounter()), "bot");
    sLog.outDetail("bot #%d <%s>", int(bot->GetGUID().GetCounter()), "bot");
    sLog.outDetail("bot #%zu <%s>", size_t(bot->GetGUID().GetCounter()), "bot");
}
'''
        self.assertEqual(scan_source('inline.cpp', good_source), [])

    def test_detector_catches_guid_key_under_platform_sized_specifier(self):
        bad_source = '''
void f(Player* bot) {
    sLog.outDetail("[BOT LOOT] %s: select target=%lu", "bot", tbhost::GuidKey(bot->GetGUID()));
    sLog.outDetail("[BOT LOOT] guid=%d", tbhost::GuidKey(bot->GetGUID()));
}
'''
        findings = scan_source('inline.cpp', bad_source, bad_guid_key_args)
        self.assertEqual(findings, [
            (3, '%lu', 'tbhost::GuidKey(bot->GetGUID())'),
            (4, '%d', 'tbhost::GuidKey(bot->GetGUID())'),
        ])

    def test_module_log_calls_pass_counter_correctly(self):
        counter, _ = module_problems()
        self.assertEqual(counter, [], "\nGetCounter() under a 4-byte integer conversion:\n" + "\n".join(counter))

    def test_module_loot_guid_keys_use_a_64bit_conversion(self):
        _, key = module_problems()
        self.assertEqual(key, [], "\nGuidKey under a conversion that is 4 bytes on Windows:\n" + "\n".join(key))


if __name__ == '__main__':
    unittest.main()
