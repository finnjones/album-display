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

import json  # noqa: E402
import hashlib  # noqa: E402

import leak_check  # noqa: E402
import release_info  # noqa: E402
import sign_firmware  # noqa: E402
import verify_release  # noqa: E402
import write_manifest  # noqa: E402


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


HEADER = """// comment
#pragma once
#define DEV_WIFI_SSID "my-home-wifi"
#define DEV_WIFI_PASS "p@ss\\"word-123"
#define PORT 8080
#define OTA_PASS "ota-secret-xyz"  // trailing comment
"""


class LeakCheckTests(unittest.TestCase):
    def test_finds_only_the_macro_whose_value_is_present(self):
        blob = b"\x00\x01junk my-home-wifi more junk"
        self.assertEqual(leak_check.find_leaks(blob, HEADER), ["DEV_WIFI_SSID"])

    def test_clean_blob_has_no_leaks(self):
        self.assertEqual(leak_check.find_leaks(b"nothing to see", HEADER), [])

    def test_short_value_cannot_be_checked(self):
        with self.assertRaises(leak_check.CannotCheck):
            leak_check.find_leaks(b"x", '#define A "short"\n#define B "long-enough-value"\n')

    def test_no_string_macros_cannot_be_checked(self):
        with self.assertRaises(leak_check.CannotCheck):
            leak_check.find_leaks(b"x", "#define PORT 8080\n")

    def test_escaped_quote_is_unescaped_before_searching(self):
        self.assertEqual(leak_check.string_macros(HEADER)["DEV_WIFI_PASS"], 'p@ss"word-123')
        self.assertEqual(leak_check.find_leaks(b'..p@ss"word-123..', HEADER), ["DEV_WIFI_PASS"])

    def test_numeric_and_commented_macros_ignored(self):
        names = leak_check.string_macros('#define N 12345678\n// #define C "commented-out-1"\n#define S "string-value"\n')
        self.assertEqual(list(names), ["S"])

    def test_device_key_text_is_flagged(self):
        leaks = leak_check.find_leaks(b"..prov: device key abc..", HEADER)
        self.assertEqual(len(leaks), 1)
        self.assertIn("prov: device key", leaks[0])

    def test_command_line_exit_codes_and_no_values_printed(self):
        with tempfile.TemporaryDirectory() as d:
            header = os.path.join(d, "secrets.h")
            fw = os.path.join(d, "fw.bin")
            with open(header, "w") as f:
                f.write(HEADER)
            run = lambda: subprocess.run([sys.executable, os.path.join(HERE, "leak_check.py"), fw, header],
                                         capture_output=True, text=True)
            with open(fw, "wb") as f:
                f.write(b"clean")
            self.assertEqual(run().returncode, 0)
            with open(fw, "wb") as f:
                f.write(b"has ota-secret-xyz inside")
            r = run()
            self.assertEqual(r.returncode, 1)
            self.assertIn("OTA_PASS", r.stdout)
            self.assertNotIn("ota-secret-xyz", r.stdout + r.stderr)
            os.remove(header)
            self.assertEqual(run().returncode, 2)


GRADLE = """android {
    defaultConfig {
        versionCode = 2
        versionName = "0.2.0"
    }
}
"""
CONFIG = """constexpr const char* FIRMWARE_VERSION = "0.2.0";
constexpr int FIRMWARE_BUILD = 2;  // integer that rises
"""


class ReleaseInfoTests(unittest.TestCase):
    def test_parsers_read_values(self):
        self.assertEqual(release_info.parse_gradle(GRADLE), (2, "0.2.0"))
        self.assertEqual(release_info.parse_firmware(CONFIG), ("0.2.0", 2))

    def test_parsers_fail_loudly(self):
        with self.assertRaises(ValueError):
            release_info.parse_gradle('versionName = "1"')
        with self.assertRaises(ValueError):
            release_info.parse_gradle(GRADLE + "versionCode = 3\n")
        with self.assertRaises(ValueError):
            release_info.parse_firmware("constexpr int FIRMWARE_BUILD = 2;")

    def test_next_tag(self):
        self.assertEqual(release_info.next_tag([]), "r1")
        self.assertEqual(release_info.next_tag(["r1", "r9", "r10", "v3", "r2-beta"]), "r11")

    def test_rising(self):
        prev = {"app": {"versionCode": 2}, "firmware": {"build": 2}}
        self.assertFalse(release_info.is_rising({"versionCode": 2, "build": 2}, prev))
        self.assertTrue(release_info.is_rising({"versionCode": 3, "build": 2}, prev))
        self.assertTrue(release_info.is_rising({"versionCode": 2, "build": 3}, prev))


