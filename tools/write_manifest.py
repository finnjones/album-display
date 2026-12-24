"""Write the release manifest (spec section 5).

Usage:
  python tools/write_manifest.py <tag> <gradle> <config.h> <apk> <firmware.bin> <signature>
      <esp32-s3 firmware.bin> <esp32-s3 signature> <out.json>
Fails if either firmware file is not built for its own chip: the displays cannot run each other's.
Standard library only.
"""

import hashlib
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_info  # noqa: E402

APP_FILE = "AlbumDisplay.apk"
FIRMWARE_FILE = "albumdisplay-firmware.bin"
FIRMWARE_S3_FILE = "albumdisplay-firmware-esp32-s3.bin"

# manifest section -> chip id in the firmware image header (esp_chip_id_t). "firmware" is the classic ESP32: app
# versions from before the second board read only that one.
FIRMWARE_CHIPS = {"firmware": 0, "firmwareEsp32S3": 9}


def chip_id(path: str) -> int:
    """The chip an ESP application image is built for: bytes 12-13 of its header, after the 0xE9 magic byte."""
    with open(path, "rb") as f:
        head = f.read(14)
    if len(head) < 14 or head[0] != 0xE9:
        raise ValueError("%s is not an ESP firmware image" % os.path.basename(path))
    return int.from_bytes(head[12:14], "little")


def file_facts(path: str) -> dict:
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return {"size": os.path.getsize(path), "sha256": digest.hexdigest()}


def firmware_entry(section: str, versions: dict, file: str, path: str, signature: str) -> dict:
    if chip_id(path) != FIRMWARE_CHIPS[section]:
        raise ValueError("%s is built for the wrong chip (id %d)" % (os.path.basename(path), chip_id(path)))
    return {"build": versions["build"], "version": versions["version"],
            "file": file, **file_facts(path), "signature": signature}


def build_manifest(tag: str, versions: dict, apk_path: str, firmware_path: str, signature: str,
                   s3_path: str, s3_signature: str) -> dict:
    return {
        "manifest": 1,
        "tag": tag,
        "app": {"versionCode": versions["versionCode"], "versionName": versions["versionName"],
                "file": APP_FILE, **file_facts(apk_path)},
        "firmware": firmware_entry("firmware", versions, FIRMWARE_FILE, firmware_path, signature),
        "firmwareEsp32S3": firmware_entry("firmwareEsp32S3", versions, FIRMWARE_S3_FILE, s3_path, s3_signature),
    }


def main(argv) -> int:
    if len(argv) != 10:
        print(__doc__)
        return 2
    tag, gradle, config, apk, firmware, signature, s3, s3_signature, out = argv[1:]
    try:
        manifest = build_manifest(tag, release_info.read_versions(gradle, config), apk, firmware, signature,
                                  s3, s3_signature)
    except (ValueError, OSError) as e:
        print("write_manifest: %s" % e)
        return 2
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
