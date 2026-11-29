#!/usr/bin/env python3
"""Wiring pins and mutations for bot text localization (#43) and the engine text table (#305 R1).

Run:
  python3 -m unittest forever/tools/test_text_wiring.py
  TEXT_MUTATE=1 python3 -m unittest forever/tools/test_text_wiring.py
"""
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "forever" / "src"
HOST = SRC / "host"
PLAYER = HOST / "player"
CONF = ROOT / "forever" / "conf" / "tortoisebots.conf.dist"
SLICE_STUBS = SRC / "slice" / "SliceLinkStubs.cpp"
SLICE_TEXTS = SRC / "slice" / "SliceBotTexts.cpp"
HOST_TEXTS = HOST / "text" / "TbBotTexts.cpp"
QUEST_ACTION = ROOT / "ai" / "playerbot" / "strategy" / "actions" / "QuestAction.cpp"
ACCEPT_QUEST_ACTION = ROOT / "ai" / "playerbot" / "strategy" / "actions" / "AcceptQuestAction.cpp"
USE_ITEM_ACTION = ROOT / "ai" / "playerbot" / "strategy" / "actions" / "UseItemAction.cpp"
PLAYERBOT_AI_CHAT = ROOT / "ai" / "playerbot" / "PlayerbotAIChat.cpp"
TB_DOCS = ROOT / "forever" / "docs" / "TB-COMMANDS.md"
UNPORTED_DOCS = ROOT / "forever" / "docs" / "UNPORTED.md"
FEATURES_DOCS = ROOT / "docs" / "play" / "features.md"
CFG_DOCS = ROOT / "docs" / "server" / "configuration.md"
PURE_TEST = ROOT / "forever" / "tools" / "test_text_pure.cpp"


