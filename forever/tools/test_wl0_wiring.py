"""Wiring pins for the world slice W0 (the pool: registry, creation and the fix round).
…
"""
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS = ROOT / "forever" / "tools"
MGR_CPP = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
REG_H = (ROOT / "forever/src/host/pool/TbPoolRegistry.h").read_text()
REG = (ROOT / "forever/src/host/pool/TbPoolRegistry.cpp").read_text()
CREATE_H = (ROOT / "forever/src/host/pool/TbPoolCreate.h").read_text()
CREATE = (ROOT / "forever/src/host/pool/TbPoolCreate.cpp").read_text()
POLICY = (ROOT / "ai/playerbot/policy/world/PoolCompositionPolicy.h").read_text()
POLICY_TEST = (ROOT / "forever/tools/test_pool_composition_policy.cpp").read_text()
REGISTRY_POLICY = (ROOT / "ai/playerbot/policy/world/PoolRegistryPolicy.h").read_text()
REGISTRY_POLICY_TEST = (ROOT / "forever/tools/test_pool_registry_policy.cpp").read_text()
COMPAT_F = (ROOT / "forever/src/compat/TbCompat_WL0.h").read_text()
COMPAT_T = (ROOT / "ai/cmangos-compat-wl0.h").read_text()
WRAPPER = (ROOT / "ai/playerbot/TbCompatWL0.h").read_text()
NAMES = (ROOT / "runtime/BotNameService.cpp").read_text()
SQL = (ROOT / "forever/sql/characters/2026_11_20_01_tb_pool.sql").read_text()
SQL_ROWS = (ROOT / "forever/sql/characters/2026_11_20_02_tb_pool_rows.sql").read_text()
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
        self.assertIn("BotMgr::Instance().CreateCharacter(chosen.id, name", func(CREATE, "Step MakeOne("))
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
        body = func(CREATE, "ChosenAccount AccountFor(")
        # The stamp is the account's e-mail: the one field AccountMgr reads back, so a row can prove its account is still its own.
        self.assertIn("sAccountMgr->CreateAccount(username, password, claim.stamp)", body)
        self.assertIn("AOR_NAME_ALREADY_EXIST", body)
        self.assertIn("AccountCarriesStamp(accountId, username, claim.stamp)", body)
        self.assertLess(body.index("sAccountMgr->CreateAccount(username, password, claim.stamp)"), body.index("AccountMgr::GetId(username)"))
        self.assertIn("std::fill(password.begin(), password.end(), '\\0')", body)
        # A result other than OK, ALREADY_EXIST or DB_INTERNAL stops the job with the code (the spec's U4).
        self.assertIn("result == AccountOpResult::AOR_DB_INTERNAL_ERROR || result == AccountOpResult::AOR_NAME_ALREADY_EXIST", body)
        self.assertIn("std::uint32_t(result)", body)
        for text, what in ((CREATE, "host/pool/TbPoolCreate.cpp"), (REG, "host/pool/TbPoolRegistry.cpp")):
            for call in log_calls(text):
                self.assertNotIn("password", call.lower(), what + ": a log or reply names the password")
        self.assertNotIn("password", REG_H.lower())
        # Never stored: the registry's own row carries no password field.
        self.assertNotIn("password", func(REG, "bool StoreAccount("))

    def test_the_pool_caps_characters_per_account_and_paces_creation(self):
        self.assertIn("kCharactersPerAccount = 10", REG)
        self.assertIn("PoolHasRoomForCharacter(CharactersOnAccount(account.id), kCharactersPerAccount)",
                      func(REG, "std::uint32_t AccountWithRoom("))
        self.assertIn("60000 / rate", func(CREATE, "CreateStart StartCreate("))
        self.assertIn("s.nextMs = s.intervalMs;", func(CREATE, "void CreateUpdate("))
        # One character per tick at most: MakeOne is called once, from the update, and the job never loops inside it.
        self.assertEqual(CREATE.count("MakeOne(s)"), 1)
        body = func(CREATE, "void CreateUpdate(")
        self.assertEqual(body.count("MakeOne(s)"), 1)

    def test_the_rate_and_the_total_cap_reach_the_creation_from_the_config(self):
        self.assertIn('GetBoolDefault("TortoiseBots.Pool.Enable", false)', REG)
        self.assertIn('GetIntDefault("TortoiseBots.Pool.CreatePerMinute", 30)', REG)
        self.assertIn('GetIntDefault("TortoiseBots.Pool.MaxCharacters", int32(world::DefaultMaxPoolCharacters))', REG)
        self.assertIn("TortoiseBots.Pool.Enable = 0", CONF)
        self.assertIn("TortoiseBots.Pool.CreatePerMinute = 30", CONF)
        self.assertIn("TortoiseBots.Pool.MaxCharacters = 50", CONF)
        self.assertIn("return s.enabled ? s.createPerMinute : 0;", REG)
        self.assertIn("return s.enabled ? s.maxCharacters : 0;", REG)
        # The create path asks the cap, the allowance and the present size before it starts.
        start = func(CREATE, "CreateStart StartCreate(")
        self.assertIn("std::uint32_t const cap = MaxCharacters();", start)
        self.assertIn("std::uint32_t const present = PoolCharacters();", start)
        self.assertIn("world::AllowedPoolCharacters(count, present, cap)", start)
        self.assertIn("its cap is {}", start)
        self.assertIn("TortoiseBots.Pool.MaxCharacters", start)
        # And it is enforced while the job runs, too.
        self.assertIn("if (s.poolCharacters >= cap)", func(CREATE, "Step MakeOne("))

    def test_a_creation_writes_its_claim_row_before_each_irreversible_step(self):
        body = func(CREATE, "ChosenAccount AccountFor(")
        self.assertLess(body.index("if (!StoreAccount(claim))"), body.index("sAccountMgr->CreateAccount(username, password, claim.stamp)"))
        make = func(CREATE, "Step MakeOne(")
        self.assertLess(make.index("if (!StoreCharacter(pending))"), make.index("BotMgr::Instance().CreateCharacter("))
        # A queued creation is not a creation: MakeOne never marks the row ready, it hands it to the confirmation, which
        # asks the characters database first (never the cache).
        self.assertNotIn("done.state = world::PoolRowState::Ready;", make)
        self.assertIn("s.pending = Pending{", make)
        confirm = func(CREATE, "bool ConfirmPending(")
        self.assertIn("CharacterOwner(p.name", confirm)
        self.assertLess(confirm.index("CharacterOwner(p.name"), confirm.index("FinishCharacter(claim"))
        # The cache entry follows the row's `ready` write (PublishCharacter), so a queued creation is never published.
        finish = func(CREATE, "bool FinishCharacter(")
        self.assertLess(finish.index("UpdateCharacter(claim)"), finish.index("PublishCharacter(claim)"))
        self.assertIn("sCharacterCache->AddCharacterCacheEntry", func(CREATE, "void PublishCharacter("))
        self.assertLess(body.index("sAccountMgr->CreateAccount("), body.index("TC_LOG_INFO(\"tortoisebots\", \"TortoiseBots: pool account"))
        # The account row is finished when the character row is.
        finish = func(CREATE, "bool FinishCharacter(")
        self.assertIn("account.state = world::PoolRowState::Ready;", finish)
        self.assertLess(finish.index("UpdateCharacter(claim)"), finish.index("account.state = world::PoolRowState::Ready;"))

    def test_reconciliation_finishes_or_marks_and_never_deletes(self):
        body = func(CREATE, "void Reconcile(")
        self.assertIn("world::DecidePoolCharacter(", body)
        self.assertIn("world::DecidePoolAccount(", body)
        self.assertNotIn("world::PoolAccountAction::RemoveAccount", body)
        # The reconciliation deletes nothing, and decides from the characters database, never the character cache.
        for forbidden in ("AccountMgr::DeleteAccount", "DeleteAccountRow", "DeleteCharacterRow", "sCharacterCache", "GetCharacterGuidByName"):
            self.assertNotIn(forbidden, body)
        self.assertIn("CharacterOwner(claim.name", body)
        self.assertIn("world::PoolRowState::Failed", body)
        # At module start and before every create.
        self.assertIn("TortoiseBots::pool::Reconcile();", SCRIPTS)
        self.assertIn("Reconcile();", func(CREATE, "CreateStart StartCreate("))
        # It runs before the cap check, and never on top of a running job.
        start = func(CREATE, "CreateStart StartCreate(")
        self.assertLess(start.index("if (s.remaining)"), start.index("Reconcile();"))
        self.assertLess(start.index("Reconcile();"), start.index("MaxCharacters()"))
        # No claim is made while a job runs, so a start cannot touch a row its own job is using.
        self.assertIn("if (s.remaining)", start)

    def test_a_created_character_reaches_the_cache_only_after_the_database(self):
        body = func(MGR_CPP, "std::string BotMgr::CreateCharacter(")
        # The saves are queued and neither commit's answer is known: nothing is published here.
        self.assertNotIn("AddCharacterCacheEntry", body)
        self.assertIn("_creating.push_back(PendingCreation{", body)
        confirm = func(MGR_CPP, "void BotMgr::ConfirmCreations(")
        self.assertLess(confirm.index("PoolCharacterOwnerCompat(creation.name"), confirm.index("AddCharacterCacheEntry"))
        update = func(MGR_CPP, "void BotMgr::Update(")
        self.assertIn("ConfirmCreations(diff);", update)
        # `.tb create` says the same thing: the saves are queued, not done.
        create = func(SCRIPTS, "static bool HandleCreate(")
        self.assertIn("its saves are queued", create)

    def test_prune_is_an_explicit_confirmed_clean_up(self):
        body = func(CREATE, "PruneReport Prune(")
        # A dry run unless `confirm`: it lists and removes nothing else.
        self.assertIn("report.applied = confirm;", body)
        self.assertIn("if (confirm)", body)
        self.assertIn("AccountMgr::DeleteAccount(accountId)", body)
        self.assertIn("world::DecideAccountPrune(facts)", body)
        self.assertIn("world::PoolAccountCheck::Trusted", body)
        self.assertIn("AccountCharacters(accountId, characters)", body)
        self.assertIn("FindCharacterRow(character.name, registryRow)", body)
        # Only failed rows are ever touched, and a running job defers the command.
        self.assertIn("world::PoolRowState::Failed", body)
        self.assertIn("if (Creating())", body)
        # The command: `.tb pool prune` alone is the dry run.
        handler = func(SCRIPTS, "static bool HandlePool(")
        self.assertIn('if (what == "prune")', handler)
        self.assertIn('Lower(*argument) != "confirm"', handler)
        self.assertIn("TortoiseBots::pool::Prune(", handler)


