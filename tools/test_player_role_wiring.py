#!/usr/bin/env python3
"""Wiring pins for the player role/spec/talents commands.

The pure word rule is compiled and checked by tools/test_player_role.cpp; this file pins what a source test can:
the player role command reaches the GameMaster path's own write (h3::ApplyRoleSpec), that write stores the role and the
spec tab before one kit rebuild, a spec-only write leaves the role alone, the respec clears the combat config only when it
can spend a point, and the addon channel advertises both verbs.

Run: python3 -m unittest tools/test_player_role_wiring.py
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ORDERS = ROOT / "forever/src/host/TbOrders.cpp"
ORDER_API = ROOT / "forever/src/host/TbOrdersApi.h"
PLAYER = ROOT / "forever/src/host/player/TbPlayerCmd.cpp"
TALENTS = ROOT / "forever/src/host/TbTalents.cpp"
ADDON_PURE = ROOT / "forever/src/host/TbAddonVerbsPure.h"
ADDON_VERBS = ROOT / "forever/src/host/TbAddonVerbs.cpp"


def read(path):
    return path.read_text()


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end() - 1)
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


class RoleWiring(unittest.TestCase):
    def setUp(self):
        self.orders = read(ORDERS)
        self.api = read(ORDER_API)
        self.player = read(PLAYER)
        self.talents = read(TALENTS)

    def test_api_declares_the_one_write(self):
        self.assertIn("struct RoleSpecWrite", self.api)
        for field in ("bool roleSet = false;", "uint8 role = 0;", "int8 specTab = -2;"):
            self.assertIn(field, self.api)
        self.assertIn("bool ApplyRoleSpec(Player* bot, RoleSpecWrite const& write, bool& engineNow, std::string& code, std::string& detail);", self.api)

    def test_apply_writes_role_and_spec_before_one_kit_rebuild(self):
        body = function_body(self.orders, r"bool ApplyRoleSpec\(Player\* bot, RoleSpecWrite const& write[^)]*\)\s*\{")

        def at(text):
            self.assertIn(text, body)
            return body.index(text)

        plan = at("PlanTankOrder(")
        role = at("if (write.roleSet)")
        stored = at("PlayerbotAIStorage::Instance().SetPlayerForcedRole(guid, write.role);")
        spec = at("PlayerbotAIStorage::Instance().SetPlayerForcedSpecTab(guid, write.specTab);")
        kit = at("ApplyKit(ai, write.roleSet ? write.role : ai->GetForcedRole(), write.roleSet);")
        refit = at("autogear::RefitRecordedGearMode(bot);")
        self.assertLess(plan, role, "the tank-kit refusal comes before a role is stored")
        self.assertLess(role, stored)
        self.assertLess(stored, spec, "the role is stored before the spec tab")
        self.assertLess(spec, kit, "one kit rebuild after both stores")
        self.assertLess(kit, refit, "the gear refit follows the kit rebuild")
        # A real player has no bot kit: the tank rule and the role map are for bot characters.
        self.assertIn("bool const hostBot = BotMgr::Instance().IsBot(guid);", body)
        self.assertIn("write.roleSet && hostBot", body)
        self.assertIn("if (hostBot)", body)
        # No engine: the stored values wait for the first tick, and the strategy snapshots are invalidated.
        self.assertIn("ai::slice::aistore::InvalidateStrategySnapshots(guid.GetCounter());", body)
        # The gear mode is refitted only when the tab really changed, so a bare role does not re-gear a hire.
        self.assertIn("bool const specChanged = write.specTab >= -1 && write.specTab != oldSpecTab;", body)
        self.assertIn("if (specChanged)\n            autogear::RefitRecordedGearMode(bot);", body)

    def test_gm_paths_share_the_write(self):
        role = function_body(self.orders, r"bool SetBotRole\(Player\* bot, uint8 role[^)]*\)\s*\{")
        self.assertIn("ApplyRoleSpec(bot, write, engineNow, code, detail)", role)
        self.assertIn("ai->SetMovementStrategy(\"follow\");", role)
        queued = self.orders[self.orders.index('if (o.verb == "role")'):self.orders.index('if (o.verb == "rekit")')]
        self.assertIn("ApplyRoleSpec(bot, write, engineNow, code, detail)", queued)
        spec = self.orders[self.orders.index('if (o.verb == "spec")'):self.orders.index("// ---- O6:")]
        self.assertIn("ApplyRoleSpec(bot, write, engineNow, code, detail)", spec)
        self.assertIn("write.specTab = int8(std::atoi(o.arg.c_str()));", spec)

    def test_player_commands_route_and_parse_before_writing(self):
        self.assertIn('if (verb == "role")', self.player)
        self.assertIn('if (verb == "talents")', self.player)
        role = function_body(self.player, r"bool HandleRoleVerb\([^)]*\)\s*\{")
        self.assertIn("ParseRoleWord(unsigned(bot->GetClass()), wordText)", role)
        self.assertLess(role.index("ParseRoleWord"), role.index("ApplyRoleSpec"), "a refused word changes nothing")
        self.assertIn("RoleWordError::NoSuchSpec", role)
        self.assertIn('"no-spec"', role)
        self.assertIn('"bad-role"', role)
        self.assertIn("DecideOwnerOrHirer(caller, FactsOf(player, bot, scope))", role)
        talents = function_body(self.player, r"bool HandleTalentsVerb\([^)]*\)\s*\{")
        self.assertIn("talents::Apply(bot, reset)", talents)
        self.assertIn('"respec-failed"', talents)

    def test_respec_drops_the_spent_entries_and_keeps_the_spec_tab(self):
        # The core validates rank-0 entries too (row gates and parent edges), so a respec must erase the spent entries,
        # not zero them; forever/tools/test_talents.cpp models that rule against the policy. The tab is picked before
        # the entries go, so the re-spend stays in the spec the bot already played.
        self.assertIn("RespecKeepsEntry(entry.GrantedRanks)", self.talents)
        self.assertIn("std::erase_if(working.Entries", self.talents)
        self.assertLess(self.talents.index("countTabs(working);"), self.talents.index("std::erase_if(working.Entries"))
        self.assertLess(self.talents.index("PickSpecTabForBot("), self.talents.index("std::erase_if(working.Entries"))
        self.assertLess(self.talents.index("std::erase_if(working.Entries"), self.talents.index("entry.Rank = 0;"))
        self.assertIn("if (report.applied > 0)", self.talents)
        self.assertIn("report.respecced = reset;", self.talents)
        self.assertIn("TalentsReport Apply(Player* bot, bool reset)", self.talents)
        self.assertIn("autogear::RefitRecordedGearMode(bot);", self.talents)

    def test_whisper_word_is_registered(self):
        context = read(ROOT / "forever/src/slice/SliceAiObjectContext.cpp")
        self.assertIn('creators["talents"] = [](PlayerbotAI* ai) { return new ChangeTalentsAction(ai); };', context)
        self.assertIn('creators["talents"] = [](PlayerbotAI* ai) { return new ChatCommandTrigger(ai, "talents"); };', context)
        self.assertIn("ai/playerbot/strategy/actions/ChangeTalentsAction.cpp",
                      read(ROOT / "forever/SLICE-W4.txt"))

    def test_addon_advertises_both_verbs(self):
        pure = read(ADDON_PURE)
        self.assertIn('word == "role" || word == "talents"', pure)
        verbs = read(ADDON_VERBS)
        for verb in ("role", "talents"):
            self.assertIn(f'addon::RegisterVerb("{verb}",', verbs)


if __name__ == "__main__":
    unittest.main()
