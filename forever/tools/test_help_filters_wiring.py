#!/usr/bin/env python3
"""Wiring, seed and pure-test pins for the help topics and chat filter chain (#305 R2).

Run:
  python3 -m unittest forever/tools/test_help_filters_wiring.py
"""
import importlib.util
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "forever" / "src"
SLICE = SRC / "slice"
HOST = SRC / "host"
FILTERS = SLICE / "SliceChatFilters.cpp"
HELP_SLICE = SLICE / "SliceHelpTexts.cpp"
HELP_HOST = HOST / "text" / "TbHelpTexts.cpp"
HELP_HEADER = HOST / "text" / "TbHelpTexts.h"
FILTER_PURE = HOST / "chat" / "TbChatFilterPure.h"
HELP_PURE = HOST / "text" / "TbHelpTextsPure.h"
STUBS = SLICE / "SliceLinkStubs.cpp"
PURE_TEST = ROOT / "forever" / "tools" / "test_help_filters_pure.cpp"
GEN = ROOT / "forever" / "tools" / "gen_help_texts_sql.py"
SQL = ROOT / "forever" / "sql" / "world" / "2026_11_28_00_tortoisebots_help_texts.sql"
UNPORTED_HEADER = ROOT / "ai" / "playerbot" / "UnportedFeatures.h"
UNPORTED_DOC = ROOT / "forever" / "docs" / "UNPORTED.md"
WHISPERS_DOC = ROOT / "docs" / "play" / "commands" / "whispers.md"
LIMITS_DOC = ROOT / "docs" / "play" / "known-limitations.md"
CHANGELOG = ROOT / "CHANGELOG.md"
SQL_README = ROOT / "forever" / "sql" / "README.md"
CAPABILITIES = ROOT / "docs" / "developers" / "data" / "capabilities.tsv"
DONOR_MAP = ROOT / "docs" / "developers" / "data" / "donor-map.tsv"
FEATURES_DOC = ROOT / "docs" / "play" / "features.md"


def read(path):
    p = Path(path)
    return p.read_text(encoding="utf-8", errors="replace") if p.exists() else ""


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def load_generator():
    spec = importlib.util.spec_from_file_location("gen_help_texts_sql", GEN)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def format_links(text):
    """The clickable form of the stored `[h:code|name]` links, for the chat-length check."""
    def repl(match):
        kind, body = match.group(1), match.group(2)
        if "|" not in body:
            return match.group(0)
        code, name = body.split("|", 1)
        if kind == "h" and ":" not in code:
            code += ":" + name
        if kind == "h":
            return "|c0000FFFF|Hvalue:help:" + code + "|h[" + name + "]|h|r"
        return "|c0000FF00|Hvalue:command:" + code + "|h[" + name + "]|h|r"
    return re.sub(r"\[([hc]):([^\]]*)\]", repl, text)


def run_pure_test():
    gxx = shutil.which("g++")
    if not gxx:
        return True, "skipped (no g++)"
    with tempfile.TemporaryDirectory(prefix="help-filters-pure-") as tmp:
        exe = Path(tmp) / "test_help_filters_pure"
        built = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), "-I", str(ROOT / "forever" / "src"),
             "-I", str(ROOT / "ai"), str(PURE_TEST), "-o", str(exe)],
            capture_output=True, text=True, timeout=120)
        if built.returncode != 0:
            return False, built.stdout + built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
        return ran.returncode == 0, ran.stdout + ran.stderr


