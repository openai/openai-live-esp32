#!/usr/bin/env python3

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

MAGIC = 0x4D5A4150
VERSION = 1
PATH_MAX = 64
TYPE_UNKNOWN = 0
TYPE_GIF = 1
TYPE_VPG = 2
TYPE_JPG = 3
ALIGNMENT = 4

HEADER_FMT = "<IHHIII"
ENTRY_FMT = f"<{PATH_MAX}sIIHH"


def detect_type(path: Path) -> int:
    suffix = path.suffix.lower()
    if suffix == ".gif":
        return TYPE_GIF
    if suffix == ".vpg":
        return TYPE_VPG
    if suffix in (".jpg", ".jpeg"):
        return TYPE_JPG
    return TYPE_UNKNOWN


def iter_assets(root: Path) -> list[Path]:
    files = []
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        if detect_type(path) == TYPE_UNKNOWN:
            continue
        files.append(path)
    return files


def align_up(value: int, alignment: int) -> int:
    return (value + alignment - 1) // alignment * alignment


def build_image(root: Path, output: Path, partition_size: int | None) -> int:
    files = iter_assets(root)
    if not files:
        raise RuntimeError(f"no supported assets found in {root}")

    entries = []
    payload = bytearray()
    seen = set()

    for path in files:
        rel = path.relative_to(root).as_posix()
        if rel in seen:
            raise RuntimeError(f"duplicate asset path: {rel}")
        seen.add(rel)

        encoded = rel.encode("utf-8")
        if len(encoded) >= PATH_MAX:
            raise RuntimeError(f"asset path too long ({len(encoded)} >= {PATH_MAX}): {rel}")

        data = path.read_bytes()
        while len(payload) % ALIGNMENT != 0:
            payload.append(0xFF)

        offset = len(payload)
        payload.extend(data)
        entries.append((encoded, offset, len(data), detect_type(path)))

    table = bytearray()
    for encoded, offset, size, asset_type in entries:
        table.extend(
            struct.pack(
                ENTRY_FMT,
                encoded.ljust(PATH_MAX, b"\0"),
                offset,
                size,
                asset_type,
                0,
            )
        )

    header = struct.pack(
        HEADER_FMT,
        MAGIC,
        VERSION,
        0,
        len(entries),
        len(table),
        len(payload),
    )
    image = bytearray(header)
    image.extend(table)
    image.extend(payload)

    if partition_size is not None:
        if len(image) > partition_size:
            raise RuntimeError(
                f"packed assets too large: {len(image)} bytes > partition {partition_size} bytes"
            )
        image.extend(b"\xFF" * (partition_size - len(image)))

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(image)

    total_payload = sum(size for _, _, size, _ in entries)
    print(
        f"Packed {len(entries)} assets into {output} "
        f"(payload={total_payload} bytes, image={len(image)} bytes)"
    )
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Build MZ33 mmap assets image")
    parser.add_argument("--input", required=True, help="Input asset root directory")
    parser.add_argument("--output", required=True, help="Output image path")
    parser.add_argument(
        "--partition-size",
        type=lambda value: int(value, 0),
        default=None,
        help="Optional partition size used for overflow validation and image padding",
    )
    args = parser.parse_args()

    root = Path(args.input).resolve()
    output = Path(args.output).resolve()

    if not root.exists():
        raise RuntimeError(f"asset root not found: {root}")
    if not root.is_dir():
        raise RuntimeError(f"asset root is not a directory: {root}")

    return build_image(root, output, args.partition_size)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)
