#!/usr/bin/env python3
"""Prepare private MZ33 configuration and the shared peer dependencies."""

import argparse
import os
from pathlib import Path

from prepare_peer import prepare
from prepare_voice import load_wifi, write_secrets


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
    print(f"Private configuration: {cache / 'private'}")
    print(f"Peer dependencies: {cache / 'vendor/peer'}")


if __name__ == "__main__":
    main()
