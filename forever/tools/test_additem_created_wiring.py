"""Wiring pins for the item-instance GUIDs `.tb additem` answers (issue #398).

The bench records the GUID low parts a grant created, so its teardown removes exactly those item instances and never one it did not
create. `.tb additem` keeps its answer (the carried count `Player::GetItemCount(entry, false)`) and appends `created=<low part;...>`: the
low parts of the instances the grant created, in the order the character holds them (the equipment slots, then the bags), and the empty
value when nothing new was created (the store merged into a stack the bot already had and the core kept that stack's GUID).

Run:
  python3 -m unittest forever/tools/test_additem_created_wiring.py
  python3 forever/tools/test_additem_created_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = (ROOT / "forever/src/TbScripts.cpp").read_text()
ITEMS = (ROOT / "forever/src/host/TbTestKitItems.h").read_text()
DOCS = (ROOT / "forever/docs/TB-COMMANDS.md").read_text()


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n}\n")]


def check(scripts=SCRIPTS, items=ITEMS, docs=DOCS):
    add = function(scripts, "static bool HandleAddItem(")
    # The answer keeps what additem already said: the item and the count it now carries.
    if "GetItemCount(entry, false)" not in add:
        raise AssertionError("additem must keep its answer: GetItemCount(entry, false) is the count itemscan reads back as inv=")
    if "now has %u of item %u" not in add:
        raise AssertionError("additem must keep its existing answer text")
    # The grant goes through the host half, which names the instances it created.
    if "items::Grant(" not in add:
        raise AssertionError("additem must create through host/TbTestKitItems.h's items::Grant")
    if "StoreNewItemInBestSlots(" in add:
        raise AssertionError("additem must not call StoreNewItemInBestSlots itself: only the host half can say what it created")
    if "items::CreatedValue(" not in add:
        raise AssertionError("additem must answer the created instances through items::CreatedValue")
    if " created=%s" not in add:
        raise AssertionError("additem must APPEND created=<low part;...> to its existing answer")
    if "created=" in add.split(" created=%s")[0]:
        raise AssertionError("created= is the only new field: the old answer fields stay as they were")
    if "the item was not stored (bags full?). created=%s" not in add:
        raise AssertionError("a refused grant must still name the instances it created: the core equips before the bags can refuse")

    # The host half: the core call is unchanged, and the new instances are the counters the character holds now and did not hold before.
    if "StoreNewItemInBestSlots(entry, amount, context)" not in items:
        raise AssertionError("the host half must make the core's own Player::StoreNewItemInBestSlots call")
    if "HeldInstances(player, entry)" not in items:
        raise AssertionError("the host half must read the held instances before and after the grant")
    if "std::find(before.begin(), before.end(), counter) == before.end()" not in items:
        raise AssertionError("created instances are the counters held after the call that the character did not hold before")
    for loc in ("ItemSearchLocation::Equipment", "ItemSearchLocation::Inventory", "ItemSearchLocation::ReagentBank"):
        if loc not in items:
            raise AssertionError("HeldInstances must walk %s: the stores GetItemCount(entry, false) counts" % loc)
    if "ItemSearchLocation::Bank" in items:
        raise AssertionError("HeldInstances must not walk the bank: additem never stores there")
    if ".GetCounter()" not in items:
        raise AssertionError("created= carries the GUID low parts (GetCounter())")
    grant = function(items, "inline std::vector<uint64> Grant(")
    if "if (!stored)" in grant or "return {};" in grant:
        raise AssertionError("items::Grant must diff HeldInstances even when stored is false (partial equip before full bags)")
    if "value += ';';" not in items:
        raise AssertionError("created= separates the low parts with ';'")
    if "value += std::to_string(counter);" not in items:
        raise AssertionError("created= prints the low part as a decimal number")

    line = next((l for l in docs.splitlines() if l.startswith("* `.tb additem ")), "")
    if not line:
        raise AssertionError("TB-COMMANDS.md has no `.tb additem` contract line")
    for needle in ("created=<guid;guid;...>", "low part", "empty when"):
        if needle not in line:
            raise AssertionError("TB-COMMANDS.md `.tb additem` line must carry %s" % needle)


class AddItemCreatedWiring(unittest.TestCase):
    def test_the_answer_names_the_instances_it_created(self):
        check()

    def test_mutations_are_caught(self):
        with self.assertRaises(AssertionError):
            check(scripts=SCRIPTS.replace("items::Grant(", "items::Store(", 1))
        with self.assertRaises(AssertionError):
            check(scripts=SCRIPTS.replace(" created=%s", " created=%%s"))
        with self.assertRaises(AssertionError):
            check(items=ITEMS.replace("std::find(before.begin(), before.end(), counter) == before.end()", "true"))
        with self.assertRaises(AssertionError):
            check(items=ITEMS.replace("ItemSearchLocation::ReagentBank", "ItemSearchLocation::Bank"))
        with self.assertRaises(AssertionError):
            check(items=ITEMS.replace("value += ';';", "value += ',';"))
        with self.assertRaises(AssertionError):
            check(docs=DOCS.replace("created=<guid;guid;...>", "created=<count>"))
        with self.assertRaises(AssertionError):
            check(scripts=SCRIPTS.replace('(bags full?). created=%s', '(bags full?).'))
        with self.assertRaises(AssertionError):
            check(items=ITEMS.replace("std::vector<uint64> created;", "if (!stored)\n        return {};\n    std::vector<uint64> created;"))

    def test_grant_reports_partial_equip_when_bags_full(self):
        cxx = shutil.which("g++")
        if not cxx:
            self.skipTest("no g++ on PATH")
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "Item.h").write_text(
                "#pragma once\n"
                "#include <cstdint>\n"
                "using uint32 = std::uint32_t;\n"
                "using uint64 = std::uint64_t;\n"
                "enum class ItemContext : std::uint8_t { NONE = 0 };\n"
                "enum class ItemSearchLocation : std::uint32_t { Equipment = 1, Inventory = 2, ReagentBank = 4 };\n"
                "inline ItemSearchLocation operator|(ItemSearchLocation a, ItemSearchLocation b) {\n"
                "    return ItemSearchLocation(std::uint32_t(a) | std::uint32_t(b));\n"
                "}\n"
                "enum class ItemSearchCallbackResult { Continue, Stop };\n"
                "struct ObjectGuid { uint64 counter; uint64 GetCounter() const { return counter; } };\n"
                "struct Item {\n"
                "    uint32 entry = 0;\n"
                "    uint64 guid = 0;\n"
                "    uint32 GetEntry() const { return entry; }\n"
                "    ObjectGuid GetGUID() const { return {guid}; }\n"
                "};\n"
            )
            (root / "Player.h").write_text(
                "#pragma once\n"
                "#include \"Item.h\"\n"
                "#include <functional>\n"
                "#include <vector>\n"
                "struct Player {\n"
                "    std::vector<Item> items;\n"
                "    std::function<bool(uint32, uint32, ItemContext)> onStore;\n"
                "    template <typename Fn>\n"
                "    void ForEachItem(ItemSearchLocation, Fn fn) const {\n"
                "        for (auto const& it : items) {\n"
                "            Item copy = it;\n"
                "            if (fn(&copy) == ItemSearchCallbackResult::Stop) break;\n"
                "        }\n"
                "    }\n"
                "    bool StoreNewItemInBestSlots(uint32 entry, uint32 amount, ItemContext ctx) {\n"
                "        return onStore(entry, amount, ctx);\n"
                "    }\n"
                "};\n"
            )
            driver = root / "test_grant.cpp"
            driver.write_text(
                "#include \"host/TbTestKitItems.h\"\n"
                "#include <cassert>\n"
                "#include <cstdio>\n"
                "namespace items = TortoiseBots::h3::items;\n"
                "int main() {\n"
                "    // 1. Equipped 1 instance onto the body, then bags refused the rest (stored == false).\n"
                "    {\n"
                "        Player p;\n"
                "        p.items = {{100, 5001}};\n"
                "        p.onStore = [&](uint32 entry, uint32, ItemContext) {\n"
                "            p.items.insert(p.items.begin(), {entry, 9001});\n"
                "            return false;\n"
                "        };\n"
                "        bool stored = true;\n"
                "        auto created = items::Grant(&p, 100, 2, ItemContext::NONE, stored);\n"
                "        if (stored || created != std::vector<uint64>{9001} || items::CreatedValue(created) != \"9001\") {\n"
                "            std::fprintf(stderr, \"FAIL partial-equip-bags-full: stored=%d created_size=%zu val=%s\\n\",\n"
                "                         int(stored), created.size(), items::CreatedValue(created).c_str());\n"
                "            return 1;\n"
                "        }\n"
                "    }\n"
                "    // 2. Nothing created when bags are full and nothing equipped.\n"
                "    {\n"
                "        Player p;\n"
                "        p.onStore = [&](uint32, uint32, ItemContext) { return false; };\n"
                "        bool stored = true;\n"
                "        auto created = items::Grant(&p, 100, 1, ItemContext::NONE, stored);\n"
                "        assert(!stored && created.empty() && items::CreatedValue(created).empty());\n"
                "    }\n"
                "    // 3. Merged into existing stack (stored == true, no new GUID).\n"
                "    {\n"
                "        Player p;\n"
                "        p.items = {{100, 5001}};\n"
                "        p.onStore = [&](uint32, uint32, ItemContext) { return true; };\n"
                "        bool stored = false;\n"
                "        auto created = items::Grant(&p, 100, 3, ItemContext::NONE, stored);\n"
                "        assert(stored && created.empty());\n"
                "    }\n"
                "    // 4. Normal grant creating two new instances.\n"
                "    {\n"
                "        Player p;\n"
                "        p.onStore = [&](uint32 entry, uint32, ItemContext) {\n"
                "            p.items.push_back({entry, 9002});\n"
                "            p.items.push_back({entry, 9003});\n"
                "            return true;\n"
                "        };\n"
                "        bool stored = false;\n"
                "        auto created = items::Grant(&p, 100, 2, ItemContext::NONE, stored);\n"
                "        assert(stored && created == (std::vector<uint64>{9002, 9003}) && items::CreatedValue(created) == \"9002;9003\");\n"
                "    }\n"
                "    return 0;\n"
                "}\n"
            )
            exe = root / "test_grant"
            built = subprocess.run(
                [cxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(root),
                 "-I", str(ROOT / "forever" / "src"), str(driver), "-o", str(exe)],
                capture_output=True, text=True,
            )
            self.assertEqual(built.returncode, 0, built.stderr)
            ran = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        try:
            check(items=ITEMS.replace("std::find(before.begin(), before.end(), counter) == before.end()", "true"))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
