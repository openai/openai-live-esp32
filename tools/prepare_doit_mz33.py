#!/usr/bin/env python3
"""Prepare private DOIT MZ33 configuration and the shared peer dependencies."""

import argparse
import hashlib
import io
import os
import tarfile
import urllib.request
from pathlib import Path

from prepare_peer import prepare
from prepare_voice import load_wifi, write_secrets

DOIT = "a469c286d774ac254ca2ee52da5b0f76c25bcc79"
DOIT_SHA256 = "296229ffce496766a6cf40c6e9aa6343954f01da6214da65cb5c883e4bc75e93"


def prepare_drivers(root: Path):
    # Include the linker adjustment in the cache version.
    marker = root / ".live-doit-pin"
    version = f"{DOIT}-ld1"
    if marker.exists() and marker.read_text() == version:
        return
    # Use a pinned archive so public CI does not need a GitHub API token.
    url = f"https://codeload.github.com/doit-open-org/dahuangfeng-xiaozhi/tar.gz/{DOIT}"
    with urllib.request.urlopen(url, timeout=90) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != DOIT_SHA256:
        raise ValueError("DOIT source archive checksum mismatch")
    panel = "firmware/doit/MZ33-JJYX-S3-7014/esp_lcd_jd9855"
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        for member in archive:
            name = member.name.removeprefix(f"dahuangfeng-xiaozhi-{DOIT}/")
            if member.isfile() and (
                name.startswith("components/vb_adapter/")
                or name in ("LICENSE", panel + ".c", panel + ".h")
            ):
                member.name = name
                archive.extract(member, root, filter="data")

    # Match the component's own linker fragment. IDF 5.5.6 rejects an orphan
    # between flash.rodata and flash.tdata. The table holds 4-byte pointers.
    driver = root / "components/vb_adapter"
    header = driver / "priv_inc/vb_protocol.h"
    header.write_text(
        header.read_text().replace('section("vb_cmd_evt")', 'section(".vb_cmd_evt")')
    )
    fragment = driver / "link.lf"
    fragment.write_text(
        fragment.read_text().replace("KEEP() SURROUND", "KEEP() ALIGN(4) SURROUND")
    )
    protocol = driver / "vb_procotol.c"
    protocol.write_text(
        protocol.read_text()
        .replace("__start_vb_cmd_evt", "_vb_cmd_evt_start")
        .replace("__stop_vb_cmd_evt", "_vb_cmd_evt_end")
    )
    marker.write_text(version)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--cache", type=Path, default=Path.home() / ".cache/openai-live-doit-mz33"
    )
    parser.add_argument("--key-file", type=Path)
    parser.add_argument("--wifi-file", type=Path, required=True)
    args = parser.parse_args()
    key = (
        args.key_file.read_text().strip()
        if args.key_file
        else os.environ.get("OPENAI_API_KEY", "")
    )
    if not key:
        parser.error("Set OPENAI_API_KEY or supply --key-file (value is never printed)")
    try:
        networks = load_wifi(args.wifi_file)
    except ValueError as exc:
        parser.error(str(exc))
    if not networks:
        parser.error("At least one Wi-Fi profile is required")
    args.cache.mkdir(parents=True, exist_ok=True, mode=0o700)
    args.cache.chmod(0o700)
    write_secrets(args.cache / "private", key, networks)
    prepare_drivers(args.cache / "vendor/doit")
    prepare(args.cache / "vendor/peer")
    print(f"Private configuration: {args.cache / 'private'}")
    print(f"Peer dependencies: {args.cache / 'vendor/peer'}")


if __name__ == "__main__":
    main()
