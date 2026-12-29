# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes the small archives in this folder, all with the same two files, "side a.tap" and "side b.tap"."""

import bz2
import gzip
import io
import lzma
import pathlib
import struct
import subprocess
import sys
import zipfile
import zlib

HERE = pathlib.Path(__file__).parent
FILES = {"side b.tap": b"second side" * 20, "side a.tap": b"first side" * 20}


def zipped(files):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            archive.writestr(zipfile.ZipInfo(name), data)
    return out.getvalue()


def crc16(data):  # LHA's
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = crc >> 1 ^ (0xA001 if crc & 1 else 0)
    return crc


def lha(files):  # not compressed, headers of level 0
    out = b""
    for name, data in files.items():
        name = name.encode()
        rest = b"-lh0-" + struct.pack("<IIIBB", len(data), len(data), 0x5A210000, 0x20, 0)
        rest += bytes([len(name)]) + name + struct.pack("<H", crc16(data))
        out += bytes([len(rest), sum(rest) & 0xFF]) + rest + data
    return out + b"\0"


def rar(files):  # RAR 1.5 to 4, not compressed
    def block(kind, flags, rest, data=b""):
        head = struct.pack("<BHH", kind, flags, len(rest) + 7) + rest
        return struct.pack("<H", zlib.crc32(head) & 0xFFFF) + head + data

    out = b"Rar!\x1a\x07\x00" + block(0x73, 0, bytes(6))
    for name, data in files.items():
        name = name.encode()
        rest = struct.pack("<IIBIIBBHI", len(data), len(data), 2, zlib.crc32(data), 0x5A210000, 20, 0x30, len(name), 0x20)
        out += block(0x74, 0x8000, rest + name, data)
    return out + block(0x7B, 0x4000, b"")


def main(bsdtar):
    (HERE / "two.rar").write_bytes(rar(FILES))
    (HERE / "two.lzh").write_bytes(lha(FILES))
    a = FILES["side a.tap"]
    (HERE / "side a.tap.gz").write_bytes(gzip.compress(a, mtime=0))
    (HERE / "side a.tap.bz2").write_bytes(bz2.compress(a))
    (HERE / "side a.tap.xz").write_bytes(lzma.compress(a))
    inner = {name.replace(".tap", ".zip"): zipped({name: data}) for name, data in FILES.items()}
    (HERE / "nested.zip").write_bytes(zipped({"about.txt": b"two sides", **inner}))
    for name, data in FILES.items():
        (HERE / name).write_bytes(data)
    subprocess.run([bsdtar, "-c", "-f", "two.7z", "--format", "7zip", *FILES], cwd=HERE, check=True)
    for name in FILES:
        (HERE / name).unlink()


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "bsdtar")
