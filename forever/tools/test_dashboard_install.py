#!/usr/bin/env python3
"""Configure and install test for the dashboard download option in the repository's CMakeLists.txt.

The build fetches the observability dashboard for the platform from this module's release, checks it against the
published SHA-256 and installs it next to worldserver, together with the generated zone art. This test runs `cmake` on
a tiny stand-in core (a no-op `trinity_add_module` and one dummy module source) with the repository added as the module:

  * no network                      -> configure succeeds, one warning, no program, the build goes on
  * a release with a matching hash  -> the program lands in build/tortoise-observability and installs next to the server
  * a release with a wrong hash     -> refused with the same warning
  * TORTOISEBOTS_DASHBOARD_DOWNLOAD=OFF -> no download, no warning; the art rule stays

The generated ForeverCore art set (`maps/`, `icons/` and the lookup tables) is installed into `forever-art/` next to the
program, where the auto-start looks for it when `TortoiseBots.Dashboard.ArtDir` is empty.

Run:  python3 -m unittest forever/tools/test_dashboard_install.py        (needs cmake and a C++ compiler)
      DASH_INSTALL_MUTATE=1 python3 -m unittest forever/tools/test_dashboard_install.py   (install rule removed: must FAIL)
"""
import functools
import hashlib
import http.server
import os
import re
import shutil
import socket
import subprocess
import tempfile
import threading
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
CMAKE = ROOT / "CMakeLists.txt"
PROGRAM = "tortoise-observability-windows-amd64.exe" if os.name == "nt" else "tortoise-observability-linux-amd64"
WARNING = "could not download the dashboard program"

STANDIN_CORE = """cmake_minimum_required(VERSION 3.16)
project(standin CXX)
function(trinity_add_module library loader)
endfunction()
add_subdirectory(module)
"""


def module_cmake():
    text = CMAKE.read_text()
    if os.environ.get("DASH_INSTALL_MUTATE"):
        text = re.sub(r"  install\(PROGRAMS \"\$\{TB_DASH_PATH\}\".*?\n", "", text)
        assert 'install(PROGRAMS "${TB_DASH_PATH}"' not in text, "mutation did not remove the install rule"
    return text


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


class Release:
    """A local release folder served over HTTP."""

    def __init__(self, directory, program_bytes, sha_hex):
        self.directory = Path(directory)
        self.directory.mkdir(parents=True, exist_ok=True)
        (self.directory / PROGRAM).write_bytes(program_bytes)
        (self.directory / "tortoise-observability-sha256.txt").write_text(f"{sha_hex}  {PROGRAM}\n")
        handler = functools.partial(QuietHandler, directory=str(self.directory))
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.url = f"http://127.0.0.1:{self.server.server_address[1]}"

    def close(self):
        self.server.shutdown()
        self.server.server_close()


class QuietHandler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def write_module(tmp):
    module = tmp / "module"
    (module / "forever" / "src").mkdir(parents=True)
    (module / "forever" / "src" / "standin.cpp").write_text("")
    art = tmp / "art"
    (art / "maps").mkdir(parents=True)
    (art / "maps" / "index.json").write_text('{"1": {"w": 1, "h": 1}}')
    (art / "maps" / "1.webp").write_bytes(b"RIFF0000WEBP")
    (art / "icons").mkdir()
    (art / "icons" / "1.png").write_bytes(b"\x89PNG")
    (art / "spells-text.json").write_text("{}")
    (module / "CMakeLists.txt").write_text(module_cmake())
    (tmp / "CMakeLists.txt").write_text(STANDIN_CORE)


