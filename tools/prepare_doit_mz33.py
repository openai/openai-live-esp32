#!/usr/bin/env python3
"""Build the DOIT MZ33 product application against this Live SDK checkout."""

import argparse
import hashlib
import io
import os
import subprocess
import tarfile
import urllib.request
from pathlib import Path

from prepare_peer import prepare
from prepare_voice import load_wifi, write_secrets

SDK = Path(__file__).resolve().parents[1]
EXAMPLE = SDK / "examples/doit_mz33"
DOIT = "a8a633860465ba8a91ffaad9b4a031c93c5e6487"
DOIT_SHA256 = "a5df9bf57bbf30eeadc26973990176bfc07ae25c59f3be7c130feb4cabe4bb54"
BOARD = "firmware/doit/MZ33-JJYX-S3-7014"


def extract_product(data: bytes, root: Path):
    if hashlib.sha256(data).hexdigest() != DOIT_SHA256:
        raise ValueError("DOIT source archive checksum mismatch")
    # Never import a vendor sdkconfig, build tree or prebuilt OTA library.
    files = {"LICENSE", "CMakeLists.txt", "sdkconfig.defaults", "sdkconfig.defaults.esp32s3"}
    folders = ("components/", "main/", "ui/", "scripts/", "firmware/_common/", BOARD + "/")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        for member in archive:
            name = member.name.removeprefix(f"dahuangfeng-xiaozhi-{DOIT}/")
            if not member.isfile() or name.startswith("components/vb6824/"):
                continue
            if name in files or name.startswith(folders):
                member.name = name
                archive.extract(member, root, filter="data")


def prepare_product(root: Path):
    patch = EXAMPLE / "product.patch"
    marker = root / ".live-doit-pin"
    version = DOIT + ":" + hashlib.sha256(patch.read_bytes()).hexdigest()
    if not marker.exists() or marker.read_text() != version:
        url = f"https://codeload.github.com/doit-open-org/dahuangfeng-xiaozhi/tar.gz/{DOIT}"
        with urllib.request.urlopen(url, timeout=120) as response:
            extract_product(response.read(), root)
        subprocess.run(["git", "apply", patch], cwd=root, check=True)
        marker.write_text(version)

    # The vendor normally downloads a second SDK. Link this checkout instead.
    # GMF provides esp_audio_codec 2.5.0, so omit only the S3 2.4.1 manifest.
    live = root / ".live"
    components = live / "sdk/components"
    (components / "live_esp32").mkdir(parents=True, exist_ok=True)
    links = {
        live / "deps": root.parent / "vendor/peer",
        live / "sdk/packages": SDK / "packages",
        components / "live": SDK / "components/live",
        components / "live_peer": SDK / "components/live_peer",
        root / "main/live_voice_secrets.h": root.parent / "private/live_voice_secrets.h",
    }
    for source in (SDK / "components/live_esp32").iterdir():
        if source.name != "idf_component.yml":
            links[components / "live_esp32" / source.name] = source
    for dest, source in links.items():
        if dest.is_symlink():
            if dest.readlink() == source:
                continue
            dest.unlink()
        dest.symlink_to(source, target_is_directory=source.is_dir())

    # Component Manager 2.5 writes absolute paths for three local components.
    lock = (EXAMPLE / "dependencies.lock").read_text()
    (root / "dependencies.lock").write_text(
        lock.replace("path: components/", f"path: {root}/components/")
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--cache", type=Path, default=Path.home() / ".cache/openai-live-doit-mz33-product"
    )
    parser.add_argument("--key-file", type=Path)
    parser.add_argument("--wifi-file", type=Path, help="Optional initial Wi-Fi profiles")
    args = parser.parse_args()
    key = (
        args.key_file.read_text().strip()
        if args.key_file
        else os.environ.get("OPENAI_API_KEY", "")
    )
    if not key or any(char.isspace() for char in key):
        parser.error("Set OPENAI_API_KEY or supply a single-line key with --key-file")
    try:
        networks = load_wifi(args.wifi_file)
    except ValueError as exc:
        parser.error(str(exc))
    cache = args.cache.resolve()
    cache.mkdir(parents=True, exist_ok=True, mode=0o700)
    cache.chmod(0o700)
    write_secrets(cache / "private", key, networks)
    prepare(cache / "vendor/peer")
    prepare_product(cache / "firmware")
    print(f"Firmware project: {cache / 'firmware'}")
    print(f"Run there: idf.py @{BOARD}/live.cfg build")


if __name__ == "__main__":
    main()
