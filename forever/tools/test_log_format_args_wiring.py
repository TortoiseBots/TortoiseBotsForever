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
Every argument that prints a guid counter or a `tbhost::GuidKey` must hand the
conversion the width it reads: a bare `GetCounter()` or key needs `%llu`/`%zu`
(8 bytes on every supported build), an explicit 32-bit cast may pair with a 4-byte
conversion (`%u`), and a platform-sized cast (`unsigned long`) or a cast of the
other width is an error. `%lu` alone is 8 bytes only on LP64, so on its own it
never carries the value.

The loot trace shares one key: every `[BOT LOOT]` line prints `tbhost::GuidKey`,
never a raw `GetCounter()`, and prints it whole: a 4-byte conversion or a narrowing
cast truncates the key, and the line could no longer be matched to the others for the
same loot. So a stuck loot can be followed from the queue line to the movement and
open lines.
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

# The 64-bit guid key the loot logs print (TbGuidKey.h). `%lu` is only 8 bytes on
# LP64, 4 on Windows, so the key needs a fixed 64-bit conversion.
GUID_KEY_RE = re.compile(r'tbhost::GuidKey\s*\(')

# A cast in front of the argument fixes the width it hands the conversion. A cast alone is
# not a fix: `(unsigned long long)` under `%u` still hands printf 8 bytes for a 4-byte
# read, and `(unsigned long)` still narrows the counter to 4 bytes on Windows.
_CAST_TYPE = (
    r'(?:unsigned\s+long\s+long|unsigned\s+long|unsigned\s+short|unsigned\s+int|long\s+long|short|'
    r'unsigned|signed|int|long|'
    r'uint8_t|uint16_t|uint32_t|uint64_t|int8_t|int16_t|int32_t|int64_t|'
    r'uint8|uint16|uint32|uint64|int8|int16|int32|int64|'
    r'std::size_t|size_t|ssize_t|ptrdiff_t|intmax_t|uintmax_t)'
)
CAST_RE = re.compile(
    r'^(?:\(\s*(?P<c>' + _CAST_TYPE + r')\s*\)'
    r'|static_cast\s*<\s*(?P<s>' + _CAST_TYPE + r')\s*>\s*\('
    r'|(?P<f>' + _CAST_TYPE + r')\s*\()'
)

CAST_32 = {
    "int", "unsigned", "signed", "unsigned int", "short", "unsigned short",
    "uint8", "uint16", "uint32", "int8", "int16", "int32",
    "uint8_t", "uint16_t", "uint32_t", "int8_t", "int16_t", "int32_t",
}
CAST_64 = {
    "long long", "unsigned long long", "uint64", "int64",
    "uint64_t", "int64_t", "intmax_t", "uintmax_t",
}
# 8 bytes on every supported 64-bit build, and the type `%z` names.
CAST_SIZE = {"size_t", "std::size_t", "ssize_t", "ptrdiff_t"}

# The loot trace shares one 64-bit key across every line so a stuck loot can be followed.
LOOT_LOG_TAG = '[BOT LOOT]'


def cast_width(arg):
    """'32', 'platform', 'size' or '64' for the cast in front of an argument, or None."""
    m = CAST_RE.match(arg)
    if not m:
        return None
    name = re.sub(r'\s+', ' ', m.group('c') or m.group('s') or m.group('f')).strip()
    if name in CAST_32:
        return '32'
    if name in CAST_64:
        return '64'
    if name in CAST_SIZE:
        return 'size'
    return 'platform'


def is_guid_argument(arg):
    """True when the argument prints a 64-bit guid value: a guid counter or the shared key."""
    return 'GetCounter' in arg or GUID_KEY_RE.search(arg) is not None


def spec_width(length):
    """'32', 'platform', 'size' or '64': the width one integer conversion reads."""
    if length in ('', 'h', 'hh'):
        return '32'
    if length == 'l':
        return 'platform'
    if length == 'z':
        return 'size'
    return '64'


def guid_width_matches(spec, width):
    """A 64-bit guid value may only be narrowed by an explicit 32-bit cast under a 4-byte read."""
    if spec == '32':
        return width == '32'
    if spec == 'platform':
        return False
    return width in ('64', 'size')


def key_prints_whole(length, arg):
    """A loot-trace key must print whole: a 64-bit or `%z` conversion and no narrowing cast in front of it."""
    return spec_width(length) in ('64', 'size') and (cast_width(arg) or '64') in ('64', 'size')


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


def _bad_width_args(fmt, args):
    """(specifier, argument) pairs where a guid value's printed width does not match its conversion."""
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
        if m.group('conv') not in INT_CONVERSIONS or not is_guid_argument(arg):
            continue
        width = cast_width(arg) or '64'
        if not guid_width_matches(spec_width(m.group('len') or ''), width):
            bad.append((m.group(0), arg))
    return bad


def bad_counter_args(fmt, args):
    """The offending (specifier, argument) pairs of one log call: a guid counter under a conversion whose width it does not match."""
    return [(spec, arg) for spec, arg in _bad_width_args(fmt, args) if 'GetCounter' in arg]


def bad_guid_key_args(fmt, args):
    """The offending pairs of one log call: the shared key under a conversion that is 4 bytes on Windows."""
    return [(spec, arg) for spec, arg in _bad_width_args(fmt, args) if GUID_KEY_RE.search(arg)]