class Registry(unittest.TestCase):
    def test_every_statement_is_the_wl0_guard_and_its_two_tables(self):
        for name in ("ReadAccounts", "ReadCharacters", "FindAccountRow", "FindCharacterRow", "StoreAccount", "UpdateAccount", "DeleteAccountRow",
                     "StoreCharacter", "UpdateCharacter", "DeleteCharacterRow", "CheckSchema"):
            body = func(REG, name + "(")
            self.assertNotIn("CharacterDatabase.Query", body, name)
            self.assertNotIn("CharacterDatabase.PQuery", body, name)
            self.assertNotIn("CharacterDatabase.DirectExecute", body, name)
            self.assertNotRegex(body, r"LoginDatabase", name)
        self.assertIn("PoolCharacterQueryCompat(", REG)
        self.assertIn("PoolCharacterExecuteCompat(", REG)
        self.assertIn("CharacterSchemaHasCompat(", REG)
        # The whitelist of the guard is exactly the two tables of the migration, and the writes are the registry's four shapes.
        self.assertIn('table == "tb_pool_account" || table == "tb_pool_character"', COMPAT_F)
        for prefix in ('"INSERT INTO `"', '"UPDATE `"', '"DELETE FROM `"', '"CREATE TABLE IF NOT EXISTS `"'):
            self.assertIn(prefix, COMPAT_F)

    def test_a_missing_table_or_column_is_pool_off_with_one_line(self):
        body = func(REG, "bool CheckSchema(")
        self.assertIn("s.tableWarned", body)
        self.assertIn("the bot pool is off", body)
        self.assertIn("forever/sql/characters/2026_11_20_01_tb_pool.sql", body)
        self.assertIn("2026_11_20_02_tb_pool_rows.sql", body)
        # Never an abort: the guard asks information_schema first and answers null.
        self.assertIn("CharacterSchemaHasCompat(table, columns)", COMPAT_F)
        self.assertIn("return QueryResult();", COMPAT_F)

    def test_nothing_under_host_pool_reads_a_database_directly(self):
        for path in (ROOT / "forever/src/host/pool").glob("*"):
            text = path.read_text()
            for forbidden in ("CharacterDatabase.Query(", "CharacterDatabase.PQuery(", "CharacterDatabase.DirectExecute(", "LoginDatabase"):
                self.assertNotIn(forbidden, text, str(path))

    def test_the_accounts_are_validated_by_name_id_and_creation_stamp(self):
        body = func(REG, "world::PoolAccountFacts FactsOf(")
        self.assertIn("AccountMgr::GetName(accountId, name)", body)
        self.assertIn("AccountMgr::GetId(username)", body)
        self.assertIn("AccountMgr::GetEmail(accountId, email)", body)
        self.assertNotIn("LoginDatabase", REG)
        # The decision itself is the pure policy, tested on its own.
        for text in ("CheckPoolAccount(", "PoolAccountCheck::NameChanged", "PoolAccountCheck::NameReused",
                     "PoolAccountCheck::StampMissing", "PoolAccountCheck::StampChanged"):
            self.assertIn(text, REGISTRY_POLICY)
        for text in ("NameChanged", "StampChanged", "NameReused", "StampMissing", "NameOutsidePool"):
            self.assertIn(text, REGISTRY_POLICY_TEST)
        # A ready row that is not trusted is marked stale once and never used.
        load = func(REG, "void LoadRows(")
        self.assertIn("if (check != world::PoolAccountCheck::Trusted)", load)
        self.assertIn("account.state = world::PoolRowState::Stale;", load)
        self.assertIn("WriteAccount(account);", load)

    def test_the_migration_carries_the_state_stamp_and_both_keys(self):
        for table, columns in (
                ("tb_pool_account", ("username", "account_id", "stamp", "state", "created")),
                ("tb_pool_character", ("name", "guid", "account_id", "race", "class", "gender", "state", "created", "last_login", "last_logout"))):
            for column in columns:
                self.assertIn("`" + column + "`", SQL_ROWS)
            self.assertIn("`" + table + "`", SQL_ROWS)
        self.assertIn("ADD COLUMN `stamp`", SQL_ROWS)
        self.assertIn("ADD COLUMN `state`", SQL_ROWS)
        self.assertIn("DROP PRIMARY KEY", SQL_ROWS)
        self.assertIn("ADD PRIMARY KEY (`username`)", SQL_ROWS)
        self.assertIn("ADD PRIMARY KEY (`name`)", SQL_ROWS)
        self.assertIn("MODIFY `account_id` int unsigned DEFAULT NULL", SQL_ROWS)
        self.assertIn("MODIFY `guid` bigint unsigned DEFAULT NULL", SQL_ROWS)
        # The old rows carry no stamp: they are stale, never used and never removed.
        self.assertIn("UPDATE `tb_pool_account` SET `state` = 'stale'", SQL_ROWS)
        self.assertIn("UPDATE `tb_pool_character` SET `state` = 'stale'", SQL_ROWS)
        # The same DDL is in the registry, so an enabled server needs no migration.
        self.assertIn("kCreateAccountTable", REG)
        self.assertIn("kCreateCharacterTable", REG)
        self.assertIn("PRIMARY KEY (`username`),\"", REG)
        self.assertIn("PRIMARY KEY (`name`),\"", REG)
        self.assertIn("`stamp` char(16) NOT NULL DEFAULT '',\"", REG)
        self.assertIn("`state` varchar(8) NOT NULL DEFAULT 'creating',\"", REG)

    def test_the_pool_counts_ready_and_unfinished_characters(self):
        self.assertIn("s.pendingCharacters", REG)
        self.assertIn("std::uint32_t(s.characters.size()) + s.pendingCharacters", func(REG, "std::uint32_t PoolCharacters("))
        # A creating row does not count as a ready one, but does count toward the cap.
        self.assertIn("++s.pendingCharacters;", REG)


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
        self.assertIn('if (what != "create")', handler)
        self.assertIn("TortoiseBots::pool::StartCreate(count)", handler)
        self.assertIn("if (!start.started)", handler)
        # `.tb pool prune` is a word, not a number: the second argument is a string, and `confirm` is the only other one.
        self.assertIn("Optional<std::string> argument", handler)
        self.assertIn('Lower(*argument) != "confirm"', handler)
        self.assertIn(".tb pool prune confirm", handler)
        # The tick is right after the bot update, before the dashboard's work.
        tick = func(SCRIPTS, "void OnBeforeMapsUpdate(")
        self.assertLess(tick.index("BotMgr::Instance().Update(diff);"), tick.index("TortoiseBots::pool::CreateUpdate(diff);"))
        self.assertLess(tick.index("TortoiseBots::pool::CreateUpdate(diff);"), tick.index("TortoiseBots::Dashboard::Update(diff);"))
        # And the config, both at boot and on a reload; the reconciliation once, at boot.
        self.assertEqual(SCRIPTS.count("TortoiseBots::pool::LoadConfig();"), 2)
        self.assertEqual(SCRIPTS.count("TortoiseBots::pool::Reconcile();"), 1)
        init = func(SCRIPTS, "void OnWorldInitialized(")
        self.assertLess(init.index("TortoiseBots::pool::LoadConfig();"), init.index("TortoiseBots::pool::Reconcile();"))

    def test_the_off_build_creates_nothing_and_says_so(self):
        tail = CREATE[CREATE.index("#else"):]
        self.assertIn("the bot engine is not built in (TORTOISEBOTS_SLICE1 is off)", tail)
        self.assertIn("void CreateUpdate(std::uint32_t /*diff*/) {}", tail)
        self.assertIn("void Reconcile() {}", tail)
        self.assertIn("return false;", tail)

    def test_the_slice_list_carries_the_name_service_and_the_build_reads_it(self):
        listed = [l.strip() for l in LIST.splitlines() if l.strip() and not l.startswith("#")]
        self.assertIn("runtime/BotNameService.cpp", listed)
        self.assertIn("forever/SLICE-W0.txt", CMAKE)
        self.assertIn("WL0_KEYS", GEN)
        self.assertIn("SLICE9_KEYS, W1_KEYS, WL0_KEYS)", GEN)


