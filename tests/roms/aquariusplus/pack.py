# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Packs test.bin into romfs.bin, the ESP32's own files as the Aquarius+ has them: a record for each file (its length,
the place, size, date, time and packed size, the name), a nought, and the files packed with xz. Run it here:

    python pack.py
"""
import lzma
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
NAME = b"test.bin\0"
data = (HERE / "test.bin").read_bytes()
packed = lzma.compress(data, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC32,
                       filters=[{"id": lzma.FILTER_LZMA2, "preset": 9, "dict_size": 1 << 15}])
length = 17 + len(NAME)
record = struct.pack("<BIIHHI", length, length + 1, len(data), 0x5999, 0x6000, len(packed))
(HERE / "romfs.bin").write_bytes(record + NAME + b"\0" + packed)
