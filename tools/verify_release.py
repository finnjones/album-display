"""Checks used by tools/release.sh before and after building.

  verify_release.py files <release-out dir> <firmware-signing-key.pem>
      the APK and firmware in the folder still match manifest.json (size, SHA-256) and the
      firmware signature verifies. Exit 0 if so, 1 otherwise (says which check failed).
  verify_release.py find-apksigner
      prints the path of the newest apksigner in the Android SDK build-tools; exit 1 if none.
  verify_release.py signer-ok
      reads `apksigner verify --print-certs` output on stdin; exit 0 if signed by CN=Album Display.
Standard library only. Never prints keys or signatures.
"""

import glob
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sign_firmware  # noqa: E402
import write_manifest  # noqa: E402

SIGNER_NAME = "CN=Album Display"


def check_files(out_dir: str, key_path: str) -> list:
    """Problems found (empty list = all good)."""
    problems = []
    with open(os.path.join(out_dir, "manifest.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    for section in ("app", "firmware"):
        entry = manifest[section]
        path = os.path.join(out_dir, entry["file"])
        if not os.path.isfile(path):
            problems.append("%s: file missing" % entry["file"])
            continue
        facts = write_manifest.file_facts(path)
        if facts["size"] != entry["size"]:
            problems.append("%s: size differs from manifest" % entry["file"])
        if facts["sha256"] != entry["sha256"]:
            problems.append("%s: SHA-256 differs from manifest" % entry["file"])
    fw = os.path.join(out_dir, manifest["firmware"]["file"])
    if os.path.isfile(fw) and not sign_firmware.verify(fw, key_path, manifest["firmware"]["signature"]):
        problems.append("%s: signature does not verify" % manifest["firmware"]["file"])
    return problems


def find_apksigner(env: dict = None) -> str:
    """Newest build-tools apksigner under ANDROID_HOME / ANDROID_SDK_ROOT / the default SDK folder."""
    env = os.environ if env is None else env
    roots = [env.get("ANDROID_HOME"), env.get("ANDROID_SDK_ROOT"),
             os.path.join(env["LOCALAPPDATA"], "Android", "Sdk") if env.get("LOCALAPPDATA") else None]
    found = []
    for root in filter(None, roots):
        for path in glob.glob(os.path.join(root, "build-tools", "*", "apksigner*")):
            if os.path.basename(path) in ("apksigner", "apksigner.bat"):
                version = os.path.basename(os.path.dirname(path))
                key = tuple(int(n) for n in re.findall(r"\d+", version))
                found.append((key, path))
    if not found:
        raise FileNotFoundError("apksigner not found in the Android SDK build-tools")
    return max(found)[1]


def signer_ok(apksigner_output: str) -> bool:
    return any(SIGNER_NAME in line and "certificate DN" in line for line in apksigner_output.splitlines())


def main(argv) -> int:
    try:
        if len(argv) == 4 and argv[1] == "files":
            problems = check_files(argv[2], argv[3])
            for p in problems:
                print("MISMATCH " + p)
            return 1 if problems else 0
        if len(argv) == 2 and argv[1] == "find-apksigner":
            print(find_apksigner())
            return 0
        if len(argv) == 2 and argv[1] == "signer-ok":
            return 0 if signer_ok(sys.stdin.read()) else 1
    except (OSError, KeyError, ValueError) as e:
        print("verify_release: %s" % e)
        return 2
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
