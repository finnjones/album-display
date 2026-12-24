"""Small helpers for tools/release.sh: read version numbers, pick the next tag, compare releases.

  release_info.py check-rising <gradle> <config.h> <previous-manifest.json>
  release_info.py next-tag <tag> [<tag> ...]
  release_info.py summary <manifest.json>
  release_info.py notes <manifest.json>
  release_info.py field <manifest.json> <tag|commit-file>   (tag only: prints manifest["tag"])
Standard library only. Every parser fails loudly when a value is missing or ambiguous.
"""

import json
import re
import sys


def _single(pattern: str, text: str, what: str) -> str:
    found = re.findall(pattern, text, re.MULTILINE)
    if len(found) != 1:
        raise ValueError("expected exactly one %s, found %d" % (what, len(found)))
    return found[0]


def parse_gradle(text: str):
    """(versionCode, versionName) from build.gradle.kts."""
    code = int(_single(r"^\s*versionCode\s*=\s*(\d+)\s*$", text, "versionCode"))
    name = _single(r'^\s*versionName\s*=\s*"([^"]+)"\s*$', text, "versionName")
    return code, name


def parse_firmware(text: str):
    """(FIRMWARE_VERSION, FIRMWARE_BUILD) from config.h."""
    version = _single(r'^\s*constexpr\s+const\s+char\*\s+FIRMWARE_VERSION\s*=\s*"([^"]+)"\s*;', text,
                      "FIRMWARE_VERSION")
    build = int(_single(r"^\s*constexpr\s+int\s+FIRMWARE_BUILD\s*=\s*(\d+)\s*;", text, "FIRMWARE_BUILD"))
    return version, build


def read_versions(gradle_path: str, config_path: str) -> dict:
    with open(gradle_path, encoding="utf-8") as f:
        code, name = parse_gradle(f.read())
    with open(config_path, encoding="utf-8") as f:
        version, build = parse_firmware(f.read())
    return {"versionCode": code, "versionName": name, "build": build, "version": version}


def next_tag(tags) -> str:
    """r<N> where N is one more than the highest existing r<number> tag; r1 when there is none."""
    numbers = [int(m.group(1)) for t in tags for m in [re.fullmatch(r"r(\d+)", t.strip())] if m]
    return "r%d" % (max(numbers, default=0) + 1)


def is_rising(new: dict, previous_manifest: dict) -> bool:
    """True if the app versionCode or the firmware build is higher than in the previous release."""
    return (new["versionCode"] > previous_manifest["app"]["versionCode"]
            or new["build"] > previous_manifest["firmware"]["build"])


def summary(m: dict) -> str:
    a, f, s3 = m["app"], m["firmware"], m["firmwareEsp32S3"]
    return "\n".join([
        "tag:       %s" % m["tag"],
        "app:       %s (code %d)  %d bytes  sha256 %s" % (a["versionName"], a["versionCode"], a["size"], a["sha256"]),
        "firmware:  %s (build %d)  %d bytes  sha256 %s" % (f["version"], f["build"], f["size"], f["sha256"]),
        "esp32-s3:  %s (build %d)  %d bytes  sha256 %s" % (s3["version"], s3["build"], s3["size"], s3["sha256"]),
    ])


def notes(m: dict) -> str:
    return "App %s (code %d), display firmware %s (build %d)." % (
        m["app"]["versionName"], m["app"]["versionCode"], m["firmware"]["version"], m["firmware"]["build"])


def _load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def main(argv) -> int:
    try:
        cmd = argv[1]
        if cmd == "check-rising" and len(argv) == 5:
            if is_rising(read_versions(argv[2], argv[3]), _load(argv[4])):
                return 0
            print("neither the app versionCode nor the firmware build is higher than the previous release")
            return 1
        if cmd == "next-tag":
            print(next_tag(argv[2:]))
            return 0
        if cmd == "summary" and len(argv) == 3:
            print(summary(_load(argv[2])))
            return 0
        if cmd == "notes" and len(argv) == 3:
            print(notes(_load(argv[2])))
            return 0
        if cmd == "field" and len(argv) == 4 and argv[3] == "tag":
            print(_load(argv[2])["tag"])
            return 0
    except (ValueError, OSError, KeyError, IndexError) as e:
        print("release_info: %s" % e)
        return 2
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
