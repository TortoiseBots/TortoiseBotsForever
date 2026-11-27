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
        # A unique/MaxCount refusal is not "no room": no bag item may pay for it.
        self.assertIn("StoreFailureIsNoRoom(first)", make_room)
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


if __name__ == "__main__":
    unittest.main()