def read(path):
    return Path(path).read_text(encoding="utf-8", errors="replace") if Path(path).exists() else ""


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    if not m:
        raise AssertionError(f"function not found: {signature_regex}")
    start = source.index("{", m.end() - 1 if source[m.end() - 1] == "{" else m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError(f"unbalanced braces in {signature_regex}")


def catalog_keys(catalog_text):
    return set(re.findall(r'\{\s*"([^"]+)"\s*,\s*\{', strip_comments(catalog_text)))


def check_catalog_keys(catalog_text, src_texts):
    keys = catalog_keys(catalog_text)
    if not keys:
        raise AssertionError("TbTextCatalog.h defines no catalog keys")
    call_re = re.compile(r'tbtext::(?:Whisper|For)\s*\([^;]*?,\s*"([^"]+)"')
    for rel, text in src_texts.items():
        clean = strip_comments(text)
        for m in call_re.finditer(clean):
            key = m.group(1)
            if key not in keys:
                raise AssertionError(f"{rel}: key {key!r} is missing from TbTextCatalog.h")


def check_locale_of(tbtext_cpp):
    clean = strip_comments(tbtext_cpp)
    body = function_body(clean, r"uint8_t\s+LocaleOf\s*\([^)]*\)\s*\{")
    for pin in (
        "GetSessionDbLocaleIndex()",
        "IsKnownBot(",
        "English(",
        "LOCALE_enUS",
    ):
        if pin not in body:
            raise AssertionError(f"LocaleOf lost `{pin}`")
    if not re.search(r"if\s*\(\s*!s_localize", body) and "s_localize" not in body:
        raise AssertionError("LocaleOf must check s_localize")


def check_no_db_or_network(texts):
    forbidden = re.compile(r"\b(?:Database|Query|Execute|http|curl|socket)\b", re.I)
    for name, text in texts.items():
        clean = strip_comments(text)
        m = forbidden.search(clean)
        if m:
            raise AssertionError(f"{name} contains forbidden token `{m.group(0)}`")


def check_pure_core_free(pure_h):
    clean = strip_comments(pure_h)
    for forbidden in ("Player.h", "Config.h", "ObjectMgr.h", "WorldSession.h", "Common.h", "Define.h"):
        if forbidden in clean:
            raise AssertionError(f"TbTextPure.h must stay core-free (includes {forbidden})")


def check_defaults(tbtext_cpp, conf_text, addon_info_text):
    clean = strip_comments(tbtext_cpp)
    if 'GetBoolDefault("TortoiseBots.Texts.Localize", false)' not in clean:
        raise AssertionError("TbText.cpp LoadConfig must read TortoiseBots.Texts.Localize defaulting to false")
    if "bool s_localize = false;" not in clean:
        raise AssertionError("TbText.cpp must initialize s_localize = false")
    if re.search(r"^TortoiseBots\.Texts\.Localize\s*=\s*0$", conf_text, re.M) is None:
        raise AssertionError("tortoisebots.conf.dist must set TortoiseBots.Texts.Localize = 0")
    block = re.search(r"#\s+TortoiseBots\.Texts\.Localize\n(.*?)\n\n", conf_text, re.S)
    if not block or not re.search(r"Default:\s+0\b", block.group(1)):
        raise AssertionError("tortoisebots.conf.dist must state Default: 0 for TortoiseBots.Texts.Localize")
    if not re.search(
        r'\{\s*"texts-localize",\s*"TortoiseBots\.Texts\.Localize",\s*true,\s*0,\s*"Bot whispers in your language"\s*\}',
        strip_comments(addon_info_text),
    ):
        raise AssertionError("TbAddonInfo.cpp kFeatures must carry the off-by-default texts-localize row")


def check_commands_registered(scripts_cpp, player_cmd_cpp):
    scripts = strip_comments(scripts_cpp)
    if "tbtext::LoadConfig();" not in scripts:
        raise AssertionError("TbScripts.cpp must call tbtext::LoadConfig()")
    link_pos = scripts.find('{ "link",')
    text_pos = scripts.find('{ "text",')
    if link_pos < 0 or text_pos < 0 or text_pos < link_pos:
        raise AssertionError("TbScripts.cpp must register `{ \"text\", HandleText, ... }` after `link`")
    if not re.search(
        r'\{\s*"text"\s*,\s*HandleText\s*,\s*rbac::RBAC_PERM_COMMAND_GM\s*,\s*Console::No\s*\}',
        scripts,
    ):
        raise AssertionError("TbScripts.cpp `.tb text` row does not match RBAC_PERM_COMMAND_GM, Console::No")
    if "tbtext::Whisper(" not in scripts:
        raise AssertionError("TbScripts.cpp HandleText must dispatch via tbtext::Whisper")

    pcmd = strip_comments(player_cmd_cpp)
    dispatch = function_body(pcmd, r"bool\s+Dispatch\s*\(\s*Player\*\s*player\s*,\s*std::string_view\s+rest\s*\)\s*\{")
    features_at = dispatch.find('verb == "features"')
    lang_at = dispatch.find('verb == "language"')
    gate_at = dispatch.find("!s_commands && !caller.gm")
    if features_at < 0 or lang_at < 0 or gate_at < 0:
        raise AssertionError("TbPlayerCmd.cpp Dispatch missing features, language, or s_commands gate")
    if not (features_at < lang_at < gate_at):
        raise AssertionError("TbPlayerCmd.cpp `.bot language` must sit after `features` and before `!s_commands && !caller.gm`")
    if ".bot language auto|en|status" not in pcmd:
        raise AssertionError("TbPlayerCmd.cpp missing `.bot language` help line")


def check_engine_untouched(stubs_cpp):
    # #305 R1 moved every PlayerbotTextMgr member to slice/SliceBotTexts.cpp, and R2 moved the help manager to
    # slice/SliceHelpTexts.cpp. Their own pins live in test_bot_texts_sql.py and test_help_filters_wiring.py.
    clean = strip_comments(stubs_cpp)
    if re.search(r"PlayerbotTextMgr::", clean):
        raise AssertionError("SliceLinkStubs.cpp must not define PlayerbotTextMgr members (they moved to SliceBotTexts.cpp)")
    if re.search(r"PlayerbotHelpMgr::", clean):
        raise AssertionError("SliceLinkStubs.cpp must not define PlayerbotHelpMgr members (they moved to SliceHelpTexts.cpp)")


def check_bot_texts_wiring(slice_texts, host_texts, conf_text):
    clean = strip_comments(slice_texts)
    body = function_body(clean, r"std::string\s+PlayerbotTextMgr::GetBotText\s*\(\s*std::string\s+name\s*\)\s*\{")
    if "bottexts::Get(name)" not in body:
        raise AssertionError("SliceBotTexts.cpp GetBotText(std::string) must forward to TbBotTexts")
    if "bottexts::Load()" not in clean:
        raise AssertionError("SliceBotTexts.cpp LoadBotTexts must forward to TbBotTexts::Load")
    priority = function_body(clean, r"int32\s+PlayerbotTextMgr::GetLocalePriority\s*\(\s*\)\s*\{")
    if "return -1;" not in priority:
        raise AssertionError("SliceBotTexts.cpp GetLocalePriority must stay -1 (the texts answer English)")

    host = strip_comments(host_texts)
    if "TbSqlNames::Query" not in host:
        raise AssertionError("TbBotTexts.cpp must read the table through the guarded TbSqlNames::Query")
    if 'GetBoolDefault("TortoiseBots.BotTexts.Enable", false)' not in host:
        raise AssertionError("TbBotTexts.cpp must read TortoiseBots.BotTexts.Enable defaulting to false")
    load_body = function_body(host, r"void\s+Load\s*\(\s*\)\s*\{")
    schema_block = re.search(r"if\s*\(\s*schemaMissing\s*\)\s*\{([^}]*)\}", load_body, re.S)
    if not schema_block or "s_enabled = false;" not in schema_block.group(1):
        raise AssertionError("TbBotTexts.cpp Load() must set s_enabled = false when schemaMissing is true")
    if re.search(r"^TortoiseBots\.BotTexts\.Enable\s*=\s*0$", conf_text, re.M) is None:
        raise AssertionError("tortoisebots.conf.dist must set TortoiseBots.BotTexts.Enable = 0")
    block = re.search(r"#\s+TortoiseBots\.BotTexts\.Enable\n(.*?)\n\n", conf_text, re.S)
    if not block or not re.search(r"Default:\s+0\b", block.group(1)):
        raise AssertionError("tortoisebots.conf.dist must state Default: 0 for TortoiseBots.BotTexts.Enable")


def check_use_item_amount(use_item_action):
    ui = strip_comments(use_item_action)
    body = function_body(ui, r"bool\s+UseAction::UseItemInternal\s*\([^)]*\)\s*\{")
    if re.search(r'replyArgs\["%amount"\]\s*=\s*count\s*;', body):
        raise AssertionError(
            'UseItemAction.cpp assigns uint32 count directly to replyArgs["%amount"] (std::string::operator=(char))'
        )
    if not re.search(r'replyArgs\["%amount"\]\s*=\s*std::to_string\s*\(\s*remaining\s*\)\s*;', body):
        raise AssertionError('UseItemAction.cpp must report the count left after the use in replyArgs["%amount"]')
    if re.search(r"if\s*\(\s*count\s*>\s*1\s*\)", body):
        raise AssertionError(
            'UseItemAction.cpp treats one item left as "the last one"; only zero left is the last one'
        )
    if not re.search(r"if\s*\(\s*remaining\s*>\s*0\s*\)", body):
        raise AssertionError("UseItemAction.cpp must choose the remaining line on remaining > 0")
    if "countBeforeUse" not in body:
        raise AssertionError("UseItemAction.cpp must read the stack count before the use (a cast takes its item later)")


def check_quest_accept_privacy(quest_action, accept_quest_action, use_item_action, ai_chat):
    qa = strip_comments(quest_action)
    accept_body = function_body(qa, r"bool\s+QuestAction::AcceptQuest\s*\([^)]*\)\s*\{")
    if "QuestAcceptIsPrivate(success, TortoiseBots::bottexts::Enabled())" not in accept_body:
        raise AssertionError("QuestAction::AcceptQuest must gate isPrivate with QuestAcceptIsPrivate(success, TortoiseBots::bottexts::Enabled())")
    if re.search(r"ai->TellPlayer\s*\(\s*requester\s*,\s*outputMessage\s*,\s*[^,]+,\s*false\s*\)", accept_body):
        raise AssertionError("QuestAction::AcceptQuest still passes literal isPrivate=false on quest_accepted")

    aq = strip_comments(accept_quest_action)
    for fn_sig in (
        r"bool\s+AcceptQuestShareAction::Execute\s*\([^)]*\)\s*\{",
        r"bool\s+ConfirmQuestAction::Execute\s*\([^)]*\)\s*\{",
        r"bool\s+QuestDetailsAction::Execute\s*\([^)]*\)\s*\{",
    ):
        body = function_body(aq, fn_sig)
        if 'BOT_TEXT("quest_accept")' not in body:
            raise AssertionError(f"{fn_sig} missing quest_accept reply")
        if "QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled())" not in body:
            raise AssertionError(f"{fn_sig} must pass QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled())")

    ui = strip_comments(use_item_action)
    use_quest_body = function_body(ui, r"bool\s+UseAction::UseQuestGiverItem\s*\([^)]*\)\s*\{")
    if "QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled())" not in use_quest_body:
        raise AssertionError("UseAction::UseQuestGiverItem must pass QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled())")

    chat = strip_comments(ai_chat)
    tell_body = function_body(chat, r"bool\s+PlayerbotAI::TellPlayerNoFacing\s*\([^)]*\)\s*\{")
    if "if (!isPrivate && bot->GetGroup())" not in tell_body:
        raise AssertionError("TellPlayerNoFacing must keep !isPrivate guard before group party/raid routing")


def check_r2_sites(src_texts):
    # Every module whisper site in R2 routes through tbtext.
    guild_join = strip_comments(src_texts["forever/src/host/TbHostGuildJoin.cpp"])
    if "bot->Whisper(" in guild_join or "tbtext::Whisper(" not in guild_join:
        raise AssertionError("TbHostGuildJoin.cpp must route all whispers through tbtext::Whisper")
    ritual = strip_comments(src_texts["forever/src/host/TbHostRitualFill.cpp"])
    if "bot->Whisper(" in ritual or 'tbtext::Whisper(bot, initiator, "tb_ritual_using"' not in ritual:
        raise AssertionError("TbHostRitualFill.cpp must route its whisper through tbtext::Whisper")
    enchant = strip_comments(src_texts["forever/src/host/TbHostGuildOrderEnchant.cpp"])
    if "bot->Whisper(" in enchant or "tbtext::Whisper(" not in enchant:
        raise AssertionError("TbHostGuildOrderEnchant.cpp must route all whispers through tbtext::Whisper")
    hint = strip_comments(src_texts["forever/src/host/TbHostAddonHint.cpp"])
    if "tbtext::For(" not in hint:
        raise AssertionError("TbHostAddonHint.cpp must localize its hint via tbtext::For")


def check_docs(tb_docs, unported_docs, features_docs, cfg_docs):
    for needle in (".tb text", ".bot language", "Bot texts and languages"):
        if needle not in tb_docs:
            raise AssertionError(f"TB-COMMANDS.md missing `{needle}`")
    if "TortoiseBots.Texts.Localize" not in features_docs:
        raise AssertionError("docs/play/features.md missing TortoiseBots.Texts.Localize")
    if "TortoiseBots.Texts.Localize" not in cfg_docs:
        raise AssertionError("docs/server/configuration.md missing TortoiseBots.Texts.Localize")
    if "tbtext::Whisper" not in unported_docs and "module whispers" not in unported_docs.lower():
        raise AssertionError("forever/docs/UNPORTED.md must note module whispers vs engine BOT_TEXT")


def run_pure_cpp(pure_h_text, catalog_h_text):
    gxx = shutil.which("g++")
    if not gxx:
        return True, "skipped (no g++)"
    with tempfile.TemporaryDirectory(prefix="text-pure-") as tmp:
        host_dir = Path(tmp) / "host"
        host_dir.mkdir(parents=True)
        (host_dir / "TbTextPure.h").write_text(pure_h_text, encoding="utf-8")
        (host_dir / "TbTextCatalog.h").write_text(catalog_h_text, encoding="utf-8")
        (host_dir / "TbQuestOfferPure.h").write_text(read(HOST / "TbQuestOfferPure.h"), encoding="utf-8")
        exe = Path(tmp) / "test_text_pure"
        built = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", tmp, str(PURE_TEST), "-o", str(exe)],
            capture_output=True,
            text=True,
            timeout=120,
        )
        if built.returncode != 0:
            return False, built.stdout + built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
        return ran.returncode == 0, ran.stdout + ran.stderr


