"""Sign or verify a firmware file for the display's over-the-air update.

Usage:
  python tools/sign_firmware.py <firmware.bin> <key.pem>
      prints the signature: ECDSA P-256 over SHA-256 of the whole file, raw r||s
      (64 bytes), standard base64 with padding (88 characters).
  python tools/sign_firmware.py --verify <firmware.bin> <key.pem> <signature>
      exit 0 if the signature is good, 1 if not.

Standard library plus the openssl command line tool.
"""

import base64
import os
import shutil
import subprocess
import sys
import tempfile


def find_openssl() -> str:
    found = shutil.which("openssl")
    if found:
        return found
    for path in ("C:/Program Files/Git/mingw64/bin/openssl.exe", "/mingw64/bin/openssl"):
        if os.path.exists(path):
            return path
    sys.exit("openssl not found")


def _read_der_length(der: bytes, pos: int):
    first = der[pos]
    if first < 0x80:
        return first, pos + 1
    count = first & 0x7F
    return int.from_bytes(der[pos + 1:pos + 1 + count], "big"), pos + 1 + count


def der_to_raw(der: bytes) -> bytes:
    """DER ECDSA signature -> 64 bytes r||s, each left-padded to 32 bytes."""
    if der[0] != 0x30:
        raise ValueError("not a DER sequence")
    _, pos = _read_der_length(der, 1)
    parts = []
    for _ in range(2):
        if der[pos] != 0x02:
            raise ValueError("expected a DER integer")
        length, pos = _read_der_length(der, pos + 1)
        value = der[pos:pos + length].lstrip(b"\x00")
        if len(value) > 32:
            raise ValueError("integer longer than 32 bytes")
        parts.append(value.rjust(32, b"\x00"))
        pos += length
    return parts[0] + parts[1]


def _der_integer(value: bytes) -> bytes:
    value = value.lstrip(b"\x00") or b"\x00"
    if value[0] & 0x80:
        value = b"\x00" + value
    return b"\x02" + bytes([len(value)]) + value


def raw_to_der(raw: bytes) -> bytes:
    """64 bytes r||s -> DER ECDSA signature."""
    if len(raw) != 64:
        raise ValueError("raw signature must be 64 bytes")
    body = _der_integer(raw[:32]) + _der_integer(raw[32:])
    return b"\x30" + bytes([len(body)]) + body  # body is at most 70 bytes


def sign(firmware: str, key: str) -> str:
    der = subprocess.run([find_openssl(), "dgst", "-sha256", "-sign", key, firmware],
                         check=True, capture_output=True).stdout
    return base64.b64encode(der_to_raw(der)).decode("ascii")


def verify(firmware: str, key: str, signature: str) -> bool:
    try:
        raw = base64.b64decode(signature, validate=True)
        der = raw_to_der(raw)
    except ValueError:
        return False
    openssl = find_openssl()
    with tempfile.TemporaryDirectory() as tmp:
        pub = os.path.join(tmp, "pub.pem")
        sig = os.path.join(tmp, "sig.der")
        subprocess.run([openssl, "ec", "-in", key, "-pubout", "-out", pub],
                       check=True, capture_output=True)
        with open(sig, "wb") as f:
            f.write(der)
        result = subprocess.run([openssl, "dgst", "-sha256", "-verify", pub,
                                 "-signature", sig, firmware], capture_output=True)
    return result.returncode == 0


def main(argv):
    if len(argv) == 5 and argv[1] == "--verify":
        ok = verify(argv[2], argv[3], argv[4])
        print("OK" if ok else "BAD SIGNATURE")
        return 0 if ok else 1
    if len(argv) == 3:
        print(sign(argv[1], argv[2]))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
