#!/usr/bin/env python3
"""Production guard: the production firmware holds no demo mode, sample data or membership.

The kiosk's sources also build the demo firmware (esp32-kiosk/src/variant.h): its parts are written between "#if KIOSK_DEMO" and "#endif"
(or "#else" for the production alternative). This script cuts those parts out, as the compiler does for the production build, and searches
what is left of every firmware source. variant.h, which only defines the flag, is the one file not searched.
The built binaries are checked as well: tools/build_flasher.py --check looks for the demo texts in firmware.bin.

    python3 tests/production_guard.py        # exit 1 and the offending lines if the production firmware has any demo or membership text
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FOLDERS = ["esp32-kiosk/src", "promini-relay/src", "shared/relay_proto"]
SUFFIXES = {".cpp", ".h", ".c", ".ino"}
SKIP = {"variant.h"}
FORBIDDEN = re.compile(r"\bdemo\b|\bmember(s|ship)?\b", re.IGNORECASE)
OPEN, ELSE, CLOSE = re.compile(r"^\s*#\s*(if|ifdef|ifndef)\b"), re.compile(r"^\s*#\s*(else|elif)\b"), re.compile(r"^\s*#\s*endif\b")
OWN = {"#if KIOSK_DEMO": True, "#if !KIOSK_DEMO": False}     # value of "is this the demo build" for which the part is kept


def production_text(path):
    """The file as the production build sees it: (line number, line) for every line that is kept."""
    stack, kept = [], []                                       # stack: ("own", kept_in_production) or ("other", True)
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        directive = re.sub(r"\s*(//.*|/\*.*\*/)\s*$", "", line.strip())
        if "KIOSK_DEMO" in line and line.lstrip().startswith("#") and directive not in OWN:
            sys.exit(f"{path.relative_to(ROOT)}:{number}: only '#if KIOSK_DEMO' and '#if !KIOSK_DEMO' (with #else and #endif) may test the flag: {line.strip()}")
        if directive in OWN:
            stack.append(("own", not OWN[directive]))
            continue
        if OPEN.match(line):
            stack.append(("other", True))
        elif ELSE.match(line) and stack and stack[-1][0] == "own":
            stack[-1] = ("own", not stack[-1][1])
            continue
        elif CLOSE.match(line):
            if not stack:
                sys.exit(f"{path.relative_to(ROOT)}:{number}: #endif without #if")
            if stack.pop()[0] == "own":
                continue
        if all(keep for kind, keep in stack if kind == "own"):
            kept.append((number, line))
    if stack:
        sys.exit(f"{path.relative_to(ROOT)}: a #if is never closed")
    return kept


def main():
    files = sorted(p for folder in FOLDERS for p in (ROOT / folder).rglob("*")
                   if p.is_file() and p.suffix in SUFFIXES and "fonts" not in p.parts and p.name not in SKIP)
    found = [f"{path.relative_to(ROOT)}:{number}: {line.strip()}" for path in files for number, line in production_text(path) if FORBIDDEN.search(line)]
    if found:
        print("\n".join(found))
        print("FAIL: demo or membership text in the production firmware (see above). Put it between #if KIOSK_DEMO and #endif.")
        sys.exit(1)
    print(f"production guard: no demo or membership text in {len(files)} firmware files (the KIOSK_DEMO parts are cut out)")


if __name__ == "__main__":
    main()
