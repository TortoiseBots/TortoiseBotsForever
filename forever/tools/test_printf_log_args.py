#!/usr/bin/env python3
"""No printf-style log call may name more conversions than it passes arguments.

The module's log sinks are C varargs: `sLog.outX` (`CmangosLogProxy::Emit` in the compat shim) hands the format and the
arguments straight to `snprintf`, `TB_LOG_*` expands to `sLog.outString`, and `BotActionLog::Write` is a varargs function.
Two of the three cannot be checked at compile time at all: the shim's format is a template parameter, and `Write` carries
no printf attribute. In `ai/` translation units `sLog` is `BotLog`, whose `out*` methods do carry the attribute
(`ATTR_PRINTF`), but the build only warns, it does not fail, so a mismatch still reaches a running server. A call whose
format names more conversions than the call passes makes `snprintf` read a value that was never there; with `%s` that is a
garbage pointer read at log-detail level, and with `%d` it is whatever the next argument happens to be.

This test parses every such call whose format is a literal (concatenated literals count) and asserts the number of
conversions equals the number of arguments after the format. It catches the argument-count half of the problem. The
argument-type half (`%s` on a `std::string`, `%lu` on a byte span, `%d` on a counter wider than `int`) is not covered
here: the compiler diagnoses it where a caller goes through a printf-attributed function, and the format is not written
in place for the calls that have no attribute.

Run: python3 -m unittest forever/tools/test_printf_log_args.py
"""
import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCAN_DIRS = ("ai", "runtime", "host", "behavior", os.path.join("forever", "src"))

# (call pattern, index of the format argument among the call's arguments)
SINKS = (
    (re.compile(r"sLog\.out\w+\s*\("), 0),
    (re.compile(r"TB_LOG_\w+\s*\("), 0),
    (re.compile(r"BotActionLog::Write\s*\("), 2),
)
# A format that is one or more adjacent string literals and nothing else. A format held in a variable or built by a
# macro is skipped: the call site does not say what it names.
LITERAL_FORMAT = re.compile(r'\s*(?:"(?:[^"\\]|\\.)*"\s*)+')
STRING_LITERAL = re.compile(r'"(?:[^"\\]|\\.)*"')
# A conversion: flags, width, precision, length modifier, conversion character.
CONVERSION = re.compile(r"%[-+ #0']*(?:\*|\d+)?(?:\.(?:\*|\d+))?(?:hh|h|ll|l|j|z|t|L)?[diouxXeEfFgGaAcspn]")


def split_arguments(src, start):
    """The arguments of the call whose opening parenthesis ends just before `start`, split on top-level commas.

    Tracks parentheses, braces, brackets and quoted literals, so a comma inside a nested call or a format string does
    not split. Returns None when the call is not closed (a malformed or partially scanned call).
    """
    depth = 1
    i = start
    quote = None
    args = []
    current = start
    while i < len(src):
        c = src[i]
        if quote:
            if c == "\\":
                i += 2
                continue
            if c == quote:
                quote = None
            i += 1
            continue
        if c in "\"'":
            quote = c
            i += 1
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if depth == 0:
                args.append(src[current:i])
                return args
        elif c == "," and depth == 1:
            args.append(src[current:i])
            current = i + 1
        i += 1
    return None


def format_text(argument):
    """The text of a format argument that is only adjacent string literals, else None."""
    if not LITERAL_FORMAT.fullmatch(argument):
        return None
    return "".join(part[1:-1] for part in STRING_LITERAL.findall(argument))


def conversion_count(fmt):
    """How many values `fmt` reads: every conversion, with `%%` skipped and `*` width/precision adding one each."""
    count = 0
    i = 0
    while True:
        i = fmt.find("%", i)
        if i < 0:
            return count
        if fmt.startswith("%%", i):
            i += 2
            continue
        match = CONVERSION.match(fmt, i)
        if not match:
            i += 1
            continue
        count += 1 + match.group(0).count("*")
        i = match.end()


def mismatched_calls(path):
    """(line, conversions, arguments, format) for every literal-format log call in `path` that names a different
    number of conversions than it passes arguments."""
    with open(path, encoding="utf-8", errors="replace") as handle:
        src = handle.read()
    problems = []
    for pattern, format_index in SINKS:
        for call in pattern.finditer(src):
            args = split_arguments(src, call.end())
            if not args or len(args) <= format_index:
                continue
            fmt = format_text(args[format_index])
            if fmt is None:
                continue
            conversions = conversion_count(fmt)
            passed = len(args) - format_index - 1
            if conversions != passed:
                line = src.count("\n", 0, call.start()) + 1
                problems.append((line, conversions, passed, fmt.strip()))
    return problems


def source_files():
    for top in SCAN_DIRS:
        for base, _dirs, files in os.walk(os.path.join(ROOT, top)):
            for name in files:
                if name.endswith((".cpp", ".h", ".hpp")):
                    yield os.path.join(base, name)


class PrintfLogArguments(unittest.TestCase):
    def test_literal_formats_name_every_argument(self):
        failures = []
        for path in source_files():
            for line, conversions, passed, fmt in mismatched_calls(path):
                failures.append(f"{os.path.relpath(path, ROOT)}:{line}: format names {conversions} value(s), "
                                f"call passes {passed}: {fmt[:100]}")
        self.assertEqual([], failures, "\n" + "\n".join(failures))


if __name__ == "__main__":
    unittest.main()
