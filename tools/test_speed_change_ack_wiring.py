"""Bots answer the core's forced speed change (issue #1604).

The layout of the ack is the policy test tools/test_speed_change_ack_policy.cpp.
This pins the glue: PlayerbotAIPackets.cpp must handle every SMSG_FORCE_*
speed packet the core can send, forward the packet to the engine's own handlers
and answer no forced speed change, keep the existing "check mount state"
dispatch, and add nothing to a knockback. Below that dispatch, the copy filter
still lists the speed packets and the ack is dropped between maps like the other
map readers.

BEHAVIOUR GONE, PR #364 (commit 14678ece5): the ack read, its headless guard,
the SpeedChange diagnostic and the knockback model all read the 1.12 packet
layouts, which this core does not send; the two blocks now forward the speed
packet and return, and answer nothing. Those four pins are kept, skipped,
naming where the behaviour went.
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
PACKETS = (ROOT / "ai/playerbot/PlayerbotAIPackets.cpp").read_text()
AI = (ROOT / "ai/playerbot/PlayerbotAI.cpp").read_text()
DELIVERY = (ROOT / "runtime/policy/infra/DeferredDeliveryPolicy.h").read_text()
GONE = "PR #364 (commit 14678ece5) dropped the 1.12-layout ack, its guard, the diagnostic and the knockback model"


def body(text, start, end="\n}\n"):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


def speed_block():
    start = PACKETS.index("case SMSG_FORCE_WALK_SPEED_CHANGE:")
    return PACKETS[start:PACKETS.index("case SMSG_MOVE_KNOCK_BACK:", start)]


class SpeedCasesTest(unittest.TestCase):
    def test_every_core_speed_packet_has_a_case(self):
        block = speed_block()
        for opcode in ("SMSG_FORCE_WALK_SPEED_CHANGE", "SMSG_FORCE_RUN_SPEED_CHANGE",
                       "SMSG_FORCE_RUN_BACK_SPEED_CHANGE", "SMSG_FORCE_SWIM_SPEED_CHANGE",
                       "SMSG_FORCE_SWIM_BACK_SPEED_CHANGE", "SMSG_FORCE_TURN_RATE_CHANGE"):
            self.assertIn(f"case {opcode}:", block)

    def test_the_block_forwards_and_answers_nothing(self):
        block = speed_block()
        self.assertIn("botOutgoingPacketHandlers.AddPacket(packet);\n        return;", block)
        self.assertNotIn("HandleForceSpeedChangeAckOpcodes", block)

    def test_the_knockback_block_models_nothing(self):
        knock = body(PACKETS, "case SMSG_MOVE_KNOCK_BACK:", "case SMSG_CAST_RESULT:")
        self.assertNotIn("HandleMoveKnockBackAck", knock)
        self.assertNotIn("CMSG_MOVE_KNOCK_BACK_ACK", knock)

    def test_the_mount_check_dispatch_is_kept(self):
        self.assertIn("botOutgoingPacketHandlers.AddPacket(packet);", speed_block())
        self.assertIn('{ SMSG_FORCE_RUN_SPEED_CHANGE, "check mount state", false },', PACKETS)

    @unittest.skip(GONE)
    def test_the_block_echoes_what_the_server_sent(self):
        block = speed_block()
        self.assertIn("PackedGuidReadCompat(tbcompat::Feature::PacketHandlerTables, p, guid)", block)
        self.assertIn("p >> counter >> speed;", block)
        self.assertIn("SpeedChangeAck::WriteAck(ack, guid.GetRawValue(), counter, player->m_movementInfo, speed)", block)
        self.assertIn("player->GetSession()->HandleForceSpeedChangeAckOpcodes(ack);", block)

    @unittest.skip(GONE)
    def test_only_a_headless_bot_session_acks(self):
        block = speed_block()
        guard = block.index("!IsHeadlessCompat(bot->GetSession())")
        self.assertLess(guard, block.index("HandleForceSpeedChangeAckOpcodes(ack)"))
        # The ack is built from the bot's own guid; a pet's change is not acked
        # with the wrong mover.
        self.assertIn("if (guid != bot->getObjectGuid())", block)

    @unittest.skip(GONE)
    def test_the_diagnostic_is_opt_in_throttled_and_named(self):
        block = speed_block()
        self.assertIn("sPlayerbotAIConfig.raidBossDiagnostics", block)
        self.assertIn('sPlayerbotAIConfig.logEvent(this, "SpeedChange"', block)
        self.assertIn("speedChangeAckLogMs", block)
        self.assertIn(">= 1000", block)
        self.assertIn("HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED)", block)
        self.assertIn("GetSpeedRate(type)", block)
        self.assertIn('" counter=" << counter', block)

    @unittest.skip(GONE)
    def test_the_knockback_ack_is_modelled(self):
        knock = body(PACKETS, "case SMSG_MOVE_KNOCK_BACK:")
        self.assertIn("WorldPacket ack(CMSG_MOVE_KNOCK_BACK_ACK);", knock)
        self.assertIn("player->GetSession()->HandleMoveKnockBackAck(ack);", knock)


class HandledOpcodeTest(unittest.TestCase):
    def test_the_copy_filter_lists_the_speed_packets(self):
        fn = body(AI, "bool PlayerbotAI::HandlesBotOutgoingOpcode(uint16 opcode)")
        for opcode in ("SMSG_FORCE_WALK_SPEED_CHANGE", "SMSG_FORCE_RUN_BACK_SPEED_CHANGE",
                       "SMSG_FORCE_SWIM_SPEED_CHANGE", "SMSG_FORCE_SWIM_BACK_SPEED_CHANGE",
                       "SMSG_FORCE_TURN_RATE_CHANGE"):
            self.assertIn(opcode, fn)

    def test_between_maps_the_ack_is_dropped_like_the_other_map_readers(self):
        fn = body(DELIVERY, "inline bool ReadsBotMap(uint16_t opcode)")
        for name in ("kServerWalk", "kServerRun", "kServerRunBack", "kServerSwim",
                     "kServerSwimBack", "kServerTurnRate"):
            self.assertIn(f"SpeedChangeAck::{name}", fn)


if __name__ == "__main__":
    unittest.main()