def run_help_loader_cpp():
    """Compile the real host reader against a fake world database and check what it answers."""
    gxx = shutil.which("g++")
    if not gxx:
        return True, "skipped (no g++)"
    with tempfile.TemporaryDirectory(prefix="help-loader-") as tmp:
        tmp_path = Path(tmp)
        (tmp_path / "DatabaseEnv.h").write_text(
            "#pragma once\n"
            "#include <cstdint>\n"
            "#include <memory>\n"
            "#include <string>\n"
            "#include <utility>\n"
            "#include <vector>\n"
            "using uint64 = std::uint64_t;\n"
            "struct Field {\n"
            "    std::string str;\n"
            "    uint64 u64 = 0;\n"
            "    std::string GetString() const { return str; }\n"
            "    uint64 GetUInt64() const { return u64; }\n"
            "};\n"
            "struct ResultSet {\n"
            "    std::vector<std::vector<Field>> rows;\n"
            "    std::size_t idx = 0;\n"
            "    Field* Fetch() { return rows[idx].data(); }\n"
            "    bool NextRow() { return ++idx < rows.size(); }\n"
            "};\n"
            "using QueryResult = std::shared_ptr<ResultSet>;\n"
            "struct FakeWorldDatabase {\n"
            "    bool tablePresent = true;\n"
            "    std::vector<std::vector<Field>> rows;\n"
            "    int schemaQueries = 0;\n"
            "    QueryResult Query(char const* sql) {\n"
            "        std::string const s(sql ? sql : \"\");\n"
            "        if (s.find(\"information_schema.COLUMNS\") != std::string::npos) {\n"
            "            ++schemaQueries;\n"
            "            auto res = std::make_shared<ResultSet>();\n"
            "            Field f;\n"
            "            f.u64 = tablePresent ? 3 : 0;\n"
            "            res->rows.push_back({f});\n"
            "            return res;\n"
            "        }\n"
            "        if (!tablePresent)\n"
            "            return QueryResult();\n"
            "        auto res = std::make_shared<ResultSet>();\n"
            "        res->rows = rows;\n"
            "        return res;\n"
            "    }\n"
            "};\n"
            "inline FakeWorldDatabase& FakeWorldDb() { static FakeWorldDatabase db; return db; }\n"
            "#define WorldDatabase FakeWorldDb()\n",
            encoding="utf-8",
        )
        (tmp_path / "Log.h").write_text(
            "#pragma once\n"
            "#define TC_LOG_WARN(...) do {} while (0)\n"
            "#define TC_LOG_ERROR(...) do {} while (0)\n"
            "#define TC_LOG_INFO(...) do {} while (0)\n",
            encoding="utf-8",
        )
        (tmp_path / "main.cpp").write_text(
            "#include \"host/text/TbHelpTexts.h\"\n"
            "#include \"DatabaseEnv.h\"\n"
            "#include <cstdio>\n"
            "#include <string>\n"
            "int main() {\n"
            "    auto& db = FakeWorldDb();\n"
            "    db.tablePresent = true;\n"
            "    auto add = [&db](std::string const& name, std::string const& text) {\n"
            "        Field n; n.str = name; Field t; t.str = text; Field t2; t2.str = text;\n"
            "        db.rows.push_back({n, t, t2});\n"
            "    };\n"
            "    add(\"help:main\", \"index\");\n"
            "    add(\"chatfilter:class\", \"classes\");\n"
            "    auto rows = TortoiseBots::helptexts::Load();\n"
            "    if (rows.size() != 2) { std::printf(\"rows %zu\\n\", rows.size()); return 1; }\n"
            "    if (rows[0].name != \"help:main\" || rows[0].templateText != \"index\" || rows[0].text != \"index\") return 2;\n"
            "    if (rows[1].name != \"chatfilter:class\" || rows[1].text != \"classes\") return 3;\n"
            "    db.tablePresent = false;\n"
            "    db.rows.clear();\n"
            "    auto missing = TortoiseBots::helptexts::Load();\n"
            "    if (!missing.empty()) return 4;\n"
            "    std::printf(\"help loader: rows and missing table\\n\");\n"
            "    return 0;\n"
            "}\n",
            encoding="utf-8",
        )
        exe = tmp_path / "help_loader"
        built = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(tmp_path), "-I", str(ROOT / "forever" / "src"),
             str(HELP_HOST), str(tmp_path / "main.cpp"), "-o", str(exe)],
            capture_output=True, text=True, timeout=120)
        if built.returncode != 0:
            return False, built.stdout + built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
        return ran.returncode == 0, ran.stdout + ran.stderr


