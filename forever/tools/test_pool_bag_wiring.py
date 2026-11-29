"""Wiring pins for the pool/hire bag upkeep.

The pure picker is runtime/PoolBagPolicy.h (tools/test_pool_bag_policy.cpp); these pins prove where the live half
(forever/src/host/TbPoolBags.cpp) is reached, that only pool bots and hired companions are touched, and that the
catalog is an in-memory pass over the item store rather than a database query.

Run:
  python3 forever/tools/test_pool_bag_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
HOST = (ROOT / "forever/src/host/TbPoolBags.cpp").read_text()
HEADER = (ROOT / "forever/src/host/TbPoolBags.h").read_text()
EQUIP = (ROOT / "ai/playerbot/strategy/actions/EquipAction.cpp").read_text()
POLICY = (ROOT / "runtime/PoolBagPolicy.h").read_text()
TEST = (ROOT / "tools/test_pool_bag_policy.cpp").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class PoolBagWiring(unittest.TestCase):
    def test_catalog_is_built_at_world_start(self):
        world = body(SCRIPTS, "void OnWorldInitialized() override", "void OnStartup() override")
        self.assertIn("TortoiseBots::poolbags::BuildCatalog();", world)
        self.assertIn("GetItemTemplateStore()", HOST)
        self.assertIn("catalog.built = true;", HOST)

    def test_login_syncs_after_the_spawn_kit(self):
        login = body(SCRIPTS, "void OnLogin(Player* player, bool /*firstLogin*/) override", "void OnLevelChanged")
        self.assertIn('TortoiseBots::poolbags::Sync(player, "login");', login)
        self.assertLess(login.index("TortoiseBots::poolspawn::SeedSpawnKit(player);"),
            login.index('TortoiseBots::poolbags::Sync(player, "login");'))

    def test_level_hook_syncs(self):
        level = body(SCRIPTS, "void OnLevelChanged(Player* player, uint8 /*oldLevel*/) override", "void OnFreeTalentPointsChanged")
        self.assertIn('TortoiseBots::poolbags::Sync(player, "level");', level)

    def test_equipment_audit_syncs_out_of_combat(self):
        execute = body(EQUIP, "bool EquipUpgradesAction::Execute(Event& event)", "if (event.getSource() == \"trade status\")")
        self.assertIn('TortoiseBots::poolbags::Sync(bot, "audit");', execute)
        self.assertIn("!sServerFacade.IsInCombat(bot)", execute.split('TortoiseBots::poolbags::Sync(bot, "audit");')[0])
        self.assertLess(execute.index('TortoiseBots::poolbags::Sync(bot, "audit");'),
            execute.index("tbhost::equip::MayAutoEquipUpgrades(bot)"))

    def test_only_pool_bots_and_hires_are_eligible(self):
        eligible = body(HOST, "bool Eligible(Player* bot)", "bool EquipBag(")
        self.assertIn("mgr.IsOwnedBot(guid)", eligible)
        self.assertIn("mgr.IsPoolBot(guid)", eligible)
        self.assertIn("HireLifecycle::Instance().IsHired(guid)", eligible)

    def test_catalog_is_not_a_database_read(self):
        for needle in ("CharacterDatabase", "WorldDatabase", "Query(", "TbCharStore", "SELECT "):
            self.assertNotIn(needle, HOST)
        self.assertIn("proto.GetMaxCount() != 1", HOST)  # four slots cannot take one unique bag
        self.assertIn("ITEM_FLAG_UNIQUE_EQUIPPABLE", HOST)

    def test_bag_equip_goes_through_the_core(self):
        self.assertIn("bot->CanEquipNewItem(slot, dest, itemId, false)", HOST)
        self.assertIn("bot->EquipNewItem(dest, itemId, ItemContext::NONE, true)", HOST)
        self.assertIn("EvacuateBag(bot, action.slot, replaceSlots)", HOST)
        self.assertIn("bag->IsEmpty()", HOST)

    def test_policy_ladder_and_test_exist(self):
        self.assertIn("kPlainBagBaselineSlots = 16", POLICY)
        self.assertIn("kPlainBagTierTwoLevel = 40", POLICY)
        self.assertIn("kPlainBagTierThreeLevel = 60", POLICY)
        self.assertIn("PickPlainBag", TEST)
        self.assertIn("PickAmmoBag", TEST)
        self.assertIn("AmmoBagIsUpgrade", TEST)

    def test_header_declares_the_live_half(self):
        self.assertIn("void BuildCatalog();", HEADER)
        self.assertIn("std::uint32_t Sync(Player* bot, char const* why);", HEADER)


if __name__ == "__main__":
    unittest.main()
