#!/usr/bin/env python3
"""Wiring pins and mutations for `.tb snapshot` (#323), the read-only bot snapshot.

The world reads cannot run without a server, so the pure rules (paging, the stat list, the source word, the spawn-kit
ledger) are proven by forever/tools/test_snapshot.cpp, compiled and run from here; these pins prove the handler stands
where it must and answers what it must: the shared `.tb` address with control required, the reply grammar's record kinds
and published key order, the trait-config reader and the worn-slot reads, and no write to the bot at all.

With SNAPSHOT_MUTATE=1 (run on the build VM) each mutation below is applied to the real sources and must turn the
matching check red:
  unbounded          a page holds at most ten bots
  default-limit      a call reads five bots unless `limit=` says otherwise
  zero-stats-kept    an item's stat rows drop the zero values
  unknown-as-spawn   only the spawn kit's own pieces answer `source=spawn`
  tab-sentinel       an unknown tab is an empty value, never -1
  access-open        the address needs control of the bot
  writes             the read-out only reads the trait config
  order-swapped      the item line's keys stay in their published order
  unpaged            the reply walks only the page the pure rule chose
  replaced-piece     a slot the kit's piece was replaced in answers `unknown` again, even by the same entry
  unbounded-rows     a reply stops at its own row budget, not at what the trait config holds
  headers-unbudgeted a bot header is charged to the same budget as its rows
  row-budget-raised  the row budget is a hard one, not a number the config can pass
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
HOST = ROOT / "forever" / "src" / "host"
PURE = HOST / "TbSnapshotPure.h"
HDR = HOST / "TbSnapshot.h"
CPP = HOST / "TbSnapshot.cpp"
TALENTS = HOST / "TbTalents.cpp"
ORIGIN = HOST / "gear" / "TbGearOrigin.h"
SCRIPTS = ROOT / "forever" / "src" / "TbScripts.cpp"
OFF = HOST / "TbH3Off.cpp"
CMAKE = ROOT / "CMakeLists.txt"
UNIT = ROOT / "forever" / "tools" / "test_snapshot.cpp"
TB_DOC = ROOT / "forever" / "docs" / "TB-COMMANDS.md"
PLAY_DOC = ROOT / "docs" / "play" / "commands" / "bot-snapshot.md"
PLAY_INDEX = ROOT / "docs" / "play" / "commands" / "README.md"
ADMIN = ROOT / "docs" / "server" / "admin-commands.md"


def read(path):
    return pathlib.Path(path).read_text(encoding="utf-8")


# ---- the checks (plain functions so the mutate runner can call them on mutated text) ----

def check_registration(scripts):
    assert '#include "host/TbSnapshot.h"' in scripts, "TbScripts.cpp does not include the handler"
    assert ("{ \"snapshot\", TortoiseBots::snap::HandleSnapshot, rbac::RBAC_PERM_COMMAND_GM, Console::Yes }"
            in scripts), "the `.tb snapshot` row is missing from the command table"


def check_off_build(cpp, cmake):
    assert ('bool HandleSnapshot(ChatHandler* handler, Trinity::ChatCommands::Tail args) '
            '{ return h3::NotBuilt(handler, args, "snapshot"); }' in cpp), \
        "the option-OFF build must answer engine-not-built"
    assert "TbSnapshot" in cmake, "CMakeLists.txt does not exclude the handler from the option-OFF build"


def check_header(hdr):
    assert "bool HandleSnapshot(ChatHandler* handler, Trinity::ChatCommands::Tail args);" in hdr, \
        "the header does not declare the handler"


def check_access(cpp):
    # The address is the shared one, with control required: a caller reads its own bots, never another player's character.
    assert "h3::ResolveAddress(args, pos, h3::SenderPlayer(handler), leaderFollows, false, true)" in cpp, \
        "the address must be resolved with requireControl, so another player's character is refused"


def check_read_only(cpp, talents=None, pure=None, origin=None):
    # Every module file the snapshot reads through: a write to the bot or its config must not appear in any of them.
    # TbTalents.cpp is the one that also holds the writer (Sync), so its check is the reader's body alone.
    forbidden = ("UpdateTraitConfig", "SetEnchantment", "ApplyEnchantment", "EquipItem", "EquipNewItem",
                 "StoreNewItem", "DestroyItem", "SwapItem", "SpendTalent", "ResetTrait", "Sync(bot")
    for name in forbidden:
        assert name not in cpp, f"the snapshot must not change a bot: found {name}"
    if talents is not None:
        start = "std::vector<SpentTalent> ReadSpentTalents(Player* bot)"
        body = talents[talents.index(start):talents.index("\nvoid LoadConfig()")]
        for name in forbidden:
            assert name not in body, f"the talent reader must stay read-only: found {name}"
    for text, label in ((pure, "TbSnapshotPure.h"), (origin, "TbGearOrigin.h")):
        if text is None:
            continue
        for name in forbidden:
            assert name not in text, f"{label}, which the snapshot reads through, must stay read-only: found {name}"


def check_reads(cpp):
    assert "talents::ReadSpentTalents(bot)" in cpp, "talents must come from the read-only trait-config reader"
    assert "bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)" in cpp, "worn items are the bot's equipment slots"
    # The item's own facts, never the template mirror: a bonus list or a random suffix changes every one of them at once,
    # and a template read would answer the base values as if they described this item.
    for read in ("item->GetItemLevel(bot)", "item->GetRequiredLevel()", "item->GetQuality()",
                 "item->GetItemStatType(i)", "item->GetItemStatValue(i, bot)"):
        assert read in cpp, f"the item row must read {read} from the item instance"
    assert "tbcompat::ItemProto" not in cpp, "the item template mirror is the base template, not this item instance"
    assert "item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT)" in cpp, "the item line must carry the permanent enchant id"
    assert "item->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT)" in cpp, "the item line must carry the temporary enchant id"
    assert "item->GetItemRandomBonusListId()" in cpp, "the item line must carry the random bonus-list id"
    assert "SpecSourceWord(" in cpp and "spec_src" in cpp, "a fallback spec must be marked as one"
    assert "KindWord(" in cpp, "the talent row must say which id space its `id` came from"
    assert "gear::origin::IsKitPiece(" in cpp, "the source word must come from the spawn-kit ledger"
    assert "item->GetGUID().GetCounter()" in cpp, "the source word must name the item instance, not only its entry"
    assert "SourceWord(" in cpp and "StatPairs(" in cpp and "TabWord(" in cpp, \
        "the source word, the stat list and the tab word must be the pure helpers"


def check_paging(cpp, pure=None):
    assert "ParsePaging(args.w, pos, paging, code, detail)" in cpp, "the paging words must be parsed by the pure rule"
    assert "Slice(who.bots.size(), paging)" in cpp, "the page must be the pure slice of the addressed bots"
    assert 'args.w[1].compare(0, 6, "limit=") != 0' in cpp and 'args.w[1].compare(0, 5, "page=") != 0' in cpp, \
        "`party limit=` must read the caller's bots, not take `limit=` for a leader's name"
    assert "FitBot(spent.size(), items, rowsLeft)" in cpp, "a bot must be planned against the reply-wide budget"
    assert "(rows.shown ? 1 : 0) + rows.talents + rows.items" in cpp, \
        "the header must be charged to the same budget as its rows"
    assert "written < rows.items" in cpp, "the item loop must stop at the rows the budget allows"
    assert 'N("bots", botsShown)' in cpp, "`bots=` must count the bots the reply showed"
    assert "omittedRows != 0" in cpp, "a reply the budget cut must say trunc=yes"
    if pure is not None:
        assert "kDefaultLimit = 5;" in pure and "kMaxLimit = 10;" in pure, "the limits moved"
        assert "kMaxPage = 1000;" in pure, "the page bound moved"
        assert "kMaxReplyRows = 700;" in pure, "the reply-wide row budget moved"


def block_keys(source, start, end):
    i = source.index(start)
    j = source.index(end, i)
    block = source[i:j]
    for var in ("head.", "rec.", "end."):
        block = block.replace(var, ".")
    return re.findall(r'\.(?:S|N|B|P|LP|Csv)\("([a-z_]+)"', block)


def check_key_order(cpp):
    head = block_keys(cpp, 'Rec head("bot");', 'reply.Line(head);')
    assert head == ["name", "class", "spec", "spec_src", "level", "talents", "items"], \
        f"the bot-header key order changed: {head}"

    talent = block_keys(cpp, 'Rec rec("talent");', 'reply.Line(rec);')
    assert talent == ["bot", "id", "kind", "spell", "rank", "max", "tab", "name"], \
        f"the talent key order changed: {talent}"

    item = block_keys(cpp, 'Rec rec("item");', 'reply.Line(rec);')
    assert item == ["bot", "slot", "item", "ilvl", "req", "quality", "enchant", "temp", "bonus", "stats", "source"], \
        f"the item key order changed: {item}"

    end = block_keys(cpp, 'Rec end("snapshot");', 'reply.End(end);')
    assert end == ["bots", "matched", "page", "limit", "more", "omitted", "trunc", "target"], \
        f"the end key order changed: {end}"


def check_origin(origin):
    assert "NoteKitPiece" in origin and "IsKitPiece" in origin, "the spawn-kit ledger is missing"
    assert "IsKitPiece(uint32_t characterGuidLow, uint8_t slot, uint32_t itemId, uint32_t itemGuidLow)" in origin
    assert "piece->second.itemGuidLow == itemGuidLow" in origin, \
        "a same-entry replacement must compare false, so the item instance is part of the record"


def check_docs(tb_doc, play_doc, play_index, admin):
    assert ".tb snapshot" in tb_doc, "forever/docs/TB-COMMANDS.md does not document .tb snapshot"
    for token in ("snapshot-begin", "snapshot-end", "bot name=", "spec_src=", "talent bot=", "kind=", "item bot=",
                  "temp=", "bonus=", "source=", "limit=", "page=", "more=", "omitted=", "trunc="):
        assert token in tb_doc, f"TB-COMMANDS.md is missing {token}"
    assert play_doc.is_file(), "docs/play/commands/bot-snapshot.md is missing"
    text = read(play_doc)
    for token in (".tb snapshot", "talent", "enchant", "spec_src=", "kind=", "temp=", "bonus=", "source=", "limit=",
                  "omitted=", "trunc="):
        assert token in text, f"bot-snapshot.md is missing {token}"
    assert ".tb snapshot" in play_index, "the commands index does not name .tb snapshot"
    assert ".tb snapshot" in admin, "the admin-commands table does not name .tb snapshot"


# ---- the unit test, compiled against the real or a mutated pure header ----

def run_unit(pure_text):
    with tempfile.TemporaryDirectory() as tmp:
        (pathlib.Path(tmp) / "host").mkdir(parents=True)
        (pathlib.Path(tmp) / "host" / "TbSnapshotPure.h").write_text(pure_text)
        exe = pathlib.Path(tmp) / "test_snapshot"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-Wall", "-Wextra", "-I", tmp,
                                "-I", str(ROOT / "forever" / "src"), str(UNIT), "-o", str(exe)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout + ran.stderr


class Wiring(unittest.TestCase):
    def test_the_command_is_registered(self):
        check_registration(read(SCRIPTS))

    def test_the_header_names_the_handler(self):
        check_header(read(HDR))

    def test_the_option_off_build_answers_not_built(self):
        check_off_build(read(OFF), read(CMAKE))

    def test_the_address_needs_control(self):
        check_access(read(CPP))

    def test_the_snapshot_changes_nothing(self):
        check_read_only(read(CPP), read(TALENTS), read(PURE), read(ORIGIN))

    def test_it_reads_the_trait_config_and_the_worn_slots(self):
        check_reads(read(CPP))

    def test_the_page_is_bounded(self):
        check_paging(read(CPP), read(PURE))

    def test_the_keys_are_in_published_order(self):
        check_key_order(read(CPP))

    def test_the_spawn_kit_ledger(self):
        check_origin(read(ORIGIN))

    def test_the_docs(self):
        check_docs(read(TB_DOC), PLAY_DOC, read(PLAY_INDEX), read(ADMIN))

    def test_the_policy_rules_hold(self):
        passed, output = run_unit(read(PURE))
        self.assertTrue(passed, msg=output)


PURE_MUTANTS = [
    # name, original, mutant
    ("unbounded", "constexpr std::uint32_t kMaxLimit = 10;", "constexpr std::uint32_t kMaxLimit = 100;"),
    ("default-limit", "constexpr std::uint32_t kDefaultLimit = 5;", "constexpr std::uint32_t kDefaultLimit = 10;"),
    ("zero-stats-kept", "        if (value != 0)", "        if (true)"),
    ("unknown-as-spawn", 'return fromSpawnKit ? "spawn" : "unknown";', 'return "spawn";'),
    ("tab-sentinel", "return tab < 0 ? std::string() : std::to_string(tab);", "return std::to_string(tab);"),
    ("kind-word", 'return fromTalentTable ? "talent" : "node";', 'return "talent";'),
    ("spec-source", 'return ownPick ? "bot" : "class";', 'return "bot";'),
    ("row-budget-raised", "constexpr std::uint32_t kMaxReplyRows = 700;", "constexpr std::uint32_t kMaxReplyRows = 100000;"),
]


def run_mutations():
    pure = read(PURE)
    cpp = read(CPP)
    origin = read(ORIGIN)
    passed, output = run_unit(pure)
    if not passed:
        print(f"ERROR: the unmutated header fails the unit test:\n{output}", file=sys.stderr)
        return 1
    survivors = []
    for name, original, mutant in PURE_MUTANTS:
        if pure.count(original) != 1:
            print(f"ERROR: {name}: anchor found {pure.count(original)} times, expected 1", file=sys.stderr)
            return 1
        ok, _ = run_unit(pure.replace(original, mutant, 1))
        if ok:
            survivors.append(name)
        else:
            print(f"MUTATION CAUGHT: {name}")

    cpp_mutants = [
        ("access-open", "h3::ResolveAddress(args, pos, h3::SenderPlayer(handler), leaderFollows, false, true)",
         "h3::ResolveAddress(args, pos, h3::SenderPlayer(handler), leaderFollows, false, false)", check_access),
        ("writes", "talents::ReadSpentTalents(bot)", "talents::Sync(bot, \"snapshot\")", check_reads),
        ("order-swapped", 'N("ilvl", item->GetItemLevel(bot))\n                .N("req", item->GetRequiredLevel())',
         'N("req", item->GetRequiredLevel())\n                .N("ilvl", item->GetItemLevel(bot))', check_key_order),
        # The item read that looked complete while describing the base template.
        ("template-ilvl", 'N("ilvl", item->GetItemLevel(bot))', 'N("ilvl", proto ? proto->ItemLevel : 0)', check_reads),
        ("template-stats", "int32(std::lround(item->GetItemStatValue(i, bot)))",
         "int32(item->GetTemplate()->GetStatPercentEditor(i))", check_reads),
        ("unpaged", "Slice(who.bots.size(), paging)", "Page{0, who.bots.size(), false}", check_paging),
        ("unbounded-rows", "FitBot(spent.size(), items, rowsLeft)", "BotRows{true, spent.size(), items, 0}", check_paging),
        ("headers-unbudgeted", "(rows.shown ? 1 : 0) + rows.talents + rows.items", "rows.talents + rows.items", check_paging),
    ]
    for name, original, mutant, check in cpp_mutants:
        if cpp.count(original) != 1:
            print(f"ERROR: {name}: anchor found {cpp.count(original)} times, expected 1", file=sys.stderr)
            return 1
        try:
            check(cpp)
        except AssertionError as error:
            print(f"ERROR: the unmutated source fails {name}'s check: {error}", file=sys.stderr)
            return 1
        try:
            check(cpp.replace(original, mutant, 1))
        except AssertionError:
            print(f"MUTATION CAUGHT: {name}")
            continue
        survivors.append(name)

    # The read-only denylist also covers the talent reader's own body, so a write slipped into it is caught.
    talents = read(TALENTS)
    anchor = "    WorldPackets::Traits::TraitConfig config(*stored);"
    if talents.count(anchor) != 1:
        print("ERROR: talent-reader-writes: anchor not found", file=sys.stderr)
        return 1
    try:
        check_read_only(cpp, talents, pure, origin)
    except AssertionError as error:
        print(f"ERROR: the unmutated talent reader fails the read-only check: {error}", file=sys.stderr)
        return 1
    mutated = talents.replace(anchor, "    talents::Sync(bot, \"snapshot\");\n" + anchor, 1)
    try:
        check_read_only(cpp, mutated, pure, origin)
    except AssertionError:
        print("MUTATION CAUGHT: talent-reader-writes")
    else:
        survivors.append("talent-reader-writes")

    # The ledger is what makes `source=spawn` honest: a replaced piece must answer false again.
    mutation = origin.replace("return piece != bot->second.end() && piece->second.itemId == itemId &&\n"
                              "        piece->second.itemGuidLow == itemGuidLow;",
                              "return piece != bot->second.end();", 1)
    if mutation == origin:
        print("ERROR: replaced-piece: anchor not found", file=sys.stderr)
        return 1
    ok, _ = run_unit_with_origin(pure, mutation)
    if ok:
        survivors.append("replaced-piece")
    else:
        print("MUTATION CAUGHT: replaced-piece")

    if survivors:
        print(f"ERROR: mutations survived: {survivors}", file=sys.stderr)
        return 1
    return 0


def run_unit_with_origin(pure_text, origin_text):
    with tempfile.TemporaryDirectory() as tmp:
        (pathlib.Path(tmp) / "host" / "gear").mkdir(parents=True)
        (pathlib.Path(tmp) / "host" / "TbSnapshotPure.h").write_text(pure_text)
        (pathlib.Path(tmp) / "host" / "gear" / "TbGearOrigin.h").write_text(origin_text)
        exe = pathlib.Path(tmp) / "test_snapshot"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-Wall", "-Wextra", "-I", tmp,
                                "-I", str(ROOT / "forever" / "src"), str(UNIT), "-o", str(exe)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout + ran.stderr


if __name__ == "__main__":
    if os.environ.get("SNAPSHOT_MUTATE") == "1":
        sys.exit(run_mutations())
    unittest.main()