def check_filter_slice(text):
    clean = strip_comments(text)
    for needle in (
        "std::string ChatFilter::Filter(std::string message, std::string filter)",
        "CompositeChatFilter::CompositeChatFilter",
        "CompositeChatFilter::~CompositeChatFilter",
        "std::string CompositeChatFilter::Filter(std::string message)",
    ):
        if needle not in clean:
            raise AssertionError("SliceChatFilters.cpp is missing %r" % needle)
    for name in (
        "StrategyChatFilter", "RoleChatFilter", "ClassChatFilter", "RaceChatFilter", "RtiChatFilter",
        "CombatTypeChatFilter", "LevelChatFilter", "GroupChatFilter", "GuildChatFilter", "StateChatFilter",
        "UsageChatFilter", "TalentSpecChatFilter", "LocationChatFilter", "RandomChatFilter", "GearChatFilter",
        "QuestChatFilter",
    ):
        if "class " + name not in clean:
            raise AssertionError("SliceChatFilters.cpp is missing %s" % name)
        if "new " + name not in clean:
            raise AssertionError("SliceChatFilters.cpp builds no %s in the chain" % name)
    if "NoteFilters" in clean:
        raise AssertionError("SliceChatFilters.cpp still counts the ported chain as unported")
    for token in ("std::stoul", "std::stoi", "std::stol", "std::stoul"):
        if token in clean:
            raise AssertionError("SliceChatFilters.cpp parses chat text with a throwing conversion (%s)" % token)
    if "GetTargetIcon" not in clean:
        raise AssertionError("the raid-mark filter must read Group::GetTargetIcon")


def check_help_slice(text):
    clean = strip_comments(text)
    if "helptexts::Load()" not in clean:
        raise AssertionError("SliceHelpTexts.cpp LoadBotHelpTexts must read host/text/TbHelpTexts")
    if "ChatHelper::formatValue" not in clean:
        raise AssertionError("SliceHelpTexts.cpp FormatHelpTopic must build the clickable link with ChatHelper::formatValue")
    if "helptexts::MakeList" not in clean or "helptexts::ReplaceAll" not in clean:
        raise AssertionError("SliceHelpTexts.cpp must forward makeList/replace to the pure helpers")
    if "helptexts::NameMatches" not in clean:
        raise AssertionError("SliceHelpTexts.cpp FindBotText must use the pure name match")


def check_help_host(text):
    clean = strip_comments(text)
    if "TbSqlNames::Query" not in clean:
        raise AssertionError("TbHelpTexts.cpp must read the table through the guarded TbSqlNames::Query")
    for column in ("`name`", "`template_text`", "`text`"):
        if column not in clean:
            raise AssertionError("TbHelpTexts.cpp query is missing %s" % column)
    if "ai_playerbot_help_texts" not in clean:
        raise AssertionError("TbHelpTexts.cpp does not read ai_playerbot_help_texts")
    if "schemaMissing" not in clean:
        raise AssertionError("TbHelpTexts.cpp must answer the missing-table case")


def check_stubs(text):
    clean = strip_comments(text)
    for token in ("ChatFilter::", "CompositeChatFilter::", "PlayerbotHelpMgr::", "NoteFilters", "NoteTexts"):
        if token in clean:
            raise AssertionError("SliceLinkStubs.cpp still defines %s (the port owns it now)" % token)


def check_unported(header_text, doc_text):
    for text, name in ((header_text, "UnportedFeatures.h"), (doc_text, "UNPORTED.md")):
        if "help topics" in text or "chat filter chain" in text:
            raise AssertionError("%s still lists help topics or the chat filter chain" % name)
    rows = len(re.findall(r"^\s*X\(", header_text, flags=re.M))
    dead = re.search(r"^## In the table but no longer called \((\d+)\)", doc_text, flags=re.M)
    if dead:
        rows -= int(dead.group(1))
    if 'Still answered "not ported yet" (%d)' % rows not in doc_text:
        raise AssertionError("forever/docs/UNPORTED.md count must be %d" % rows)


def check_topics(generator):
    topics = generator.TOPICS
    names = [name for name, _ in topics]
    if len(names) != len(set(names)):
        raise AssertionError("help topic names must be unique")
    for required in (
        "help:main", "help:search", "help:filters",
        "chatfilter:class", "chatfilter:role", "chatfilter:race", "chatfilter:rti", "chatfilter:combat",
        "chatfilter:level", "chatfilter:gear", "chatfilter:strategy", "chatfilter:group", "chatfilter:guild",
        "chatfilter:state", "chatfilter:usage", "chatfilter:talent spec", "chatfilter:location",
        "chatfilter:random", "chatfilter:quest",
    ):
        if required not in names:
            raise AssertionError("missing help topic %r" % required)
    if "<found>" not in dict(topics)["help:search"]:
        raise AssertionError("help:search must carry the <found> placeholder")
    if "[h:help:filters|" not in dict(topics)["help:main"]:
        raise AssertionError("help:main must link the filter index")

    known = set(names)
    for name, text in topics:
        if not text.strip():
            raise AssertionError("empty help topic %r" % name)
        for code in re.findall(r"\[h:([^|\]]+)\|", text):
            if code not in known:
                raise AssertionError("topic %r links unknown topic %r" % (name, code))
        for line in format_links(text).split("\n"):
            if len(line) > 240:
                raise AssertionError("topic %r has a %d-character chat line after link formatting" % (name, len(line)))


