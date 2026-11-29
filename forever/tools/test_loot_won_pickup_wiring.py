"""Wiring pins for #412: a bot that wins a group-loot roll while its bags are full makes room and re-loots the win.

Proven by reading the sources (plus the two standalone policy tests, compiled and run here):
(1) the host's won-roll poll reports a win the bags could not hold on the tick it resolves, and reads the
    corpse's own loot (not an open window) to learn the winner;
(2) the win event records a pending entry, and the value that holds it is registered in the full and slice contexts;
(3) the service pass throws out junk (never for an autonomous alt) and re-queues the corpse ahead of the sweep;
(4) the store pass takes a won item past the loot filter, the bag floor and the stack-space test;
(5) a corpse holding this bot's won item is opened even when the round-robin turn is another member's, and
    "should loot object" answers yes for the win whatever the item filter thinks.

Run: python3 -m unittest forever/tools/test_loot_won_pickup_wiring.py
"""
import pathlib
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


LOOT_ROLL = read("ai/playerbot/strategy/actions/LootRollAction.cpp")
LOOT_ACTION = read("ai/playerbot/strategy/actions/LootAction.cpp")
ADD_LOOT = read("ai/playerbot/strategy/actions/AddLootAction.cpp")
LOOT_STACK = read("ai/playerbot/LootObjectStack.cpp")
LOOT_VALUES_H = read("ai/playerbot/strategy/values/LootValues.h")
LOOT_VALUES = read("ai/playerbot/strategy/values/LootValues.cpp")
CORPSE_POLICY = read("ai/playerbot/policy/loot/CorpseLootPolicy.h")
VALUE_CTX = read("ai/playerbot/strategy/values/ValueContext.h")
SLICE_CTX = read("forever/src/slice/SliceAiObjectContext.cpp")
GEN = read("forever/tools/slice_gen_context.py")
HOST_LOOT = read("forever/src/host/TbLootHelpers.h")
HOST_ROLL = read("forever/src/host/TbRollWon.cpp")
HEADER_TASKS = "runtime/RemoteCommanderTasks.h"


def body(text, start, end="\n}\n"):
    """The function body from `start` to the next closing brace at column 0."""
    i = text.index(start)
    return text[i:text.index(end, i) + len(end)]


def compile_and_run(test_file):
    with subprocess.Popen(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT),
                           str(ROOT / test_file), "-o", "/tmp/" + pathlib.Path(test_file).stem],
                          cwd=str(ROOT), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as build:
        out = build.communicate(timeout=180)[0]
        if build.returncode != 0:
            return False, out
    with subprocess.Popen(["/tmp/" + pathlib.Path(test_file).stem], stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True) as run:
        out = run.communicate(timeout=60)[0]
        return run.returncode == 0, out