def bad_loot_trace_args(fmt, args):
    """The offending pairs of one `[BOT LOOT]` call: a raw counter, or the shared key under a conversion that drops half of it."""
    if LOOT_LOG_TAG not in fmt:
        return []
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
        if 'GetCounter' in arg:
            bad.append((m.group(0), arg))
        elif GUID_KEY_RE.search(arg) is not None and not key_prints_whole(m.group('len') or '', arg):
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
    """(line number, specifier, argument) for every argument `check` rejects in one file, in line order."""
    return sorted(
        (text[:offset].count('\n') + 1, spec, arg)
        for offset, fmt, args in iter_log_calls(text)
        for spec, arg in check(fmt, args)
    )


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
    """(counter findings, guid-key findings, loot-trace findings) over every module source, scanned once."""
    global _MODULE_PROBLEMS
    if _MODULE_PROBLEMS is None:
        counter, key, loot = [], [], []
        for path in module_sources():
            text = path.read_text(encoding='utf-8', errors='replace')
            name = path.relative_to(ROOT)
            found = sorted(
                (text[:offset].count('\n') + 1, kind, spec, arg)
                for offset, fmt, args in iter_log_calls(text)
                for kind, check in (('counter', bad_counter_args),
                                    ('key', bad_guid_key_args),
                                    ('loot', bad_loot_trace_args))
                for spec, arg in check(fmt, args)
            )
            for line, kind, spec, arg in found:
                entry = f"{name}:{line}: {spec} <- {arg}"
                (counter if kind == 'counter' else key if kind == 'key' else loot).append(entry)
        _MODULE_PROBLEMS = (counter, key, loot)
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

    def test_detector_catches_a_cast_that_does_not_match_the_conversion(self):
        bad_source = '''
void f(Player* bot) {
    sLog.outDetail("bot #%u <%s>", (unsigned long long)bot->GetGUID().GetCounter(), "bot");
    SC_LOG("bot #%u", (unsigned long long)bot->GetGUID().GetCounter());
    sLog.outDetail("bot #%llu <%s>", (unsigned int)bot->GetGUID().GetCounter(), "bot");
    sLog.outDetail("bot #%lu <%s>", (long long)bot->GetGUID().GetCounter(), "bot");
    sLog.outDetail("bot #%llu <%s>", (unsigned long)bot->GetGUID().GetCounter(), "bot");
}
'''
        findings = scan_source('inline.cpp', bad_source)
        self.assertEqual(findings, [
            (3, '%u', '(unsigned long long)bot->GetGUID().GetCounter()'),
            (4, '%u', '(unsigned long long)bot->GetGUID().GetCounter()'),
            (5, '%llu', '(unsigned int)bot->GetGUID().GetCounter()'),
            (6, '%lu', '(long long)bot->GetGUID().GetCounter()'),
            (7, '%llu', '(unsigned long)bot->GetGUID().GetCounter()'),
        ])

    def test_detector_catches_raw_counter_in_the_loot_trace(self):
        bad_source = '''
void f(Player* bot, LootObject loot) {
    sLog.outDebug("[BOT LOOT] %s: MoveToLoot guid=%llu dist=%.1f", "bot", (unsigned long long)loot.guid.GetCounter(), 1.0f);
    sLog.outDebug("[BOT LOOT] %s: MoveToLoot abort guid=%llu (IsLootPossible=false)", "bot", (unsigned long long)loot.guid.GetCounter());
    sLog.outDebug("[BOT LOOT] %s: MoveToLoot guid=%llu dist=%.1f", "bot", (unsigned long long)tbhost::GuidKey(loot.guid), 1.0f);
}
'''
        findings = scan_source('inline.cpp', bad_source, bad_loot_trace_args)
        self.assertEqual(findings, [
            (3, '%llu', '(unsigned long long)loot.guid.GetCounter()'),
            (4, '%llu', '(unsigned long long)loot.guid.GetCounter()'),
        ])

    def test_detector_catches_narrowed_key_in_the_loot_trace(self):
        bad_source = '''
void f(Player* bot, LootObject loot) {
    sLog.outDebug("[BOT LOOT] %s: MoveToLoot guid=%u dist=%.1f", "bot", (unsigned int)tbhost::GuidKey(loot.guid), 1.0f);
    sLog.outDebug("[BOT LOOT] %s: MoveToLoot guid=%llu", "bot", (unsigned int)tbhost::GuidKey(loot.guid));
    sLog.outDebug("[BOT LOOT] %s: DoLoot target=%u", "bot", tbhost::GuidKey(loot.guid));
    sLog.outDebug("[BOT LOOT] %s: keep guid=%llu queued", "bot", (unsigned long long)tbhost::GuidKey(loot.guid));
}
'''
        findings = scan_source('inline.cpp', bad_source, bad_loot_trace_args)
        self.assertEqual(findings, [
            (3, '%u', '(unsigned int)tbhost::GuidKey(loot.guid)'),
            (4, '%llu', '(unsigned int)tbhost::GuidKey(loot.guid)'),
            (5, '%u', 'tbhost::GuidKey(loot.guid)'),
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
        counter, _, _ = module_problems()
        self.assertEqual(counter, [], "\nGetCounter() under a 4-byte integer conversion:\n" + "\n".join(counter))

    def test_module_loot_guid_keys_use_a_64bit_conversion(self):
        _, key, _ = module_problems()
        self.assertEqual(key, [], "\nGuidKey under a conversion that is 4 bytes on Windows:\n" + "\n".join(key))

    def test_module_loot_trace_prints_the_shared_key(self):
        _, _, loot = module_problems()
        self.assertEqual(loot, [], "\n[BOT LOOT] line printing a raw guid counter instead of the shared key:\n" + "\n".join(loot))


if __name__ == '__main__':
    unittest.main()
