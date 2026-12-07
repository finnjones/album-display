"""Write the release manifest (spec section 5).

Usage:
  python tools/write_manifest.py <tag> <gradle> <config.h> <apk> <firmware.bin> <signature> <out.json>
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


def file_facts(path: str) -> dict:
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return {"size": os.path.getsize(path), "sha256": digest.hexdigest()}


def build_manifest(tag: str, versions: dict, apk_path: str, firmware_path: str, signature: str) -> dict:
    return {
        "manifest": 1,
        "tag": tag,
        "app": {"versionCode": versions["versionCode"], "versionName": versions["versionName"],
                "file": APP_FILE, **file_facts(apk_path)},
        "firmware": {"build": versions["build"], "version": versions["version"],
                     "file": FIRMWARE_FILE, **file_facts(firmware_path), "signature": signature},
    }


def main(argv) -> int:
    if len(argv) != 8:
        print(__doc__)
        return 2
    tag, gradle, config, apk, firmware, signature, out = argv[1:]
    try:
        manifest = build_manifest(tag, release_info.read_versions(gradle, config), apk, firmware, signature)
    except (ValueError, OSError) as e:
        print("write_manifest: %s" % e)
        return 2
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
