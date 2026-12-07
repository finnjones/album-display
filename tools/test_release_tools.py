"""Tests for the release signing tools. Run from the repo root:
  python -m unittest tools/test_release_tools.py -v
Uses the real openssl and a throw-away key in a temporary directory."""

import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import sign_firmware  # noqa: E402


def der_int(value: bytes) -> bytes:
    """DER INTEGER for a big-endian unsigned value."""
    value = value.lstrip(b"\x00") or b"\x00"
    if value[0] & 0x80:
        value = b"\x00" + value
    return b"\x02" + bytes([len(value)]) + value


def der_sig(r: bytes, s: bytes) -> bytes:
    body = der_int(r) + der_int(s)
    return b"\x30" + bytes([len(body)]) + body


class DerConversion(unittest.TestCase):
    def test_pads_short_r_to_32_bytes(self):
        r = bytes(range(1, 32))  # 31 bytes
        s = bytes([0x7F]) * 32
        raw = sign_firmware.der_to_raw(der_sig(r, s))
        self.assertEqual(len(raw), 64)
        self.assertEqual(raw[:32], b"\x00" + r)
        self.assertEqual(raw[32:], s)

    def test_strips_leading_zero_of_high_bit_integer(self):
        r = bytes([0x80]) + bytes(31)  # DER adds a 0x00 in front
        s = bytes([0xFF]) * 32
        der = der_sig(r, s)
        self.assertEqual(der[4:6], b"\x00\x80")
        raw = sign_firmware.der_to_raw(der)
        self.assertEqual(raw, r + s)

    def test_raw_to_der_round_trip(self):
        for r, s in [(bytes([1]) * 32, bytes([0x90]) * 32),
                     (b"\x00" * 3 + bytes([5]) * 29, bytes([0x20]) * 32)]:
            raw = r + s
            self.assertEqual(sign_firmware.der_to_raw(sign_firmware.raw_to_der(raw)), raw)


class WithOpenssl(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.dir = cls.tmp.name
        cls.key = os.path.join(cls.dir, "key.pem")
        cls.openssl = sign_firmware.find_openssl()
        subprocess.run([cls.openssl, "ecparam", "-name", "prime256v1", "-genkey",
                        "-noout", "-out", cls.key], check=True, capture_output=True)
        cls.fw = os.path.join(cls.dir, "firmware.bin")
        with open(cls.fw, "wb") as f:
            f.write(os.urandom(5000))

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def tool(self, *args):
        return subprocess.run([sys.executable, os.path.join(HERE, *args[:1])] + list(args[1:]),
                              capture_output=True, text=True)

    def test_raw_to_der_verifies_with_openssl(self):
        der = subprocess.run([self.openssl, "dgst", "-sha256", "-sign", self.key, self.fw],
                             check=True, capture_output=True).stdout
        der2 = sign_firmware.raw_to_der(sign_firmware.der_to_raw(der))
        sig = os.path.join(self.dir, "sig.der")
        pub = os.path.join(self.dir, "pub.pem")
        with open(sig, "wb") as f:
            f.write(der2)
        subprocess.run([self.openssl, "ec", "-in", self.key, "-pubout", "-out", pub],
                       check=True, capture_output=True)
        r = subprocess.run([self.openssl, "dgst", "-sha256", "-verify", pub,
                            "-signature", sig, self.fw], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_sign_then_verify_passes(self):
        out = self.tool("sign_firmware.py", self.fw, self.key)
        self.assertEqual(out.returncode, 0, out.stderr)
        sig = out.stdout.strip()
        self.assertEqual(len(sig), 88)
        ok = self.tool("sign_firmware.py", "--verify", self.fw, self.key, sig)
        self.assertEqual(ok.returncode, 0, ok.stderr)

    def test_flipped_byte_fails_verification(self):
        sig = self.tool("sign_firmware.py", self.fw, self.key).stdout.strip()
        with open(self.fw, "rb") as f:
            data = bytearray(f.read())
        data[100] ^= 0x01
        bad = os.path.join(self.dir, "bad.bin")
        with open(bad, "wb") as f:
            f.write(data)
        r = self.tool("sign_firmware.py", "--verify", bad, self.key, sig)
        self.assertEqual(r.returncode, 1)

    def test_header_matches_openssl_public_key(self):
        out = self.tool("pubkey_header.py", self.key)
        self.assertEqual(out.returncode, 0, out.stderr)
        self.assertIn("safe to publish", out.stdout)
        self.assertIn("constexpr uint8_t UPDATE_PUBKEY[65]", out.stdout)
        body = out.stdout.split("UPDATE_PUBKEY[65]", 1)[1]
        got = bytes(int(h, 16) for h in re.findall(r"0x([0-9a-fA-F]{2})", body))
        self.assertEqual(len(got), 65)
        self.assertEqual(got[0], 0x04)
        der = subprocess.run([self.openssl, "ec", "-in", self.key, "-pubout", "-outform", "DER"],
                             check=True, capture_output=True).stdout
        self.assertEqual(got, der[-65:])


if __name__ == "__main__":
    unittest.main()
