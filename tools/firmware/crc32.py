# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Works out the CRC32 of the firmware files that the cores know by their SHA-1, from the files themselves.

    python tools/firmware/crc32.py <folder>...

Reads the dumps from site/catalogue.json, looks for them in firmware/ and in the folders named, and writes
src/host/firmware/crc32.inl. A line that is there already stays when its file isn't found.
"""

import hashlib
import json
import pathlib
import re
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
TABLE = ROOT / "src/host/firmware/crc32.inl"
HEAD = """// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written by tools/firmware/crc32.py: the first 16 digits of a dump's SHA-1, and its CRC32.
"""


def main():
    catalogue = json.loads((ROOT / "site/catalogue.json").read_text(encoding="utf-8"))
    known = {}
    for system in catalogue["systems"]:
        for requirement in system["firmware"]:
            for file in requirement["files"]:
                known[file["sha1"]] = file["size"]
    sums = {}
    if TABLE.exists():
        old = dict(re.findall(r"\{0x([0-9A-F]{16}), 0x([0-9A-F]{8})\}", TABLE.read_text(encoding="utf-8")))
        sums = {sha: old[sha[:16].upper()] for sha in known if sha[:16].upper() in old}
    sizes = set(known.values())
    for folder in [ROOT / "firmware", *map(pathlib.Path, sys.argv[1:])]:
        for path in folder.rglob("*"):
            if path.is_file() and path.stat().st_size in sizes:
                data = path.read_bytes()
                sha = hashlib.sha1(data).hexdigest()
                if sha in known:
                    sums[sha] = f"{zlib.crc32(data):08X}"
    lines = [f"{{0x{sha[:16].upper()}, 0x{sums[sha]}}}," for sha in sorted(sums)]
    rows = [" ".join(lines[i:i + 3]) for i in range(0, len(lines), 3)]
    TABLE.write_text(HEAD + "\n".join(rows) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(sums)} of {len(known)} dumps")


main()
