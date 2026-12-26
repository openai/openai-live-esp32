"""Check that every standalone board script prepares its own private cache."""

import os
import runpy
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1] / "tools"
CACHES = {
    "prepare_m5stack.py": "openai-live-m5stack",
    "prepare_stackchan.py": "openai-live-stackchan",
    "prepare_sonatino.py": "openai-live-sonatino",
    "prepare_waveshare_round.py": "openai-live-waveshare-round",
}


class PrepareBoardTest(unittest.TestCase):
    def run_script(self, name, home, *args, key="fixture-key"):
        destinations = []
        wifi = home / "wifi.json"
        wifi.write_text('{"ssid": "fixture", "password": "testpass"}')
        with (
            patch.object(sys, "path", [str(TOOLS), *sys.path]),
            patch.object(sys, "argv", [name, "--wifi-file", str(wifi), *args]),
            patch.dict(os.environ, {"OPENAI_API_KEY": key}),
            patch.object(Path, "home", return_value=home),
            patch("prepare_peer.prepare", destinations.append),
        ):
            sys.modules.pop("prepare_board", None)
            runpy.run_path(str(TOOLS / name), run_name="__main__")
        return destinations

    def test_each_board_uses_its_own_cache(self):
        for name, cache in CACHES.items():
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                home = Path(directory)
                root = home / ".cache" / cache
                self.assertEqual(self.run_script(name, home), [root / "vendor/peer"])
                header = (root / "private/live_voice_secrets.h").read_text()
                self.assertIn('LIVE_API_KEY[] = "fixture-key";', header)
                self.assertIn("LIVE_WIFI_PROFILE_COUNT = 1", header)

    def test_cache_and_key_file_options(self):
        with tempfile.TemporaryDirectory() as directory:
            home = Path(directory)
            key = home / "key"
            key.write_text("file-key\n")
            args = ("--cache", str(home / "custom"), "--key-file", str(key))
            self.run_script("prepare_sonatino.py", home, *args)
            header = (home / "custom/private/live_voice_secrets.h").read_text()
            self.assertIn('LIVE_API_KEY[] = "file-key";', header)

    def test_missing_key_is_rejected(self):
        with (
            tempfile.TemporaryDirectory() as directory,
            patch("sys.stderr"),
            self.assertRaises(SystemExit),
        ):
            self.run_script("prepare_m5stack.py", Path(directory), key="")


if __name__ == "__main__":
    unittest.main()