class Behaviour(unittest.TestCase):
    """The registry and creation's own translation units against a fake core: g++ and a run, no build tree."""

    def test_the_pool_check_passes(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="pool-registry-") as tmp:
            tmp_path = pathlib.Path(tmp)
            out = self.build_and_run(tmp_path, (ROOT / "forever/src/host/pool/TbPoolRegistry.cpp").read_text(),
                                     (ROOT / "forever/src/host/pool/TbPoolCreate.cpp").read_text(), gxx)
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)
        self.assertIn("RESULT: PASS", out.stdout)

    def build_and_run(self, tmp, registry, create, gxx):
        for rel in ("forever/tools/pool_registry_check.cpp", "forever/src/host/pool/TbPoolRegistry.h",
                    "forever/src/host/pool/TbPoolCreate.h", "forever/src/compat/TbCompat_WL0.h",
                    "forever/src/compat/TbCompat_CharStore.h", "forever/src/compat/TbSqlNames.h",
                    "ai/playerbot/policy/world/PoolRegistryPolicy.h", "ai/playerbot/policy/world/PoolCompositionPolicy.h"):
            (tmp / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / rel, tmp / rel)
        shutil.copytree(TOOLS / "pool_registry_fakes", tmp / "forever/tools/pool_registry_fakes")
        (tmp / "forever/src/host/pool/TbPoolRegistry.cpp").write_text(registry)
        (tmp / "forever/src/host/pool/TbPoolCreate.cpp").write_text(create)
        exe = tmp / "pool_registry_check"
        subprocess.run([gxx, "-std=c++17", "-O0", "-DTORTOISEBOTS_SLICE1",
                        "-I", str(tmp / "forever/tools/pool_registry_fakes"), "-I", str(tmp / "forever/src"), "-I", str(tmp),
                        str(tmp / "forever/tools/pool_registry_check.cpp"),
                        str(tmp / "forever/src/host/pool/TbPoolRegistry.cpp"),
                        str(tmp / "forever/src/host/pool/TbPoolCreate.cpp"), "-o", str(exe)],
                       check=True, capture_output=True, text=True)
        return subprocess.run([str(exe)], capture_output=True, text=True)


