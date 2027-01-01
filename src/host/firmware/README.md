<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Firmware

A core declares the ROMs it needs, by SHA-1. These find them.

| File | What it is |
|---|---|
| `firmware_manager.*` | looks in the file that the user chose, then the user's firmware folder, then the ROMs that come with Vitrine |
| `known_crc32.*` | a known ROM's CRC32, for people to search by. Only the SHA-1 decides |
| `crc32.inl` | the list of them, written by tools/firmware/crc32.py |

The ROMs of every system are listed in [`docs/firmware.md`](../../../docs/firmware.md). Tests: `firmware_tests.cpp` in
`tests/unit/host`.
