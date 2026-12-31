"""Check that the MZ33 image contains the product UI, audio and asset partition."""

import argparse
import hashlib
import json
import re
from pathlib import Path

import yaml


def verify(root: Path, transport: str, language: str):
    build = root / "build-live"
    expected = Path(__file__).with_name("dependencies.lock").read_text()
    actual = (root / "dependencies.lock").read_text().replace(f"path: {root}/", "path: ")
    assert yaml.safe_load(expected) == yaml.safe_load(actual), "Dependency lock drift"
    config = (root / "sdkconfig.live").read_text().splitlines()
    assert "CONFIG_OPENAI_LIVE=y" in config
    assert f"CONFIG_OPENAI_LIVE_{transport}=y" in config
    assert f"CONFIG_LANGUAGE_{language}=y" in config
    assert not any(line.startswith("CONFIG_OPENAI_API_KEY=") for line in config)

    locale = {"ZH_CN": "zh-CN", "EN_US": "en-US"}[language]
    header = (root / "main/assets/lang_config.h").read_text()
    assert f'constexpr const char* CODE = "{locale}";' in header, "Stale language header"

    flash = json.loads((build / "flasher_args.json").read_text())["flash_files"]
    assert flash["0xd000"] == "ota_data_initial.bin"
    assert flash["0x20000"] == "xiaozhi.bin"
    assert flash["0x510000"] == "doit_assets.bin"
    assert 0 < (build / "xiaozhi.bin").stat().st_size <= 0x4F0000
    # Preserve the product NVS size and application offsets as well as the
    # entire 10 MiB resource image, including its table and padding.
    table = (build / flash["0x8000"]).read_bytes()
    assert hashlib.sha256(table).hexdigest() == (
        "d04d60ed36faabb9bd16c5ddb8ec0289d6297a011202d494dfdb1354415ca318"
    ), "Unexpected MZ33 partition table"
    assets = (build / "doit_assets.bin").read_bytes()
    assert hashlib.sha256(assets).hexdigest() == (
        "db9deaff3db8a3c55014d54f60e74c46a6bdd154bcd398d02653cd8162e241e8"
    ), "Product assets differ from the pinned DOIT image"

    linked = (build / "xiaozhi.map").read_text()
    # A successful link alone does not prove that the page and event registries
    # survived section garbage collection or that the table bounds are correct.
    for name, size in (("cl_ui_page", 16 * 12), ("vb_cmd_evt", 17 * 8)):
        bounds = re.findall(rf"(0x[0-9a-f]+)\s+_{name}_(?:start|end) = ABSOLUTE", linked)
        start, end = (int(value, 16) for value in bounds)
        assert start % 4 == 0 and end - start == size, name
    for symbol in (
        "page_home_hd",
        "page_setting_hd",
        "page_music_hd",
        "page_music_fft_hd",
        "page_alarm_hd",
        "page_countdown_hd",
        "VB_CMD_RECV_AUDIO_evt",
        "VB_CMD_SYS_ALARM_RING_evt",
        "esp_lcd_touch_new_i2c_cst816d",
        "esp_lcd_new_panel_jd9855",
        "live_esp32_init" if transport == "WEBRTC" else "esp_transport_ws_set_config",
    ):
        assert re.search(rf"0x[0-9a-f]+ +{symbol}$", linked, re.MULTILINE), symbol
    print(f"Verified MZ33 {transport} {language}, UI pages, 7014, touch and flash layout")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("transport", choices=["WEBRTC", "WEBSOCKET"])
    parser.add_argument("language", choices=["ZH_CN", "EN_US"])
    args = parser.parse_args()
    verify(args.firmware.resolve(), args.transport, args.language)