# Each mutation restores one of the defects this round fixes; the check has to catch it.
MUTATIONS = {
    # (1) the identity: the row is used whenever the account resolves, as before the stamp/name/id check.
    "identity-not-checked": ((
        "        if (check != world::PoolAccountCheck::Trusted)\n        {\n            TC_LOG_ERROR(\"tortoisebots\", \"TortoiseBots: pool account row {} (id #{}) is stale: {}.",
        "        if (false)\n        {\n            TC_LOG_ERROR(\"tortoisebots\", \"TortoiseBots: pool account row {} (id #{}) is stale: {}.",
    ), "registry"),
    # (2) the write-ahead claims: the rows are written after the irreversible step again.
    "account-claim-not-written-first": ((
        "        if (!StoreAccount(claim))\n",
        "        if (false && !StoreAccount(claim))\n",
    ), "create"),
    "character-claim-not-written-first": ((
        "    if (!StoreCharacter(pending))\n",
        "    if (false && !StoreCharacter(pending))\n",
    ), "create"),
    # The reconciliation never runs (a crash leaves the account/character unmanaged).
    "no-reconciliation": ((
        "    bool const anyClaim = std::any_of(rows.accounts.begin(), rows.accounts.end(), [](Account const& row) { return row.state == world::PoolRowState::Creating; })\n"
        "        || std::any_of(rows.characters.begin(), rows.characters.end(), [](Character const& row) { return row.state == world::PoolRowState::Creating; });\n"
        "    if (!anyClaim)",
        "    bool const anyClaim = std::any_of(rows.accounts.begin(), rows.accounts.end(), [](Account const& row) { return row.state == world::PoolRowState::Creating; })\n"
        "        || std::any_of(rows.characters.begin(), rows.characters.end(), [](Character const& row) { return row.state == world::PoolRowState::Creating; });\n"
        "    if (true)",
    ), "create"),
    # (3) the total cap: the request is no longer bounded by the pool's size.
    "cap-not-enforced": ((
        "    std::uint32_t const allowed = world::AllowedPoolCharacters(count, present, cap);",
        "    std::uint32_t const allowed = count;",
    ), "create"),
    # (4) the critical finding: a transient character-cache miss is read as "the character does not exist".
    "reconciliation-decides-from-the-cache": ((
        "        bool found = false;\n"
        "        std::uint64_t guid = 0;\n"
        "        std::uint32_t owner = 0;\n"
        "        world::PoolCharacterPresence presence = world::PoolCharacterPresence::Unanswered;\n"
        "        if (CharacterOwner(claim.name, found, guid, owner))\n"
        "        {\n"
        "            if (!found)\n"
        "                presence = world::PoolCharacterPresence::Absent;\n"
        "            else\n"
        "                presence = owner == claim.accountId ? world::PoolCharacterPresence::OnAccount : world::PoolCharacterPresence::Elsewhere;\n"
        "        }\n",
        "        bool found = !sCharacterCache->GetCharacterGuidByName(claim.name).IsEmpty();\n"
        "        std::uint64_t guid = found ? sCharacterCache->GetCharacterGuidByName(claim.name).GetCounter() : 0;\n"
        "        std::uint32_t owner = found ? sCharacterCache->GetCharacterAccountIdByName(claim.name) : 0;\n"
        "        world::PoolCharacterPresence presence = found\n"
        "            ? (owner == claim.accountId ? world::PoolCharacterPresence::OnAccount : world::PoolCharacterPresence::Elsewhere)\n"
        "            : world::PoolCharacterPresence::Absent;\n",
    ), "create"),
    # (5) the other critical half: a creation is ready as soon as its saves are queued.
    "creation-ready-when-queued": ((
        "    s.pending = Pending{ true, name, chosen.username, chosen.id, composition.race, composition.klass, gender, pending.created, 0, 0 };\n"
        "    return Step::Queued;",
        "    pending.state = world::PoolRowState::Ready;\n"
        "    UpdateCharacter(pending);\n"
        "    return Step::Made;",
    ), "create"),
    # (6) the reconciliation deletes an account again.
    "reconciliation-deletes-again": ((
        "            case world::PoolAccountAction::MarkFailed:\n"
        "                claim.state = world::PoolRowState::Failed;\n",
        "            case world::PoolAccountAction::MarkFailed:\n"
        "                AccountMgr::DeleteAccount(claim.id);\n"
        "                claim.state = world::PoolRowState::Failed;\n",
    ), "create"),
    # (7) prune no longer proves the account is the pool's.
    "prune-does-not-verify-the-account": ((
        "        if (check != world::PoolAccountCheck::Trusted)\n"
        "        {\n"
        "            report.lines.push_back(head + \": kept, \" + world::PoolAccountCheckText(check));",
        "        if (false)\n"
        "        {\n"
        "            report.lines.push_back(head + \": kept, \" + world::PoolAccountCheckText(check));",
    ), "create"),
    # (8) prune no longer proves that every character on the account is the pool's.
    "prune-ignores-foreign-characters": ((
        "        if (world::DecideAccountPrune(facts) == world::PoolPruneAction::KeepAccount)",
        "        if (false)",
    ), "create"),
}


@unittest.skipUnless(__import__("os").environ.get("POOL_REGISTRY_MUTATE") == "1", "set POOL_REGISTRY_MUTATE=1 to compile the mutations")
class Mutations(Behaviour):
    def test_each_mutation_fails_the_check(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        for name, ((old, new), which) in MUTATIONS.items():
            with self.subTest(mutation=name):
                registry = (ROOT / "forever/src/host/pool/TbPoolRegistry.cpp").read_text()
                create = (ROOT / "forever/src/host/pool/TbPoolCreate.cpp").read_text()
                source = registry if which == "registry" else create
                self.assertIn(old, source, f"mutation {name} no longer applies")
                if which == "registry":
                    registry = registry.replace(old, new, 1)
                else:
                    create = create.replace(old, new, 1)
                with tempfile.TemporaryDirectory(prefix="pool-mutate-") as tmp:
                    out = self.build_and_run(pathlib.Path(tmp), registry, create, gxx)
                self.assertNotEqual(out.returncode, 0, f"mutation {name} was NOT caught:\n{out.stdout}")
                self.assertIn("FAIL", out.stdout)


if __name__ == "__main__":
    unittest.main()