def run_bot_texts_loader_cpp():
    gxx = shutil.which("g++")
    if not gxx:
        return True, "skipped (no g++)"
    with tempfile.TemporaryDirectory(prefix="bot-texts-load-") as tmp:
        tmp_path = Path(tmp)
        (tmp_path / "Config.h").write_text(
            "#pragma once\n"
            "#include <string>\n"
            "struct FakeConfigMgr {\n"
            "    bool botTextsEnable = false;\n"
            "    bool GetBoolDefault(char const*, bool def) const { return botTextsEnable; }\n"
            "};\n"
            "inline FakeConfigMgr* sConfigMgrPtr() { static FakeConfigMgr mgr; return &mgr; }\n"
            "#define sConfigMgr sConfigMgrPtr()\n",
            encoding="utf-8",
        )
        (tmp_path / "DatabaseEnv.h").write_text(
            "#pragma once\n"
            "#include <cstddef>\n"
            "#include <cstdint>\n"
            "#include <memory>\n"
            "#include <string>\n"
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
            "    bool tablePresent = false;\n"
            "    int queries = 0;\n"
            "    QueryResult Query(char const* sql) {\n"
            "        ++queries;\n"
            "        std::string s(sql ? sql : \"\");\n"
            "        if (s.find(\"information_schema.COLUMNS\") != std::string::npos) {\n"
            "            auto res = std::make_shared<ResultSet>();\n"
            "            Field f; f.u64 = tablePresent ? 10 : 0;\n"
            "            res->rows.push_back({f});\n"
            "            return res;\n"
            "        }\n"
            "        if (!tablePresent)\n"
            "            return QueryResult();\n"
            "        auto res = std::make_shared<ResultSet>();\n"
            "        std::vector<Field> row(10);\n"
            "        row[0].str = \"quest_accept\";\n"
            "        row[1].str = \"Quest accepted\";\n"
            "        res->rows.push_back(std::move(row));\n"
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
        (tmp_path / "Random.h").write_text(
            "#pragma once\n"
            "#include <cstdint>\n"
            "inline std::uint32_t urand(std::uint32_t min, std::uint32_t) { return min; }\n",
            encoding="utf-8",
        )
        driver = tmp_path / "driver.cpp"
        driver.write_text(
            "#include \"Config.h\"\n"
            "#include \"DatabaseEnv.h\"\n"
            "#include \"host/text/TbBotTexts.h\"\n"
            "#include \"host/text/TbBotTextsPure.h\"\n"
            "#include <cstdio>\n"
            "int main() {\n"
            "    sConfigMgr->botTextsEnable = true;\n"
            "    WorldDatabase.tablePresent = false;\n"
            "    TortoiseBots::bottexts::Load();\n"
            "    if (TortoiseBots::bottexts::Enabled()) {\n"
            "        std::printf(\"FAIL: Enabled() stayed true when schemaMissing is true\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    if (TortoiseBots::bottexts::QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled())) {\n"
            "        std::printf(\"FAIL: QuestAcceptIsPrivate stayed true when schemaMissing is true\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    if (!TortoiseBots::bottexts::Get(\"quest_accept\").empty()) {\n"
            "        std::printf(\"FAIL: Get() non-empty when schemaMissing is true\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    if (!TortoiseBots::bottexts::Get(\"quest_accept\", { { \"%q\", \"x\" } }).empty() ||\n"
            "        !TortoiseBots::bottexts::Get(\"no_such_key\", { { \"%q\", \"x\" } }).empty()) {\n"
            "        std::printf(\"FAIL: placeholder Get() answered a key while bot texts are off\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    WorldDatabase.tablePresent = true;\n"
            "    TortoiseBots::bottexts::Load();\n"
            "    if (!TortoiseBots::bottexts::Enabled()) {\n"
            "        std::printf(\"FAIL: Enabled() false when table is present\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    if (!TortoiseBots::bottexts::QuestAcceptIsPrivate(true, TortoiseBots::bottexts::Enabled())) {\n"
            "        std::printf(\"FAIL: QuestAcceptIsPrivate false when table is present\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    if (TortoiseBots::bottexts::Get(\"quest_accept\") != \"Quest accepted\") {\n"
            "        std::printf(\"FAIL: Get(quest_accept) returned unexpected text\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    if (TortoiseBots::bottexts::Get(\"quest_accept\", { { \"%q\", \"x\" } }) != \"Quest accepted\" ||\n"
            "        TortoiseBots::bottexts::Get(\"no_such_key\", { { \"%q\", \"x\" } }) != \"no_such_key\") {\n"
            "        std::printf(\"FAIL: placeholder Get() lost its text or its name fallback while bot texts are on\\n\");\n"
            "        return 1;\n"
            "    }\n"
            "    std::printf(\"test_bot_texts_load: passed\\n\");\n"
            "    return 0;\n"
            "}\n",
            encoding="utf-8",
        )
        exe = tmp_path / "test_bot_texts_load"
        built = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
             "-I", str(tmp_path), "-I", str(SRC),
             str(HOST_TEXTS), str(driver), "-o", str(exe)],
            capture_output=True, text=True, timeout=120,
        )
        if built.returncode != 0:
            return False, built.stdout + built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
        return ran.returncode == 0, ran.stdout + ran.stderr


