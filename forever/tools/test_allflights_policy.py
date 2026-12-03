"""Compiles and runs the pure all-flight-paths policy test.

The rule (which taxi nodes a team may use) is header-only and core-free, so the test drives the
same function the login unlock calls.

Run: python3 -m unittest forever/tools/test_allflights_policy.py
"""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class AllFlightsPolicy(unittest.TestCase):
    def test_team_node_rule(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_allflights_policy"
            subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{ROOT}",
                 str(ROOT / "forever/tools/test_allflights_policy.cpp"), "-o", str(exe)],
                check=True, capture_output=True, text=True)
            subprocess.run([str(exe)], check=True, capture_output=True, text=True)
