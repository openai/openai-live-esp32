"""Check the MZ33 driver selection and IDF linker fix without network access."""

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
    def test_rejects_bad_archive_before_extraction(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "vendor"
            with patch("urllib.request.urlopen", return_value=io.BytesIO(b"bad")):
                with self.assertRaisesRegex(ValueError, "checksum"):
                    mz33.prepare_drivers(root)
            self.assertFalse(root.exists())

    def test_driver_subset_and_linker_table(self):
        panel = "firmware/doit/MZ33-JJYX-S3-7014/esp_lcd_jd9855"
        files = {
            "LICENSE": b"license",
            "components/vb_adapter/priv_inc/vb_protocol.h": b'section("vb_cmd_evt")',
            "components/vb_adapter/link.lf": b"KEEP() SURROUND(vb_cmd_evt)",
            "components/vb_adapter/vb_procotol.c": b"__start_vb_cmd_evt __stop_vb_cmd_evt",
            panel + ".c": b"panel",
            panel + ".h": b"header",
            "components/other/main.c": b"skip",
        }
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w:gz") as archive:
            for name, content in files.items():
                info = tarfile.TarInfo(f"dahuangfeng-xiaozhi-{mz33.DOIT}/{name}")
                info.size = len(content)
                archive.addfile(info, io.BytesIO(content))
        digest = hashlib.sha256(data.getvalue()).hexdigest()
        data.seek(0)
        with (
            tempfile.TemporaryDirectory() as tmp,
            patch.object(mz33, "DOIT_SHA256", digest),
            patch("urllib.request.urlopen", return_value=data) as download,
        ):
            root = Path(tmp)
            mz33.prepare_drivers(root)
            mz33.prepare_drivers(root)
            download.assert_called_once()
            self.assertFalse((root / "components/other").exists())
            for name in ("LICENSE", panel + ".c", panel + ".h"):
                self.assertEqual((root / name).read_bytes(), files[name])
            driver = root / "components/vb_adapter"
            self.assertIn('".vb_cmd_evt"', (driver / "priv_inc/vb_protocol.h").read_text())
            self.assertIn("ALIGN(4) SURROUND(vb_cmd_evt)", (driver / "link.lf").read_text())
            self.assertEqual(
                (driver / "vb_procotol.c").read_text(), "_vb_cmd_evt_start _vb_cmd_evt_end"
            )
