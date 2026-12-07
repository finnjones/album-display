"""Check that a firmware image contains none of the private values from secrets.h.

Usage:
  python tools/leak_check.py <firmware.bin> <secrets.h>
Exit 0: clean.  Exit 1: a value (or the text "prov: device key") was found; only macro
names are printed, never values.  Exit 2: the check could not be made (secrets.h missing,
no string macros in it, or a value shorter than 6 characters, which would match by chance).
Standard library only.
"""

import re
import sys

MIN_VALUE_LENGTH = 6
DEVICE_KEY_MARKER = b"prov: device key"
_STRING_MACRO = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+"((?:[^"\\\n]|\\.)*)"', re.MULTILINE)
_ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "'": "'", "0": "\0"}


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


def main(argv) -> int:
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
    if leaks:
        print("LEAK FOUND in firmware: " + ", ".join(leaks))
        return 1
    print("leak check clean")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