class TextWiring(unittest.TestCase):
    def setUp(self):
        self.pure_h = read(HOST / "TbTextPure.h")
        self.catalog_h = read(HOST / "TbTextCatalog.h")
        self.tbtext_h = read(HOST / "TbText.h")
        self.tbtext_cpp = read(HOST / "TbText.cpp")
        self.scripts_cpp = read(SRC / "TbScripts.cpp")
        self.player_cmd_cpp = read(PLAYER / "TbPlayerCmd.cpp")
        self.addon_info_cpp = read(HOST / "TbAddonInfo.cpp")
        self.conf_text = read(CONF)
        self.stubs_cpp = read(SLICE_STUBS)
        self.slice_texts = read(SLICE_TEXTS)
        self.host_texts = read(HOST_TEXTS)
        self.quest_action = read(QUEST_ACTION)
        self.accept_quest_action = read(ACCEPT_QUEST_ACTION)
        self.use_item_action = read(USE_ITEM_ACTION)
        self.ai_chat = read(PLAYERBOT_AI_CHAT)
        self.src_texts = {
            str(p.relative_to(ROOT)).replace(os.sep, "/"): p.read_text(encoding="utf-8", errors="replace")
            for p in list(SRC.rglob("*.cpp")) + list(SRC.rglob("*.h"))
        }

    def test_pure_test_builds_and_passes(self):
        ok, out = run_pure_cpp(self.pure_h, self.catalog_h)
        self.assertTrue(ok, out)

    def test_catalog_keys_exist_for_every_call(self):
        check_catalog_keys(self.catalog_h, self.src_texts)

    def test_locale_of_reads_session_locale_and_gates(self):
        check_locale_of(self.tbtext_cpp)

    def test_no_db_or_network_calls(self):
        check_no_db_or_network({
            "TbTextPure.h": self.pure_h,
            "TbTextCatalog.h": self.catalog_h,
            "TbText.h": self.tbtext_h,
            "TbText.cpp": self.tbtext_cpp,
        })

    def test_pure_header_is_core_free(self):
        check_pure_core_free(self.pure_h)

    def test_defaults_off_and_synced(self):
        check_defaults(self.tbtext_cpp, self.conf_text, self.addon_info_cpp)

    def test_commands_and_config_registered(self):
        check_commands_registered(self.scripts_cpp, self.player_cmd_cpp)

    def test_engine_text_stubs_gone(self):
        check_engine_untouched(self.stubs_cpp)

    def test_bot_texts_wiring(self):
        check_bot_texts_wiring(self.slice_texts, self.host_texts, self.conf_text)

    def test_bot_texts_load_disables_when_table_missing(self):
        ok, out = run_bot_texts_loader_cpp()
        self.assertTrue(ok, out)

    def test_use_item_remaining_amount_is_formatted(self):
        check_use_item_amount(self.use_item_action)

    def test_quest_accept_whispers_requester_when_enabled(self):
        check_quest_accept_privacy(self.quest_action, self.accept_quest_action, self.use_item_action, self.ai_chat)

    def test_r2_whispers_wired(self):
        check_r2_sites(self.src_texts)

    def test_docs_updated(self):
        check_docs(read(TB_DOCS), read(UNPORTED_DOCS), read(FEATURES_DOCS), read(CFG_DOCS))