def check_sql(generator, sql_text):
    if generator.render() != sql_text:
        raise AssertionError("the help SQL is stale: run forever/tools/gen_help_texts_sql.py")
    for needle in (
        "CREATE TABLE IF NOT EXISTS `ai_playerbot_help_texts`",
        "`template_changed`",
        "`template_text`",
        "WHERE NOT EXISTS (",
        "`have`.`name` = `seed`.`name`",
    ):
        if needle not in sql_text:
            raise AssertionError("help SQL is missing %r" % needle)
    if "INSERT INTO `ai_playerbot_help_texts` (`name`, `template_text`, `text`" not in sql_text:
        raise AssertionError("help SQL must insert name/template_text/text and the locale cells")


def check_docs(whispers, limits, changelog, sql_readme, capabilities, donor_map, features):
    if "@warrior follow" not in whispers or "Chat filters" not in whispers:
        raise AssertionError("docs/play/commands/whispers.md must document the chat filters")
    if "help <word>" not in whispers and "help <topic>" not in whispers:
        raise AssertionError("docs/play/commands/whispers.md must document the help topics")
    if "help topics" in limits or "chat filters" in limits:
        raise AssertionError("docs/play/known-limitations.md still lists help topics or chat filters")
    if "help topics" not in changelog.lower() and "chat filter" not in changelog.lower():
        raise AssertionError("CHANGELOG.md must name the round")
    if "2026_11_28_00_tortoisebots_help_texts.sql" not in sql_readme:
        raise AssertionError("forever/sql/README.md must describe the help table file")
    if "BOT-HELP" not in capabilities or "CHAT-FILTERS" not in capabilities:
        raise AssertionError("docs/developers/data/capabilities.tsv must carry the help and filter rows")
    if "PlayerbotHelpMgr.cpp" not in donor_map or "ChatFilter.cpp" not in donor_map:
        raise AssertionError("docs/developers/data/donor-map.tsv must record the two donor files")
    if "chat filter" not in features.lower() and "help topic" not in features.lower():
        raise AssertionError("docs/play/features.md must name the player-facing feature")


class HelpFiltersWiring(unittest.TestCase):
    def setUp(self):
        self.filters = read(FILTERS)
        self.help_slice = read(HELP_SLICE)
        self.help_host = read(HELP_HOST)
        self.stubs = read(STUBS)
        self.generator = load_generator()

    def test_files_exist(self):
        for path in (FILTERS, HELP_SLICE, HELP_HOST, HELP_HEADER, FILTER_PURE, HELP_PURE, PURE_TEST, GEN, SQL):
            self.assertTrue(path.exists(), "missing %s" % path.relative_to(ROOT))

    def test_pure_test_builds_and_passes(self):
        ok, out = run_pure_test()
        self.assertTrue(ok, out)

    def test_help_loader_reads_rows_and_survives_a_missing_table(self):
        ok, out = run_help_loader_cpp()
        self.assertTrue(ok, out)

    def test_filter_slice(self):
        check_filter_slice(self.filters)

    def test_help_slice(self):
        check_help_slice(self.help_slice)

    def test_help_host(self):
        check_help_host(self.help_host)

    def test_stubs_are_gone(self):
        check_stubs(self.stubs)

    def test_unported_list(self):
        check_unported(read(UNPORTED_HEADER), read(UNPORTED_DOC))

    def test_topics(self):
        check_topics(self.generator)

    def test_sql_is_current(self):
        check_sql(self.generator, read(SQL))

    def test_docs(self):
        check_docs(
            read(WHISPERS_DOC),
            read(LIMITS_DOC),
            read(CHANGELOG),
            read(SQL_README),
            read(CAPABILITIES),
            read(DONOR_MAP),
            read(FEATURES_DOC),
        )


if __name__ == "__main__":
    unittest.main()
