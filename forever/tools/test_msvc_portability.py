"""Guard: MSVC portability - no POSIX-only includes, no Windows-macro names.

Catches the mechanical breakages from the Nov 2026 MSVC pass:
- <strings.h> is POSIX-only (MSVC has no such header); use the core's
  StringConvert.h (StringEqualI) instead.
- strcasecmp is POSIX-only; same replacement.
- A variable named `near` collides with the near macro windows.h defines
  (same for `far`); rename (e.g. nearMobs).
- A derived overload that hides a base virtual (C4263/C4264, errors in ForeverCore's MSVC settings): add a
  using-declaration NEXT TO the derived declaration.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FAIL = []
def check_no(path_rel, pattern, why):
    path = os.path.join(ROOT, path_rel)
    try:
        text = open(path, encoding="utf-8", errors="replace").read()
    except FileNotFoundError:
        FAIL.append("%s: file missing" % path_rel)
        return
    for i, line in enumerate(text.splitlines(), 1):
        if re.search(pattern, line):
            FAIL.append("%s:%d: %s" % (path_rel, i, why))


FILES = [
    "forever/src/host/cmd/TbCmdTasks.cpp",
    "forever/src/host/run/TbRunOrders.cpp",
    "forever/src/host/run/TbRunTasks.cpp",
]
for f in FILES:
    check_no(f, r"#include\s*<strings\.h>", "POSIX-only <strings.h>; use StringConvert.h")
    check_no(f, r"\bstrcasecmp\s*\(", "POSIX-only strcasecmp; use StringEqualI")

DASH = "forever/src/TbDashboard.cpp"
check_no(DASH, r"\blist<Creature\*>\s+near\s*;", "variable named `near` collides with the windows.h macro")

# `far` is the same macro family; flag a bare local named far too.
for f in FILES + [DASH]:
    check_no(f, r"\b(far)\s*[=;,)]", "variable named `far` collides with the windows.h macro (check manually)")

# Filter the `far` heuristic: only report if it looks like a declaration.
FAIL[:] = [x for x in FAIL if "far`" not in x or "Creature* far" in x or " far;" in x or " far =" in x or " far," in x]

# Hidden virtuals (ForeverCore's MSVC settings turn C4263/C4264 into errors): the using-declaration is ADDED next to the
# derived declaration, never in its place (the first version of this change deleted three declarations and a class's
# closing brace). Each pair below must be present, the derived declaration right after its using line.
def read(path_rel):
    return open(os.path.join(ROOT, path_rel), encoding="utf-8", errors="replace").read()

PAIRS = [
    ("ai/playerbot/PlayerbotAI.h", "using PlayerbotAIBase::UpdateAI;",
     "virtual void UpdateAI(uint32 elapsed, bool minimal = false);"),
    ("ai/playerbot/TravelMgr.h", "using WorldWpSquare::IsIn;",
     "virtual bool IsIn(const WorldPosition& pos, float radius = 0) const"),
    ("ai/playerbot/strategy/Value.h", "using MemoryCalculatedValue<T>::GetDelta;",
     "virtual T GetDelta(uint32 window)"),
    ("ai/playerbot/strategy/actions/PullActions.h", "using Action::GetTarget;",
     "virtual Unit* GetTarget(Event& event) = 0;"),
]
for path_rel, using, decl in PAIRS:
    text = read(path_rel)
    if using not in text:
        FAIL.append("%s: missing `%s`" % (path_rel, using))
    # The derived declaration follows its using line within a few lines (same class), not just anywhere in the file.
    elif decl not in text[text.index(using):text.index(using) + 200]:
        FAIL.append("%s: the derived declaration `%s` is gone from beside `%s`" % (path_rel, decl, using))
# With the base overload brought in, a one-argument call is ambiguous (MSVC C2668: the derived default argument and the
# base overload both match). Before, the base overload was hidden, so these calls reached the derived version; they now
# pass the default argument explicitly, which keeps that.
for path_rel, call in (("ai/playerbot/TravelMgr.cpp", "tDestination->IsIn(bot, 0);"),
                       ("forever/src/host/TbEngineBrain.cpp", "brain->ai->UpdateAI(diff, false);")):
    if call not in read(path_rel):
        FAIL.append("%s: `%s` is missing (a one-argument call is ambiguous)" % (path_rel, call))
if "virtual T Get() override { return MemoryCalculatedValue<T>::Get(); }" not in read("ai/playerbot/strategy/Value.h"):
    FAIL.append("ai/playerbot/strategy/Value.h: LogCalculatedValue::Get() is gone")
pull = read("ai/playerbot/strategy/actions/PullActions.h")
if pull.count("{") != pull.count("}"):
    FAIL.append("ai/playerbot/strategy/actions/PullActions.h: unbalanced braces (%d { vs %d })" % (pull.count("{"), pull.count("}")))
request = pull[pull.index("class PullRequestAction"):pull.index("class PullMyTargetAction")]
if "};" not in request:
    FAIL.append("ai/playerbot/strategy/actions/PullActions.h: PullRequestAction has no closing `};`")

# The gz file functions (bot log compression, loot log reader): ForeverCore's bundled Windows zlib leaves out its gz*.c
# files, so the module compiles those four files of the core's copy on Windows (the worldserver link failed without).
cmake = read("CMakeLists.txt")
uses_gz = any("gzopen(" in read(f) for f in ("ai/playerbot/PlayerbotAIConfig.cpp", "forever/src/host/TbAddonLootLog.cpp"))
if uses_gz:
    if "if(NOT UNIX)" not in cmake:
        FAIL.append("CMakeLists.txt: no Windows-only block for zlib's gz files")
    for gz in ("gzclose.c", "gzlib.c", "gzread.c", "gzwrite.c"):
        if "${CMAKE_SOURCE_DIR}/dep/zlib/" + gz not in cmake:
            FAIL.append("CMakeLists.txt: dep/zlib/%s is not compiled on Windows (gz* would not link)" % gz)

if FAIL:
    print("MSVC portability failures:")
    for x in FAIL:
        print("  " + x)
    sys.exit(1)
print("no MSVC portability regressions: OK")
