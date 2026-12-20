#!/usr/bin/env python3
"""Repository hygiene check for VioAVR CI and local development.

Verifies:
1. No case-insensitive path collisions (breaks macOS/Windows checkouts).
2. No tracked native binaries (ELF, PE, Mach-O) or build artifact extensions.
"""

from __future__ import annotations

import pathlib
import subprocess
import sys

FORBIDDEN_EXTS = {".elf", ".o", ".a", ".so", ".dylib", ".dll", ".exe", ".cm", ".bin"}
BINARY_MAGICS = (
    b"\x7fELF",
    b"\xfe\xed\xfa\xce",
    b"\xce\xfa\xed\xfe",
    b"\xfe\xed\xfa\xcf",
    b"\xcf\xfa\xed\xfe",
)


def main() -> int:
    files = [
        line
        for line in subprocess.check_output(["git", "ls-files"], text=True).splitlines()
        if line
    ]

    errors: list[str] = []

    seen: dict[str, str] = {}
    for f in files:
        key = f.lower()
        if key in seen:
            errors.append(f"Case-insensitive collision: {seen[key]!r} <-> {f!r}")
        else:
            seen[key] = f

    for f in files:
        p = pathlib.Path(f)
        if not p.is_file():
            continue
        if p.suffix.lower() in FORBIDDEN_EXTS:
            errors.append(f"Forbidden tracked binary/artifact extension: {f}")
            continue
        with p.open("rb") as fp:
            head = fp.read(4)
        if head in BINARY_MAGICS or head[:2] == b"MZ":
            errors.append(f"Tracked native executable/library binary: {f}")

    if errors:
        print("Repository hygiene check failed:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print(f"OK: {len(files)} tracked files checked (0 collisions, 0 native binaries).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
