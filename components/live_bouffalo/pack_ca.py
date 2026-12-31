# SPDX-License-Identifier: Apache-2.0
"""Pack PEM trust anchors as length-prefixed DER for Mbed TLS."""

import base64
from pathlib import Path
import re
import struct
import sys


source, output = map(Path, sys.argv[1:])
certificates = re.findall(
    rb"-----BEGIN CERTIFICATE-----\s+([A-Za-z0-9+/=\r\n]+)-----END CERTIFICATE-----",
    source.read_bytes(),
)
if not certificates:
    raise SystemExit(f"No PEM certificates in {source}")

bundle = bytearray()
for certificate in certificates:
    der = base64.b64decode(b"".join(certificate.splitlines()), validate=True)
    bundle.extend(struct.pack(">H", len(der)))
    bundle.extend(der)
output.write_bytes(bundle)
