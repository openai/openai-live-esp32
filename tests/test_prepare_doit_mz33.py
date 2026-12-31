"""Exercise DOIT archive filtering and SDK staging without network access."""

import hashlib
import io
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import prepare_doit_mz33 as mz33


class Mz33PreparationTest(unittest.TestCase):
    def test_rejects_wrong_archive_before_extraction(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "firmware"
            with self.assertRaisesRegex(ValueError, "checksum"):
                mz33.extract_product(b"bad", root)
            self.assertFalse(root.exists())

    def test_product_sources_without_vendor_configuration(self):
        keep = [
            "LICENSE",
            "ui/page_manager/LICENSE",
            "ui/page/home/pg_home.c",
            "components/vb_adapter/vb_audio.c",
            "main/protocols/openai_live.cc",
            "firmware/_common/assets_fix/en-US/language.json",
            mz33.BOARD + "/assets/SYS/neutral.gif",
            mz33.BOARD + "/live.cfg",
        ]
        skip = ["sdkconfig", "sdkconfig.live", "build/app.bin", "components/vb6824/libs/lib.a"]
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w:gz") as archive:
            for name in keep + skip:
                archive.addfile(tarfile.TarInfo(f"dahuangfeng-xiaozhi-{mz33.DOIT}/{name}"))
        blob = data.getvalue()
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            mz33, "DOIT_SHA256", hashlib.sha256(blob).hexdigest()
        ):
            root = Path(tmp)
            mz33.extract_product(blob, root)
            for name in keep:
                self.assertTrue((root / name).is_file(), name)
            for name in skip:
                self.assertFalse((root / name).exists(), name)

    def test_repeat_preparation_preserves_device_settings_and_current_sdk(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "firmware"
            (root / "main").mkdir(parents=True)
            config = root / "sdkconfig.live"
            config.write_text("CONFIG_LANGUAGE_EN_US=y\n")
            with (
                patch("urllib.request.urlopen", return_value=io.BytesIO()) as download,
                patch.object(mz33, "extract_product"),
                patch("subprocess.run") as apply,
            ):
                mz33.prepare_product(root)
                mz33.prepare_product(root)
                download.assert_called_once()
                apply.assert_called_once()
            self.assertEqual(config.read_text(), "CONFIG_LANGUAGE_EN_US=y\n")
            sdk = root / ".live/sdk"
            for path in (
                "components/live/live.c",
                "components/live_peer/CMakeLists.txt",
                "components/live_esp32/live_esp32.cpp",
                "packages/peer/src/agent.c",
            ):
                self.assertTrue((sdk / path).samefile(mz33.SDK / path))
            self.assertFalse((sdk / "components/live_esp32/idf_component.yml").exists())