def configure(tmp, url, download="ON", seed=False):
    build = tmp / "build"
    if seed:
        target = build / "tortoise-observability"
        target.mkdir(parents=True)
        (target / PROGRAM).write_bytes(b"seeded")
        os.chmod(target / PROGRAM, 0o755)
    result = subprocess.run(
        ["cmake", "-S", str(tmp), "-B", str(build),
         "-DBUILD_TORTOISEBOTS=1",
         f"-DTORTOISEBOTS_DASHBOARD_DOWNLOAD={download}",
         f"-DTORTOISEBOTS_DASHBOARD_RELEASE_URL={url}",
         f"-DTORTOISEBOTS_DASHBOARD_ART_DIR={tmp / 'art'}"],
        capture_output=True, text=True)
    return result, build


def output(result):
    return " ".join((result.stdout + result.stderr).split())


@unittest.skipUnless(shutil.which("cmake") and shutil.which("c++"), "cmake or a C++ compiler not installed")
class DashboardInstall(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)
        write_module(self.tmp)

    def tearDown(self):
        self._tmp.cleanup()

    def test_offline_configure_warns_once_and_continues(self):
        result, build = configure(self.tmp, f"http://127.0.0.1:{free_port()}")
        self.assertEqual(result.returncode, 0, output(result))
        self.assertEqual(output(result).count(WARNING), 1, output(result))
        self.assertFalse((build / "tortoise-observability" / PROGRAM).exists())

    def test_verified_release_is_fetched_and_installed(self):
        program = b"#!/bin/sh\necho tortoise-observability\n"
        release = Release(self.tmp / "release", program, hashlib.sha256(program).hexdigest())
        try:
            result, build = configure(self.tmp, release.url)
        finally:
            release.close()
        self.assertEqual(result.returncode, 0, output(result))
        self.assertNotIn(WARNING, output(result))
        fetched = build / "tortoise-observability" / PROGRAM
        self.assertEqual(fetched.read_bytes(), program)
        if os.name != "nt":
            self.assertTrue(os.access(fetched, os.X_OK), "the downloaded program is not executable")

        prefix = self.tmp / "prefix"
        installed = subprocess.run(["cmake", "--install", str(build), "--prefix", str(prefix)],
                                   capture_output=True, text=True)
        self.assertEqual(installed.returncode, 0, output(installed))
        root = prefix if os.name == "nt" else prefix / "bin"
        self.assertEqual((root / PROGRAM).read_bytes(), program)
        self.assertEqual((root / "forever-art" / "maps" / "index.json").read_text(), '{"1": {"w": 1, "h": 1}}')
        self.assertTrue((root / "forever-art" / "maps" / "1.webp").is_file(), "the map art was not installed")
        self.assertTrue((root / "forever-art" / "icons" / "1.png").is_file(), "the icon art was not installed")
        self.assertTrue((root / "forever-art" / "spells-text.json").is_file())

    def test_checksum_mismatch_is_refused(self):
        release = Release(self.tmp / "release", b"tampered", "0" * 64)
        try:
            result, build = configure(self.tmp, release.url)
        finally:
            release.close()
        self.assertEqual(result.returncode, 0, output(result))
        self.assertEqual(output(result).count(WARNING), 1, output(result))
        self.assertFalse((build / "tortoise-observability" / PROGRAM).exists())

    def test_option_off_does_not_fetch(self):
        result, build = configure(self.tmp, f"http://127.0.0.1:{free_port()}", download="OFF")
        self.assertEqual(result.returncode, 0, output(result))
        self.assertNotIn(WARNING, output(result))
        self.assertNotIn("downloading the dashboard program", output(result))
        self.assertFalse((build / "tortoise-observability").exists())
        self.assertIn("forever-art", (build / "module" / "cmake_install.cmake").read_text())

    def test_install_rule_names_the_program_and_the_art(self):
        # A build folder with the program already there (a previous configure) needs no network at all.
        result, build = configure(self.tmp, f"http://127.0.0.1:{free_port()}", seed=True)
        self.assertEqual(result.returncode, 0, output(result))
        self.assertNotIn(WARNING, output(result))
        install = (build / "module" / "cmake_install.cmake").read_text()
        self.assertIn(PROGRAM, install)
        self.assertIn("forever-art", install)


if __name__ == "__main__":
    unittest.main()
