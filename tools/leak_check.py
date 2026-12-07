"""Check that a firmware image contains none of the private values from secrets.h.

Usage:
  python tools/leak_check.py <firmware.bin> <secrets.h>
  python tools/leak_check.py --apk <app.apk>
Exit 0: clean.  Exit 1: a value (or the text "prov: device key") was found, or a build-machine
folder path is present (/home/, /mnt/c, Users/ in firmware; C:\\Users, C:/Users, /home/ in any
APK entry); only macro names, kinds of path and counts are printed, never values.  Exit 2: the check could not be made (secrets.h missing,
no string macros in it, or a value shorter than 6 characters, which would match by chance).
Standard library only.
"""

import re
import sys
import zipfile

MIN_VALUE_LENGTH = 6
DEVICE_KEY_MARKER = b"prov: device key"
_STRING_MACRO = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+"((?:[^"\\\n]|\\.)*)"', re.MULTILINE)
_ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "'": "'", "0": "\0"}


# Folder-path markers that must not appear in published files (they reveal the build machine's user name).
FIRMWARE_PATH_MARKERS = (b"/home/", b"/mnt/c", b"Users/", b"Users\\")
APK_PATH_MARKERS = (b"C:\\Users", b"C:/Users", b"/home/")


class CannotCheck(Exception):
    """The leak check could not be carried out; do not treat the firmware as clean."""


def _unescape(text: str) -> str:
    return re.sub(r"\\(.)", lambda m: _ESCAPES.get(m.group(1), m.group(1)), text)


def string_macros(header_text: str) -> dict:
    """Name -> value of every `#define NAME "value"` line (numbers and other macros ignored)."""
    return {name: _unescape(raw) for name, raw in _STRING_MACRO.findall(header_text)}


def find_leaks(blob: bytes, header_text: str) -> list:
    """Names of string macros whose values occur in blob. Raises CannotCheck if unsafe to judge."""
    macros = string_macros(header_text)
    if not macros:
        raise CannotCheck("no string macros found in the header")
    short = sorted(n for n, v in macros.items() if len(v) < MIN_VALUE_LENGTH)
    if short:
        raise CannotCheck("value shorter than %d characters for: %s" % (MIN_VALUE_LENGTH, ", ".join(short)))
    leaks = [n for n, v in macros.items() if v.encode("utf-8") in blob]
    if DEVICE_KEY_MARKER in blob:
        leaks.append("(text '%s' present)" % DEVICE_KEY_MARKER.decode("ascii"))
    return leaks


# The app's own package com.albumdisplay.app.home is not a folder path.
_OWN_PACKAGE_HOME = b"/app/home/"


def find_path_leaks(blob: bytes, markers=FIRMWARE_PATH_MARKERS) -> list:
    """[(marker text, count)] for every marker present in blob."""
    found = []
    for m in markers:
        n = blob.count(m) - (blob.count(_OWN_PACKAGE_HOME) if m == b"/home/" else 0)
        if n > 0:
            found.append((m.decode("ascii"), n))
    return found


def find_apk_path_leaks(apk_path: str) -> list:
    """Same for an APK: the markers are counted over the bytes of every zip entry."""
    counts = {}
    with zipfile.ZipFile(apk_path) as z:
        for info in z.infolist():
            for marker, n in find_path_leaks(z.read(info), APK_PATH_MARKERS):
                counts[marker] = counts.get(marker, 0) + n
    return list(counts.items())


def describe_path_leaks(found: list) -> str:
    return ", ".join("%s x%d" % (kind, n) for kind, n in found)


def main(argv) -> int:
    if len(argv) == 3 and argv[1] == "--apk":
        try:
            found = find_apk_path_leaks(argv[2])
        except (OSError, zipfile.BadZipFile) as e:
            print("LEAK CHECK COULD NOT RUN: %s" % (getattr(e, "strerror", None) or "not a readable APK"))
            return 2
        if found:
            print("PATH LEAK FOUND in app: " + describe_path_leaks(found))
            return 1
        print("leak check clean")
        return 0
    if len(argv) != 3:
        print(__doc__)
        return 2
    try:
        with open(argv[1], "rb") as f:
            blob = f.read()
        with open(argv[2], "r", encoding="utf-8", errors="replace") as f:
            header = f.read()
        leaks = find_leaks(blob, header)
    except (OSError, CannotCheck) as e:
        print("LEAK CHECK COULD NOT RUN: %s" % (getattr(e, "strerror", None) or e))
        return 2
    paths = find_path_leaks(blob)
    if leaks:
        print("LEAK FOUND in firmware: " + ", ".join(leaks))
    if paths:
        print("PATH LEAK FOUND in firmware: " + describe_path_leaks(paths))
    if leaks or paths:
        return 1
    print("leak check clean")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
