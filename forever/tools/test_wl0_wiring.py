"""Wiring pins for the world slice W0-A (the pool: registry and creation).

The decisions themselves are exercised by standalone tests (forever/tools/test_pool_composition_policy.cpp); these pins read the
sources and prove the ORDER and the CUTS stay where FOREVER-W0-W4-SPEC.md, round W0-A, and forever/docs/W0-A-NOTES.md put them:
the pool writes only its own characters-database tables and only through the WL0 guard, a created character is the core's own
creation in its race's start position, its account comes from `AccountMgr::CreateAccount` and its password is never logged or
stored, creation is paced and stops on a failure, and the config's fallbacks are the shipped template's values.

Run: python3 -m unittest forever/tools/test_wl0_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MGR_CPP = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
REG_H = (ROOT / "forever/src/host/pool/TbPoolRegistry.h").read_text()
REG = (ROOT / "forever/src/host/pool/TbPoolRegistry.cpp").read_text()
CREATE_H = (ROOT / "forever/src/host/pool/TbPoolCreate.h").read_text()
CREATE = (ROOT / "forever/src/host/pool/TbPoolCreate.cpp").read_text()
POLICY = (ROOT / "ai/playerbot/policy/world/PoolCompositionPolicy.h").read_text()
POLICY_TEST = (ROOT / "forever/tools/test_pool_composition_policy.cpp").read_text()
COMPAT_F = (ROOT / "forever/src/compat/TbCompat_WL0.h").read_text()
COMPAT_T = (ROOT / "ai/cmangos-compat-wl0.h").read_text()
WRAPPER = (ROOT / "ai/playerbot/TbCompatWL0.h").read_text()
NAMES = (ROOT / "runtime/BotNameService.cpp").read_text()
SQL = (ROOT / "forever/sql/characters/2026_11_20_01_tb_pool.sql").read_text()
CONF = (ROOT / "forever/conf/tortoisebots.conf.dist").read_text()
LIST = (ROOT / "forever/SLICE-W0.txt").read_text()
CMAKE = (ROOT / "CMakeLists.txt").read_text()
GEN = (ROOT / "forever/tools/slice_gen_context.py").read_text()


def func(text, signature):
    """The text of the function whose definition line contains `signature` (up to its closing brace)."""
    i = text.index(signature)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


def log_calls(text):
    """The format strings of the core log calls and the command replies in a source text."""
    calls = []
    for m in re.finditer(r"TC_LOG_(?:TRACE|DEBUG|INFO|WARN|ERROR)\(\s*\"[^\"]*\"\s*,\s*(.*?)\);", text, re.S):
        calls.append(m.group(1))
    for m in re.finditer(r"PSendSysMessage\((.*?)\);", text, re.S):
        calls.append(m.group(1))
    return calls


class Creation(unittest.TestCase):
    def test_a_created_character_is_the_core_creation_in_its_race_start_position(self):
        body = func(MGR_CPP, "std::string BotMgr::CreateCharacter(")
        self.assertIn("info.UseNPE = false;", body)
        self.assertLess(body.index("info.UseNPE = false;"), body.index("player->Create("))
        self.assertIn("SetAtLoginFlag(AT_LOGIN_FIRST)", body)
        self.assertIn("player->SaveToDB(", body)
        # The pool creates through that one call, never with its own Player::Create.
        self.assertIn("BotMgr::Instance().CreateCharacter(accountId, name", func(CREATE, "Step MakeOne("))
        self.assertNotIn("Player::Create", CREATE)

    def test_the_composition_is_the_policy_and_the_gender_is_rolled(self):
        body = func(CREATE, "Step MakeOne(")
        self.assertIn("world::CompositionAt(", body)
        self.assertIn("world::GenderAt(", body)
        self.assertIn("PickBotCharacterName(composition.race, composition.klass, gender)", body)
        # And the policy is the one the spec pins: the vanilla pairs, the races the test refuses.
        self.assertIn("RaceHuman = 1", POLICY)
        self.assertIn("RaceTroll = 8", POLICY)
        self.assertIn("ClassDruid = 11", POLICY)
        for refused in ("IsVanillaPair(w::RaceHuman, 6 /*death knight*/)", "IsVanillaPair(w::RaceOrc, w::ClassPaladin)",
                        "IsVanillaPair(w::RaceTauren, w::ClassRogue)"):
            self.assertIn(refused, POLICY_TEST)
        self.assertIn("perRace[race] >= 12 && perRace[race] <= 13", POLICY_TEST)

    def test_accounts_come_from_the_core_and_the_password_is_never_logged_or_stored(self):
        body = func(CREATE, "std::uint32_t AccountFor(")
        self.assertIn("sAccountMgr->CreateAccount(username, password)", body)
        self.assertIn("AOR_NAME_ALREADY_EXIST", body)
        self.assertLess(body.index("sAccountMgr->CreateAccount(username, password)"), body.index("AccountMgr::GetId(username)"))
        self.assertIn("std::fill(password.begin(), password.end(), '\\0')", body)
        # A result other than OK or ALREADY_EXIST stops the job with the code (the spec's U4).
        self.assertIn("result != AccountOpResult::AOR_OK", body)
        self.assertIn("uint32(result)", body)
        for text, what in ((CREATE, "host/pool/TbPoolCreate.cpp"), (REG, "host/pool/TbPoolRegistry.cpp")):
            for call in log_calls(text):
                self.assertNotIn("password", call.lower(), what + ": a log or reply names the password")
        self.assertNotIn("password", REG_H.lower())
        # Never stored: the registry's own row carries no password field.
        self.assertNotIn("password", func(REG, "bool StoreAccount("))

    def test_the_pool_caps_characters_per_account_and_paces_creation(self):
        self.assertIn("kCharactersPerAccount = 10", REG)
        self.assertIn("< kCharactersPerAccount", func(REG, "std::uint32_t AccountWithRoom("))
        self.assertNotIn("< 10", func(REG, "std::uint32_t AccountWithRoom("))
        self.assertIn("60000 / rate", func(CREATE, "CreateStart StartCreate("))
        self.assertIn("s.nextMs = s.intervalMs;", func(CREATE, "void CreateUpdate("))
        # One character per tick at most: MakeOne is called once, from the update, and the job never loops inside it.
        self.assertEqual(CREATE.count("MakeOne(s)"), 1)
        body = func(CREATE, "void CreateUpdate(")
        self.assertEqual(body.count("MakeOne(s)"), 1)

    def test_the_rate_reaches_the_creation_from_the_config(self):
        self.assertIn('GetBoolDefault("TortoiseBots.Pool.Enable", false)', REG)
        self.assertIn('GetIntDefault("TortoiseBots.Pool.CreatePerMinute", 30)', REG)
        self.assertIn("TortoiseBots.Pool.Enable = 0", CONF)
        self.assertIn("TortoiseBots.Pool.CreatePerMinute = 30", CONF)
        self.assertIn("return s.enabled ? s.createPerMinute : 0;", REG)


class Registry(unittest.TestCase):
    def test_every_statement_is_the_wl0_guard_and_its_two_tables(self):
        for name in ("ReadAccounts", "ReadCharacters", "FindCharacter", "StoreAccount", "StoreCharacter"):
            body = func(REG, name + "(") if name != "FindCharacter" else func(REG, "bool FindCharacter(")
            self.assertNotIn("CharacterDatabase.Query", body, name)
            self.assertNotIn("CharacterDatabase.PQuery", body, name)
            self.assertNotRegex(body, r"LoginDatabase", name)
        self.assertIn("PoolCharacterQueryCompat(", REG)
        self.assertIn("PoolCharacterExecuteCompat(", REG)
        self.assertIn("CharacterSchemaHasCompat(", REG)
        # The whitelist of the guard is exactly the two tables of the migration.
        self.assertIn('table == "tb_pool_account" || table == "tb_pool_character"', COMPAT_F)
        self.assertIn('"INSERT INTO `"', COMPAT_F)
        self.assertIn('"CREATE TABLE IF NOT EXISTS `"', COMPAT_F)

    def test_a_missing_table_is_pool_off_with_one_line(self):
        body = func(REG, "bool CheckSchema(")
        self.assertIn("s.tableWarned", body)
        self.assertIn("the bot pool is off", body)
        self.assertIn("forever/sql/characters/2026_11_20_01_tb_pool.sql", body)
        # Never an abort: the guard asks information_schema first (compat/TbCompat_CharStore.h) and answers null.
        self.assertIn("CharacterSchemaHasCompat(table, columns)", COMPAT_F)
        self.assertIn("return QueryResult();", COMPAT_F)

    def test_nothing_under_host_pool_reads_a_database_directly(self):
        for path in (ROOT / "forever/src/host/pool").glob("*"):
            text = path.read_text()
            for forbidden in ("CharacterDatabase.Query(", "CharacterDatabase.PQuery(", "CharacterDatabase.Execute(", "LoginDatabase"):
                self.assertNotIn(forbidden, text, str(path))

    def test_the_accounts_are_validated_without_auth_sql(self):
        self.assertIn("bool AccountExists(Account const& account)", REG)
        self.assertIn("AccountMgr::GetName(account.id, name)", REG)
        self.assertNotIn("LoginDatabase", REG)

    def test_the_migration_names_the_specified_columns(self):
        for table, columns in (
                ("tb_pool_account", ("account_id", "username", "created")),
                ("tb_pool_character", ("guid", "account_id", "race", "class", "gender", "created", "last_login", "last_logout"))):
            self.assertIn("CREATE TABLE IF NOT EXISTS `" + table + "`", SQL)
            for column in columns:
                self.assertIn("`" + column + "`", SQL)
        self.assertEqual(len(re.findall(r"^CREATE TABLE IF NOT EXISTS", SQL, re.M)), 2)
        self.assertIn("PRIMARY KEY (`account_id`)", SQL)
        self.assertIn("PRIMARY KEY (`guid`)", SQL)
        # The same DDL is in the registry, so an enabled server needs no migration.
        self.assertIn("kCreateAccountTable", REG)
        self.assertIn("kCreateCharacterTable", REG)


class Compat(unittest.TestCase):
    def test_both_sides_of_the_name_check_and_the_wrapper(self):
        self.assertIn("inline bool CheckPlayerNameCompat(std::string const& name)", COMPAT_F)
        self.assertIn("ObjectMgr::CheckPlayerName(name, LOCALE_enUS, true) == CHAR_NAME_SUCCESS", COMPAT_F)
        # Turtle keeps the call it always made.
        self.assertIn("ObjectMgr::CheckPlayerName(name, true) == CHAR_NAME_SUCCESS", COMPAT_T)
        self.assertIn('__has_include("TbCompat_WL0.h")', WRAPPER)
        self.assertIn('#include "TbCompat_WL0.h"', WRAPPER)
        self.assertIn('#include "cmangos-compat-wl0.h"', WRAPPER)
        # The name service calls the pair, not the core's signature.
        self.assertIn("CheckPlayerNameCompat(name)", NAMES)
        self.assertNotIn("ObjectMgr::CheckPlayerName(name, true)", NAMES)
        self.assertIn('#include "playerbot/TbCompatWL0.h"', NAMES)

    def test_unused_turtle_pool_helpers_do_less(self):
        body = func(COMPAT_T, "inline std::unique_ptr<QueryResult> PoolCharacterQueryCompat(")
        self.assertIn("*schemaMissing = true", body)
        self.assertIn("return std::unique_ptr<QueryResult>();", body)
        self.assertIn("inline void PoolCharacterExecuteCompat(std::string const& /*sql*/) {}", COMPAT_T)


class Wiring(unittest.TestCase):
    def test_the_console_command_and_the_world_tick(self):
        self.assertIn('{ "pool",   HandlePool,', SCRIPTS)
        handler = func(SCRIPTS, "static bool HandlePool(")
        self.assertIn('Lower(action) != "create"', handler)
        self.assertIn("TortoiseBots::pool::StartCreate(*count)", handler)
        self.assertIn("if (!start.started)", handler)
        # The tick is right after the bot update, before the dashboard's work.
        tick = func(SCRIPTS, "void OnBeforeMapsUpdate(")
        self.assertLess(tick.index("BotMgr::Instance().Update(diff);"), tick.index("TortoiseBots::pool::CreateUpdate(diff);"))
        self.assertLess(tick.index("TortoiseBots::pool::CreateUpdate(diff);"), tick.index("TortoiseBots::Dashboard::Update(diff);"))
        # And the config, both at boot and on a reload.
        self.assertEqual(SCRIPTS.count("TortoiseBots::pool::LoadConfig();"), 2)

    def test_the_off_build_creates_nothing_and_says_so(self):
        tail = CREATE[CREATE.index("#else"):]
        self.assertIn("the bot engine is not built in (TORTOISEBOTS_SLICE1 is off)", tail)
        self.assertIn("void CreateUpdate(std::uint32_t /*diff*/) {}", tail)
        self.assertIn("return false;", tail)

    def test_the_slice_list_carries_the_name_service_and_the_build_reads_it(self):
        listed = [l.strip() for l in LIST.splitlines() if l.strip() and not l.startswith("#")]
        self.assertIn("runtime/BotNameService.cpp", listed)
        self.assertIn("forever/SLICE-W0.txt", CMAKE)
        self.assertIn("WL0_KEYS", GEN)
        self.assertIn("SLICE9_KEYS, W1_KEYS, WL0_KEYS)", GEN)


if __name__ == "__main__":
    unittest.main()
