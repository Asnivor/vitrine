# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Works out the CRC32, MD5 and SHA-256 of the firmware files that the cores know by their SHA-1, from the files.

    python tools/firmware/checksums.py <folder>...

Reads the dumps from site/catalogue.json, looks for them in firmware/ and in the folders named, also in zip archives,
and writes src/host/firmware/sums.inl. A line that is there already stays when its file isn't found.
"""

import hashlib
import json
import pathlib
import re
import sys
import zipfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
TABLE = ROOT / "src/host/firmware/sums.inl"
HEAD = """// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written by tools/firmware/checksums.py: the first 16 digits of a dump's SHA-1, its CRC32, its MD5 and its SHA-256, which
// are zeros where nobody here has the file.
"""


def sum_row(data):
    md5, sha256 = hashlib.md5(data).hexdigest().upper(), hashlib.sha256(data).hexdigest().upper()
    halves = [f"0x{text[at:at + 16]}" for text in (md5, sha256) for at in range(0, len(text), 16)]
    return f"0x{zlib.crc32(data):08X}, {{{', '.join(halves[:2])}}}, {{{', '.join(halves[2:])}}}"


def files_in(folder, sizes):
    for path in folder.rglob("*"):
        if not path.is_file():
            continue
        if path.stat().st_size in sizes:
            yield path.read_bytes()
        if path.suffix.lower() == ".zip" and zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as archive:
                for entry in archive.infolist():
                    if entry.file_size in sizes and not entry.flag_bits & 1:
                        yield archive.read(entry)


def main():
    catalogue = json.loads((ROOT / "site/catalogue.json").read_text(encoding="utf-8"))
    known = {}
    for system in catalogue["systems"]:
        for requirement in system["firmware"]:
            for file in requirement["files"]:
                known[file["sha1"]] = file["size"]
    sums = {}
    if TABLE.exists():
        old = dict(re.findall(r"^\{0x([0-9A-F]{16}), (.*)\},$", TABLE.read_text(encoding="utf-8"), re.M))
        sums = {sha: old[sha[:16].upper()] for sha in known if sha[:16].upper() in old}
    sizes = set(known.values())
    seen = set()
    for folder in [ROOT / "firmware", *map(pathlib.Path, sys.argv[1:])]:
        for data in files_in(folder, sizes):
            sha = hashlib.sha1(data).hexdigest()
            if sha in known and sha not in seen:
                seen.add(sha)
                sums[sha] = sum_row(data)
    lines = [f"{{0x{sha[:16].upper()}, {sums[sha]}}}," for sha in sorted(sums)]
    TABLE.write_text(HEAD + "\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(sums)} of {len(known)} dumps; {len(seen)} of them from their files")


main()
