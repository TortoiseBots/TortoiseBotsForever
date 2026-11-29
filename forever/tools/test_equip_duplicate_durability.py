"""Exercise the production comparison tail and auto-equip guards with duplicate copies.

The IDs and durability values are from the pre-RFC Nov 27 character backup,
reported in out/w3-159-nov27.md. Scores are deliberately synthetic: the bug is
copy identity, independent of the exact weight scale. No server is needed.
"""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


def fixture_source(root):
    equip = (root / 'ai/playerbot/strategy/actions/EquipAction.cpp').read_text()
    usage = (root / 'ai/playerbot/strategy/values/ItemUsageValue.cpp').read_text()
    # These boundaries predate the fix, so the same fixture runs against dev.
    begin = equip.index('        // BAD_EQUIP means')
    guards = equip[begin:equip.index('        // The displaced main hand', begin)]
    begin = usage.index('    Item* item = CurrentItem(itemProto, bot);',
                        usage.index('bool isBetter = false;'))
    tail = usage[begin:usage.index('\n}', begin)]
    return r'''
#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>
constexpr int INVENTORY_SLOT_BAG_0 = 255;
constexpr int ITEM_CLASS_ARMOR = 4;
enum class ItemUsage { ITEM_USAGE_NONE, ITEM_USAGE_EQUIP, ITEM_USAGE_BAD_EQUIP, ITEM_USAGE_BROKEN_EQUIP };
ItemUsage forcedUsage = ItemUsage::ITEM_USAGE_NONE;
struct ItemTemplate {
    int id, score;
    int GetId() const { return id; }
    int GetClass() const { return ITEM_CLASS_ARMOR; }
    int GetSubClass() const { return 1; }
};
struct Item {
    ItemTemplate proto;
    int durability, maxDurability = 100;
    bool IsBroken() const { return maxDurability > 0 && durability == 0; }
};
struct Player {
    std::vector<Item*> inventory;
    Item* worn = nullptr;
    Item* GetItemByPos(int, int) const { return worn; }
};
int ItemDurability(Item* i) { return i->durability; }
int ItemMaxDurability(Item* i) { return i->maxDurability; }
Item* CurrentItem(ItemTemplate const* proto, Player* bot) {
    Item* best = nullptr;
    for (Item* i : bot->inventory)
        if (i->proto.id == proto->id && (!best || i->durability >= best->durability))
            best = i;
    return best;
}
namespace ItemUsageValue {
inline Item* CurrentItem(ItemTemplate const* proto, Player* bot) { return ::CurrentItem(proto, bot); }
}
ItemUsage Compare(Player* bot, Item* candidate) {
    if (forcedUsage != ItemUsage::ITEM_USAGE_NONE)
        return forcedUsage;
    if (!bot->worn) return ItemUsage::ITEM_USAGE_EQUIP;
    Item* oldItem = bot->worn;
    ItemTemplate const* itemProto = &candidate->proto;
    ItemTemplate const* oldItemProto = &oldItem->proto;
    int statWeight = itemProto->score, oldStatWeight = oldItemProto->score;
    bool shouldEquip = statWeight > oldStatWeight;
    bool existingShouldEquip = true;
    bool isBetter = statWeight > oldStatWeight * 1.1;
''' + tail + r'''
}
bool AutoEquip(Player* bot, Item* item) {
    ItemUsage usage = Compare(bot, item);
    if (usage != ItemUsage::ITEM_USAGE_EQUIP && usage != ItemUsage::ITEM_USAGE_BAD_EQUIP)
        return false;
    int slot = 0;
    ItemTemplate const* proto = &item->proto;
    (void)proto;
    for (int once = 0; once < 1; ++once) {
''' + guards + r'''
        bot->worn = item;
        return true;
    }
    return false;
}
int main() {
    // Higher-scoring broken item; lower-scoring broken and healthy duplicates.
    struct Pair { int high, low, healthyDurability; };
    Pair pairs[] = {{5443,4820,75}, {273293,6591,35}, {6323,5752,30}};
    for (auto pair : pairs) {
        for (bool startHigh : {false, true}) {
            // Cover either bag-copy order; the worn copy may later enter bags.
            for (bool healthyFirst : {false, true}) {
                Item high{{pair.high,20},0}, broken{{pair.low,10},0};
                Item healthy{{pair.low,10},pair.healthyDurability};
                Player bot{{&high,&broken,&healthy}, startHigh ? &high : &broken};
                if (healthyFirst) std::reverse(bot.inventory.begin(), bot.inventory.end());
                int swaps = 0;
                for (int audit = 0; audit < 100; ++audit) {
                    for (auto* item : bot.inventory) {
                        if (item != bot.worn && AutoEquip(&bot,item)) { ++swaps; break; }
                    }
                }
                if (bot.worn != &healthy || swaps > 2) {
                    std::cerr << "loop/recovery failure " << pair.high << '/' << pair.low
                              << " startHigh=" << startHigh << " healthyFirst=" << healthyFirst
                              << " swaps=" << swaps << '\n';
                    return 1;
                }
                // Repair unlocks the genuine higher-score upgrade; no permanent blacklist.
                high.durability = 100;
                assert(AutoEquip(&bot,&high));
                assert(bot.worn == &high);
            }
        }
    }
    // The narrow fix must still let a non-duplicate broken upgrade through.
    Item highBroken{{5443,20},0}, lowBroken{{4820,10},0};
    Player nonduplicate{{&highBroken,&lowBroken}, &lowBroken};
    assert(AutoEquip(&nonduplicate,&highBroken));
    assert(nonduplicate.worn == &highBroken);

    // A usage path that approved a spec transition must not be vetoed merely
    // because the candidate is broken; the duplicate check is the only gate.
    Item twoHander{{900,30},100}, oneHander{{901,20},0};
    Player transition{{&oneHander}, &twoHander};
    forcedUsage = ItemUsage::ITEM_USAGE_EQUIP;
    assert(AutoEquip(&transition,&oneHander));
    assert(transition.worn == &oneHander);
    forcedUsage = ItemUsage::ITEM_USAGE_NONE;

    Item broken{{5443,20},0};
    Player empty{{&broken},nullptr};
    assert(AutoEquip(&empty,&broken)); // Empty-slot behavior is preserved.
    Item cosmetic{{1,30},0,0};
    empty.inventory.push_back(&cosmetic);
    assert(AutoEquip(&empty,&cosmetic)); // Zero max durability is not broken.
    Item healthy{{4820,10},75};
    Player occupied{{&broken,&healthy},&healthy};
    assert(!AutoEquip(&occupied,&broken));
    std::cout << "PASS: 12 repeated-audit cases, repaired upgrade, empty and non-durable slots\n";
}
'''


class DuplicateDurability(unittest.TestCase):
    def test_repeated_audits_settle_on_the_healthy_copy(self):
        root = Path(os.environ.get('EQUIP_TEST_ROOT', ROOT))
        with tempfile.TemporaryDirectory(prefix='equip-duplicates-') as tmp:
            src = Path(tmp) / 'fixture.cpp'
            binary = Path(tmp) / 'fixture'
            src.write_text(fixture_source(root))
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra',
                            '-Werror', str(src), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_explicit_equip_is_not_gated(self):
        source = (ROOT / 'ai/playerbot/strategy/actions/EquipAction.cpp').read_text()
        manual = source[:source.index('bool EquipUpgradesAction::Execute(')]
        self.assertNotIn('item->IsBroken()', manual)


if __name__ == '__main__':
    unittest.main()
