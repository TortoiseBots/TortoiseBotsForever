"""Wiring pins for bot surnames (#517): creation write, cache update, startup backfill and config gates.

Run: python3 -m unittest forever/tools/test_bot_surnames_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
BOTMGR_H = (ROOT / "forever/src/TbBotMgr.h").read_text()
BOTMGR = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
CREATE_H = (ROOT / "forever/src/host/pool/TbPoolCreate.h").read_text()
CREATE = (ROOT / "forever/src/host/pool/TbPoolCreate.cpp").read_text()
POOL_DB = (ROOT / "forever/src/host/pool/TbPoolDb.h").read_text()
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
CONF = (ROOT / "forever/conf/tortoisebots.conf.dist").read_text()
NAMES_H = (ROOT / "runtime/BotNames.h").read_text()
NAME_SVC_H = (ROOT / "runtime/BotNameService.h").read_text()
NAME_SVC = (ROOT / "runtime/BotNameService.cpp").read_text()


def func(text, signature):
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


class BotSurnamesWiring(unittest.TestCase):
    def test_create_character_writes_surname_in_same_transaction_and_updates_cache(self):
        self.assertIn("std::string const& surname = {}", BOTMGR_H)
        append_fn = func(BOTMGR, "void AppendSurnameUpdate(")
        self.assertIn("CHAR_UPD_CHAR_SURNAME", append_fn)
        self.assertIn("setString(0, surname)", append_fn)
        self.assertIn("setUInt64(1, guidLow)", append_fn)

        create_fn = func(BOTMGR, "std::string BotMgr::CreateCharacter(")
        self.assertIn("CharacterCache::AreSurnamesEnabled()", create_fn)
        self.assertIn("AppendSurnameUpdate(characterTransaction", create_fn)
        self.assertIn("pending->surname = effectiveSurname", create_fn)

        confirm_fn = func(BOTMGR, "void BotMgr::ConfirmCreations()")
        self.assertIn("CharacterCache::AreSurnamesEnabled()", confirm_fn)
        self.assertIn("sCharacterCache->UpdateCharacterSurname(player->GetGUID(), creation.surname)", confirm_fn)

    def test_pool_create_picks_surname_behind_both_switches(self):
        make_one = func(CREATE, "Step MakeOne(")
        self.assertIn('GetBoolDefault("TortoiseBots.Names.Surnames", true)', make_one)
        self.assertIn("CharacterCache::AreSurnamesEnabled()", make_one)
        self.assertIn("PickBotCharacterSurname(composition.race)", make_one)
        self.assertIn("CreateCharacter(chosen.id, name, composition.race, composition.klass, gender, surname)", make_one)

    def test_startup_backfill_only_touches_pool_characters_and_respects_switches(self):
        self.assertIn("void BackfillSurnames();", CREATE_H)
        backfill = func(CREATE, "void BackfillSurnames()")
        self.assertIn("if (!Enabled())", backfill)
        self.assertIn('GetBoolDefault("TortoiseBots.Names.Surnames", true)', backfill)
        self.assertIn("CharacterCache::AreSurnamesEnabled()", backfill)
        self.assertIn("Characters()", backfill)
        self.assertIn("TbPoolDb::CharactersMissingSurname(", backfill)
        self.assertIn("BotMgr::Instance().ApplyCharacterSurnames(", backfill)

        apply_fn = func(BOTMGR, "void BotMgr::ApplyCharacterSurnames(")
        self.assertIn("CharacterCache::AreSurnamesEnabled()", apply_fn)
        self.assertIn("AppendSurnameUpdate(trans", apply_fn)
        self.assertIn("CharacterDatabase.CommitTransaction(trans)", apply_fn)
        self.assertIn("sCharacterCache->UpdateCharacterSurname(", apply_fn)

        init_fn = func(SCRIPTS, "void OnWorldInitialized(")
        self.assertIn("TortoiseBots::pool::BackfillSurnames();", init_fn)
        self.assertLess(init_fn.index("TortoiseBots::pool::Reconcile();"), init_fn.index("TortoiseBots::pool::BackfillSurnames();"))

    def test_missing_surname_query_uses_schema_guard(self):
        missing_fn = func(POOL_DB, "inline bool CharactersMissingSurname(")
        self.assertIn('TbCharStore::HasColumns("characters", { "guid", "surname" })', missing_fn)
        self.assertIn("TbCharStore::Query(sql)", missing_fn)

    def test_config_template_matches_code_default(self):
        self.assertIn("TortoiseBots.Names.Surnames = 1", CONF)
        self.assertIn("std::string PickBotCharacterSurname(uint8_t race);", NAME_SVC_H)
        self.assertIn("Pools().GenerateSurname(race, Roll)", NAME_SVC)
        self.assertIn("IsExcludedBotSurname", NAMES_H)


if __name__ == "__main__":
    unittest.main()