def image(chip: int, body: bytes) -> bytes:
    """Bytes with an ESP image header for `chip` in front."""
    return b"\xe9" + bytes(11) + chip.to_bytes(2, "little") + body


CLASSIC, S3 = image(0, b"firmware" * 50), image(9, b"s3 firmware" * 40)


class WriteManifestTests(unittest.TestCase):
    def write(self, d, fw, s3):
        paths = {}
        for name, data in (("apk", b"apk"), ("fw", fw), ("s3", s3), ("gradle", GRADLE.encode()), ("config", CONFIG.encode())):
            paths[name] = os.path.join(d, name)
            with open(paths[name], "wb") as f:
                f.write(data)
        out = os.path.join(d, "manifest.json")
        r = subprocess.run([sys.executable, os.path.join(HERE, "write_manifest.py"), "r3", paths["gradle"], paths["config"],
                            paths["apk"], paths["fw"], "SIG==", paths["s3"], "S3SIG==", out], capture_output=True, text=True)
        return r, out

    def test_swapped_or_foreign_firmware_is_refused(self):
        for fw, s3 in ((S3, CLASSIC), (CLASSIC, CLASSIC), (S3, S3), (CLASSIC, b"not an image at all")):
            with tempfile.TemporaryDirectory() as d:
                r, out = self.write(d, fw, s3)
                self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
                self.assertFalse(os.path.exists(out))

    def test_manifest_has_exactly_the_spec_fields_and_correct_facts(self):
        with tempfile.TemporaryDirectory() as d:
            paths = {}
            for name, data in (("apk", b"apk bytes" * 100), ("fw", CLASSIC), ("s3", S3),
                               ("gradle", GRADLE.encode()), ("config", CONFIG.encode())):
                paths[name] = os.path.join(d, name)
                with open(paths[name], "wb") as f:
                    f.write(data)
            out = os.path.join(d, "manifest.json")
            r = subprocess.run([sys.executable, os.path.join(HERE, "write_manifest.py"), "r3", paths["gradle"],
                                paths["config"], paths["apk"], paths["fw"], "SIG==", paths["s3"], "S3SIG==", out],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            with open(out) as f:
                m = json.load(f)
            self.assertEqual(list(m), ["manifest", "tag", "app", "firmware", "firmwareEsp32S3"])
            self.assertEqual(m["manifest"], 1)
            self.assertEqual(m["tag"], "r3")
            self.assertEqual(list(m["app"]), ["versionCode", "versionName", "file", "size", "sha256"])
            self.assertEqual(list(m["firmware"]), ["build", "version", "file", "size", "sha256", "signature"])
            self.assertEqual((m["app"]["versionCode"], m["app"]["versionName"]), (2, "0.2.0"))
            self.assertEqual((m["firmware"]["build"], m["firmware"]["version"]), (2, "0.2.0"))
            self.assertEqual(m["app"]["file"], "AlbumDisplay.apk")
            self.assertEqual(m["firmware"]["file"], "albumdisplay-firmware.bin")
            self.assertEqual(m["app"]["size"], 900)
            self.assertEqual(m["firmware"]["size"], len(CLASSIC))
            self.assertEqual(m["app"]["sha256"], hashlib.sha256(b"apk bytes" * 100).hexdigest())
            self.assertEqual(m["firmware"]["sha256"], hashlib.sha256(CLASSIC).hexdigest())
            self.assertEqual(m["firmware"]["signature"], "SIG==")
            self.assertEqual(list(m["firmwareEsp32S3"]), list(m["firmware"]))
            self.assertEqual(m["firmwareEsp32S3"]["file"], "albumdisplay-firmware-esp32-s3.bin")
            self.assertEqual(m["firmwareEsp32S3"]["sha256"], hashlib.sha256(S3).hexdigest())
            self.assertEqual((m["firmwareEsp32S3"]["build"], m["firmwareEsp32S3"]["signature"]), (2, "S3SIG=="))
            self.assertIn("r3", release_info.summary(m))


class VerifyReleaseTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = self.tmp.name
        self.addCleanup(self.tmp.cleanup)
        self.key = os.path.join(self.dir, "key.pem")
        subprocess.run([sign_firmware.find_openssl(), "ecparam", "-name", "prime256v1", "-genkey", "-noout",
                        "-out", self.key], check=True, capture_output=True)
        self.out = os.path.join(self.dir, "out")
        os.mkdir(self.out)
        with open(os.path.join(self.out, "AlbumDisplay.apk"), "wb") as f:
            f.write(b"apk" * 50)
        def firmware(name, data):
            path = os.path.join(self.out, name)
            with open(path, "wb") as f:
                f.write(data)
            return dict(file=name, signature=sign_firmware.sign(path, self.key), **write_manifest.file_facts(path))
        manifest = {"manifest": 1, "tag": "r1",
                    "app": dict(file="AlbumDisplay.apk", **write_manifest.file_facts(os.path.join(self.out, "AlbumDisplay.apk"))),
                    "firmware": firmware("albumdisplay-firmware.bin", CLASSIC),
                    "firmwareEsp32S3": firmware("albumdisplay-firmware-esp32-s3.bin", S3)}
        with open(os.path.join(self.out, "manifest.json"), "w") as f:
            json.dump(manifest, f)

    def test_matching_files_pass(self):
        self.assertEqual(verify_release.check_files(self.out, self.key), [])

    def test_changed_apk_is_reported(self):
        with open(os.path.join(self.out, "AlbumDisplay.apk"), "ab") as f:
            f.write(b"x")
        problems = verify_release.check_files(self.out, self.key)
        self.assertEqual(len(problems), 2)  # size and hash

    def test_changed_firmware_fails_hash_and_signature(self):
        for name in ("albumdisplay-firmware.bin", "albumdisplay-firmware-esp32-s3.bin"):
            with self.subTest(name):
                with open(os.path.join(self.out, name), "r+b") as f:
                    f.seek(40)
                    f.write(b"X")
                problems = [p for p in verify_release.check_files(self.out, self.key) if p.startswith(name + ":")]
                self.assertTrue(any("SHA-256" in p for p in problems))
                self.assertTrue(any("signature" in p for p in problems))

    def test_firmware_for_the_wrong_chip_is_reported(self):
        path = os.path.join(self.out, "manifest.json")
        with open(path) as f:
            m = json.load(f)
        m["firmware"], m["firmwareEsp32S3"] = m["firmwareEsp32S3"], m["firmware"]
        with open(path, "w") as f:
            json.dump(m, f)
        problems = verify_release.check_files(self.out, self.key)
        self.assertEqual(len([p for p in problems if "wrong chip" in p]), 2)

    def test_missing_file_is_reported(self):
        os.remove(os.path.join(self.out, "AlbumDisplay.apk"))
        self.assertEqual(verify_release.check_files(self.out, self.key), ["AlbumDisplay.apk: file missing"])

    def test_find_apksigner_picks_newest_version(self):
        for v in ("34.0.0", "9.0.0", "36.0.0"):
            d = os.path.join(self.dir, "sdk", "build-tools", v)
            os.makedirs(d)
            open(os.path.join(d, "apksigner.bat"), "w").close()
        found = verify_release.find_apksigner({"ANDROID_HOME": os.path.join(self.dir, "sdk")})
        self.assertIn("36.0.0", found)
        with self.assertRaises(FileNotFoundError):
            verify_release.find_apksigner({"ANDROID_HOME": os.path.join(self.dir, "nowhere")})

    DIGEST = "f185d58e5c21f5f93cb77b4f7b5b8de00b8dfa343ba99ff9016f09a652f76d43"

    def signer_text(self, digest=DIGEST, name="CN=Album Display, O=Home"):
        return ("Signer #1 certificate DN: %s\n" % name
                + "Signer #1 certificate SHA-256 digest: %s\n" % digest
                + "Signer #1 certificate SHA-1 digest: 0000\n")

    def test_signer_check(self):
        self.assertTrue(verify_release.signer_ok(self.signer_text(), self.DIGEST))
        self.assertTrue(verify_release.signer_ok(self.signer_text(self.DIGEST.upper()), self.DIGEST))
        self.assertFalse(verify_release.signer_ok(self.signer_text(name="CN=Android Debug, O=Android"), self.DIGEST))
        self.assertFalse(verify_release.signer_ok("", self.DIGEST))

    def test_signer_with_other_certificate_is_refused(self):
        self.assertFalse(verify_release.signer_ok(self.signer_text("ab" * 32), self.DIGEST))

    def test_signer_without_digest_line_is_refused(self):
        self.assertFalse(verify_release.signer_ok("Signer #1 certificate DN: CN=Album Display, O=Home\n", self.DIGEST))

    def test_two_signers_are_refused(self):
        two = self.signer_text() + self.signer_text().replace("Signer #1", "Signer #2")
        self.assertFalse(verify_release.signer_ok(two, self.DIGEST))

    def test_pinned_digest_file_is_the_default(self):
        self.assertTrue(verify_release.signer_ok(self.signer_text()))
        self.assertFalse(verify_release.signer_ok(self.signer_text("ab" * 32)))


class PathLeakTests(unittest.TestCase):
    def test_firmware_kinds(self):
        blob = b"x /home/someone/.platformio/a.cpp y /home/b/c /mnt/c/foo Users/z Users\\z"
        found = dict(leak_check.find_path_leaks(blob))
        self.assertEqual(found, {"/home/": 2, "/mnt/c": 1, "Users/": 1, "Users\\": 1})

    def test_clean_firmware(self):
        self.assertEqual(leak_check.find_path_leaks(b"./.platformio/packages/x.cpp and /usr/lib"), [])

    def test_apk_scans_every_zip_entry_including_compressed(self):
        import zipfile
        with tempfile.TemporaryDirectory() as d:
            apk = os.path.join(d, "a.apk")
            with zipfile.ZipFile(apk, "w", zipfile.ZIP_DEFLATED) as z:
                z.writestr("classes.dex", b"..C:\\Users\\me\\proj.." * 50)
                z.writestr("res/x.txt", b"clean")
                z.writestr("lib/y.so", b"C:/Users/me /home/me")
            found = dict(leak_check.find_apk_path_leaks(apk))
            self.assertEqual(found, {"C:\\Users": 50, "C:/Users": 1, "/home/": 1})

    def test_the_apps_own_home_package_is_not_a_path(self):
        import zipfile
        with tempfile.TemporaryDirectory() as d:
            apk = os.path.join(d, "a.apk")
            with zipfile.ZipFile(apk, "w") as z:
                z.writestr("classes.dex", b"Lcom/albumdisplay/app/home/HomeScreenKt;")
            self.assertEqual(leak_check.find_apk_path_leaks(apk), [])
            with zipfile.ZipFile(apk, "w") as z:
                z.writestr("classes.dex", b"Lcom/albumdisplay/app/home/HomeScreenKt; /home/me/x")
            self.assertEqual(leak_check.find_apk_path_leaks(apk), [("/home/", 1)])

    def test_clean_apk(self):
        import zipfile
        with tempfile.TemporaryDirectory() as d:
            apk = os.path.join(d, "a.apk")
            with zipfile.ZipFile(apk, "w") as z:
                z.writestr("classes.dex", b"nothing here")
            self.assertEqual(leak_check.find_apk_path_leaks(apk), [])

    def test_command_line_path_check_names_kind_and_count_not_text(self):
        with tempfile.TemporaryDirectory() as d:
            header = os.path.join(d, "secrets.h")
            fw = os.path.join(d, "fw.bin")
            with open(header, "w") as f:
                f.write(HEADER)
            with open(fw, "wb") as f:
                f.write(b"at /home/someone-private/x.cpp")
            r = subprocess.run([sys.executable, os.path.join(HERE, "leak_check.py"), fw, header],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 1)
            self.assertIn("/home/", r.stdout)
            self.assertNotIn("someone-private", r.stdout + r.stderr)

    def test_command_line_apk_mode(self):
        import zipfile
        with tempfile.TemporaryDirectory() as d:
            apk = os.path.join(d, "a.apk")
            with zipfile.ZipFile(apk, "w") as z:
                z.writestr("classes.dex", b"C:\\Users\\secretname\\x")
            run = lambda: subprocess.run([sys.executable, os.path.join(HERE, "leak_check.py"), "--apk", apk],
                                         capture_output=True, text=True)
            r = run()
            self.assertEqual(r.returncode, 1)
            self.assertNotIn("secretname", r.stdout + r.stderr)
            with zipfile.ZipFile(apk, "w") as z:
                z.writestr("classes.dex", b"clean")
            self.assertEqual(run().returncode, 0)


if __name__ == "__main__":
    unittest.main()
