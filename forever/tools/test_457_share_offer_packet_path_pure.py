"""Byte-level pin for #457's live packet parser.

BotSession::SendPacket records a share offer only after parsing the native wire bytes. This test compiles the same
parser used by the session, not a reimplementation, and drives both native packet layouts through it.

Run: python3 -m unittest forever/tools/test_457_share_offer_packet_path_pure.py
"""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class ShareOfferPacketPathPure(unittest.TestCase):
    def test_both_native_packet_layouts(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = pathlib.Path(tmp)
            exe = tmp_path / "test_share_packet"
            subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{ROOT}",
                 str(ROOT / "forever/tools/test_457_share_offer_packet_path_pure.cpp"), "-o", str(exe)],
                check=True, capture_output=True, text=True)
            subprocess.run([str(exe)], check=True, capture_output=True, text=True)