class LootWonPickup(unittest.TestCase):
    def test_the_policy_tests_run(self):
        # A win whose bags were full is announced on the tick it resolves (was: waited for a bag).
        ok, out = compile_and_run("forever/tools/test_roll_won_pure.cpp")
        self.assertTrue(ok, out)
        self.assertIn("0 failed", out)
        # The pickup window and the room-making picks (junk only, grey first, autonomous alt never).
        ok, out = compile_and_run("forever/tools/test_loot_won_pickup_policy.cpp")
        self.assertTrue(ok, out)
        self.assertIn("0 failed", out)

    def test_the_poll_reads_the_corpse_not_a_window(self):
        # The old lookup only saw a window the bot had opened; a full-bag winner has none.
        self.assertIn("loot::LootOfGuid(bot, owner)", HOST_ROLL)
        self.assertNotIn("GetLootByWorldObjectGUID", HOST_ROLL)
        self.assertIn("fate.winnerIsBot = slot && slot->rollWinnerGUID == botGuid;", HOST_ROLL)
        # The win is reported whether or not the item reached the bags: only `held` (the bag-count
        # fallback for a corpse the bot cannot see) is an alternative signal, never a gate.
        self.assertIn("if (fate.winnerIsBot || fate.held)", read("forever/src/host/TbRollWonPure.h"))

    def test_the_pending_value_exists_and_is_registered(self):
        self.assertIn("struct PendingWonLootEntry", LOOT_VALUES_H)
        self.assertIn("ObjectGuid lootGuid;", LOOT_VALUES_H)
        self.assertIn("uint32 slot = 0;", LOOT_VALUES_H)
        self.assertIn("class PendingWonLoot : public ManualSetValue<PendingWonLootList>", LOOT_VALUES_H)
        self.assertIn('"pending won loot"', LOOT_VALUES_H)
        creator = 'creators["pending won loot"] = [](PlayerbotAI* ai) { return new PendingWonLoot(ai); };'
        self.assertIn(creator, VALUE_CTX)
        self.assertIn(creator, SLICE_CTX)
        start = GEN.index("SLICE9_KEYS = {")
        keys = GEN[start:GEN.index("\n}\n", start)]
        self.assertIn("pending won loot", keys)

    def test_the_win_event_records_the_pending_pickup(self):
        action = body(LOOT_ROLL, "bool RollWonLogAction::Execute(")
        self.assertIn("tbhost::loot::WonLootOnSource(bot, lootGuid, slot)", action)
        # The win is logged where it stands: a RollWon row means the item reached the bags,
        # a bags-full win stays RollWonPending until its pickup.
        self.assertIn('wonItem ? "RollWonPending" : "RollWon"', action)
        self.assertLess(action.index("tbhost::loot::WonLootOnSource(bot, lootGuid, slot)"),
                        action.index('wonItem ? "RollWonPending" : "RollWon"'))
        self.assertIn('SET_AI_VALUE(PendingWonLootList, "pending won loot", pending);', action)
        self.assertIn("ai::ServicePendingWonLoot(ai, false);", action)
        # A stale slot from an earlier resolution must not duplicate the entry.
        self.assertIn("entry.slot == slot", action)

    def test_the_service_queues_without_destroying_inventory(self):
        service = body(LOOT_ROLL, "bool ai::ServicePendingWonLoot(")
        self.assertIn("ai::WonLootPendingExpired(itr->wonAt, now)", service)
        self.assertIn("tbhost::loot::WonLootOnSource(bot, itr->lootGuid, itr->slot)", service)
        # ServicePendingWonLoot must never destroy inventory before the source is queued,
        # approached, opened and validated inside StoreLootAction.
        self.assertNotIn("ai::MakeRoomForWonLoot(", service)
        self.assertIn("ai::CanMakeRoomForWonLoot(ai, bot, itr->itemId, itr->itemCount)", service)
        # Do not ignore Add refusing an abandoned source or a hire barred from looting.
        self.assertIn("HireMayLoot(", service)
        self.assertIn("bool const added = lootStack->Add(itr->lootGuid, true);", service)
        self.assertIn("if (!added && !lootStack->Contains(itr->lootGuid))", service)
        self.assertLess(service.index("if (!added && !lootStack->Contains(itr->lootGuid))"),
                        service.index("itr->queuedForLoot = true;"))
        self.assertIn('RESET_AI_VALUE(bool, "has available loot");', service)
        self.assertIn('RESET_AI_VALUE(bool, "can loot");', service)
        # Nothing is queued when no room can be made: the master is told once and the entry retries.
        self.assertIn("announcedFullBags", service)

    def test_an_autonomous_alt_throws_nothing_out(self):
        make_room = body(LOOT_ROLL, "bool MakeRoomForItem(")
        self.assertIn("refuseAutonomousAlt", make_room)
        self.assertIn("TortoiseBots::AltBotService::Instance().IsAutonomous(bot->GetGUID())", make_room)
        self.assertLess(make_room.index("IsAutonomous("), make_room.index("bot->DestroyItem("))
        # A unique/MaxCount refusal is not "no room": no bag item may pay for it. The check
        # runs before the loop and on every iteration, because the core reports the partial
        # refusal only once a freed slot lets the storable part fit.
        self.assertIn("if (!StoreFailureIsNoRoom(storeResult))", make_room)
        self.assertGreaterEqual(make_room.count("StoreFailureIsNoRoom(storeResult)"), 2)
        self.assertLess(make_room.index("while (!canStore(storeResult))"),
                        make_room.index("bot->DestroyItem("))
        self.assertLess(make_room.index("if (!StoreFailureIsNoRoom(storeResult))",
                                        make_room.index("while (!canStore(storeResult))")),
                        make_room.index("bot->DestroyItem("))
        won = body(LOOT_ROLL, "bool ai::MakeRoomForWonLoot(")
        self.assertIn("MakeRoomForItem(ai, bot, itemId, count, true)", won)
        order = body(LOOT_ROLL, "bool ai::MakeRoomForGuildOrderLoot(")
        self.assertIn("MakeRoomForItem(ai, bot, itemId, count, false)", order)

    def test_the_store_pass_takes_the_won_item_past_the_filters(self):
        store = body(LOOT_ACTION, "bool StoreLootAction::Execute(")
        self.assertIn("tbhost::loot::WonLootSlot(loot, bot, itemindex)", store)
        self.assertIn("if (commanderOrder && !isWonItem)", store)
        self.assertIn("else if (!isWonItem &&", store)
        self.assertIn("if (!commanderOrder && !isWonItem && tbhost::loot::BagFloor(", store)
        # All slot/permission checks must run before MakeRoomForWonLoot can touch inventory,
        # and MakeRoomForWonLoot must run immediately before Autostore, which must confirm the
        # slot was consumed before clearing the pending entry.
        self.assertIn("tbhost::loot::Autostore(bot, loot, itemindex);", store)
        self.assertLess(store.index("ai::BotMayTakeLootSlot("),
                        store.index("ai::AttemptWonLootSlotPickup("))
        self.assertLess(store.index("ai::AttemptWonLootSlotPickup("),
                        store.index("ai::MakeRoomForWonLoot(ai, bot, itemid, itemcount)"))
        self.assertLess(store.index("ai::MakeRoomForWonLoot(ai, bot, itemid, itemcount)"),
                        store.index("performAutostore,"))
        self.assertLess(store.index("performAutostore,"),
                        store.index("LootItem const* slotAfter = loot->GetItemInSlot(itemindex);"))
        self.assertIn("if (status != ai::WonLootPickupStatus::Taken)", store)
        self.assertLess(store.index("if (status != ai::WonLootPickupStatus::Taken)"),
                        store.index("itr->lootGuid == guid && itr->slot == itemindex"))

    def test_the_corpse_opens_for_the_won_item(self):
        self.assertIn("inline bool HasWonLootFor(Loot const& loot, Player const* viewer)", CORPSE_POLICY)
        may = body(LOOT_STACK, "static bool MayLootCorpse(")
        self.assertIn("ai::HasWonLootFor(*loot, bot)", may)
        possible = body(LOOT_STACK, "bool LootObject::IsLootPossible(")
        self.assertIn("bool const holdsWonLoot", possible)
        self.assertIn('? AI_VALUE2(bool, "should loot object", qualifier())', possible)
        should = body(LOOT_VALUES, "bool ShouldLootObject::Calculate()")
        self.assertIn("lItem->rollWinnerGUID == bot->GetGUID()", should)
        self.assertIn("ai::CanMakeRoomForWonLoot(ai, bot, lItem->itemid, lItem->count)", should)

    def test_the_sweep_retries_pending_wins(self):
        self.assertIn("added |= ServicePendingWonLoot(ai, playerOrder);", ADD_LOOT)
        self.assertIn('#include "LootRollAction.h"', ADD_LOOT)

    def test_commanded_group_game_object_gate_matches_open_loot(self):
        order_fn = body(LOOT_STACK, "std::vector<LootObject> LootObjectStack::OrderByDistance(")
        go_gate = order_fn[order_fn.index("if (guid.IsGameObject())"):order_fn.index("if (!lootObject.IsLootPossible(bot))")]
        open_fn = body(LOOT_ACTION, "bool OpenLootAction::Execute(")
        open_gate = open_fn[open_fn.index("if (lootGuid.IsGameObject())"):open_fn.index("stoppedForCast = false;")]
        # The rule itself, as the header writes it (the header's other inline helpers need the engine).
        header = read(HEADER_TASKS)
        rule = header[header.index("inline bool OwnLootTakesObject("):header.index("\n}", header.index("inline bool OwnLootTakesObject(")) + 2]

        # Compile and run the extracted OrderByDistance and OpenLootAction game-object gates
        # against the real OwnLootTakesObject rule.
        cpp = """
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

// Stub minimal types to compile the extracted gates.
using uint32 = uint32_t;
constexpr uint32 SKILL_NONE = 0;
struct ObjectGuid {
    bool go = true;
    bool IsGameObject() const { return go; }
    uint64_t raw = 42;
};
struct Player { ObjectGuid guid{false}; ObjectGuid GetGUID() const { return guid; } };
namespace TortoiseBots { namespace BotCommands { bool IsInCommandedGroup(Player*) { return true; } } }
namespace tbhost { inline uint64_t GuidKey(ObjectGuid g) { return g.raw; } }
struct LootOrdersStub {
    bool watching = false;
    bool Watching(uint64_t, uint64_t, uint32_t&) const { return watching; }
};
namespace TortoiseBots { namespace RemoteCommander {
""" + rule + """
    inline LootOrdersStub& LootOrders() { static LootOrdersStub s; return s; }
}}
struct LootTarget { ObjectGuid guid; bool playerOrder; };
struct LootObject { ObjectGuid guid; uint32 skillId = 0; };
struct Val { void Set(LootObject) {} };
struct Ctx { Val v; template <class T> Val* GetValue(const char*) { return &v; } };

static bool OrderGatePasses(Player* bot, ObjectGuid guid, bool playerOrder, uint32 skillId)
{
    LootTarget entry{guid, playerOrder};
    LootTarget* i = &entry;
    (void)i;
    int commanded = -1;
    (void)commanded;
    LootObject lootObject;
    lootObject.guid = guid;
    lootObject.skillId = skillId;
    for (int pass = 0; pass < 1; ++pass)
    {
""" + go_gate + """
        return true;
    }
    return false;
}

static bool OpenGatePasses(Player* bot, ObjectGuid lootGuid, Ctx* context, uint32 skillId)
{
    LootObject lootObject;
    lootObject.guid = lootGuid;
    lootObject.skillId = skillId;
""" + open_gate + """
    return true;
}

int main()
{
    Player bot;
    Ctx ctx;
    ObjectGuid chest{true, 99};

    // Commanded bot, no commander LootOrders watch, chest queued with playerOrder=true (won roll or plain 'loot'):
    // OrderByDistance must not select a game object that OpenLootAction refuses.
    TortoiseBots::RemoteCommander::LootOrders().watching = false;
    bool const selected = OrderGatePasses(&bot, chest, true, 0);
    bool const opened = OpenGatePasses(&bot, chest, &ctx, 0);
    if (selected && !opened)
    {
        std::printf("FAIL: OrderByDistance selected chest (playerOrder=true) while OpenLootAction refused it\\n");
        return 1;
    }
    assert(!selected && !opened);

    // The herb/ore node the bot's own gather sweep queued is its own: both gates take it without an order.
    assert(OrderGatePasses(&bot, chest, false, 182));
    assert(OpenGatePasses(&bot, chest, &ctx, 182));

    // When commander's LootOrders watches the chest, OpenLootAction accepts it.
    TortoiseBots::RemoteCommander::LootOrders().watching = true;
    assert(OpenGatePasses(&bot, chest, &ctx, 0));
    std::printf("OK\\n");
    return 0;
}
"""
        import tempfile
        with tempfile.NamedTemporaryFile("w", suffix=".cpp", delete=False) as f:
            f.write(cpp)
            src_path = f.name
        exe_path = src_path[:-4]
        try:
            with subprocess.Popen(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", src_path, "-o", exe_path],
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as build:
                out = build.communicate(timeout=60)[0]
                self.assertEqual(build.returncode, 0, out)
            with subprocess.Popen([exe_path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as run:
                out = run.communicate(timeout=60)[0]
                self.assertEqual(run.returncode, 0, out)
                self.assertIn("OK", out)
        finally:
            pathlib.Path(src_path).unlink(missing_ok=True)
            pathlib.Path(exe_path).unlink(missing_ok=True)

        self.assertIn("OwnLootTakesObject(true, commanded == 1, false,", go_gate)
        self.assertIn("lootObject.skillId != SKILL_NONE", go_gate)
        self.assertIn("lootObject.skillId != SKILL_NONE", open_gate)

    def test_store_won_loot_checks_can_make_room_before_destroying_junk(self):
        store = body(LOOT_ACTION, "bool StoreLootAction::Execute(")
        call_start = store.index("ai::AttemptWonLootSlotPickup(")
        call_end = store.index("performAutostore,", call_start)
        make_room_block = store[call_start:call_end]

        # Extract the actual makeRoom lambda from StoreLootAction::Execute and run it against a
        # mock inventory where CanMakeRoomForWonLoot is false (e.g. 2 slots needed, 1 junk stack).
        lambda_start = make_room_block.index("[&]()")
        lambda_body = make_room_block[lambda_start:make_room_block.rindex("},") + 1]
        cpp = """
#include <cassert>
#include <cstdint>
#include <cstdio>

struct Player {};
struct PlayerbotAI {};
enum InventoryResult { EQUIP_ERR_OK = 0, EQUIP_ERR_INV_FULL = 1 };
struct ItemPosCountVec {};
#define NULL_BAG 0
#define NULL_SLOT 0
struct BotStub : Player {
    int freeSlots = 0;
    InventoryResult CanStoreNewItem(int, int, ItemPosCountVec&, uint32_t, uint32_t) const {
        return freeSlots >= 2 ? EQUIP_ERR_OK : EQUIP_ERR_INV_FULL;
    }
};
static int g_junk = 1;
static int g_destroyed = 0;
namespace ai {
    bool CanMakeRoomForWonLoot(PlayerbotAI*, Player*, uint32_t, uint32_t) {
        return g_junk >= 2;
    }
    bool MakeRoomForWonLoot(PlayerbotAI*, Player*, uint32_t, uint32_t) {
        while (g_junk > 0) {
            --g_junk;
            ++g_destroyed;
        }
        return false; // 2 slots needed, only 1 junk existed
    }
}

int main()
{
    PlayerbotAI aiObj;
    PlayerbotAI* ai = &aiObj;
    BotStub botObj;
    BotStub* bot = &botObj;
    uint32_t itemid = 1234;
    uint32_t itemcount = 2;

    auto makeRoom = """ + lambda_body + """;
    bool const ok = makeRoom();
    assert(!ok);
    if (g_destroyed != 0)
    {
        std::printf("FAIL: destroyed %d junk item(s) even though room could not be made in full\\n", g_destroyed);
        return 1;
    }
    std::printf("OK\\n");
    return 0;
}
"""
        import tempfile
        with tempfile.NamedTemporaryFile("w", suffix=".cpp", delete=False) as f:
            f.write(cpp)
            src_path = f.name
        exe_path = src_path[:-4]
        try:
            with subprocess.Popen(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", src_path, "-o", exe_path],
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as build:
                out = build.communicate(timeout=60)[0]
                self.assertEqual(build.returncode, 0, out)
            with subprocess.Popen([exe_path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as run:
                out = run.communicate(timeout=60)[0]
                self.assertEqual(run.returncode, 0, out)
                self.assertIn("OK", out)
        finally:
            pathlib.Path(src_path).unlink(missing_ok=True)
            pathlib.Path(exe_path).unlink(missing_ok=True)

        self.assertIn("ai::CanMakeRoomForWonLoot(ai, bot, itemid, itemcount)", make_room_block)
        self.assertLess(
            make_room_block.index("ai::CanMakeRoomForWonLoot(ai, bot, itemid, itemcount)"),
            make_room_block.index("ai::MakeRoomForWonLoot(ai, bot, itemid, itemcount)"),
        )


if __name__ == "__main__":
    unittest.main()
