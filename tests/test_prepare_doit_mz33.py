"""Check MZ33 provisioning without downloading peer dependencies."""

import contextlib
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import prepare_doit_mz33 as mz33


class Mz33PreparationTest(unittest.TestCase):
    def test_prepare_only_writes_private_configuration_and_peer_dependencies(self):
        with tempfile.TemporaryDirectory() as tmp:
            cache = Path(tmp).resolve()
            output = io.StringIO()
            with (
                patch.object(sys, "argv", ["prepare", "--cache", tmp]),
                patch.dict(os.environ, OPENAI_API_KEY="test-fixture"),
                patch.object(mz33, "prepare") as peer,
                contextlib.redirect_stdout(output),
            ):
                mz33.main()
            peer.assert_called_once_with(cache / "vendor/peer")
            self.assertFalse((cache / "firmware").exists())
            header = cache / "private/live_voice_secrets.h"
            self.assertEqual(header.stat().st_mode & 0o777, 0o600)
            self.assertIn("LIVE_WIFI_PROFILE_COUNT = 0", header.read_text())
            self.assertNotIn("test-fixture", output.getvalue())

    def test_explicit_key_and_initial_wifi(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            key = root / "api-key"
            key.write_text("fixture-from-file\n")
            wifi = root / "wifi.json"
            wifi.write_text('{"ssid":"example-network","password":"fixture-password"}')
            args = ["prepare", "--cache", tmp, "--wifi-file", str(wifi), "--key-file", str(key)]
            with (
                patch.object(sys, "argv", args),
                patch.object(mz33, "prepare"),
                contextlib.redirect_stdout(io.StringIO()),
            ):
                mz33.main()
            header = (root / "private/live_voice_secrets.h").read_text()
            self.assertIn("fixture-from-file", header)
            self.assertIn("example-network", header)

    def test_invalid_key_fails_before_preparing_dependencies(self):
        with (
            patch.object(sys, "argv", ["prepare"]),
            patch.dict(os.environ, OPENAI_API_KEY="first\nsecond"),
            patch.object(mz33, "prepare") as peer,
            contextlib.redirect_stderr(io.StringIO()),
            self.assertRaises(SystemExit),
        ):
            mz33.main()
        peer.assert_not_called()