@unittest.skipUnless(os.environ.get("TEXT_MUTATE") == "1", "mutations run with TEXT_MUTATE=1")
class Mutations(unittest.TestCase):
    def test_default_on_caught(self):
        tbtext_cpp = read(HOST / "TbText.cpp")
        conf_text = read(CONF)
        addon_info = read(HOST / "TbAddonInfo.cpp")
        mutated = tbtext_cpp.replace('GetBoolDefault("TortoiseBots.Texts.Localize", false)',
                                     'GetBoolDefault("TortoiseBots.Texts.Localize", true)', 1)
        self.assertNotEqual(mutated, tbtext_cpp)
        with self.assertRaises(AssertionError):
            check_defaults(mutated, conf_text, addon_info)

    def test_locale_ignored_caught(self):
        tbtext_cpp = read(HOST / "TbText.cpp")
        anchor = "return static_cast<uint8_t>(session->GetSessionDbLocaleIndex());"
        self.assertIn(anchor, tbtext_cpp)
        mutated = tbtext_cpp.replace(anchor, "return 3;", 1)
        with self.assertRaises(AssertionError):
            check_locale_of(mutated)

    def test_no_fallback_caught(self):
        if not shutil.which("g++"):
            self.skipTest("no g++")
        pure_h = read(HOST / "TbTextPure.h")
        catalog_h = read(HOST / "TbTextCatalog.h")
        anchor = "return row.cell[0] ? std::string_view(row.cell[0]) : std::string_view();"
        self.assertIn(anchor, pure_h)
        mutated = pure_h.replace(anchor, 'return std::string_view("");', 1)
        ok, _ = run_pure_cpp(mutated, catalog_h)
        self.assertFalse(ok, "no-fallback mutation survived test_text_pure")

    def test_db_call_caught(self):
        tbtext_cpp = read(HOST / "TbText.cpp")
        mutated = tbtext_cpp + "\nstatic void BadMutant() { CharacterDatabase.Query(\"SELECT 1\"); }\n"
        with self.assertRaises(AssertionError):
            check_no_db_or_network({"TbText.cpp": mutated})


if __name__ == "__main__":
    unittest.main()
